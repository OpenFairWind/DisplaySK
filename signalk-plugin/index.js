/*
 * displaysk-editor
 *
 * Serves any number of ESP32-P4 touch displays from one Signal K server.
 * Each display has an id (set in its firmware) and shows one layout from the
 * layout library. Layouts are written in MDL (Mast Display Language) or with
 * the visual editor web app shipped in public/.
 *
 * Per display <id>:
 *   server -> display (deltas)
 *     displays.<id>.config     compiled layout JSON (v2)
 *     displays.<id>.page       current page index
 *     displays.<id>.night      night palette on/off
 *     displays.<id>.command    {seq, cmds:[{id, prop, value}]}
 *     displays.<id>.rename     {to, seq}: the display saves the new id and reconnects
 *                              under it; null once it announced itself as <to>
 *   display -> server (PUT)
 *     displays.announce        {id, fw, w, h, touch, board, net, rssi, rename}   on connect + every minute
 *     displays.<id>.event      {page, id, event, value?}  touch events (an autopilot widget:
 *                              standby, mode, adjust, tack: carried out by the plugin)
 *     displays.<id>.page       page index after a swipe / goto
 *   anyone -> server (PUT)
 *     displays.<id>.page | night | command
 *     displays.<id>.rename     new id (online displays whose firmware follows renames)
 *
 * Remote control (DisplaySK Remote web app, Node-RED, KIP…), standard Signal K,
 * no admin rights needed (PUT needs a user with write access):
 *     displays.list         [{id, name, online, orientation, page, pageId, pages:[{id,title}]}]
 *     displays.scenes       [{id, name, icon, pages:{displayId: pageId}}]   PUT: replace all
 *     displays.scene        PUT a scene id or name -> every display jumps to its page
 *     displays.activeScene  {id, name, time, skipped}  last scene applied
 *
 * REST API for the editor (admin only when security is on):
 *   GET  /plugins/displaysk-editor/api/state
 *   PUT  /plugins/displaysk-editor/api/config
 *   POST /plugins/displaysk-editor/api/compile
 *   POST /plugins/displaysk-editor/api/displays/:id/(page|night|command|rename)
 *   PUT  /plugins/displaysk-editor/api/splash        splash image (PNG, BMP or GIF bytes)
 *   DELETE /plugins/displaysk-editor/api/splash      back to the built-in DisplaySK logo
 *
 * Splash screen image for the displays (read access: a display's device token,
 * signalk-server >= 2.31; any client with security off):
 *   GET  /plugins/displaysk-editor/splash/:hash      the image named in displays.<id>.config "splash"
 */

const fs = require('fs')
const path = require('path')
const mdl = require('./public/mdl.js')

const EXAMPLES = ['x362']   // others the editor can start a layout from (GET /api/example?name=)
const DEFAULT_MDL = fs.readFileSync(path.join(__dirname, 'examples', 'default.mdl'), 'utf8')
const PROPS = ['text', 'color', 'bg', 'visible', 'value', 'reset']   // reset: minmax, graph, timer
const DISPLAY_ID = /^[a-z0-9_]{1,15}$/
const RESERVED_IDS = ['announce', 'list', 'scene', 'scenes', 'activescene', 'all']
const SCENE_ID = /^[a-z0-9_-]{1,24}$/
const LAYOUT_ID = /^[a-z0-9_-]{1,24}$/
const ONLINE_MS = 150 * 1000
const VERSION = require('./package.json').version

module.exports = function (app) {
  const plugin = {
    id: 'displaysk-editor',
    name: 'DisplaySK Editor',
    description: 'Touch displays (ESP32-P4) with pages and widgets: layouts, events and commands over Signal K'
  }

  /* state that survives plugin restarts (saving from the editor restarts the plugin) */
  const pageOf = {}            // display id -> page index
  const status = {}            // display id -> {lastSeen, fw, w, h, touch, rename}
  const renaming = {}          // new id -> old id, until the display announces the new one
  let night = false

  /* per-run state */
  let cfg = null               // normalised configuration
  let compiled = {}            // layout id -> compile result
  let layoutErrors = {}        // layout id -> message
  let handled = new Set()      // display ids with PUT handlers in this run
  let timers = []
  let unsubs = []
  let restartPlugin = null

  plugin.schema = {
    type: 'object',
    description: 'Use the "DisplaySK Editor" web app (Webapps menu) to edit displays, layouts, pages and widgets visually.',
    properties: {
      nightMode: { type: 'string', title: 'Night palette', enum: ['auto', 'day', 'night'], default: 'auto', description: 'auto follows environment.mode (signalk-derived-data)' },
      splash: {
        type: 'object',
        title: 'Splash screen (the image: upload it in the DisplaySK Editor, Displays tab)',
        properties: {
          timeoutMs: { type: 'integer', title: 'Longest time on screen at start, ms (0 = none)', minimum: 0, maximum: 60000, default: 15000 },
          bg: { type: 'string', title: 'Background colour (#rrggbb)', pattern: '^#[0-9a-fA-F]{6}$', default: '#ffffff' }
        }
      },
      displays: {
        type: 'array',
        title: 'Displays',
        items: {
          type: 'object',
          required: ['id', 'layout'],
          properties: {
            id: { type: 'string', title: 'Display id (as set in the firmware)', pattern: '^[a-z0-9_]{1,15}$' },
            name: { type: 'string', title: 'Name' },
            layout: { type: 'string', title: 'Layout id' },
            flip: { type: 'boolean', title: 'Mounted upside down (rotate 180°)', default: false },
            autoCycleSeconds: { type: 'number', title: 'Auto-cycle pages every N seconds (0 = off)', default: 0 }
          }
        }
      },
      scenes: {
        type: 'array',
        title: 'Scenes (edit them in the DisplaySK Remote web app)',
        items: {
          type: 'object',
          required: ['id', 'name'],
          properties: {
            id: { type: 'string', title: 'Scene id', pattern: '^[a-z0-9_-]{1,24}$' },
            name: { type: 'string', title: 'Name' },
            icon: { type: 'string', title: 'Icon (emoji)' },
            pages: { type: 'object', title: 'Display id -> page id', additionalProperties: { type: 'string' } }
          }
        }
      },
      layouts: {
        type: 'array',
        title: 'Layouts',
        items: {
          type: 'object',
          required: ['id', 'mdl'],
          properties: {
            id: { type: 'string', title: 'Layout id', pattern: '^[a-z0-9_-]{1,24}$' },
            name: { type: 'string', title: 'Name' },
            mdl: { type: 'string', title: 'MDL' }
          }
        }
      }
    }
  }
  plugin.uiSchema = { layouts: { items: { mdl: { 'ui:widget': 'textarea', 'ui:options': { rows: 20 } } } } }

  /* ----------------------------------------------------------- splash -- */

  /* The image is kept in the plugin's data directory (splash.img + splash.json);
     its timeout and background colour are in the configuration (cfg.splash). */
  function dataDir () {
    const d = app.getDataDirPath ? app.getDataDirPath() : path.join(__dirname, 'data')
    fs.mkdirSync(d, { recursive: true })
    return d
  }
  let splashImage = null   // {hash, fmt, size, w, h, name} or null = the built-in logo; bytes read on demand

  function loadSplash () {
    splashImage = null
    try {
      const meta = JSON.parse(fs.readFileSync(path.join(dataDir(), 'splash.json'), 'utf8'))
      const bytes = fs.readFileSync(path.join(dataDir(), 'splash.img'))
      const s = mdl.splashSniff(bytes)
      if (!s.error && mdl.splashHash(bytes) === meta.hash && bytes.length === meta.size) splashImage = Object.assign({}, meta, s)
    } catch (e) { /* none */ }
  }

  function saveSplash (bytes, name) {
    if (!bytes || !bytes.length) throw new Error('empty image')
    if (bytes.length > mdl.SPLASH.maxSize) throw Object.assign(new Error(`image is ${bytes.length} bytes: at most ${mdl.SPLASH.maxSize}`), { code: 413 })
    const s = mdl.splashSniff(bytes)
    if (s.error) throw new Error(s.error)
    const meta = { hash: mdl.splashHash(bytes), fmt: s.fmt, size: bytes.length, w: s.w, h: s.h, name: String(name || '').slice(0, 80) }
    fs.writeFileSync(path.join(dataDir(), 'splash.img'), bytes)
    fs.writeFileSync(path.join(dataDir(), 'splash.json'), JSON.stringify(meta))
    splashImage = meta
    return meta
  }

  function deleteSplash () {
    for (const f of ['splash.img', 'splash.json']) { try { fs.unlinkSync(path.join(dataDir(), f)) } catch (e) { /* gone */ } }
    splashImage = null
  }

  /* what each display's layout carries: "hash" "" = the built-in logo */
  function splashValue () {
    const i = splashImage
    return { ms: cfg.splash.timeoutMs, bg: cfg.splash.bg, hash: i ? i.hash : '', fmt: i ? i.fmt : '', size: i ? i.size : 0 }
  }

  function splashState () {
    return Object.assign({ custom: !!splashImage }, splashImage || {}, { timeoutMs: cfg.splash.timeoutMs, bg: cfg.splash.bg })
  }

  function normaliseSplash (s) {
    s = s && typeof s === 'object' ? s : {}
    const ms = Number(s.timeoutMs)
    return {
      timeoutMs: Number.isInteger(ms) && ms >= 0 && ms <= mdl.SPLASH.maxMs ? ms : mdl.SPLASH.defaultMs,
      bg: /^#[0-9a-f]{6}$/i.test(s.bg || '') ? s.bg.toLowerCase() : mdl.SPLASH.defaultBg
    }
  }

  /* ----------------------------------------------------------- config -- */

  // v0.1/v0.2 single-display settings become layout "default" on display "mast"
  function normalise (opts = {}) {
    let layouts = Array.isArray(opts.layouts) ? opts.layouts.filter(l => l && l.id) : []
    let displays = Array.isArray(opts.displays) ? opts.displays.filter(d => d && d.id) : []
    if (layouts.length === 0) {
      let src = DEFAULT_MDL
      try {
        if (opts.layoutFile) src = fs.readFileSync(opts.layoutFile, 'utf8')
        else if (opts.layout && opts.layout.trim()) src = opts.layout
        else if (Array.isArray(opts.pages) && opts.pages.length) src = mdl.fromSimplePages(opts.pages)
      } catch (e) {
        app.error(`cannot read layout: ${e.message}`)
      }
      layouts = [{ id: 'default', name: 'Default', mdl: src }]
    }
    if (displays.length === 0) {
      displays = [{ id: 'mast', name: 'Mast', layout: layouts[0].id, autoCycleSeconds: opts.autoCycleSeconds || 0 }]
    }
    return {
      splash: normaliseSplash(opts.splash),
      scenes: normaliseScenes(opts.scenes),
      nightMode: ['auto', 'day', 'night'].includes(opts.nightMode) ? opts.nightMode : 'auto',
      layouts: layouts.map(l => ({ id: l.id, name: l.name || l.id, mdl: String(l.mdl || '') })),
      displays: displays.map(d => ({ id: d.id, name: d.name || d.id, layout: d.layout || layouts[0].id, flip: d.flip === true, autoCycleSeconds: d.autoCycleSeconds > 0 ? d.autoCycleSeconds : 0 }))
    }
  }

  function normaliseScenes (list) {
    return (Array.isArray(list) ? list : []).filter(sc => sc && sc.id).map(sc => ({
      id: String(sc.id),
      name: String(sc.name || sc.id).slice(0, 40),
      icon: sc.icon ? String(sc.icon).slice(0, 8) : '',
      pages: Object.fromEntries(Object.entries(sc.pages || {}).filter(([k, v]) => typeof v === 'string' && v).map(([k, v]) => [k, v]))
    }))
  }

  function validateScenes (list) {
    const errors = []
    if (!Array.isArray(list)) return [{ where: 'scenes', message: 'must be an array' }]
    if (list.length > 50) errors.push({ where: 'scenes', message: 'max 50 scenes' })
    const ids = new Set()
    for (const sc of list) {
      const w = `scene ${sc && sc.id}`
      if (!sc || typeof sc !== 'object') { errors.push({ where: 'scenes', message: 'each scene must be an object' }); continue }
      if (!SCENE_ID.test(sc.id || '')) errors.push({ where: w, message: 'id: a-z, 0-9, _ and -, max 24' })
      else if (ids.has(sc.id)) errors.push({ where: w, message: 'duplicate scene id' })
      ids.add(sc.id)
      if (!sc.name || typeof sc.name !== 'string') errors.push({ where: w, message: 'name is required' })
      if (sc.pages !== undefined && (typeof sc.pages !== 'object' || Array.isArray(sc.pages))) errors.push({ where: w, message: 'pages must be {displayId: pageId}' })
      for (const [k, v] of Object.entries(sc.pages || {})) {
        if (!DISPLAY_ID.test(k)) errors.push({ where: w, message: `bad display id "${k}"` })
        if (typeof v !== 'string') errors.push({ where: w, message: `page for ${k} must be a page id` })
      }
    }
    return errors
  }

  // full check before saving; returns a list of {where, message}
  function validate (c) {
    const errors = []
    if (!c || !Array.isArray(c.layouts) || !Array.isArray(c.displays)) return [{ where: 'config', message: 'layouts and displays must be arrays' }]
    if (c.layouts.length === 0) errors.push({ where: 'layouts', message: 'at least one layout is needed' })
    const lids = new Set()
    for (const l of c.layouts) {
      if (!LAYOUT_ID.test(l.id || '')) errors.push({ where: `layout ${l.id}`, message: 'id: a-z, 0-9, _ and -, max 24' })
      else if (lids.has(l.id)) errors.push({ where: `layout ${l.id}`, message: 'duplicate layout id' })
      lids.add(l.id)
      try {
        mdl.compile(l.mdl || '')
      } catch (e) {
        errors.push({ where: `layout ${l.id}`, layout: l.id, message: e.message })
      }
    }
    const dids = new Set()
    for (const d of c.displays) {
      if (!DISPLAY_ID.test(d.id || '')) errors.push({ where: `display ${d.id}`, message: 'id: a-z, 0-9 and _, max 15' })
      else if (RESERVED_IDS.includes(d.id)) errors.push({ where: `display ${d.id}`, message: `"${d.id}" is reserved, choose another id` })
      else if (dids.has(d.id)) errors.push({ where: `display ${d.id}`, message: 'duplicate display id' })
      dids.add(d.id)
      if (!lids.has(d.layout)) errors.push({ where: `display ${d.id}`, message: `layout "${d.layout}" does not exist` })
      if (d.flip !== undefined && typeof d.flip !== 'boolean') errors.push({ where: `display ${d.id}`, message: 'flip must be true or false' })
    }
    if (c.nightMode !== undefined && !['auto', 'day', 'night'].includes(c.nightMode)) errors.push({ where: 'nightMode', message: 'auto, day or night' })
    if (c.scenes !== undefined) errors.push(...validateScenes(c.scenes))
    if (c.splash !== undefined) {
      const s = c.splash
      if (!s || typeof s !== 'object' || Array.isArray(s)) errors.push({ where: 'splash', message: 'must be {timeoutMs, bg}' })
      else {
        if (s.timeoutMs !== undefined && !(Number.isInteger(s.timeoutMs) && s.timeoutMs >= 0 && s.timeoutMs <= mdl.SPLASH.maxMs)) errors.push({ where: 'splash', message: `timeout: 0 to ${mdl.SPLASH.maxMs} ms (0 = no splash screen)` })
        if (s.bg !== undefined && !/^#[0-9a-f]{6}$/i.test(s.bg)) errors.push({ where: 'splash', message: 'background: #rrggbb' })
      }
    }
    return errors
  }

  function compileAll () {
    compiled = {}
    layoutErrors = {}
    for (const l of cfg.layouts) {
      try {
        compiled[l.id] = mdl.compile(l.mdl)
      } catch (e) {
        layoutErrors[l.id] = e.message
        compiled[l.id] = mdl.compile(DEFAULT_MDL)
      }
    }
  }

  /* --------------------------------------------------------- displays -- */

  function publish (p, value) {
    app.handleMessage(plugin.id, { updates: [{ values: [{ path: p, value }] }] })
  }

  function displayCfg (id) { return cfg.displays.find(d => d.id === id) }
  // unknown displays that announce themselves get the first layout until configured
  function layoutIdOf (id) { const d = displayCfg(id); return d ? d.layout : cfg.layouts[0].id }
  function compiledOf (id) { return compiled[layoutIdOf(id)] }
  function known (id) { return !!displayCfg(id) || !!status[id] }

  function pageIndex (id, v) {
    const pages = compiledOf(id).layout.pages
    const n = pages.length
    const cur = pageOf[id] || 0
    if (v === 'next') return (cur + 1) % n
    if (v === 'prev') return (cur - 1 + n) % n
    if (Number.isInteger(v) && v >= 0 && v < n) return v
    if (typeof v === 'string') {
      const i = pages.findIndex(p => p.id === v)
      if (i >= 0) return i
      if (/^\d+$/.test(v) && +v < n) return +v
    }
    return -1
  }

  function setPage (id, v) {
    const i = pageIndex(id, v)
    if (i < 0) return false
    pageOf[id] = i
    publish(`displays.${id}.page`, i)
    publishList()
    return true
  }

  function setNight (v) {
    night = !!v
    for (const id of activeIds()) publish(`displays.${id}.night`, night)
    publishList()
  }

  /* --------------------------------------------- remote control: list -- */

  function isOnline (id) { return !!status[id] && Date.now() - status[id].lastSeen < ONLINE_MS }

  function listValue () {
    return activeIds().map(id => {
      const d = displayCfg(id)
      const L = compiledOf(id).layout
      const page = Math.min(pageOf[id] || 0, L.pages.length - 1)
      return {
        id,
        name: d ? d.name : id,
        configured: !!d,
        online: isOnline(id),
        orientation: L.h > L.w ? 'portrait' : 'landscape',
        layout: layoutIdOf(id),
        page,
        pageId: L.pages[page].id,
        pages: L.pages.map(p => ({ id: p.id, title: p.title })),
        net: status[id] ? status[id].net : undefined,
        rssi: status[id] ? status[id].rssi : undefined,
        night
      }
    })
  }

  let lastList = ''
  function publishList (force) {
    if (!cfg) return
    const v = listValue()
    const j = JSON.stringify(v)
    if (!force && j === lastList) return
    lastList = j
    publish('displays.list', v)
  }

  /* -------------------------------------------- remote control: scenes -- */

  let activeScene = null

  function publishScenes () {
    publish('displays.scenes', cfg.scenes)
  }

  function findScene (v) {
    if (typeof v !== 'string') return null
    const key = v.trim().toLowerCase()
    return cfg.scenes.find(sc => sc.id === key) || cfg.scenes.find(sc => sc.name.toLowerCase() === key) || null
  }

  // every display in the scene jumps to its page; unknown displays/pages are reported, not fatal
  function applyScene (v) {
    const sc = findScene(v)
    if (!sc) throw new Error(`unknown scene "${v}"`)
    const skipped = []
    let applied = 0
    for (const [id, pageId] of Object.entries(sc.pages)) {
      if (!known(id)) { skipped.push(`${id}: display unknown`); continue }
      if (!compiledOf(id).layout.pages.some(p => p.id === pageId)) { skipped.push(`${id}: no page "${pageId}" in its layout`); continue }
      setPage(id, pageId)
      applied++
    }
    activeScene = { id: sc.id, name: sc.name, time: new Date().toISOString(), applied, skipped }
    publish('displays.activeScene', activeScene)
    return activeScene
  }

  function saveScenes (list) {
    const errors = validateScenes(list)
    if (errors.length) throw new Error(errors.map(e => `${e.where}: ${e.message}`).join('; '))
    cfg.scenes = normaliseScenes(list)
    publishScenes()
    // persist without restarting: scenes do not change what the displays show
    const toSave = Object.assign({}, cfg)
    app.savePluginOptions(toSave, err => { if (err) app.error(`cannot save scenes: ${err}`) })
  }

  /* Rotation the display applies to its landscape HDMI panel:
     portrait layouts turn it by 90°, "upside down" mounting adds 180°. */
  function rotOf (id) {
    const L = compiledOf(id).layout
    const d = displayCfg(id)
    return ((L.h > L.w ? 90 : 0) + (d && d.flip ? 180 : 0)) % 360
  }

  // how the layout fits the panel the display reported (native size, e.g. 1280x720)
  function fitOf (id) {
    const s = status[id]
    if (!s || !s.w || !s.h) return null
    const L = compiledOf(id).layout
    const portrait = L.h > L.w
    const sw = portrait ? Math.min(s.w, s.h) : Math.max(s.w, s.h)
    const sh = portrait ? Math.max(s.w, s.h) : Math.min(s.w, s.h)
    if (sw === L.w && sh === L.h) return 'exact'
    return L.w <= sw && L.h <= sh ? 'smaller' : 'larger'
  }

  function publishDisplay (id) {
    const c = compiledOf(id)
    if ((pageOf[id] || 0) >= c.layout.pages.length) pageOf[id] = 0
    publish(`displays.${id}.config`, Object.assign({}, c.layout, { rot: rotOf(id), splash: splashValue() }))
    publish(`displays.${id}.page`, pageOf[id] || 0)
    publish(`displays.${id}.night`, night)
  }

  function activeIds () {
    const ids = new Set(cfg.displays.map(d => d.id))
    for (const [id, s] of Object.entries(status)) if (Date.now() - s.lastSeen < 10 * ONLINE_MS) ids.add(id)
    return [...ids]
  }

  function seen (id, info) {
    status[id] = Object.assign(status[id] || {}, info || {}, { lastSeen: Date.now() })
  }

  /* ---------------------------------------------- commands to display -- */

  // "sog.text=\"hi\"; dpt.visible=0; page wind; night on"
  function parseCommands (id, input) {
    const list = []
    const items = typeof input === 'string'
      ? input.split(/[;\n]/).map(s => s.trim()).filter(Boolean)
      : (Array.isArray(input) ? input : [input])
    for (const it of items) {
      if (typeof it === 'object' && it) {
        for (const prop of PROPS) if (prop in it) list.push({ id: it.id, prop, value: it[prop] })
        if ('page' in it) list.push({ page: it.page })
        if ('night' in it) list.push({ night: it.night })
        continue
      }
      let m
      if ((m = /^page\s+(\S+)$/i.exec(it))) { list.push({ page: m[1] }); continue }
      if ((m = /^night\s+(on|off|1|0|true|false)$/i.exec(it))) { list.push({ night: /^(on|1|true)$/i.test(m[1]) }); continue }
      if ((m = /^([A-Za-z_]\w*)\.(\w+)\s*=\s*(.*)$/.exec(it))) {
        let v = m[3].trim()
        if (/^".*"$/.test(v)) v = v.slice(1, -1)
        else if (v !== '' && Number.isFinite(Number(v))) v = Number(v)
        list.push({ id: m[1], prop: m[2], value: v })
        continue
      }
      throw new Error(`cannot parse command "${it}"`)
    }
    const ids = new Set(compiledOf(id).layout.pages.flatMap(p => p.widgets.map(w => w.id)))
    for (const c of list) {
      if (c.prop === undefined) continue
      if (!ids.has(c.id)) throw new Error(`unknown widget "${c.id}"`)
      if (!PROPS.includes(c.prop)) throw new Error(`unknown property "${c.prop}" (${PROPS.join(', ')})`)
      if (c.prop === 'visible') c.value = !['0', 'false', 'off', 0, false].includes(c.value)
      if (c.prop === 'value' && typeof c.value !== 'number') throw new Error(`${c.id}.value must be a number (Signal K units)`)
      if (c.prop === 'text') c.value = String(c.value).slice(0, 31)
    }
    return list
  }

  function runCommands (id, input) {
    const list = parseCommands(id, input)
    const toDisplay = []
    for (const c of list) {
      if (c.page !== undefined) { if (!setPage(id, c.page)) throw new Error(`unknown page "${c.page}"`) } else if (c.night !== undefined) setNight(c.night)
      else toDisplay.push({ id: c.id, prop: c.prop, value: c.value })
    }
    if (toDisplay.length) publish(`displays.${id}.command`, { seq: Date.now(), cmds: toDisplay })
    return list.length
  }

  /* ----------------------------------------------------------- rename -- */

  // Tell an online display to take another id, and move its settings (layout,
  // name, mounting, auto-cycle, scene pages, current page) to the new id.
  // The display keeps its Signal K token: it is not tied to the id.
  function renameDisplay (from, to) {
    if (typeof to !== 'string' || !DISPLAY_ID.test(to)) throw new Error('new id: a-z, 0-9 and _, max 15')
    if (RESERVED_IDS.includes(to)) throw new Error(`"${to}" is reserved, choose another id`)
    if (to === from) throw new Error('same id')
    if (displayCfg(to) || isOnline(to)) throw Object.assign(new Error(`id "${to}" is already used`), { code: 409 })
    if (!isOnline(from)) throw Object.assign(new Error('the display is offline: rename it on its Settings screen'), { code: 409 })
    if (!status[from].rename) throw Object.assign(new Error('this firmware cannot be renamed remotely: set the id on its Settings screen'), { code: 409 })

    publish(`displays.${from}.rename`, { to, seq: Date.now() })
    renaming[to] = from
    let save = false
    const d = displayCfg(from)
    if (d) {
      d.id = to
      if (d.name === from) d.name = to
      save = true
    }
    for (const sc of cfg.scenes) {
      if (sc.pages[from] !== undefined) {
        sc.pages[to] = sc.pages[from]
        delete sc.pages[from]
        save = true
      }
    }
    if (pageOf[from] !== undefined) pageOf[to] = pageOf[from]
    delete pageOf[from]
    status[to] = Object.assign({}, status[from])
    delete status[from]
    ensureHandlers(to)
    publishDisplay(to)   // its layout is waiting when it subscribes under the new id
    publishList()
    publishScenes()
    updateStatus()
    if (save) {
      // no restart: the handlers of the new id are registered above
      app.savePluginOptions(Object.assign({}, cfg), err => { if (err) app.error(`cannot save the renamed display: ${err}`) })
    }
    app.debug && app.debug(`display "${from}" renamed "${to}"`)
  }

  /* ----------------------------------------------- events from display -- */

  function currentValue (p) {
    const node = app.getSelfPath && app.getSelfPath(p)
    return node && typeof node === 'object' && 'value' in node ? node.value : node
  }

  async function handleEvent (id, ev) {
    if (!ev || typeof ev !== 'object' || typeof ev.id !== 'string' || typeof ev.event !== 'string') {
      throw new Error('event must be {page, id, event, value?}')
    }
    seen(id)
    // a select sends which option was chosen (its index); its value is in the layout
    const widget = compiledOf(id).layout.pages.flatMap(p => p.widgets).find(w => w.id === ev.id)
    if (widget && widget.t === 'autopilot') return handlePilot(id, widget, ev)
    const sel = widget && widget.t === 'select' ? widget : null
    if (sel && ev.event === 'change') {
      if (!Number.isInteger(ev.value) || !(ev.value in sel.vals)) throw new Error(`${ev.id}: no option ${JSON.stringify(ev.value)}`)
      ev = Object.assign({}, ev, { value: mdl.literal(sel.vals[ev.value]) })
    }
    if (widget && mdl.CONTROLS.includes(widget.t)) ev = Object.assign({}, ev, { value: controlValue(widget, ev) })
    publish(`displays.${id}.event`, { display: id, page: ev.page, id: ev.id, event: ev.event, value: ev.value, time: new Date().toISOString() })

    const a = compiledOf(id).actions[ev.id]
    if (!a || !(ev.event in a.triggers)) return
    let value = a.triggers[ev.event]
    if (value === undefined) {
      if (a.toggle) value = !currentValue(a.state)
      else if (ev.value !== undefined) value = ev.value
      else value = true
    }
    const to = (a.paths && a.paths[ev.event]) || a.put || a.emit   // a dimmer has a path for each event
    if (a.emit) publish(a.paths ? to : a.emit, value)
    if (a.put) {
      const put = a.paths ? to : a.put
      const err = await putPath(put, value)
      if (err) app.error(`PUT ${put}=${JSON.stringify(value)} failed: ${err}`)
    }
  }

  // What a switch, a dimmer or a stepper sent, checked: the value for Signal K
  function controlValue (w, ev) {
    const v = ev.value
    const bad = () => new Error(`${ev.id}: ${ev.event} ${JSON.stringify(v)} is not valid`)
    if (ev.event === 'switch' || (ev.event === 'change' && w.t === 'switch')) {
      if (![0, 1, true, false].includes(v)) throw bad()
      return w.vals ? mdl.literal(w.vals[+v]) : !!v
    }
    if (ev.event !== 'change') return v
    if (typeof v !== 'number' || !Number.isFinite(v)) throw bad()
    const lo = w.t === 'dimmer' ? 0 : mdl.toSI(w.unit || 'raw', w.min)
    const hi = w.t === 'dimmer' ? 1 : mdl.toSI(w.unit || 'raw', w.max)
    return Math.max(lo, Math.min(hi, v))
  }

  // PUT a path of this vessel; resolves to null, or to why it failed
  function putPath (p, value) {
    return new Promise(resolve => {
      const done = reply => {
        if (reply && reply.state === 'PENDING') return
        resolve(reply && reply.statusCode && reply.statusCode >= 300 ? String(reply.message || reply.statusCode) : null)
      }
      try {
        const r = app.putSelfPath(p, value, done)
        if (r && r.state && r.state !== 'PENDING') done(r)
        else if (r && typeof r.then === 'function') r.then(done, e => resolve(e.message))
      } catch (e) {
        resolve(e.message)
      }
    })
  }

  /* -------------------------------------------------------- autopilot -- */

  const PILOT = 'steering.autopilot'
  const PILOT_STEPS = [-10, -1, 1, 10]
  const PILOT_MS = 10000       // an autopilot that has not answered by then did not do it
  const pilotNote = {}         // "display widget" -> timer that takes the message away

  // The pilot registered with the server's autopilot API (v2), or null. The server gives
  // plugins no function to command it, only to provide one, so this looks inside.
  function pilotProvider () {
    const api = app.autopilotApi
    if (!api || !(api.autopilotProviders instanceof Map) || !api.defaultDeviceId) return null
    const provider = api.autopilotProviders.get(api.defaultProviderId)
    return provider ? { provider, device: api.defaultDeviceId } : null
  }

  async function pilotV2 ({ provider, device }, cmd, value) {
    if (cmd === 'standby') return provider.disengage(device)
    if (cmd === 'adjust') return provider.adjustTarget(value * Math.PI / 180, device)
    if (cmd === 'tack') return provider.tack(value < 0 ? 'port' : 'starboard', device)
    const info = await provider.getData(device)
    const o = (info && info.options) || {}
    const states = (o.states || []).map(s => s.name)
    if (states.includes(value) || (!states.length && !(o.modes || []).length)) return provider.setState(value, device)
    if (!(o.modes || []).includes(value)) throw new Error(`The pilot has no mode ${value}`)
    await provider.setMode(value, device)          // pilots with states like enabled/disabled
    if (!info.engaged) await provider.engage(device)
  }

  // the paths of @signalk/signalk-autopilot, also on servers without the v2 API
  async function pilotV1 (cmd, value) {
    const err = cmd === 'adjust' ? await putPath(PILOT + '.actions.adjustHeading', value)
      : cmd === 'tack' ? await putPath(PILOT + '.actions.tack', value < 0 ? 'port' : 'starboard')
        : await putPath(PILOT + '.state', cmd === 'standby' ? 'standby' : value)
    if (err) throw new Error(/not supported|no .*handler/i.test(err) ? 'No autopilot on the server' : err)
  }

  function inTime (promise) {
    let t
    return Promise.race([promise, new Promise((resolve, reject) => { t = setTimeout(() => reject(new Error('The autopilot did not answer')), PILOT_MS) })]).finally(() => clearTimeout(t))
  }

  async function pilotCommand (cmd, value) {
    const v2 = pilotProvider()
    if (cmd !== 'standby') return inTime(v2 ? pilotV2(v2, cmd, value) : pilotV1(cmd, value))
    // letting go of the helm: when one way fails, try the other
    if (!v2) return inTime(pilotV1(cmd))
    try { await inTime(pilotV2(v2, cmd)) } catch (e) {
      app.error(`autopilot standby (v2 API): ${(e && e.message) || e}; trying PUT ${PILOT}.state`)
      try { await inTime(pilotV1(cmd)) } catch (e2) { throw e }
    }
  }

  // a line of text on the widget, for 6 seconds
  function notePilot (id, wid, message) {
    const key = `${id} ${wid}`
    const show = text => publish(`displays.${id}.command`, { seq: Date.now(), cmds: [{ id: wid, prop: 'text', value: text }] })
    clearTimeout(pilotNote[key])
    delete pilotNote[key]
    show([...message].slice(0, 31).join(''))
    pilotNote[key] = setTimeout(() => { delete pilotNote[key]; show('') }, 6000)
    if (pilotNote[key].unref) pilotNote[key].unref()
  }

  // A button of an autopilot widget. The display already asked for the second tap; what it
  // sends is checked again here, against what the server knows now.
  async function handlePilot (id, w, ev) {
    let value
    if (ev.event === 'mode') {
      if (!Number.isInteger(ev.value) || !(ev.value in w.vals)) throw new Error(`${ev.id}: no mode ${JSON.stringify(ev.value)}`)
      value = w.vals[ev.value]
    } else if (ev.event === 'adjust') {
      if (!PILOT_STEPS.includes(ev.value)) throw new Error(`${ev.id}: adjust must be ${PILOT_STEPS.join(', ')}`)
      value = ev.value
    } else if (ev.event === 'tack') {
      if (!w.tacks || ![-1, 1].includes(ev.value)) throw new Error(`${ev.id}: no such tack`)
      value = ev.value
    } else if (ev.event !== 'standby') throw new Error(`${ev.id}: unknown event ${ev.event}`)
    publish(`displays.${id}.event`, { display: id, page: ev.page, id: ev.id, event: ev.event, value, time: new Date().toISOString() })
    try {
      if ((ev.event === 'adjust' || ev.event === 'tack') && !mdl.pilotState(w, currentValue).engaged) throw new Error('Autopilot is not engaged')
      await pilotCommand(ev.event, value)
    } catch (e) {
      const why = String((e && e.message) || e || 'refused')
      app.error(`autopilot ${ev.event}${value === undefined ? '' : ' ' + value} from display ${id}: ${why}`)
      notePilot(id, ev.id, why)
      throw new Error(why)
    }
  }

  /* ----------------------------------------------------- PUT handlers -- */

  const ok = { state: 'COMPLETED', statusCode: 200 }
  const bad = (msg, code = 400) => ({ state: 'COMPLETED', statusCode: code, message: msg })

  function ensureHandlers (id) {
    if (handled.has(id)) return
    handled.add(id)
    const ctx = 'vessels.self'
    const base = `displays.${id}`
    const gone = () => !known(id)
    app.registerPutHandler(ctx, `${base}.page`, (c, p, v) => {
      if (gone()) return bad('unknown display', 404)
      seen(id)
      return setPage(id, v) ? ok : bad('page index, page id, "next" or "prev"')
    })
    app.registerPutHandler(ctx, `${base}.night`, (c, p, v) => { setNight(v); return ok })
    app.registerPutHandler(ctx, `${base}.command`, (c, p, v) => {
      if (gone()) return bad('unknown display', 404)
      try { runCommands(id, v); return ok } catch (e) { return bad(e.message) }
    })
    app.registerPutHandler(ctx, `${base}.rename`, (c, p, v) => {
      if (gone()) return bad('unknown display', 404)
      try { renameDisplay(id, v); return ok } catch (e) { return bad(e.message, e.code || 400) }
    })
    app.registerPutHandler(ctx, `${base}.event`, (c, p, v, cb) => {
      if (gone()) return bad('unknown display', 404)
      handleEvent(id, v).then(() => cb(ok), e => cb(bad(e.message)))
      return { state: 'PENDING' }
    })
  }

  function announce (v) {
    if (!v || typeof v !== 'object' || !DISPLAY_ID.test(v.id || '')) return bad('announce needs {id} (a-z, 0-9, _)')
    if (RESERVED_IDS.includes(v.id)) return bad(`display id "${v.id}" is reserved`)
    const fresh = !status[v.id]
    seen(v.id, {
      fw: typeof v.fw === 'string' ? v.fw.slice(0, 40) : undefined,
      w: Number.isFinite(v.w) ? v.w : undefined,
      h: Number.isFinite(v.h) ? v.h : undefined,
      touch: typeof v.touch === 'boolean' ? v.touch : undefined,
      board: typeof v.board === 'string' ? v.board.slice(0, 48) : undefined,
      net: ['ethernet', 'wifi', 'none'].includes(v.net) ? v.net : undefined,
      rssi: Number.isFinite(v.rssi) ? v.rssi : undefined,
      rename: v.rename === true
    })
    if (renaming[v.id]) {   // renamed: clear the order, or a display set back to the old id would follow it again
      publish(`displays.${renaming[v.id]}.rename`, null)
      delete renaming[v.id]
    }
    if (fresh && !displayCfg(v.id)) app.debug && app.debug(`new display "${v.id}" shows layout ${layoutIdOf(v.id)}`)
    ensureHandlers(v.id)
    publishDisplay(v.id)
    publishList()
    updateStatus()
    return ok
  }

  function updateStatus () {
    if (!app.setPluginStatus) return
    const online = activeIds().filter(id => status[id] && Date.now() - status[id].lastSeen < ONLINE_MS).length
    const errs = Object.keys(layoutErrors)
    const msg = `${cfg.displays.length} display(s), ${online} online, ${cfg.layouts.length} layout(s)`
    if (errs.length && app.setPluginError) app.setPluginError(`${msg} - error in layout ${errs[0]}: ${layoutErrors[errs[0]]}`)
    else app.setPluginStatus(msg)
  }

  /* ------------------------------------------------------------- REST -- */

  function stateJson () {
    const ids = [...new Set([...cfg.displays.map(d => d.id), ...Object.keys(status)])]
    return {
      version: VERSION,
      night,
      config: cfg,
      activeScene,
      layoutErrors,
      splash: splashState(),
      displays: ids.map(id => {
        const d = displayCfg(id)
        const s = status[id] || {}
        const c = compiledOf(id)
        return {
          id,
          name: d ? d.name : id,
          configured: !!d,
          layout: layoutIdOf(id),
          orientation: c.layout.h > c.layout.w ? 'portrait' : 'landscape',
          size: [c.layout.w, c.layout.h],
          flip: d ? d.flip : false,
          rot: rotOf(id),
          fit: fitOf(id),
          autoCycleSeconds: d ? d.autoCycleSeconds : 0,
          online: !!s.lastSeen && Date.now() - s.lastSeen < ONLINE_MS,
          lastSeen: s.lastSeen ? new Date(s.lastSeen).toISOString() : null,
          fw: s.fw,
          w: s.w,
          h: s.h,
          touch: s.touch,
          board: s.board,
          net: s.net,
          rssi: s.rssi,
          rename: !!s.rename,
          page: pageOf[id] || 0,
          pages: c.layout.pages.map(p => ({ id: p.id, title: p.title }))
        }
      })
    }
  }

  plugin.registerWithRouter = function (router) {
    const body = req => req.body || {}
    const need = res => { if (!cfg) { res.status(503).json({ error: 'plugin not started' }); return true } return false }

    /* the displays download the splash image here: open to read-only tokens
       where the server knows route permissions (signalk-server >= 2.31) */
    const readable = typeof router.access === 'function' ? router.access('readonly') : router
    readable.get('/splash/:hash', (req, res) => {
      if (!splashImage || req.params.hash !== splashImage.hash) return res.status(404).json({ error: 'no such splash image' })
      res.set('Cache-Control', 'no-cache')
      res.type(splashImage.fmt === 'bmp' ? 'image/bmp' : `image/${splashImage.fmt}`)
      res.send(fs.readFileSync(path.join(dataDir(), 'splash.img')))
    })

    // the editor: upload (raw bytes, any image/* or octet-stream type), remove, preview
    router.put('/api/splash', (req, res) => {
      if (need(res)) return
      const chunks = []
      let size = 0
      let over = false
      req.on('data', c => { size += c.length; if (size > mdl.SPLASH.maxSize) over = true; else chunks.push(c) })
      req.on('end', () => {
        if (over) return res.status(413).json({ ok: false, error: `image larger than ${mdl.SPLASH.maxSize} bytes` })
        try {
          let name = req.get('X-File-Name') || ''
          try { name = decodeURIComponent(name) } catch (e) { /* as sent */ }
          saveSplash(Buffer.concat(chunks), name)
          for (const id of activeIds()) publishDisplay(id)
          res.json({ ok: true, splash: splashState() })
        } catch (e) {
          res.status(e.code || 400).json({ ok: false, error: e.message })
        }
      })
    })
    router.delete('/api/splash', (req, res) => {
      if (need(res)) return
      deleteSplash()
      for (const id of activeIds()) publishDisplay(id)
      res.json({ ok: true, splash: splashState() })
    })
    router.get('/api/splash/image', (req, res) => {
      if (!splashImage) return res.sendFile(path.join(__dirname, 'public', 'splash-default.png'))
      res.set('Cache-Control', 'no-cache')
      res.type(splashImage.fmt === 'bmp' ? 'image/bmp' : `image/${splashImage.fmt}`)
      res.send(fs.readFileSync(path.join(dataDir(), 'splash.img')))
    })

    router.get('/api/state', (req, res) => { if (!need(res)) res.json(stateJson()) })
    router.get('/api/example', (req, res) => {
      const name = req.query && req.query.name
      if (!name) return res.type('text/plain').send(DEFAULT_MDL)
      if (!EXAMPLES.includes(name)) return res.status(404).json({ error: 'no such example' })
      res.type('text/plain').send(fs.readFileSync(path.join(__dirname, 'examples', name + '.mdl'), 'utf8'))
    })

    router.post('/api/compile', (req, res) => {
      try {
        const r = mdl.compile(String(body(req).mdl || ''))
        res.json({ ok: true, layout: r.layout, warnings: r.warnings, paths: r.paths })
      } catch (e) {
        res.json({ ok: false, error: e.message })
      }
    })

    router.put('/api/config', (req, res) => {
      if (need(res)) return
      const next = Object.assign({}, body(req))
      if (next.scenes === undefined) next.scenes = cfg.scenes   // the layout editor does not edit scenes
      const errors = validate(next)
      if (errors.length) return res.status(400).json({ ok: false, errors })
      const clean = normalise(next)
      res.json({ ok: true })
      // restart applies the new configuration (handlers, timers, publication)
      if (restartPlugin) restartPlugin(clean)
      else app.savePluginOptions(clean, () => { plugin.stop(); plugin.start(clean) })
    })

    router.post('/api/displays/:id/:what', (req, res) => {
      if (need(res)) return
      const { id, what } = req.params
      if (!known(id)) return res.status(404).json({ ok: false, error: 'unknown display' })
      const v = body(req).value
      try {
        if (what === 'page') { if (!setPage(id, v)) throw new Error('bad page') } else if (what === 'night') setNight(v)
        else if (what === 'command') runCommands(id, v)
        else if (what === 'rename') renameDisplay(id, v)
        else return res.status(404).json({ ok: false, error: 'unknown action' })
        res.json({ ok: true })
      } catch (e) {
        res.status(e.code || 400).json({ ok: false, error: e.message })
      }
    })
  }

  /* -------------------------------------------------------- lifecycle -- */

  plugin.start = function (opts, restart) {
    restartPlugin = typeof restart === 'function' ? restart : null
    cfg = normalise(opts)
    loadSplash()
    compileAll()
    handled = new Set()
    if (cfg.nightMode !== 'auto') night = cfg.nightMode === 'night'

    app.registerPutHandler('vessels.self', 'displays.announce', (c, p, v) => announce(v))
    app.registerPutHandler('vessels.self', 'displays.scene', (c, p, v) => {
      try {
        const r = applyScene(v)
        return r.applied || !r.skipped.length ? ok : bad(`nothing applied: ${r.skipped.join('; ')}`)
      } catch (e) { return bad(e.message, 404) }
    })
    app.registerPutHandler('vessels.self', 'displays.scenes', (c, p, v) => {
      try { saveScenes(v); return ok } catch (e) { return bad(e.message) }
    })
    for (const id of activeIds()) {
      ensureHandlers(id)
      publishDisplay(id)
    }

    if (cfg.nightMode === 'auto' && app.streambundle) {
      unsubs.push(app.streambundle.getSelfStream('environment.mode').onValue(mode => {
        const n = mode === 'night'
        if (n !== night) setNight(n)
      }))
    }
    for (const d of cfg.displays) {
      if (d.autoCycleSeconds) timers.push(setInterval(() => setPage(d.id, 'next'), d.autoCycleSeconds * 1000))
    }
    timers.push(setInterval(() => { for (const id of activeIds()) publishDisplay(id); publishList(true); publishScenes(); updateStatus() }, 30000))
    timers.push(setInterval(() => publishList(), 5000))   // online/offline changes
    publishList(true)
    publishScenes()
    if (activeScene) publish('displays.activeScene', activeScene)
    updateStatus()
  }

  plugin.stop = function () {
    timers.forEach(clearInterval)
    timers = []
    unsubs.forEach(u => typeof u === 'function' && u())
    unsubs = []
    for (const [key, t] of Object.entries(pilotNote)) {   // no message left on a display
      const [id, wid] = key.split(' ')
      clearTimeout(t)
      delete pilotNote[key]
      publish(`displays.${id}.command`, { seq: Date.now(), cmds: [{ id: wid, prop: 'text', value: '' }] })
    }
  }

  // for tests
  plugin._state = () => stateJson()
  plugin._saveSplash = (bytes, name) => { const m = saveSplash(bytes, name); for (const id of activeIds()) publishDisplay(id); return m }
  plugin._deleteSplash = () => { deleteSplash(); for (const id of activeIds()) publishDisplay(id) }
  return plugin
}
