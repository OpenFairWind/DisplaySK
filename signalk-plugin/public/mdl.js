/*
 * MDL - Mast Display Language (shared by the Signal K plugin and the web editor)
 *
 *   parse(text)   -> doc        editable document (strings, as written)
 *   print(doc)    -> text       canonical MDL text
 *   compile(text | doc) -> { layout, actions, warnings, paths }
 *                               layout = JSON v2 rendered by the ESP32 display
 *   format(unit, dec, si) -> { text, side }   same formatting as the firmware
 *
 * See MDL.md for the language reference.
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory()
  else root.MDL = factory()
})(typeof self !== 'undefined' ? self : this, function () {
  'use strict'

  const UNITS = ['raw', 'kn', 'm/s', 'km/h', 'deg', 'angle', 'bearing', 'm', 'ft', 'nm', 'C', 'V', 'A', '%']
  const UNIT_LABELS = { raw: '', kn: 'kn', 'm/s': 'm/s', 'km/h': 'km/h', deg: '', angle: '', bearing: '', m: 'm', ft: 'ft', nm: 'nm', C: '°C', V: 'V', A: 'A', '%': '%' }
  const TYPES = ['value', 'text', 'button', 'bar', 'dial', 'slider', 'led']
  const EVENTS = ['click', 'long', 'press', 'release', 'change']
  const SLOTS = ['bg', 'fg', 'dim', 'accent', 'panel', 'port', 'stbd', 'line']
  const FONTS = [20, 28, 40, 48]
  const LIMITS = { pages: 16, widgets: 160, perPage: 32, paths: 128, id: 15, text: 31, label: 15, path: 95 }
  const DISPLAY_DEFAULTS = { orientation: 'portrait', w: 720, h: 1280, swipe: 'horizontal', indicator: 'top', tapnext: false, stale: 5 }
  /* logical sizes for the 1280x720 HDMI output, by orientation */
  const SIZES = { portrait: { w: 720, h: 1280 }, landscape: { w: 1280, h: 720 } }
  const DEFAULT_THEMES = {
    day: { bg: '#000000', fg: '#ffffff', dim: '#a0a0a0', accent: '#0a84ff', panel: '#141414', port: '#ff3b30', stbd: '#30d158', line: '#303030' },
    night: { bg: '#000000', fg: '#b00000', dim: '#600000', accent: '#7a0000', panel: '#120000', port: '#b00000', stbd: '#b00000', line: '#300000' }
  }

  /* Attribute catalogue: drives validation here and the inspector in the editor. */
  const ATTRS = {
    label: { kind: 'text', max: LIMITS.label, help: 'Small caption' },
    text: { kind: 'text', max: LIMITS.text, help: 'Text shown (buttons, text widgets)' },
    path: { kind: 'path', help: 'Signal K path shown by the widget' },
    state: { kind: 'path', help: 'Path that lights the button (true / non-zero)' },
    unit: { kind: 'enum', values: UNITS, help: 'Display unit (Signal K values are SI)' },
    dec: { kind: 'int', min: 0, max: 3, help: 'Decimals' },
    min: { kind: 'number', help: 'Range start (display units)' },
    max: { kind: 'number', help: 'Range end (display units)' },
    sweep: { kind: 'int', min: 10, max: 360, help: 'Dial arc in degrees' },
    rotation: { kind: 'int', min: 0, max: 359, help: 'Dial start angle (0 = 3 o\'clock, 90 = 6 o\'clock)' },
    ticks: { kind: 'int', min: 2, max: 121, help: 'Number of ticks' },
    major: { kind: 'int', min: 1, max: 60, help: 'Every Nth tick is major' },
    labels: { kind: 'bool', help: 'Numbers on the dial' },
    color: { kind: 'color', help: 'Text / indicator color' },
    bg: { kind: 'color', help: 'Background' },
    oncolor: { kind: 'color', help: 'LED color when on' },
    offcolor: { kind: 'color', help: 'LED color when off' },
    radius: { kind: 'int', min: 0, max: 500, help: 'Corner radius' },
    font: { kind: 'enum', values: FONTS.map(String), help: 'Text size' },
    align: { kind: 'enum', values: ['left', 'center', 'right'], help: 'Text alignment' },
    x: { kind: 'int', layout: 'free' },
    y: { kind: 'int', layout: 'free' },
    w: { kind: 'int', layout: 'free' },
    h: { kind: 'int', layout: 'free' },
    weight: { kind: 'number', layout: 'stack', help: 'Relative height in a stack' },
    span: { kind: 'int', layout: 'grid', help: 'Columns' },
    rowspan: { kind: 'int', layout: 'grid', help: 'Rows' },
    events: { kind: 'events', help: 'Touch events sent to Signal K' },
    goto: { kind: 'page', help: 'Change page when tapped' },
    put: { kind: 'path', help: 'PUT this path when triggered' },
    emit: { kind: 'path', help: 'Publish this path (delta) when triggered' },
    value: { kind: 'text', help: 'Value to send (true, false, number, text)' },
    trigger: { kind: 'enum', values: EVENTS, help: 'Event that runs put/emit' }
  }
  const COMMON = ['x', 'y', 'w', 'h', 'weight', 'span', 'rowspan', 'label', 'text', 'color', 'bg', 'radius',
    'font', 'align', 'events', 'goto', 'put', 'emit', 'value', 'trigger', 'path', 'unit', 'dec']
  const PER_TYPE = {
    value: [],
    text: [],
    button: ['state'],
    bar: ['min', 'max'],
    dial: ['min', 'max', 'sweep', 'rotation', 'ticks', 'major', 'labels'],
    slider: ['min', 'max'],
    led: ['oncolor', 'offcolor']
  }
  /* attributes the editor shows first for each type */
  const TYPE_MAIN = {
    value: ['label', 'path', 'unit', 'dec'],
    text: ['text', 'path', 'unit', 'dec', 'font', 'align'],
    button: ['text', 'state', 'font'],
    bar: ['label', 'path', 'unit', 'dec', 'min', 'max'],
    dial: ['label', 'path', 'unit', 'dec', 'min', 'max', 'sweep', 'rotation', 'ticks', 'major', 'labels'],
    slider: ['label', 'path', 'unit', 'dec', 'min', 'max'],
    led: ['label', 'path', 'oncolor', 'offcolor']
  }
  const ATTR_ORDER = ['label', 'path', 'state', 'unit', 'dec', 'min', 'max', 'sweep', 'rotation', 'ticks', 'major',
    'labels', 'x', 'y', 'w', 'h', 'weight', 'span', 'rowspan', 'font', 'align', 'color', 'bg', 'oncolor', 'offcolor',
    'radius', 'events', 'put', 'emit', 'value', 'trigger', 'goto']

  class MdlError extends Error {}

  /* ------------------------------------------------------------- lexer -- */

  function tokenize (line, lineNo) {
    const toks = []
    let i = 0
    const readQuoted = () => {
      let s = ''
      i++
      while (i < line.length && line[i] !== '"') {
        if (line[i] === '\\' && i + 1 < line.length) i++
        s += line[i++]
      }
      if (line[i] !== '"') throw new MdlError(`line ${lineNo}: missing closing quote`)
      i++
      return s
    }
    while (i < line.length) {
      const c = line[i]
      if (c === ' ' || c === '\t') { i++; continue }
      if (c === '#') break                      // '#' starts a comment only at the start of a token
      if (c === '"') { toks.push({ str: readQuoted() }); continue }
      let word = ''
      while (i < line.length && !' \t"'.includes(line[i]) && line[i] !== '=') word += line[i++]
      if (line[i] === '=') {
        i++
        let val = ''
        if (line[i] === '"') val = readQuoted()
        else while (i < line.length && !' \t'.includes(line[i])) val += line[i++]
        toks.push({ key: word.toLowerCase(), val })
      } else {
        toks.push({ word })
      }
    }
    return toks
  }

  /* ------------------------------------------------------------- parse -- */

  function parse (src) {
    const doc = { display: {}, themes: { day: {}, night: {} }, pages: [] }
    let page = null
    String(src).split(/\r?\n/).forEach((raw, idx) => {
      const lineNo = idx + 1
      const toks = tokenize(raw, lineNo)
      if (toks.length === 0) return
      const head = toks[0].word
      if (!head) throw new MdlError(`line ${lineNo}: expected a keyword`)
      const kw = head.toLowerCase()
      const where = `line ${lineNo} (${kw})`
      const attrs = {}
      const words = []
      const strs = []
      for (const t of toks.slice(1)) {
        if (t.key !== undefined) attrs[t.key] = t.val
        else if (t.word !== undefined) words.push(t.word)
        else strs.push(t.str)
      }
      if (kw === 'display') {
        Object.assign(doc.display, attrs)
        return
      }
      if (kw === 'theme') {
        const name = words[0]
        if (name !== 'day' && name !== 'night') throw new MdlError(`${where}: theme must be "day" or "night"`)
        Object.assign(doc.themes[name], attrs)
        return
      }
      if (kw === 'page') {
        if (!words[0]) throw new MdlError(`${where}: page needs an id, e.g. page sail "Sail"`)
        page = { id: words[0], title: strs[0], layout: { mode: 'stack' }, widgets: [], line: lineNo }
        doc.pages.push(page)
        return
      }
      if (!page) throw new MdlError(`${where}: "${kw}" must come after a page line`)
      if (kw === 'layout') {
        page.layout = Object.assign({ mode: (words[0] || '').toLowerCase() }, words[1] ? { size: words[1] } : {}, attrs)
        page.layoutLine = lineNo
        return
      }
      if (!TYPES.includes(kw)) throw new MdlError(`${where}: unknown keyword or widget "${kw}" (widgets: ${TYPES.join(', ')})`)
      if (!words[0]) throw new MdlError(`${where}: widget needs an id, e.g. ${kw} bsp ...`)
      const w = { type: kw, id: words[0], attrs, flags: words.slice(1).map(f => f.toLowerCase()), line: lineNo }
      if (strs[0] !== undefined) w.text = strs[0]
      page.widgets.push(w)
    })
    return doc
  }

  /* ------------------------------------------------------------- print -- */

  function quote (v) {
    return '"' + String(v).replace(/\\/g, '\\\\').replace(/"/g, '\\"') + '"'
  }

  function q (v) {
    v = String(v)
    return v === '' || /[\s"]/.test(v) ? quote(v) : v
  }

  function kvs (obj, order) {
    const keys = Object.keys(obj).filter(k => obj[k] !== undefined && obj[k] !== null && obj[k] !== '')
    if (order) {
      keys.sort((a, b) => {
        const ia = order.indexOf(a.split('.')[0])
        const ib = order.indexOf(b.split('.')[0])
        return (ia < 0 ? 999 : ia) - (ib < 0 ? 999 : ib)
      })
    }
    return keys.map(k => `${k}=${q(obj[k])}`).join(' ')
  }

  function print (doc) {
    const out = []
    const d = kvs(doc.display || {})
    if (d) out.push('display ' + d)
    for (const t of ['day', 'night']) {
      const s = kvs((doc.themes || {})[t] || {})
      if (s) out.push(`theme ${t} ${s}`)
    }
    for (const p of doc.pages || []) {
      if (out.length) out.push('')
      out.push(`page ${p.id}${p.title !== undefined && p.title !== '' ? ' ' + quote(p.title) : ''}`)
      const L = p.layout || { mode: 'stack' }
      const lo = Object.assign({}, L)
      delete lo.mode
      delete lo.size
      const extra = kvs(lo)
      if (L.mode !== 'stack' || extra) {
        out.push(`  layout ${L.mode || 'stack'}${L.mode === 'grid' ? ' ' + (L.size || '2x2') : ''}${extra ? ' ' + extra : ''}`)
      }
      for (const w of p.widgets || []) {
        const parts = [w.type, w.id]
        if (w.text !== undefined && w.text !== '') parts.push(quote(w.text))
        const a = kvs(w.attrs || {}, ATTR_ORDER)
        if (a) parts.push(a)
        for (const f of w.flags || []) parts.push(f)
        out.push('  ' + parts.join(' '))
      }
    }
    return out.join('\n') + '\n'
  }

  /* ------------------------------------------------------------ values -- */

  function num (v, where, { min = -Infinity, max = Infinity, int = false } = {}) {
    const n = typeof v === 'number' ? v : Number(v)
    if (v === '' || v === undefined || !Number.isFinite(n)) throw new MdlError(`${where}: "${v}" is not a number`)
    if (n < min || n > max) throw new MdlError(`${where}: ${n} is out of range ${min}..${max}`)
    return int ? Math.round(n) : n
  }

  function color (v, where) {
    v = String(v)
    if (SLOTS.includes(v)) return v
    if (/^#[0-9a-fA-F]{6}$/.test(v)) return v.toLowerCase()
    if (/^#[0-9a-fA-F]{3}$/.test(v)) return '#' + v.slice(1).split('').map(c => c + c).join('').toLowerCase()
    throw new MdlError(`${where}: "${v}" is not a color (#rrggbb or ${SLOTS.join('/')})`)
  }

  function bool (v) {
    if (typeof v === 'boolean') return v
    return !['0', 'off', 'false', 'no'].includes(String(v).toLowerCase())
  }

  function literal (v) {
    if (v === true || v === 'true') return true
    if (v === false || v === 'false') return false
    if (typeof v === 'number') return v
    if (v !== '' && Number.isFinite(Number(v))) return Number(v)
    return v
  }

  /* ----------------------------------------------------------- compile -- */

  function compile (input) {
    const doc = typeof input === 'string' ? parse(input) : input
    const out = Object.assign({ v: 2 }, DISPLAY_DEFAULTS, { themes: JSON.parse(JSON.stringify(DEFAULT_THEMES)), pages: [] })
    const actions = {}
    const warnings = []
    const ids = new Set()
    let nwidgets = 0

    // display + themes
    const D = doc.display || {}
    const dw = 'display'
    for (const k of Object.keys(D)) if (!(k in DISPLAY_DEFAULTS)) throw new MdlError(`${dw}: unknown key "${k}"`)
    if (D.orientation !== undefined && !SIZES[D.orientation]) throw new MdlError(`${dw}: orientation must be portrait or landscape`)
    const orient = D.orientation || (D.w !== undefined && D.h !== undefined && +D.w > +D.h ? 'landscape' : 'portrait')
    out.w = SIZES[orient].w
    out.h = SIZES[orient].h
    if (D.w !== undefined) out.w = num(D.w, dw, { min: 100, max: 4096, int: true })
    if (D.h !== undefined) out.h = num(D.h, dw, { min: 100, max: 4096, int: true })
    if (D.orientation !== undefined && (out.h > out.w) !== (orient === 'portrait')) {
      throw new MdlError(`${dw}: w=${out.w} h=${out.h} is not ${orient} (remove w/h or swap them)`)
    }
    out.orientation = out.h > out.w ? 'portrait' : 'landscape'
    if (D.swipe !== undefined) {
      if (!['horizontal', 'vertical', 'off'].includes(D.swipe)) throw new MdlError(`${dw}: swipe must be horizontal, vertical or off`)
      out.swipe = D.swipe
    }
    if (D.tapnext !== undefined) out.tapnext = bool(D.tapnext)
    if (D.indicator !== undefined) {
      if (!['top', 'bottom', 'off'].includes(D.indicator)) throw new MdlError(`${dw}: indicator must be top, bottom or off`)
      out.indicator = D.indicator
    }
    if (D.stale !== undefined) out.stale = num(D.stale, dw, { min: 0, max: 3600, int: true })
    for (const t of ['day', 'night']) {
      for (const [k, v] of Object.entries((doc.themes || {})[t] || {})) {
        if (!SLOTS.includes(k)) throw new MdlError(`theme ${t}: unknown color "${k}" (${SLOTS.join(', ')})`)
        const c = color(v, `theme ${t}`)
        if (!c.startsWith('#')) throw new MdlError(`theme ${t}: colors must be #rrggbb`)
        out.themes[t][k] = c
      }
    }

    if (!doc.pages || doc.pages.length === 0) throw new MdlError('no pages defined')
    if (doc.pages.length > LIMITS.pages) throw new MdlError(`max ${LIMITS.pages} pages`)
    const pageIds = new Set()
    const pages = []

    for (const P of doc.pages) {
      const pw = P.line ? `line ${P.line} (page)` : `page "${P.id}"`
      if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(P.id || '') || P.id.length > LIMITS.id) throw new MdlError(`${pw}: bad page id "${P.id}" (letters, digits, _; max ${LIMITS.id})`)
      if (pageIds.has(P.id)) throw new MdlError(`${pw}: duplicate page id "${P.id}"`)
      pageIds.add(P.id)

      const Ls = P.layout || { mode: 'stack' }
      const lw = P.layoutLine ? `line ${P.layoutLine} (layout)` : `page "${P.id}" layout`
      const mode = (Ls.mode || 'stack').toLowerCase()
      let L
      if (mode === 'stack' || mode === 'free') L = { mode, gap: 0, pad: 0 }
      else if (mode === 'grid') {
        const m = /^(\d+)x(\d+)$/.exec(Ls.size || '')
        if (!m) throw new MdlError(`${lw}: use "layout grid COLSxROWS", e.g. layout grid 2x3`)
        L = { mode, cols: +m[1], rows: +m[2], gap: 12, pad: 12 }
        if (L.cols < 1 || L.rows < 1 || L.cols > 8 || L.rows > 12) throw new MdlError(`${lw}: grid size out of range`)
      } else throw new MdlError(`${lw}: layout must be stack, grid or free`)
      for (const k of Object.keys(Ls)) if (!['mode', 'size', 'gap', 'pad'].includes(k)) throw new MdlError(`${lw}: unknown key "${k}"`)
      if (Ls.gap !== undefined) L.gap = num(Ls.gap, lw, { min: 0, max: 200, int: true })
      if (Ls.pad !== undefined) L.pad = num(Ls.pad, lw, { min: 0, max: 400, int: true })

      const page = { id: P.id, title: String(P.title !== undefined && P.title !== '' ? P.title : P.id).slice(0, 23), layout: L, items: [], where: pw }
      pages.push(page)
      if ((P.widgets || []).length > LIMITS.perPage) throw new MdlError(`${pw}: max ${LIMITS.perPage} widgets per page`)

      for (const W of P.widgets || []) {
        const kw = W.type
        const where = W.line ? `line ${W.line} (${kw})` : `page "${P.id}" ${kw} "${W.id}"`
        if (!TYPES.includes(kw)) throw new MdlError(`${where}: unknown widget "${kw}"`)
        const id = W.id
        if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(id || '') || id.length > LIMITS.id) throw new MdlError(`${where}: bad widget id "${id}" (letters, digits, _; max ${LIMITS.id})`)
        if (ids.has(id)) throw new MdlError(`${where}: duplicate widget id "${id}" (ids are global)`)
        ids.add(id)
        if (++nwidgets > LIMITS.widgets) throw new MdlError(`${where}: max ${LIMITS.widgets} widgets`)

        const kv = Object.assign({}, W.attrs || {})
        const flags = (W.flags || []).map(f => String(f).toLowerCase())
        const allowed = new Set([...COMMON, ...PER_TYPE[kw]])
        const perEvent = {}
        for (const k of Object.keys(kv)) {
          if (kv[k] === undefined) { delete kv[k]; continue }
          kv[k] = typeof kv[k] === 'string' ? kv[k] : String(kv[k])
          const m = /^value\.([a-z]+)$/.exec(k)
          if (m) {
            if (!EVENTS.includes(m[1])) throw new MdlError(`${where}: "${k}": unknown event "${m[1]}"`)
            perEvent[m[1]] = literal(kv[k])
            continue
          }
          if (!allowed.has(k)) throw new MdlError(`${where}: "${k}" is not an attribute of ${kw}`)
        }
        for (const f of flags) if (f !== 'toggle') throw new MdlError(`${where}: unknown flag "${f}"`)

        const w = { id, t: kw }
        const text = kv.text !== undefined ? kv.text : W.text
        if (text !== undefined && text !== '') w.text = String(text).slice(0, LIMITS.text)
        if (kv.label !== undefined) w.label = kv.label.slice(0, LIMITS.label)
        if (kv.path) {
          if (kv.path.length > LIMITS.path) throw new MdlError(`${where}: path too long`)
          w.path = kv.path
        }
        if (kv.state) w.state = kv.state
        if (kv.unit) {
          if (!UNITS.includes(kv.unit)) throw new MdlError(`${where}: unit "${kv.unit}" unknown (${UNITS.join(' ')})`)
          w.unit = kv.unit
        }
        if (kv.dec !== undefined) w.dec = num(kv.dec, where, { min: 0, max: 3, int: true })
        for (const k of ['min', 'max']) if (kv[k] !== undefined) w[k] = num(kv[k], where)
        if (kv.sweep !== undefined) w.sweep = num(kv.sweep, where, { min: 10, max: 360, int: true })
        if (kv.rotation !== undefined) w.rot = num(kv.rotation, where, { min: 0, max: 359, int: true })
        if (kv.ticks !== undefined) w.ticks = num(kv.ticks, where, { min: 2, max: 121, int: true })
        if (kv.major !== undefined) w.major = num(kv.major, where, { min: 1, max: 60, int: true })
        if (kv.labels !== undefined) w.labels = bool(kv.labels)
        for (const k of ['color', 'bg', 'oncolor', 'offcolor']) if (kv[k] !== undefined) w[k] = color(kv[k], where)
        if (kv.radius !== undefined) w.radius = num(kv.radius, where, { min: 0, max: 500, int: true })
        if (kv.font !== undefined) {
          w.font = num(kv.font, where, { int: true })
          if (!FONTS.includes(w.font)) throw new MdlError(`${where}: font must be one of ${FONTS.join(', ')}`)
        }
        if (kv.align !== undefined) {
          if (!['left', 'center', 'right'].includes(kv.align)) throw new MdlError(`${where}: align must be left, center or right`)
          w.align = kv.align
        }
        if (kv.goto !== undefined) w.goto = kv.goto

        let events = kv.events !== undefined ? kv.events.split(',').map(s => s.trim()).filter(Boolean) : null
        if (events) for (const e of events) if (!EVENTS.includes(e)) throw new MdlError(`${where}: unknown event "${e}" (${EVENTS.join(', ')})`)
        const doesSomething = kv.put || kv.emit || kv.goto || flags.includes('toggle')
        if (!events && Object.keys(perEvent).length) events = Object.keys(perEvent)
        if (!events) {
          if (kw === 'button') events = ['click']
          else if (kw === 'slider') events = ['change']
          else events = doesSomething ? ['click'] : []
        }
        if (events.length) w.ev = events
        if (kw === 'slider' && !events.includes('change')) throw new MdlError(`${where}: a slider must send "change"`)

        if (['bar', 'slider'].includes(kw)) {
          if (w.min === undefined) w.min = 0
          if (w.max === undefined) w.max = 100
        }
        if (kw === 'dial') {
          if (w.min === undefined) w.min = 0
          if (w.max === undefined) w.max = 360
        }
        if (w.min !== undefined && w.max !== undefined && w.max <= w.min) throw new MdlError(`${where}: max must be greater than min`)
        if (kw === 'value' && !w.path) warnings.push(`${where}: value widget "${id}" has no path (set it with commands)`)

        const trigger = kv.trigger || (kw === 'slider' ? 'change' : events[0] || 'click')
        if (kv.trigger !== undefined && !EVENTS.includes(kv.trigger)) throw new MdlError(`${where}: unknown trigger "${kv.trigger}"`)
        const triggers = {}
        if (Object.keys(perEvent).length) Object.assign(triggers, perEvent)
        else triggers[trigger] = kv.value !== undefined ? literal(kv.value) : undefined
        for (const e of Object.keys(triggers)) {
          if ((kv.put || kv.emit) && !events.includes(e)) throw new MdlError(`${where}: "${e}" is not in events=${events.join(',')}`)
        }
        if (kv.put || kv.emit) {
          actions[id] = {
            page: P.id,
            put: kv.put,
            emit: kv.emit,
            toggle: flags.includes('toggle'),
            state: kv.state || kv.put || kv.emit,
            triggers
          }
        } else if (flags.includes('toggle') || kv.value !== undefined || Object.keys(perEvent).length) {
          throw new MdlError(`${where}: toggle/value need put= or emit=`)
        }
        page.items.push({ w, kv, where })
      }
      if (page.items.length === 0) throw new MdlError(`${pw}: page "${P.id}" has no widgets`)
    }

    // layout: absolute x/y/w/h for every widget
    for (const p of pages) {
      const L = p.layout
      const W = out.w - 2 * L.pad
      const H = out.h - 2 * L.pad
      if (L.mode === 'stack') {
        const weights = p.items.map(it => it.kv.weight !== undefined ? num(it.kv.weight, it.where, { min: 0.1, max: 20 }) : 1)
        const total = weights.reduce((a, b) => a + b, 0)
        const avail = H - L.gap * (p.items.length - 1)
        let y = L.pad
        p.items.forEach((it, i) => {
          const h = i === p.items.length - 1 ? out.h - L.pad - y : Math.round(avail * weights[i] / total)
          Object.assign(it.w, { x: L.pad, y, w: W, h })
          if (L.gap === 0 && i < p.items.length - 1) it.w.sep = true
          y += h + L.gap
        })
      } else if (L.mode === 'grid') {
        const inset = out.indicator === 'off' ? 0 : 40
        const yTop = L.pad + (out.indicator === 'top' ? inset : 0)
        const gh = H - (out.indicator === 'off' ? 0 : inset)
        const cw = (W - L.gap * (L.cols - 1)) / L.cols
        const ch = (gh - L.gap * (L.rows - 1)) / L.rows
        const used = Array.from({ length: L.rows }, () => new Array(L.cols).fill(false))
        let r = 0
        let c = 0
        for (const it of p.items) {
          const span = it.kv.span ? num(it.kv.span, it.where, { min: 1, max: L.cols, int: true }) : 1
          const rspan = it.kv.rowspan ? num(it.kv.rowspan, it.where, { min: 1, max: L.rows, int: true }) : 1
          const fits = (rr, cc) => {
            if (cc + span > L.cols || rr + rspan > L.rows) return false
            for (let a = rr; a < rr + rspan; a++) for (let b = cc; b < cc + span; b++) if (used[a][b]) return false
            return true
          }
          while (r < L.rows && !fits(r, c)) { if (++c >= L.cols) { c = 0; r++ } }
          if (r >= L.rows) throw new MdlError(`${it.where}: no room left in grid ${L.cols}x${L.rows}`)
          for (let a = r; a < r + rspan; a++) for (let b = c; b < c + span; b++) used[a][b] = true
          Object.assign(it.w, {
            x: Math.round(L.pad + c * (cw + L.gap)),
            y: Math.round(yTop + r * (ch + L.gap)),
            w: Math.round(span * cw + (span - 1) * L.gap),
            h: Math.round(rspan * ch + (rspan - 1) * L.gap)
          })
          if (it.w.bg === undefined && it.w.t !== 'button') it.w.bg = 'panel'
          if (it.w.radius === undefined) it.w.radius = 16
        }
      } else {
        for (const it of p.items) {
          for (const k of ['x', 'y', 'w', 'h']) {
            if (it.kv[k] === undefined) throw new MdlError(`${it.where}: free layout needs x, y, w and h`)
          }
          Object.assign(it.w, {
            x: num(it.kv.x, it.where, { int: true }),
            y: num(it.kv.y, it.where, { int: true }),
            w: num(it.kv.w, it.where, { min: 1, int: true }),
            h: num(it.kv.h, it.where, { min: 1, int: true })
          })
          if (it.w.x < 0 || it.w.y < 0 || it.w.x + it.w.w > out.w || it.w.y + it.w.h > out.h) {
            warnings.push(`${it.where}: "${it.w.id}" extends past the screen`)
          }
        }
      }
    }

    // goto targets, path budget
    const paths = new Set()
    for (const p of pages) {
      for (const it of p.items) {
        const g = it.w.goto
        if (g !== undefined && !['next', 'prev'].includes(g) && !pageIds.has(g)) {
          throw new MdlError(`${it.where}: goto "${g}" is not a page (use next, prev or a page id)`)
        }
        if (it.w.path) paths.add(it.w.path)
        if (it.w.state) paths.add(it.w.state)
      }
    }
    if (paths.size > LIMITS.paths) throw new MdlError(`too many different Signal K paths (${paths.size}, max ${LIMITS.paths})`)

    const layout = {
      v: 2, w: out.w, h: out.h, orientation: out.orientation, swipe: out.swipe, tapnext: out.tapnext, indicator: out.indicator, stale: out.stale,
      themes: out.themes,
      pages: pages.map(p => ({ id: p.id, title: p.title, widgets: p.items.map(it => it.w) }))
    }
    return { layout, actions, warnings, paths: [...paths] }
  }

  /* MDL text from the v0.1 simple form config (pages of up to 4 values). */
  function fromSimplePages (pages) {
    const lines = ['# generated from the simple page list']
    pages.forEach((p, i) => {
      const pid = ('p' + (i + 1) + '_' + String(p.name || '').replace(/[^A-Za-z0-9_]/g, '')).slice(0, LIMITS.id)
      lines.push(`page ${pid} "${String(p.name || 'Page ' + (i + 1)).replace(/"/g, '')}"`)
      ;(p.cells || []).slice(0, 4).forEach((c, j) => {
        const label = String(c.label || '').replace(/"/g, '')
        lines.push(`  value ${pid.slice(0, 11)}_v${j} label="${label}" path=${c.path || ''} unit=${c.unit || 'raw'} dec=${c.decimals ?? 1}`)
      })
    })
    return lines.join('\n')
  }

  /* ------------------------------------------------- unit formatting -- */

  const RAD2DEG = 57.29577951308232

  function toDisplay (u, v) {
    switch (u) {
      case 'kn': return v * 1.9438444924
      case 'km/h': return v * 3.6
      case 'deg': return v * RAD2DEG
      // %, not a loop: v - 360 === v for huge values and a loop would never end (same as layout.c)
      case 'angle': v = (v * RAD2DEG) % 360; if (v > 180) v -= 360; if (v < -180) v += 360; return v
      case 'bearing': v = (v * RAD2DEG) % 360; return v < 0 ? v + 360 : v
      case 'ft': return v * 3.280839895
      case 'nm': return v / 1852
      case 'C': return v - 273.15
      case '%': return v * 100
      default: return v
    }
  }

  function toSI (u, v) {
    switch (u) {
      case 'kn': return v / 1.9438444924
      case 'km/h': return v / 3.6
      case 'deg': case 'angle': case 'bearing': return v / RAD2DEG
      case 'ft': return v / 3.280839895
      case 'nm': return v * 1852
      case 'C': return v + 273.15
      case '%': return v / 100
      default: return v
    }
  }

  function format (u, dec, si) {
    dec = Math.max(0, Math.min(3, dec === undefined ? 1 : dec))
    const p = Math.pow(10, dec)
    let v = toDisplay(u, si)
    if (!Number.isFinite(v)) return { text: '--', side: 0 }   // NaN or Infinity from a malformed delta
    let suffix = ''
    let side = 0
    if (u === 'deg') suffix = '°'
    if (u === 'bearing') { if (Math.round(v * p) / p >= 360) v = 0; suffix = '°' }
    if (u === 'angle') {
      if (Math.round(v * p) !== 0 && Math.abs(v) < 180 - 0.5 / p) { side = v < 0 ? -1 : 1; suffix = v < 0 ? '°P' : '°S' } else suffix = '°'
      v = Math.abs(v)
    }
    if (Math.abs(v) < 0.5 / p) v = 0
    return { text: v.toFixed(dec) + suffix, side }
  }

  /* --------------------------------------------------------- helpers -- */

  /* orientation of an editor doc (without compiling it) */
  function orientationOf (doc) {
    const D = (doc && doc.display) || {}
    if (D.orientation) return D.orientation
    if (D.w !== undefined && D.h !== undefined) return +D.w > +D.h ? 'landscape' : 'portrait'
    return 'portrait'
  }

  function uniqueId (base, taken) {
    base = String(base).replace(/[^A-Za-z0-9_]/g, '').replace(/^[^A-Za-z_]+/, '') || 'w'
    base = base.slice(0, LIMITS.id - 2)
    if (!taken.has(base)) return base
    for (let i = 2; ; i++) if (!taken.has(base + i)) return base + i
  }

  /* ---------------------------------------------------------- splash -- */

  /* The splash screen image: the same checks and hash as the firmware
     (splash_img.c splash_sniff / splash_hash). bytes: Uint8Array or Buffer. */
  const SPLASH = { maxSize: 1024 * 1024 - 4096, maxPx: 1920, maxMs: 60000, defaultMs: 15000, defaultBg: '#ffffff' }

  function splashHash (bytes) {
    let h = 0x811c9dc5
    for (let i = 0; i < bytes.length; i++) h = Math.imul(h ^ bytes[i], 16777619) >>> 0
    return h.toString(16).padStart(8, '0')
  }

  /* {fmt: 'png'|'bmp'|'gif', w, h} or {error} */
  function splashSniff (d) {
    const le32 = o => (d[o] | d[o + 1] << 8 | d[o + 2] << 16 | d[o + 3] << 24) >>> 0
    const be32 = o => (d[o] << 24 | d[o + 1] << 16 | d[o + 2] << 8 | d[o + 3]) >>> 0
    let r = null
    const png = [0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]
    if (d.length >= 24 && png.every((v, i) => d[i] === v) && d[12] === 0x49 && d[13] === 0x48 && d[14] === 0x44 && d[15] === 0x52) {
      r = { fmt: 'png', w: be32(16), h: be32(20) }
    } else if (d.length >= 13 && String.fromCharCode(...d.slice(0, 6)).match(/^GIF8[79]a$/)) {
      r = { fmt: 'gif', w: d[6] | d[7] << 8, h: d[8] | d[9] << 8 }
    } else if (d.length >= 54 && d[0] === 0x42 && d[1] === 0x4d) {
      const off = le32(10); const hdr = le32(14); const w = le32(18) | 0; const h = le32(22) | 0
      const bpp = d[28] | d[29] << 8; const comp = le32(30)
      if (hdr < 40 || off < 14 + hdr || off >= d.length) return { error: 'BMP header not supported' }
      if (h < 0) return { error: 'top-down BMP not supported: save it bottom-up, or as PNG' }
      if (![16, 24, 32].includes(bpp)) return { error: `BMP with ${bpp} bits per pixel: only 16, 24 or 32 (no palette)` }
      if (!(comp === 0 || (comp === 3 && bpp !== 24))) return { error: 'compressed BMP not supported' }
      if (w > 0 && h > 0 && off + Math.floor((bpp * w + 31) / 32) * 4 * h > d.length) return { error: 'BMP is truncated' }
      r = { fmt: 'bmp', w, h }
    } else {
      return { error: 'not a PNG, BMP or GIF image' }
    }
    if (!(r.w >= 1 && r.h >= 1)) return { error: 'image has no size' }
    if (r.w > SPLASH.maxPx || r.h > SPLASH.maxPx) return { error: `image is ${r.w}x${r.h}: at most ${SPLASH.maxPx} pixels on each side` }
    return r
  }

  /* ------------------------------------------- generate from paths -- */

  /*
   * Pages and widgets from the Signal K paths a server has.
   *   entries: [{ path, units?, kind? }] or path strings. units is the Signal K
   *            meta unit (m/s, rad, K, ratio, V, A, m, Hz…), kind the value's
   *            type (number, boolean, string, object, null).
   * suggest(entries) -> [{ group, inst, path, type, label, unit, dec, min, max, id }]
   *   one widget per usable path, in display order. Left out: strings, objects
   *   (position…), the displays' own paths, notifications, the server's and the
   *   host computer's statistics, sensor housekeeping (battery, link quality) and
   *   energy counters (J).
   * groupsOf(suggestion) -> [{ id, title, count }]
   * defaultGroups(suggestion, opts) -> group ids, in priority order, whose pages fit
   *   in what the display has left (16 pages); Other is never chosen by default.
   * generate(entries, opts) -> { doc, pages, widgets, skipped }
   *   opts: orientation (portrait|landscape), style (grid|stack), perPage (1..8),
   *         groups (group ids to keep; default all), into (a doc to add pages to)
   *   A page per group; batteries, solar panels, chargers, engines and cabins get a
   *   page per instance when it fills one, small ones share a page. Within LIMITS;
   *   skipped lists the paths that did not fit.
   */
  /* page order is priority order: defaultGroups() fills the page budget in this order */
  const COURSE = /^navigation\.(course|courseGreatCircle|courseRhumbline)\./
  const KEEL = /^navigation\.(underKeel|shore|distanceToShore)(\.|$)/
  const GROUPS = [
    { id: 'nav', title: 'Navigation', test: p => /^navigation\./.test(p) && !COURSE.test(p) && !KEEL.test(p) },
    { id: 'wind', title: 'Wind', test: p => /^environment\.wind\./.test(p) },
    { id: 'depth', title: 'Depth', test: p => /^environment\.depth\./.test(p) },
    { id: 'perf', title: 'Performance', test: p => /^performance\./.test(p) },
    { id: 'steering', title: 'Steering', test: p => /^steering\./.test(p) },
    { id: 'course', title: 'Course', test: p => COURSE.test(p) },
    { id: 'batteries', title: 'Batteries', noun: 'battery', inst: 2, test: p => /^electrical\.batteries\./.test(p) },
    { id: 'tanks', title: 'Tanks', test: p => /^tanks\./.test(p) },
    { id: 'engine', title: 'Engine', noun: 'engine', inst: 1, test: p => /^propulsion\./.test(p) },
    { id: 'outside', title: 'Outside', test: p => /^environment\.(outside|water|current|sun|moon)(\.|$)/.test(p) },
    { id: 'tide', title: 'Tide', test: p => /^environment\.tide\./.test(p) },
    { id: 'keel', title: 'Under keel', test: p => KEEL.test(p) },
    { id: 'solar', title: 'Solar', noun: 'solar', inst: 2, test: p => /^electrical\.solar\./.test(p) },
    { id: 'charging', title: 'Charging', noun: 'charger', inst: 2, test: p => /^electrical\.(chargers|alternators|inverters)\./.test(p) },
    { id: 'inside', title: 'Cabin', inst: 2, test: p => /^environment\.inside\./.test(p) },
    { id: 'elec', title: 'Electrical', test: p => /^electrical\./.test(p) },
    { id: 'env', title: 'Environment', test: p => /^environment\./.test(p) },
    { id: 'other', title: 'Other', test: () => true }
  ]
  /* well-known paths: short id, label, unit, decimals */
  const KNOWN = {
    'navigation.speedOverGround': ['sog', 'SOG', 'kn', 1],
    'navigation.speedThroughWater': ['stw', 'STW', 'kn', 1],
    'navigation.courseOverGroundTrue': ['cog', 'COG', 'bearing', 0],
    'navigation.courseOverGroundMagnetic': ['cogm', 'COG MAG', 'bearing', 0],
    'navigation.headingTrue': ['hdg', 'HDG', 'bearing', 0],
    'navigation.headingMagnetic': ['hdgm', 'HDG MAG', 'bearing', 0],
    'navigation.magneticVariation': ['var', 'VAR', 'angle', 1],
    'navigation.rateOfTurn': ['rot', 'ROT', 'deg', 1],
    'navigation.log': ['log', 'LOG', 'nm', 1],
    'navigation.trip.log': ['trip', 'TRIP', 'nm', 1],
    'navigation.attitude.roll': ['heel', 'HEEL', 'angle', 0],
    'navigation.attitude.pitch': ['pitch', 'PITCH', 'angle', 0],
    'navigation.leewayAngle': ['leeway', 'LEEWAY', 'angle', 0],
    'environment.wind.speedApparent': ['aws', 'AWS', 'kn', 1],
    'environment.wind.angleApparent': ['awa', 'AWA', 'angle', 0],
    'environment.wind.speedTrue': ['tws', 'TWS', 'kn', 1],
    'environment.wind.angleTrueWater': ['twa', 'TWA', 'angle', 0],
    'environment.wind.angleTrueGround': ['twag', 'TWA GND', 'angle', 0],
    'environment.wind.speedOverGround': ['wsog', 'WIND GND', 'kn', 1],
    'environment.wind.directionTrue': ['twd', 'TWD', 'bearing', 0],
    'environment.wind.directionMagnetic': ['twdm', 'TWD MAG', 'bearing', 0],
    'environment.depth.belowTransducer': ['depth', 'DEPTH', 'm', 1],
    'environment.depth.belowKeel': ['dbk', 'UNDER KEEL', 'm', 1],
    'environment.depth.belowSurface': ['dbs', 'DEPTH SURF', 'm', 1],
    'environment.depth.belowChartDatum': ['dbcd', 'DEPTH DATUM', 'm', 1],
    'environment.water.temperature': ['wtemp', 'WATER', 'C', 1],
    'environment.outside.temperature': ['air', 'AIR', 'C', 1],
    'environment.outside.relativeHumidity': ['humid', 'HUMIDITY', '%', 0],
    'environment.outside.humidity': ['humid', 'HUMIDITY', '%', 0],
    'environment.outside.pressure': ['baro', 'BARO Pa', 'raw', 0],
    'environment.inside.temperature': ['cabin', 'CABIN', 'C', 1],
    'environment.current.drift': ['drift', 'DRIFT', 'kn', 1],
    'environment.current.setTrue': ['set', 'SET', 'bearing', 0],
    'environment.tide.heightNow': ['tide', 'TIDE', 'm', 2],
    'environment.tide.heightHigh': ['tidehi', 'TIDE HIGH', 'm', 2],
    'environment.tide.heightLow': ['tidelo', 'TIDE LOW', 'm', 2],
    'environment.tide.timeToNextExtreme': ['tidenext', 'NEXT TIDE s', 'raw', 0],
    'steering.rudderAngle': ['rudder', 'RUDDER', 'angle', 0],
    'steering.autopilot.engaged': ['apon', 'AUTOPILOT'],
    'steering.autopilot.target': ['aptgt', 'AP TARGET', 'deg', 0],
    'steering.autopilot.target.headingTrue': ['aphdg', 'AP HDG', 'bearing', 0],
    'steering.autopilot.target.headingMagnetic': ['aphdgm', 'AP HDG MAG', 'bearing', 0],
    'steering.autopilot.target.windAngleApparent': ['apawa', 'AP AWA', 'angle', 0],
    'steering.autopilot.output.error': ['aperr', 'AP ERROR', 'angle', 0],
    'steering.autopilot.output.turnRate': ['aprate', 'AP RATE', 'deg', 1],
    'performance.velocityMadeGood': ['vmg', 'VMG', 'kn', 1],
    'performance.velocityMadeGoodToWaypoint': ['vmgwp', 'VMG WPT', 'kn', 1],
    'performance.polarSpeed': ['polar', 'POLAR', 'kn', 1],
    'performance.polarSpeedRatio': ['polarpc', 'POLAR %', '%', 0],
    'navigation.course.calcValues.distance': ['dtw', 'DIST WPT', 'nm', 1],
    'navigation.course.calcValues.bearingTrue': ['btw', 'BRG WPT', 'bearing', 0],
    'navigation.course.calcValues.bearingMagnetic': ['btwm', 'BRG WPT MAG', 'bearing', 0],
    'navigation.course.calcValues.crossTrackError': ['xte', 'XTE', 'm', 0],
    'navigation.course.calcValues.velocityMadeGood': ['vmc', 'VMC', 'kn', 1],
    'navigation.course.calcValues.targetSpeed': ['tspeed', 'TARGET SPD', 'kn', 1],
    'navigation.course.calcValues.timeToGo': ['ttg', 'TTG s', 'raw', 0],
    'navigation.course.calcValues.bearingTrackTrue': ['btrk', 'BRG TRACK', 'bearing', 0],
    'navigation.course.calcValues.bearingTrackMagnetic': ['btrkm', 'BRG TRACK MAG', 'bearing', 0],
    'navigation.course.calcValues.route.distance': ['rdist', 'ROUTE DIST', 'nm', 1],
    'navigation.course.calcValues.route.timeToGo': ['rttg', 'ROUTE TTG s', 'raw', 0],
    'navigation.distanceToShore': ['shore', 'TO SHORE', 'm', 0],
    'navigation.shore.bearingTrue': ['shorebrg', 'SHORE BRG', 'bearing', 0],
    'navigation.underKeel.clearance': ['ukc', 'CLEARANCE', 'm', 1],
    'navigation.underKeel.waterLevel': ['wlevel', 'WATER LEVEL', 'm', 1],
    'navigation.underKeel.risk': ['ukrisk', 'GROUND RISK', '%', 0],
    'navigation.underKeel.timeToShoal': ['shoal', 'SHOAL IN s', 'raw', 0],
    'navigation.underKeel.escapeHeading': ['escape', 'ESCAPE HDG', 'bearing', 0]
  }
  const KNOWN_ORDER = Object.keys(KNOWN)
  /* a whole path segment as words for a label */
  const WORDS = {
    currentlevel: 'LEVEL', stateofcharge: 'SOC', temperature: 'TEMP', voltage: 'VOLTS', current: 'AMPS',
    revolutions: 'REV', oilpressure: 'OIL', oiltemperature: 'OIL TEMP', coolanttemperature: 'COOLANT',
    currentvolume: 'VOLUME', relativehumidity: 'HUMIDITY', runtime: 'HOURS',
    freshwater: 'FRESH WATER', wastewater: 'GREY WATER', blackwater: 'BLACK WATER', lubrication: 'LUBE OIL',
    timetogo: 'TIME TO GO', timeremaining: 'TIME LEFT', distance: 'DIST', bearingtrue: 'BRG', bearingmagnetic: 'BRG MAG',
    crosstrackerror: 'XTE', velocitymadegood: 'VMG', power: 'POWER', panelpower: 'POWER', refrigerator: 'FRIDGE'
  }
  /* single words, shortened only when a label is too long */
  const ABBR = {
    TEMPERATURE: 'TEMP', STARBOARD: 'STBD', FORWARD: 'FWD', THRUSTER: 'THR', ENGINE: 'ENG', HUMIDITY: 'HUM',
    MAGNETIC: 'MAG', BATTERY: 'BATT', STARTER: 'START', GENERATOR: 'GEN', PRESSURE: 'PRESS', DISTANCE: 'DIST',
    BEARING: 'BRG', HEADING: 'HDG', VOLTS: 'V', AMPS: 'A', LEVEL: 'LVL', CABIN: 'CAB', HOUSE: 'HSE'
  }
  /* segments that are containers: the instance is the segment after them */
  const CONTAINERS = /^(navigation|environment|electrical|propulsion|tanks|steering|performance|batteries|inverters|chargers|solar|alternators|outside|inside|water|wind|depth|current|courseGreatCircle|courseRhumbline|nextPoint|autopilot|target|trip|attitude|course|underKeel|shore|tide)$/i
  /* structure inside an instance, not part of its name */
  const STRUCTURE = /^(capacity|calcValues|output|load|core|route|values)$/
  const SKIP = [
    /^(displays|notifications|providers|design|communication|sensors|registrations|sails\.inventory|uuid|mmsi|name|flag|port|url)(\.|$)/,
    /^environment\.(rpi|cpu|system|computer|server)\./,                            // the host computer
    /^environment\..*\.battery$/,                                                   // a sensor's own battery
    /\.(linkQuality|rssi|signalStrength|uptime|inputVoltage|inputCurrent|stationDistance|surfaceToTransducer|envelopeRev|clearanceSigma|calcMethod)$/,
    /\.previousPoint\./
  ]
  /* unit name shown after a raw value's label (the display has no unit for these) */
  const RAW_SUFFIX = { s: 's', Pa: 'Pa', Hz: 'Hz', W: 'W', m2: 'm2', m3: 'm3', 'm3/s': 'm3/s', kg: 'kg' }

  function words (seg) {
    const k = String(seg).toLowerCase()
    if (WORDS[k]) return WORDS[k]
    return String(seg).replace(/([a-z0-9])([A-Z])/g, '$1 $2').toUpperCase()
  }

  /* the instance segment(s) before the last one: house, port, fuel 0; '' when there is none */
  function instanceOf (parts) {
    const inst = []
    for (let i = parts.length - 2; i >= 0 && inst.length < 2; i--) {
      if (CONTAINERS.test(parts[i])) break
      if (STRUCTURE.test(parts[i])) continue
      inst.unshift(parts[i])
      if (!/^\d+$/.test(parts[i])) break
    }
    return inst
  }

  /* fit words in n characters: whole, then shortening the longest words one at a
     time, then dropping words from the front (the quantity, last, is kept) */
  function fit (ws, n) {
    let w = ws.join(' ').split(' ')
    const len = () => w.join(' ').length
    while (len() > n) {
      const i = w.map((x, j) => [x.length, j]).filter(([, j]) => ABBR[w[j]]).sort((a, b) => b[0] - a[0]).map(([, j]) => j)[0]
      if (i === undefined) break
      w[i] = ABBR[w[i]]
    }
    while (w.length > 1 && len() > n) w = w.slice(1)
    return w.join(' ').slice(0, n).trim()
  }

  /* a short caption: the instance (house, port), the quantity and, for raw values, the
     unit; bare: without the instance, for a page that shows only that instance */
  function labelOf (path, suffix, bare) {
    const parts = path.split('.')
    const inst = bare ? [] : instanceOf(parts).map(s => /^\d+$/.test(s) ? s : words(s))
    const ws = [...inst, words(parts[parts.length - 1])]
    if (!suffix) return fit(ws, LIMITS.label)
    return fit(ws, LIMITS.label - suffix.length - 1) + ' ' + suffix
  }
  /* order of the quantities of one battery, panel, tank… */
  const QUANTITY = ['stateOfCharge', 'currentLevel', 'voltage', 'current', 'power', 'panelPower', 'revolutions',
    'temperature', 'relativeHumidity', 'pressure', 'oilPressure', 'coolantTemperature', 'timeRemaining', 'runTime']
  const rankOf = path => { const i = QUANTITY.indexOf(path.split('.').pop()); return i < 0 ? QUANTITY.length : i }

  /* the Signal K unit, from the path when the server has no meta for it */
  function guessUnits (path) {
    const last = path.split('.').pop()
    if (/(^|[a-z])(heading|course|bearing|direction|angle)/i.test(last)) return 'rad'
    if (/speed|velocity/i.test(last)) return 'm/s'
    if (/temperature$/i.test(last)) return 'K'
    if (/^electrical\./.test(path) && /voltage$/i.test(last)) return 'V'
    if (/^electrical\./.test(path) && /^current$/.test(last)) return 'A'
    if (/stateOfCharge|currentLevel|relativeHumidity|ratio/i.test(last)) return 'ratio'
    if (/distance|^height|Height$|depth/i.test(last)) return 'm'
    if (/timeToGo|timeRemaining|timeTo[A-Z]/.test(last)) return 's'
    return undefined
  }

  /* display unit, decimals and the suffix for a raw value, from the Signal K unit */
  function unitOf (path, units) {
    const last = path.split('.').pop()
    switch (units) {
      case 'm/s': return ['kn', 1]
      case 'rad':
        if (/heading|course|bearing|direction|set/i.test(last)) return ['bearing', 0]
        return ['angle', 0]
      case 'rad/s': return ['deg', 1]
      case 'K': return ['C', 1]
      case 'ratio': return ['%', 0]
      case 'V': return ['V', 1]
      case 'A': return ['A', 1]
      case 'm': return /log|distance/i.test(path) ? ['nm', 1] : ['m', 1]
      default: return ['raw', /^(Pa|s|W|J)$/.test(units || '') ? 0 : 1, RAW_SUFFIX[units]]
    }
  }

  function entryOf (e) {
    if (typeof e === 'string') return { path: e }
    return e && typeof e.path === 'string' ? e : null
  }

  function suggest (entries) {
    const seen = new Set()
    const out = []
    for (const raw of entries || []) {
      const e = entryOf(raw)
      if (!e || seen.has(e.path)) continue
      seen.add(e.path)
      const path = e.path
      if (!path || path.length > LIMITS.path || SKIP.some(r => r.test(path))) continue
      const k = KNOWN[path]
      const units = e.units || guessUnits(path)
      // positions, names, states; a null value counts when its unit is known (no data yet)
      if (e.kind && !['number', 'boolean'].includes(e.kind) && !(e.kind === 'null' && (units || k))) continue
      if (units === 'J') continue                                         // energy counters
      const g = GROUPS.find(g => g.test(path))
      const parts = path.split('.')
      const w = { group: g.id, path, type: 'value', inst: g.inst && parts.length > g.inst + 1 ? parts[g.inst] : '' }
      if (e.kind === 'boolean') Object.assign(w, { type: 'led', label: k ? k[1] : labelOf(path) }, k ? { id: k[0] } : {})
      else if (k) Object.assign(w, { id: k[0], label: k[1], unit: k[2], dec: k[3] })
      else {
        const [unit, dec, suffix] = unitOf(path, units)
        Object.assign(w, { label: labelOf(path, suffix), unit, dec })
        if (w.inst) w.bare = labelOf(path, suffix, true)
        if (unit === '%' && /currentLevel|stateOfCharge/.test(path)) Object.assign(w, { type: 'bar', min: 0, max: 100 })
      }
      out.push(w)
    }
    // tank levels: FUEL, or FUEL 1, FUEL 2 when there are several (Signal K counts from 0)
    const tanks = out.filter(w => /^tanks\.[^.]+\.[^.]+\.currentLevel$/.test(w.path))
    for (const w of tanks) {
      const [, type, n] = w.path.split('.')
      const several = tanks.filter(t => t.path.split('.')[1] === type).length > 1
      const num = /^\d+$/.test(n) ? String(+n + 1) : words(n)
      w.label = fit([words(type), ...(several || !/^\d+$/.test(n) ? [num] : [])], LIMITS.label)
    }
    const order = GROUPS.map(g => g.id)
    return out
      .map(w => ({ w, known: KNOWN[w.path] ? KNOWN_ORDER.indexOf(w.path) : 1e6 }))
      .sort((a, b) => order.indexOf(a.w.group) - order.indexOf(b.w.group) || a.w.inst.localeCompare(b.w.inst) ||
        a.known - b.known || rankOf(a.w.path) - rankOf(b.w.path) || a.w.path.localeCompare(b.w.path))
      .map(x => x.w)
  }

  /* groups present in a suggestion, with their widget counts */
  function groupsOf (suggestion) {
    return GROUPS.map(g => ({ id: g.id, title: g.title, count: suggestion.filter(w => w.group === g.id).length })).filter(g => g.count)
  }

  function sentence (seg) {
    const s = /^\d+$/.test(seg) ? seg : String(seg).replace(/([a-z0-9])([A-Z])/g, '$1 $2').toLowerCase()
    return s.charAt(0).toUpperCase() + s.slice(1)
  }

  /* a group's widgets in pages of up to per. An instance (a battery, a solar panel…)
     with more than half a page gets a page of its own, titled "House battery", and
     stays on it up to 8 widgets; smaller ones share pages titled by the group. With 4 or
     more per page, a single widget left over joins the page before. */
  function paginate (g, ws, per) {
    const blocks = []
    for (const w of ws) {
      const last = blocks[blocks.length - 1]
      if (g.inst && last && last.inst === w.inst) last.ws.push(w)
      else if (!g.inst && last) last.ws.push(w)
      else blocks.push({ inst: g.inst ? w.inst : '', ws: [w] })
    }
    const pages = []
    let cur = null
    const flush = () => { if (cur && cur.ws.length) pages.push(cur); cur = null }
    for (const b of blocks) {
      if (b.ws.length >= per || (g.inst && b.inst && b.ws.length > per / 2)) {
        flush()
        const size = b.inst && b.ws.length <= 8 ? b.ws.length : per
        for (let i = 0; i < b.ws.length; i += size) pages.push({ inst: b.inst, ws: b.ws.slice(i, i + size) })
        continue
      }
      if (cur && cur.ws.length + b.ws.length > per) flush()
      if (!cur) cur = { inst: null, ws: [] }
      cur.ws.push(...b.ws)
    }
    flush()
    // with 4 or more per page, a single value left over joins the page before (up to 8)
    const last = pages[pages.length - 1]
    const prev = pages[pages.length - 2]
    if (per >= 4 && pages.length > 1 && last.ws.length === 1 && prev.inst === last.inst && prev.ws.length < 8) {
      prev.ws.push(...last.ws)
      pages.pop()
    }
    let n = 0
    for (const p of pages) {
      if (p.inst) p.title = (sentence(p.inst) + (g.noun ? ' ' + g.noun : '')).slice(0, 23)
      else p.title = g.title + (n++ ? ' ' + n : '')
    }
    return pages
  }

  function perOf (opts) { return Math.max(1, Math.min(8, Math.round(+opts.perPage || 4))) }

  function defaultGroups (suggestion, opts = {}) {
    const per = perOf(opts)
    let left = LIMITS.pages - (opts.into ? opts.into.pages.length : 0)
    const out = []
    for (const g of GROUPS) {
      if (g.id === 'other') continue
      const ws = suggestion.filter(w => w.group === g.id)
      if (!ws.length) continue
      const n = paginate(g, ws, per).length
      if (n <= left) { out.push(g.id); left -= n }
    }
    return out
  }

  function generate (entries, opts = {}) {
    const into = opts.into ? JSON.parse(JSON.stringify(opts.into)) : null
    const orientation = into ? orientationOf(into) : (opts.orientation === 'landscape' ? 'landscape' : 'portrait')
    const style = opts.style === 'stack' ? 'stack' : 'grid'
    const per = perOf(opts)
    const keep = opts.groups ? new Set(opts.groups) : null
    const doc = into || { display: { orientation }, themes: { day: {}, night: {} }, pages: [] }
    const pageIds = new Set(doc.pages.map(p => p.id))
    const ids = new Set(doc.pages.flatMap(p => p.widgets.map(w => w.id)))
    const paths = new Set()
    let nwidgets = ids.size
    for (const p of doc.pages) for (const w of p.widgets) for (const k of ['path', 'state']) if (w.attrs && w.attrs[k]) paths.add(w.attrs[k])
    // grid sized to the widgets on the page: no empty cells, a single value fills the screen
    const layoutFor = n => {
      if (style === 'stack') return { mode: 'stack' }
      const across = n <= 3 ? 1 : 2
      const along = Math.ceil(n / across)
      return { mode: 'grid', size: orientation === 'portrait' ? `${across}x${along}` : `${along}x${across}` }
    }
    const list = suggest(entries).filter(w => !keep || keep.has(w.group))
    const skipped = []
    let pages = 0
    let widgets = 0
    for (const g of GROUPS) {
      const ws = list.filter(w => w.group === g.id)
      if (!ws.length) continue
      for (const chunk of paginate(g, ws, per)) {
        if (doc.pages.length >= LIMITS.pages) { skipped.push(...chunk.ws.map(w => w.path)); continue }
        const pg = { id: uniqueId(g.id, pageIds), title: chunk.title, layout: null, widgets: [] }
        for (const w of chunk.ws) {
          if (nwidgets >= LIMITS.widgets || (!paths.has(w.path) && paths.size >= LIMITS.paths)) { skipped.push(w.path); continue }
          const id = uniqueId(w.id || w.label.toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_+|_+$/g, ''), ids)
          ids.add(id)
          paths.add(w.path)
          nwidgets++
          const attrs = { label: chunk.inst && w.bare ? w.bare : w.label, path: w.path }
          if (w.unit) attrs.unit = w.unit
          if (w.dec !== undefined) attrs.dec = String(w.dec)
          if (w.min !== undefined) { attrs.min = String(w.min); attrs.max = String(w.max) }
          pg.widgets.push({ type: w.type, id, attrs, flags: [] })
        }
        if (!pg.widgets.length) continue
        pg.layout = layoutFor(pg.widgets.length)
        pageIds.add(pg.id)
        doc.pages.push(pg)
        pages++
        widgets += pg.widgets.length
      }
    }
    return { doc, pages, widgets, skipped }
  }

  return {
    splashHash, splashSniff, SPLASH,
    parse, print, compile, fromSimplePages, format, toDisplay, toSI, uniqueId, suggest, generate, groupsOf, defaultGroups,
    MdlError, UNITS, UNIT_LABELS, TYPES, EVENTS, SLOTS, FONTS, LIMITS, ATTRS, COMMON, PER_TYPE, TYPE_MAIN,
    DISPLAY_DEFAULTS, DEFAULT_THEMES, SIZES, orientationOf
  }
})
