/*
 * DisplaySK Editor - Signal K web app for the displaysk-editor plugin.
 *
 * Works on a local copy of the configuration (layouts as MDL documents,
 * displays) and saves it through the plugin's REST API, which validates it,
 * stores it and restarts the plugin so every display gets the new layout.
 */
/* global MDL, Instruments, Plans, PlanEditor */
(function () {
  'use strict'

  const API = '/plugins/displaysk-editor/api'
  const $ = id => document.getElementById(id)
  const h = (tag, props, ...children) => {
    const el = document.createElement(tag)
    for (const [k, v] of Object.entries(props || {})) {
      if (v === undefined || v === null || v === false) continue
      if (k === 'class') el.className = v
      else if (k === 'style' && typeof v === 'object') Object.assign(el.style, v)
      else if (k.startsWith('on')) el.addEventListener(k.slice(2), v)
      else if (k === 'value') el.value = v
      else if (k === 'checked') el.checked = !!v
      else el.setAttribute(k, v === true ? '' : v)
    }
    for (const c of children.flat()) if (c !== null && c !== undefined && c !== false) el.append(c.nodeType ? c : document.createTextNode(String(c)))
    return el
  }

  /* ------------------------------------------------------------- state -- */

  const S = {
    server: null,        // last GET /api/state
    cfg: null,           // working copy: {nightMode, layouts:[{id,name,doc}], displays:[{id,name,layout,autoCycleSeconds}]}
    savedJson: '',
    view: 'layouts',
    layoutId: null,
    pageIdx: 0,
    sel: null,           // widget id, or {kind:'page'|'display'|'layout'}
    compiled: null,      // compile result of the current layout (last good)
    compileError: null,
    night: false,
    live: true,
    values: {},          // path -> value (live)
    hist: {},            // path -> [{t, v}]: numbers received, for the graphs
    paths: [],
    pathInfo: [],        // [{path, units, kind}] for Generate from Signal K
    undo: [],
    redo: []
  }

  const snapshot = () => JSON.stringify({ layouts: S.cfg.layouts, displays: S.cfg.displays, nightMode: S.cfg.nightMode, splash: S.cfg.splash })
  function pushUndo () {
    S.undo.push(snapshot())
    if (S.undo.length > 100) S.undo.shift()
    S.redo = []
  }
  function restore (snap) {
    const o = JSON.parse(snap)
    Object.assign(S.cfg, o)
    if (!layout()) S.layoutId = S.cfg.layouts[0].id
    if (S.pageIdx >= doc().pages.length) S.pageIdx = Math.max(0, doc().pages.length - 1)
    if (typeof S.sel === 'string' && !findWidget(S.sel)) S.sel = null
    changed(true)
  }
  function undo () { if (S.undo.length) { S.redo.push(snapshot()); restore(S.undo.pop()) } }
  function redo () { if (S.redo.length) { S.undo.push(snapshot()); restore(S.redo.pop()) } }

  const layout = () => S.cfg.layouts.find(l => l.id === S.layoutId)
  const doc = () => layout().doc
  const page = () => doc().pages[S.pageIdx]
  function findWidget (id) {
    for (const p of doc().pages) for (const w of p.widgets) if (w.id === id) return w
    return null
  }
  const selWidget = () => typeof S.sel === 'string' ? findWidget(S.sel) : null
  const allIds = () => new Set(doc().pages.flatMap(p => p.widgets.map(w => w.id)))
  const toConfig = () => ({
    nightMode: S.cfg.nightMode,
    layouts: S.cfg.layouts.map(l => ({ id: l.id, name: l.name, mdl: MDL.print(l.doc) })),
    displays: S.cfg.displays,
    splash: S.cfg.splash
  })
  const dirty = () => JSON.stringify(toConfig()) !== S.savedJson

  /* --------------------------------------------------------------- api -- */

  async function api (method, url, body) {
    const r = await fetch(API + url, {
      method,
      credentials: 'same-origin',
      headers: body ? { 'Content-Type': 'application/json' } : {},
      body: body ? JSON.stringify(body) : undefined
    })
    if (r.status === 401 || r.status === 403) {
      $('login').classList.remove('hidden')
      throw new Error('login required')
    }
    let j = null
    try { j = await r.json() } catch (e) { j = null }
    if (!r.ok) {
      const msg = j && j.errors ? j.errors.map(e => `${e.where}: ${e.message}`).join('\n') : (j && j.error) || r.statusText
      const err = new Error(msg)
      err.data = j
      throw err
    }
    return j
  }

  function toast (msg, ms = 2500) {
    const t = h('div', { class: 'toast' }, msg)
    document.body.append(t)
    setTimeout(() => t.remove(), ms)
  }

  async function load () {
    const st = await api('GET', '/state')
    $('login').classList.add('hidden')
    S.server = st
    const layouts = st.config.layouts.map(l => {
      let d
      try { d = MDL.parse(l.mdl) } catch (e) { d = { display: {}, themes: { day: {}, night: {} }, pages: [] }; toast(`Layout ${l.id}: ${e.message}`, 6000) }
      stripLines(d)
      return { id: l.id, name: l.name, doc: d }
    })
    S.cfg = { nightMode: st.config.nightMode, layouts, displays: st.config.displays.map(d => Object.assign({}, d)), splash: Object.assign({ timeoutMs: MDL.SPLASH.defaultMs, bg: MDL.SPLASH.defaultBg }, st.config.splash) }
    S.savedJson = JSON.stringify(toConfig())
    if (!S.layoutId || !layout()) S.layoutId = layouts[0].id
    S.undo = []
    S.redo = []
    changed(true)
  }

  // at start, and Retry on the login dialog: when the session ended with unsaved changes, they stay
  async function open () {
    try {
      if (S.cfg && dirty()) {
        S.server = await api('GET', '/state')
        $('login').classList.add('hidden')
        toast('Logged in again: your changes are still here, not saved yet', 6000)
      } else await load()
      loadPaths()
      refreshStatus()
    } catch (e) { if (e.message !== 'login required') toast('Cannot load: ' + e.message, 8000) }
  }

  // line numbers only make sense for text; the editor reports errors by page/widget
  function stripLines (d) {
    for (const p of d.plans || []) {
      delete p.line
      for (const s of p.shapes) delete s.line
    }
    for (const p of d.pages) {
      delete p.line
      delete p.layoutLine
      for (const w of p.widgets) delete w.line
    }
  }

  async function refreshStatus () {
    try {
      const st = await api('GET', '/state')
      S.server = st
      const online = st.displays.filter(d => d.online).length
      $('online-badge').textContent = online ? String(online) : ''
      if (S.view === 'displays') renderDisplays()
    } catch (e) { /* keep last */ }
  }

  async function save () {
    const cfg = toConfig()
    // check every layout here first for quick feedback
    for (const l of cfg.layouts) {
      try { MDL.compile(l.mdl) } catch (e) {
        toast(`Layout "${l.name}": ${e.message}`, 6000)
        S.layoutId = l.id
        changed(true)
        return
      }
    }
    $('save').disabled = true
    $('save-status').textContent = 'Saving…'
    try {
      await api('PUT', '/config', cfg)
      S.savedJson = JSON.stringify(cfg)
      $('save-status').textContent = 'Saved'
      toast('Saved - displays update in a moment')
      setTimeout(refreshStatus, 1500)
    } catch (e) {
      $('save-status').textContent = ''
      toast('Not saved: ' + e.message, 8000)
    }
    renderTop()
  }

  /* ----------------------------------------------------- live values -- */

  let ws = null
  let wsPaths = ''
  function connectLive () {
    if (!S.live) { if (ws) ws.close(); ws = null; wsPaths = ''; return }
    const paths = MDL.subscriptions(S.compiled ? S.compiled.paths : [])
    const key = paths.join(',')
    if (ws && ws.readyState === 1 && key === wsPaths) return
    if (ws && ws.readyState === 1) { subscribe(paths); return }
    if (ws) return
    ws = new WebSocket((location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/signalk/v1/stream?subscribe=none')
    ws.onopen = () => subscribe(MDL.subscriptions(S.compiled ? S.compiled.paths : []))
    ws.onmessage = ev => {
      let m
      try { m = JSON.parse(ev.data) } catch (e) { return }
      let any = false
      for (const u of m.updates || []) {
        for (const v of u.values || []) { MDL.storeValue(S.values, v.path, v.value); record(v.path, v.value); any = true }
      }
      if (any) scheduleCanvas()
    }
    ws.onclose = () => { ws = null; wsPaths = ''; setTimeout(connectLive, 5000) }
  }
  // the graphs and extremes of the preview: what was received since the editor was opened
  function record (path, value) {
    if (typeof value !== 'number' || !Number.isFinite(value)) return
    const a = S.hist[path] = S.hist[path] || []
    const t = Date.now()
    if (a.length && t - a[a.length - 1].t < 400) a[a.length - 1] = { t, v: value }
    else a.push({ t, v: value })
    if (a.length > 2000) a.splice(0, 500)
  }
  function subscribe (paths) {
    wsPaths = paths.join(',')
    ws.send(JSON.stringify({ context: '*', unsubscribe: [{ path: '*' }] }))
    if (paths.length) ws.send(JSON.stringify({ context: 'vessels.self', subscribe: paths.map(p => ({ path: p, policy: 'instant', minPeriod: 500 })) }))
  }
  let canvasTimer = null
  function scheduleCanvas () {
    if (canvasTimer) return
    canvasTimer = setTimeout(() => { canvasTimer = null; if (S.view === 'layouts' && !drag) renderCanvas() }, 250)
  }

  async function loadPaths () {
    try {
      const r = await fetch('/signalk/v1/api/vessels/self', { credentials: 'same-origin' })
      if (!r.ok) return
      const tree = await r.json()
      const out = []
      const info = []
      const walk = (o, pre) => {
        if (!o || typeof o !== 'object') return
        if ('value' in o && (pre !== '')) {
          out.push(pre)
          const v = o.value
          info.push({ path: pre, units: o.meta && o.meta.units, zones: o.meta && o.meta.zones, kind: v === null ? 'null' : typeof v })
          return
        }
        for (const [k, v] of Object.entries(o)) {
          if (k === 'meta' || k === '$source' || k === 'timestamp' || k === 'values') continue
          walk(v, pre ? pre + '.' + k : k)
        }
      }
      walk(tree, '')
      S.paths = out.sort()
      S.pathInfo = info
      const dl = $('sk-paths')
      dl.replaceChildren(...S.paths.map(p => h('option', { value: p })))
    } catch (e) { /* no paths */ }
  }

  /* --------------------------------------------------------- compile -- */

  function recompile () {
    try {
      const r = MDL.compile(doc())
      S.compiled = r
      S.compileError = null
      $('compile-warn').classList.toggle('hidden', !r.warnings.length)
      $('compile-warn').textContent = r.warnings.join('\n')
    } catch (e) {
      S.compileError = e.message
      $('compile-warn').classList.add('hidden')
    }
    $('compile-error').classList.toggle('hidden', !S.compileError)
    $('compile-error').textContent = S.compileError ? '⚠ ' + S.compileError + '\nThe preview shows the last valid state. Fix it before saving.' : ''
    connectLive()
  }

  // after a model change
  function changed (full) {
    recompile()
    renderTop()
    if (S.view === 'layouts') {
      renderSidebar()
      renderCanvas()
      if (full) renderInspector()
    } else if (S.view === 'displays') renderDisplays()
    else if (S.view === 'source') renderSource()
  }

  /* ---------------------------------------------------------- top bar -- */

  function renderTop () {
    const d = dirty()
    $('save').disabled = !d
    if (d) $('save-status').textContent = 'Unsaved changes'
    else if ($('save-status').textContent === 'Unsaved changes') $('save-status').textContent = ''
    $('undo').disabled = !S.undo.length
    $('redo').disabled = !S.redo.length
    for (const b of $('tabs').querySelectorAll('button')) b.classList.toggle('active', b.dataset.view === S.view)
  }

  function setView (v) {
    S.view = v
    for (const id of ['layouts', 'displays', 'source']) $('view-' + id).classList.toggle('hidden', id !== v)
    if (v === 'displays') refreshStatus()
    changed(true)
  }

  /* ---------------------------------------------------------- sidebar -- */

  function usedBy (lid) { return S.cfg.displays.filter(d => d.layout === lid).map(d => d.name || d.id) }

  function layoutHasError (l) {
    try { MDL.compile(l.doc); return false } catch (e) { return true }
  }

  function renderSidebar () {
    const sb = $('sidebar')
    const els = []

    // layouts
    els.push(h('div', { class: 'row' }, h('h3', {}, 'Layouts'), h('span', { class: 'spacer' }),
      h('button', { class: 'small', id: 'generate-open', title: 'Generate pages and widgets from the Signal K paths on this server', onclick: openGenerate }, '⚡ From Signal K'),
      h('button', { class: 'small', id: 'import-open', title: 'Import dashboards from KIP or SKip', onclick: openImport }, '⇪ KIP / SKip'),
      h('button', { class: 'small', title: 'New layout', onclick: newLayout }, '+ New')))
    if (newLayoutForm) {
      const name = h('input', { id: 'new-layout-name', placeholder: 'Layout name', style: { flex: 1, minWidth: 0 } })
      const orient = h('select', {}, h('option', { value: 'portrait' }, '▯ portrait'), h('option', { value: 'landscape' }, '▭ landscape'))
      const start = h('select', { id: 'new-layout-from', title: 'Start from' }, h('option', { value: '' }, 'four values'), h('option', { value: 'x362' }, 'X-362 Sport demo'))
      start.onchange = () => { orient.disabled = !!start.value; if (start.value) { orient.value = 'landscape'; if (!name.value) name.value = 'X-362 Sport' } }
      const go = () => createLayout(name.value, orient.value, start.value)
      name.onkeydown = e => { if (e.key === 'Enter') go(); if (e.key === 'Escape') { newLayoutForm = false; renderSidebar() } }
      els.push(h('div', { class: 'row', style: { margin: '4px 0 8px', flexWrap: 'wrap' } }, name, orient, start, h('button', { class: 'small primary', onclick: go }, 'Create')))
    }
    els.push(h('ul', { class: 'list' }, S.cfg.layouts.map(l => {
      const used = usedBy(l.id)
      return h('li', {
        class: l.id === S.layoutId ? 'sel' : '',
        onclick: () => { S.layoutId = l.id; S.pageIdx = 0; S.sel = { kind: 'layout' }; changed(true) }
      },
      h('span', { class: 'dot' + (layoutHasError(l) ? ' err' : '') }),
      h('span', { class: 'name', title: l.id }, l.name),
      h('span', { class: 'tag', title: MDL.orientationOf(l.doc) }, MDL.orientationOf(l.doc) === 'landscape' ? '▭' : '▯'),
      used.length ? h('span', { class: 'tag', title: 'Used by ' + used.join(', ') }, used.length + ' disp') : null,
      h('span', { class: 'tools' },
        h('button', { title: 'Duplicate', onclick: e => { e.stopPropagation(); duplicateLayout(l) } }, '⧉'),
        h('button', { title: 'Delete', onclick: e => { e.stopPropagation(); deleteLayout(l) } }, '✕')))
    })))

    // pages
    const d = doc()
    els.push(h('div', { class: 'row' }, h('h3', {}, 'Pages'), h('span', { class: 'spacer' }),
      h('button', { class: 'small', onclick: addPage }, '+ Page')))
    els.push(h('ul', { class: 'list' }, d.pages.map((p, i) => h('li', {
      class: i === S.pageIdx && !(typeof S.sel === 'string') ? 'sel' : '',
      onclick: () => { S.pageIdx = i; S.sel = { kind: 'page' }; changed(true) }
    },
    h('span', { class: 'muted' }, String(i + 1)),
    h('span', { class: 'name' }, p.title || p.id),
    h('span', { class: 'tag' }, (p.layout && p.layout.mode) || 'stack'),
    h('span', { class: 'tools' },
      h('button', { title: 'Move up', disabled: i === 0, onclick: e => { e.stopPropagation(); movePage(i, -1) } }, '▲'),
      h('button', { title: 'Move down', disabled: i === d.pages.length - 1, onclick: e => { e.stopPropagation(); movePage(i, 1) } }, '▼'),
      h('button', { title: 'Duplicate', onclick: e => { e.stopPropagation(); duplicatePage(i) } }, '⧉'),
      h('button', { title: 'Delete', onclick: e => { e.stopPropagation(); deletePage(i) } }, '✕'))
    ))))

    // widgets of the selected page
    const p = page()
    if (p) {
      els.push(h('h3', {}, `Widgets on "${p.title || p.id}"`))
      els.push(h('ul', { class: 'list widgets' }, p.widgets.map((w, i) => h('li', {
        class: S.sel === w.id ? 'sel' : '',
        onclick: () => { S.sel = w.id; changed(true) }
      },
      h('span', { class: 'tag' }, w.type),
      h('span', { class: 'name' }, w.id + (w.attrs.label ? ' · ' + w.attrs.label : w.text ? ' · ' + w.text : '')),
      h('span', { class: 'tools' },
        h('button', { title: 'Move up', disabled: i === 0, onclick: e => { e.stopPropagation(); moveWidget(i, -1) } }, '▲'),
        h('button', { title: 'Move down', disabled: i === p.widgets.length - 1, onclick: e => { e.stopPropagation(); moveWidget(i, 1) } }, '▼'))
      ))))
      if (!p.widgets.length) els.push(h('p', { class: 'muted' }, 'Add widgets from the bar above the preview.'))
    }

    // drawings of the boat
    els.push(h('div', { class: 'row' }, h('h3', {}, 'Boat drawings'), h('span', { class: 'spacer' }),
      h('button', { class: 'small', id: 'plan-new-side', title: 'Draw the boat from the side', onclick: () => editPlan(null, 'side') }, '+ Side'),
      h('button', { class: 'small', id: 'plan-new-top', title: 'Draw the boat from above', onclick: () => editPlan(null, 'top') }, '+ Top'),
      h('button', { class: 'small', id: 'plan-new-import', title: 'Trace a side or top view from a picture', onclick: () => editPlan(null, 'import') }, '⇪ Import')))
    if ((d.plans || []).length) {
      els.push(h('ul', { class: 'list', id: 'plan-list' }, d.plans.map(x => h('li', { title: 'Edit this drawing', onclick: () => editPlan(x.id) },
        h('span', { class: 'tag' }, x.attrs.view || 'other'), h('span', { class: 'name' }, x.title || x.id), h('span', { class: 'muted' }, '✎')))))
    }

    els.push(h('h3', {}, 'Settings'))
    els.push(h('ul', { class: 'list' },
      h('li', { class: S.sel && S.sel.kind === 'display' ? 'sel' : '', onclick: () => { S.sel = { kind: 'display' }; changed(true) } }, h('span', { class: 'name' }, '⚙ Screen, swipe & colors')),
      h('li', { class: S.sel && S.sel.kind === 'layout' ? 'sel' : '', onclick: () => { S.sel = { kind: 'layout' }; changed(true) } }, h('span', { class: 'name' }, '✎ Layout name & id'))))
    sb.replaceChildren(...els)
  }

  /* ------------------------------------------------------- operations -- */

  // the drawings of the boat: PlanEditor works on a copy, Done is one step of undo here
  function editPlan (id, view, then) {
    const l = layout()
    PlanEditor.open({
      box: $('plan-editor'),
      doc: l.doc,
      id,
      view,
      h,
      toast,
      env: () => drawEnv({ t: 'boat' }),
      done: (plans, renamed, shown) => {
        pushUndo()
        l.doc.plans = plans
        for (const p of l.doc.pages) for (const w of p.widgets) if (w.type === 'boat' && renamed[w.attrs.plan]) w.attrs.plan = renamed[w.attrs.plan]
        if (then) then(shown)
        changed(true)
      }
    })
  }

  function freshDoc (orientation) {
    const v = (id, label, path, unit, dec) => ({ type: 'value', id, attrs: { label, path, unit, dec }, flags: [] })
    const values = [
      v('sog', 'SOG', 'navigation.speedOverGround', 'kn', '1'),
      v('cog', 'COG', 'navigation.courseOverGroundTrue', 'bearing', '0'),
      v('tws', 'TWS', 'environment.wind.speedTrue', 'kn', '1'),
      v('dpt', 'DEPTH', 'environment.depth.belowTransducer', 'm', '1')
    ]
    const land = orientation === 'landscape'
    return {
      display: { orientation: land ? 'landscape' : 'portrait' },
      themes: { day: {}, night: {} },
      // landscape: 2x2 grid reads better than four very wide rows
      pages: [{ id: 'main', title: 'Main', layout: land ? { mode: 'grid', size: '2x2' } : { mode: 'stack' }, widgets: values }]
    }
  }

  function layoutId (base) {
    base = String(base).toLowerCase().replace(/[^a-z0-9_-]/g, '').slice(0, 20) || 'layout'
    const taken = new Set(S.cfg.layouts.map(l => l.id))
    if (!taken.has(base)) return base
    for (let i = 2; ; i++) if (!taken.has(base + i)) return base + i
  }

  let newLayoutForm = false
  function newLayout () {
    newLayoutForm = !newLayoutForm
    renderSidebar()
    const inp = document.getElementById('new-layout-name')
    if (inp) inp.focus()
  }

  async function createLayout (name, orientation, from) {
    name = String(name || '').trim()
    if (!name) return toast('Give the layout a name')
    let d = freshDoc(orientation)
    if (from) {
      try {
        const r = await fetch(`${API}/example?name=${encodeURIComponent(from)}`, { credentials: 'same-origin' })
        if (!r.ok) throw new Error(r.statusText)
        d = MDL.parse(await r.text())
        stripLines(d)
      } catch (e) { return toast('Cannot load the example: ' + e.message, 5000) }
    }
    newLayoutForm = false
    pushUndo()
    const l = { id: layoutId(name), name, doc: d }
    S.cfg.layouts.push(l)
    S.layoutId = l.id
    S.pageIdx = 0
    S.sel = { kind: 'layout' }
    changed(true)
  }

  /* Generate from Signal K: pages and widgets from the paths the server has */
  // last choices; on: the groups ticked at the last Generate (null: the ones that fit, see MDL.defaultGroups)
  const genLast = { orientation: 'portrait', style: 'grid', per: 4, on: null }
  async function openGenerate () {
    await loadPaths()
    const box = $('generate')
    const cur = layout()
    const sug = MDL.suggest(S.pathInfo)
    const groups = MDL.groupsOf(sug)
    const close = () => box.classList.add('hidden')
    if (!sug.length) {
      box.replaceChildren(h('div', { class: 'dialog' },
        h('h2', {}, 'Generate from Signal K'),
        h('p', {}, 'This server has no numeric or on/off values yet. Connect your instruments (or the sample data) and try again.'),
        h('p', {}, h('button', { onclick: close }, 'Close'))))
      box.classList.remove('hidden')
      return
    }
    const checks = groups.map(g => h('input', { type: 'checkbox', 'data-group': g.id }))
    let touched = !!genLast.on                 // the user's own ticks are kept; defaults follow the settings
    const tick = ids => checks.forEach((c, i) => { c.checked = ids.includes(groups[i].id) })
    const target = h('select', { id: 'generate-target' },
      h('option', { value: 'new' }, 'a new layout'),
      h('option', { value: 'add' }, `"${cur.name}" (add pages)`))
    const name = h('input', { id: 'generate-name', value: 'Boat data', style: { flex: 1, minWidth: 0 } })
    const orient = h('select', { id: 'generate-orientation' }, h('option', { value: 'portrait' }, '▯ portrait'), h('option', { value: 'landscape' }, '▭ landscape'))
    const style = h('select', { id: 'generate-style' }, h('option', { value: 'grid' }, 'grid'), h('option', { value: 'stack' }, 'stack (rows)'))
    const per = h('select', { id: 'generate-per' }, [2, 3, 4, 6, 8].map(n => h('option', { value: n, selected: n === genLast.per }, String(n))))
    orient.value = genLast.orientation
    style.value = genLast.style
    const summary = h('p', { class: 'muted', id: 'generate-summary' })
    const opts = () => ({
      orientation: orient.value,
      style: style.value,
      perPage: +per.value,
      groups: groups.filter((g, i) => checks[i].checked).map(g => g.id),
      into: target.value === 'add' ? cur.doc : null
    })
    const update = () => {
      if (!touched) tick(MDL.defaultGroups(sug, { perPage: +per.value, into: target.value === 'add' ? cur.doc : null }))
      const adding = target.value === 'add'
      name.disabled = adding
      orient.disabled = adding
      if (adding) orient.value = MDL.orientationOf(cur.doc)
      const r = MDL.generate(S.pathInfo, opts())
      summary.textContent = r.pages
        ? `${r.pages} page${r.pages > 1 ? 's' : ''}, ${r.widgets} widget${r.widgets > 1 ? 's' : ''}` +
          (r.skipped.length ? ` (${r.skipped.length} paths left out: the display holds ${MDL.LIMITS.pages} pages, ${MDL.LIMITS.widgets} widgets, ${MDL.LIMITS.paths} paths)` : '')
        : 'Nothing to add: choose at least one group' + (adding ? ', or the layout is full' : '')
      go.disabled = !r.pages
    }
    const go = h('button', {
      class: 'primary',
      id: 'generate-go',
      onclick: () => {
        const o = opts()
        const r = MDL.generate(S.pathInfo, o)
        if (!r.pages) return
        Object.assign(genLast, { style: o.style, per: o.perPage, on: touched ? o.groups : null })
        if (!o.into) genLast.orientation = o.orientation
        try { MDL.compile(r.doc) } catch (e) { return toast('Cannot generate: ' + e.message, 6000) }
        pushUndo()
        if (o.into) {
          const first = cur.doc.pages.length
          cur.doc = r.doc
          S.pageIdx = first
        } else {
          const nm = name.value.trim() || 'Boat data'
          const l = { id: layoutId(nm), name: nm, doc: r.doc }
          S.cfg.layouts.push(l)
          S.layoutId = l.id
          S.pageIdx = 0
        }
        S.sel = { kind: 'page' }
        close()
        toast(`${r.pages} pages, ${r.widgets} widgets generated - edit them, then Save`, 4000)
        changed(true)
      }
    }, 'Generate')
    for (const el of [target, orient, style, per]) el.onchange = update
    for (const c of checks) c.onchange = () => { touched = true; update() }
    if (genLast.on) tick(genLast.on)
    box.replaceChildren(h('div', { class: 'dialog generate' },
      h('h2', {}, 'Generate from Signal K'),
      h('p', { class: 'muted' }, `${sug.length} values on this server. One page per group (a battery, solar panel, charger, engine or cabin gets a page of its own), with a widget per value: units, decimals and labels chosen from the Signal K path and its units. Ticked at first: the groups that fit on the display (16 pages), most useful first.`),
      h('div', { class: 'groups' }, groups.map((g, i) => h('label', { class: 'toggle' }, checks[i], ` ${g.title} `, h('span', { class: 'muted' }, `(${g.count})`)))),
      h('div', { class: 'form' },
        h('label', {}, 'Into'), target,
        h('label', {}, 'Name'), name,
        h('label', {}, 'Orientation'), orient,
        h('label', {}, 'Pages'), style,
        h('label', {}, 'Widgets per page'), per),
      summary,
      h('div', { class: 'row' }, h('span', { class: 'spacer' }), h('button', { onclick: close }, 'Cancel'), go)))
    box.classList.remove('hidden')
    update()
    name.focus()
  }

  /* Import from KIP / SKip: their dashboards as pages (a downloaded file, or a configuration saved on this server) */
  const impLast = { orientation: 'landscape', placement: 'free' }
  /* configurations KIP and SKip saved on this server: applicationData/{global|user}/{kip|skip}/11/<name>
     (served only when Signal K security is on; the editor's admin login reads both scopes) */
  async function loadKipConfigs () {
    const out = []
    // with security off the server has no applicationData: do not ask (no 404s)
    try {
      const r = await fetch('/skServer/loginStatus', { credentials: 'same-origin' })
      const st = r.ok ? await r.json() : null
      if (!st || st.authenticationRequired === false) return out
    } catch (e) { return out }
    for (const app of ['kip', 'skip']) {
      for (const scope of ['global', 'user']) {
        try {
          const r = await fetch(`/signalk/v1/applicationData/${scope}/${app}/11`, { credentials: 'same-origin' })
          if (!r.ok) continue
          const data = await r.json()
          if (!data || typeof data !== 'object' || Array.isArray(data)) continue
          for (const [name, val] of Object.entries(data)) {
            if (val && typeof val === 'object' && Array.isArray(val.dashboards)) out.push({ label: `${app === 'kip' ? 'KIP' : 'SKip'}, ${scope}: ${name}`, name, json: val })
          }
        } catch (e) { /* not there */ }
      }
    }
    return out
  }

  async function openImport () {
    const box = $('import')
    const cur = layout()
    const close = () => box.classList.add('hidden')
    const server = await loadKipConfigs()
    let src = null        // the configuration chosen: object or JSON text
    let srcName = 'KIP'
    let info = null
    const source = h('select', { id: 'import-source' },
      server.map((c, i) => h('option', { value: String(i) }, c.label)),
      h('option', { value: 'file' }, 'a file (KipConfig.json, SkipConfig.json)…'))
    const file = h('input', { type: 'file', id: 'import-file', accept: '.json,application/json' })
    const fileRow = h('div', { class: 'row' }, file)
    const about = h('p', { class: 'muted', id: 'import-info' })
    const dashBox = h('div', { class: 'groups', id: 'import-dashboards' })
    let checks = []
    const target = h('select', { id: 'import-target' },
      h('option', { value: 'new' }, 'a new layout'),
      h('option', { value: 'add' }, `"${cur.name}" (add pages)`))
    const name = h('input', { id: 'import-name', value: 'KIP', style: { flex: 1, minWidth: 0 } })
    const orient = h('select', { id: 'import-orientation' }, h('option', { value: 'landscape' }, '▭ landscape'), h('option', { value: 'portrait' }, '▯ portrait'))
    const place = h('select', { id: 'import-placement' },
      h('option', { value: 'free' }, 'as in KIP (free)'), h('option', { value: 'grid' }, 'grid'), h('option', { value: 'stack' }, 'stack (rows)'))
    orient.value = impLast.orientation
    place.value = impLast.placement
    const summary = h('p', { class: 'muted', id: 'import-summary' })
    const details = h('details', { id: 'import-details', class: 'hidden' })
    const opts = () => ({
      orientation: orient.value,
      placement: place.value,
      dashboards: checks.map((c, i) => c.checked ? i : -1).filter(i => i >= 0),
      into: target.value === 'add' ? cur.doc : null
    })
    const update = () => {
      const adding = target.value === 'add'
      name.disabled = adding
      orient.disabled = adding
      if (adding) orient.value = MDL.orientationOf(cur.doc)
      details.classList.add('hidden')
      go.disabled = true
      if (!info) { summary.textContent = ''; return }
      const r = MDL.importKip(src, opts())
      const left = r.skipped.length ? `; ${r.skipped.length} widget${r.skipped.length > 1 ? 's' : ''} left out` : ''
      summary.textContent = r.pages
        ? `${r.pages} page${r.pages > 1 ? 's' : ''}, ${r.widgets} widget${r.widgets > 1 ? 's' : ''}${left}`
        : 'Nothing to import: choose a dashboard with widgets DisplaySK can show' + (adding ? ', or the layout is full' : '') + left
      const lines = [...r.skipped.map(s => `${s.dashboard}: ${s.widget} left out (${s.reason})`), ...r.notes]
      if (lines.length) {
        details.replaceChildren(h('summary', {}, 'Details'), h('ul', {}, lines.map(l => h('li', {}, l))))
        details.classList.remove('hidden')
      }
      go.disabled = !r.pages
    }
    const show = (json, nm) => {
      src = null; info = null; checks = []
      dashBox.replaceChildren()
      try {
        info = MDL.kipInfo(json)
        src = json
      } catch (e) {
        about.textContent = 'Cannot read it: ' + e.message
        return update()
      }
      srcName = nm || info.source.split(' ')[0]
      if (target.value !== 'add') name.value = srcName
      about.textContent = `${info.source} configuration${info.version !== null ? ', version ' + info.version : ''}: ${info.dashboards.length} dashboard${info.dashboards.length === 1 ? '' : 's'}`
      checks = info.dashboards.map(d => h('input', { type: 'checkbox', checked: d.widgets > 0, 'data-dashboard': d.name }))
      checks.forEach(c => { c.onchange = update })
      dashBox.replaceChildren(...info.dashboards.map((d, i) => h('label', { class: 'toggle' }, checks[i], ` ${d.name} `, h('span', { class: 'muted' }, `(${d.widgets})`))))
      update()
    }
    const pick = () => {
      fileRow.classList.toggle('hidden', source.value !== 'file')
      if (source.value === 'file') {
        src = null; info = null; checks = []
        dashBox.replaceChildren()
        about.textContent = 'Choose the file KIP or SKip downloaded (Settings → Configurations → Download).'
        update()
        if (file.files && file.files[0]) file.onchange()
      } else {
        const c = server[+source.value]
        show(c.json, c.name)
      }
    }
    file.onchange = async () => {
      const f = file.files && file.files[0]
      if (!f) return
      if (f.size > 8 * 1024 * 1024) { about.textContent = 'This file is too large for a KIP configuration'; return }
      show(await f.text(), f.name.replace(/\.json$/i, '').replace(/Config$/, ''))
    }
    const go = h('button', {
      class: 'primary',
      id: 'import-go',
      onclick: () => {
        const o = opts()
        const r = MDL.importKip(src, o)
        if (!r.pages) return
        impLast.placement = o.placement
        if (!o.into) impLast.orientation = o.orientation
        try { MDL.compile(r.doc) } catch (e) { return toast('Cannot import: ' + e.message, 6000) }
        pushUndo()
        if (o.into) {
          const first = cur.doc.pages.length
          cur.doc = r.doc
          S.pageIdx = first
        } else {
          const nm = name.value.trim() || srcName
          const l = { id: layoutId(nm), name: nm, doc: r.doc }
          S.cfg.layouts.push(l)
          S.layoutId = l.id
          S.pageIdx = 0
        }
        S.sel = { kind: 'page' }
        close()
        toast(`${r.pages} pages, ${r.widgets} widgets imported` + (r.skipped.length ? `, ${r.skipped.length} left out` : '') + ' - check them, then Save', 5000)
        changed(true)
      }
    }, 'Import')
    for (const el of [target, orient, place]) el.onchange = update
    source.onchange = pick
    box.replaceChildren(h('div', { class: 'dialog import' },
      h('h2', {}, 'Import from KIP or SKip'),
      h('p', { class: 'muted' }, 'Each dashboard becomes a page: numbers, gauges, switches and sliders become DisplaySK widgets on the same Signal K paths. ' +
        (server.length ? `${server.length} configuration${server.length > 1 ? 's' : ''} saved on this server.` : 'No KIP or SKip configuration is saved on this server (they are saved there only when Signal K security is on), so choose a downloaded file.')),
      h('div', { class: 'form' }, h('label', {}, 'From'), source),
      fileRow,
      about,
      dashBox,
      h('div', { class: 'form' },
        h('label', {}, 'Into'), target,
        h('label', {}, 'Name'), name,
        h('label', {}, 'Orientation'), orient,
        h('label', {}, 'Widgets'), place),
      summary,
      details,
      h('div', { class: 'row' }, h('span', { class: 'spacer' }), h('button', { onclick: close }, 'Cancel'), go)))
    box.classList.remove('hidden')
    pick()
  }

  function duplicateLayout (l) {
    pushUndo()
    const c = { id: layoutId(l.id + '_copy'), name: l.name + ' copy', doc: JSON.parse(JSON.stringify(l.doc)) }
    S.cfg.layouts.splice(S.cfg.layouts.indexOf(l) + 1, 0, c)
    S.layoutId = c.id
    changed(true)
  }

  function deleteLayout (l) {
    const used = usedBy(l.id)
    if (used.length) return toast(`"${l.name}" is used by ${used.join(', ')}. Assign another layout first (Displays tab).`, 5000)
    if (S.cfg.layouts.length === 1) return toast('At least one layout is needed')
    if (!confirm(`Delete layout "${l.name}"?`)) return
    pushUndo()
    S.cfg.layouts.splice(S.cfg.layouts.indexOf(l), 1)
    S.layoutId = S.cfg.layouts[0].id
    S.pageIdx = 0
    S.sel = null
    changed(true)
  }

  function pageId (base) {
    const taken = new Set(doc().pages.map(p => p.id))
    return MDL.uniqueId(base, taken)
  }

  function addPage () {
    pushUndo()
    const id = pageId('page')
    doc().pages.splice(S.pageIdx + 1, 0, { id, title: 'New page', layout: { mode: 'stack' }, widgets: [] })
    S.pageIdx = Math.min(S.pageIdx + 1, doc().pages.length - 1)
    S.sel = { kind: 'page' }
    changed(true)
  }

  function duplicatePage (i) {
    pushUndo()
    const src = doc().pages[i]
    const copy = JSON.parse(JSON.stringify(src))
    copy.id = pageId(src.id)
    copy.title = (src.title || src.id) + ' copy'
    const ids = allIds()
    for (const w of copy.widgets) { w.id = MDL.uniqueId(w.id, ids); ids.add(w.id) }
    doc().pages.splice(i + 1, 0, copy)
    S.pageIdx = i + 1
    changed(true)
  }

  function deletePage (i) {
    const p = doc().pages[i]
    if (doc().pages.length === 1) return toast('A layout needs at least one page')
    if (p.widgets.length && !confirm(`Delete page "${p.title || p.id}" and its ${p.widgets.length} widgets?`)) return
    pushUndo()
    doc().pages.splice(i, 1)
    S.pageIdx = Math.min(S.pageIdx, doc().pages.length - 1)
    S.sel = null
    changed(true)
  }

  function movePage (i, d) {
    const ps = doc().pages
    if (i + d < 0 || i + d >= ps.length) return
    pushUndo()
    const [p] = ps.splice(i, 1)
    ps.splice(i + d, 0, p)
    S.pageIdx = i + d
    changed(true)
  }

  function moveWidget (i, d) {
    const ws = page().widgets
    if (i + d < 0 || i + d >= ws.length) return
    pushUndo()
    const [w] = ws.splice(i, 1)
    ws.splice(i + d, 0, w)
    changed(false)
  }

  const DEFAULTS = {
    value: { label: 'LABEL', path: '', unit: 'kn', dec: '1' },
    text: { _text: 'Text', font: '40' },
    button: { _text: 'BUTTON' },
    bar: { label: 'LEVEL', path: '', unit: '%', dec: '0', min: '0', max: '100' },
    dial: { label: 'AWA', path: 'environment.wind.angleApparent', unit: 'angle', dec: '0', min: '-180', max: '180', sweep: '360', rotation: '90', ticks: '37', major: '3', labels: 'off' },
    slider: { label: 'DIMMER', path: '', unit: '%', dec: '0', min: '0', max: '100' },
    led: { label: 'ALARM', path: '' },
    position: { label: 'POSITION' },
    clock: { label: 'UTC', format: 'time' },
    compass: { label: 'HDG' },
    wind: { aws: 'environment.wind.speedApparent', twa: 'environment.wind.angleTrueWater', tws: 'environment.wind.speedTrue', unit: 'kn', dec: '1' },
    heel: { label: 'HEEL', max: '40' },
    horizon: {},
    graph: { label: 'TWS', path: 'environment.wind.speedTrue', unit: 'kn', dec: '1', minutes: '10' },
    select: { label: 'MODE', path: 'electrical.chargers.main.mode', put: 'electrical.chargers.main.mode', options: 'Off:off,On:on' },
    timer: { label: 'START', minutes: '5' },
    battery: { label: 'BATTERY', path: 'electrical.batteries.house' },
    alert: { label: 'ANCHOR', path: 'notifications.navigation.anchor' },
    autopilot: { label: 'AUTOPILOT', options: 'Auto:auto,Wind:wind' },
    tabs: {},
    switch: { label: 'Light', path: 'electrical.switches.light.state' },
    dimmer: { label: 'Saloon', path: 'electrical.switches.saloon' },
    stepper: { label: 'LIMIT', path: 'electrical.ac.shore.currentLimit', unit: 'A', dec: '0', step: '1', min: '4', max: '16' },
    card: { label: 'SHORE', rows: 'electrical.ac.shore.phase.single.lineNeutralVoltage:V:0,electrical.ac.shore.phase.single.current:A:1' },
    flow: { path: 'electrical.batteries.house.current', dir: 'right' },
    tank: { label: 'FUEL', path: 'tanks.fuel.0', zones: '..15:alarm,15..25:warn' },
    boat: {}
  }
  // instruments that are as wide as high; the others that need room
  const ROUND = ['dial', 'compass', 'wind', 'horizon']
  const LARGE = { graph: [480, 300], heel: [480, 360], timer: [400, 300], battery: [400, 260], position: [480, 220], select: [480, 160], autopilot: [560, 500], tabs: [640, 66], switch: [220, 150], dimmer: [480, 130], stepper: [420, 170], card: [300, 230], flow: [160, 50], tank: [320, 160], boat: [560, 300] }

  function addWidget (type) {
    const p = page()
    if (!p) return
    if (p.widgets.length >= MDL.LIMITS.perPage) return toast(`Max ${MDL.LIMITS.perPage} widgets per page`)
    pushUndo()
    const w = { type, id: MDL.uniqueId(type === 'value' ? 'val' : type, allIds()), attrs: {}, flags: [] }
    for (const [k, v] of Object.entries(DEFAULTS[type])) {
      if (k === '_text') w.text = v
      else w.attrs[k] = v
    }
    if (type === 'battery') {   // one the boat has
      const b = S.paths.map(x => /^electrical\.batteries\.[^.]+/.exec(x)).find(Boolean)
      if (b) w.attrs.path = b[0]
    }
    if (type === 'tank') {
      const t = S.paths.map(x => /^tanks\.[^.]+\.[^.]+/.exec(x)).find(Boolean)
      if (t) w.attrs.path = t[0]
    }
    if (type === 'boat') {   // the first drawing, or one to start from
      const d = doc()
      if (!(d.plans || []).length) d.plans = [Plans.make('top', Plans.BOATS.sloop)]
      w.attrs.plan = d.plans[0].id
    }
    if ((p.layout || {}).mode === 'free') {
      const size = ROUND.includes(type) ? [480, 480] : LARGE[type] || [320, 200]
      Object.assign(w.attrs, type === 'tabs' ? { x: '0', y: '0', w: String(S.compiled ? S.compiled.layout.w : 720), h: '66' } : { x: '40', y: String(60 + (p.widgets.length % 8) * 40), w: String(size[0]), h: String(size[1]) })
    }
    const idx = typeof S.sel === 'string' ? p.widgets.findIndex(x => x.id === S.sel) : -1
    p.widgets.splice(idx >= 0 ? idx + 1 : p.widgets.length, 0, w)
    S.sel = w.id
    changed(true)
  }

  function duplicateWidget () {
    const w = selWidget()
    if (!w) return
    const p = doc().pages.find(pp => pp.widgets.includes(w))
    pushUndo()
    const c = JSON.parse(JSON.stringify(w))
    c.id = MDL.uniqueId(w.id, allIds())
    if (c.attrs.x !== undefined) { c.attrs.x = String(+c.attrs.x + 20); c.attrs.y = String(+c.attrs.y + 20) }
    p.widgets.splice(p.widgets.indexOf(w) + 1, 0, c)
    S.sel = c.id
    changed(true)
  }

  function deleteWidget () {
    const w = selWidget()
    if (!w) return
    const p = doc().pages.find(pp => pp.widgets.includes(w))
    pushUndo()
    p.widgets.splice(p.widgets.indexOf(w), 1)
    S.sel = null
    changed(true)
  }

  function moveWidgetToPage (w, targetIdx) {
    const from = doc().pages.find(pp => pp.widgets.includes(w))
    const to = doc().pages[targetIdx]
    if (!to || from === to) return
    pushUndo()
    from.widgets.splice(from.widgets.indexOf(w), 1)
    to.widgets.push(w)
    if ((to.layout || {}).mode === 'free' && w.attrs.x === undefined) Object.assign(w.attrs, { x: '40', y: '60', w: '320', h: '200' })
    S.pageIdx = targetIdx
    changed(true)
  }

  /* ------------------------------------------------------- the canvas -- */

  const DEG = '°'
  const NUM_SIZES = [220, 160, 120, 80]
  let measureCtx = null
  function textWidth (txt, px, family) {
    if (!measureCtx) measureCtx = document.createElement('canvas').getContext('2d')
    measureCtx.font = `700 ${px}px ${family}`
    return measureCtx.measureText(txt).width
  }
  const NUM_FAMILY = '"DejaVu Sans Condensed", "Arial Narrow", "Roboto Condensed", sans-serif'

  function theme () {
    const t = S.compiled ? S.compiled.layout.themes : MDL.DEFAULT_THEMES
    return S.night ? t.night : t.day
  }
  function colorOf (c, fallback) {
    const T = theme()
    if (!c) return T[fallback]
    if (c.startsWith('#')) {
      if (!S.night) return c
      const r = parseInt(c.slice(1, 3), 16); const g = parseInt(c.slice(3, 5), 16); const b = parseInt(c.slice(5, 7), 16)
      const lum = (r * 77 + g * 150 + b * 29) >> 8
      return `rgb(${Math.floor(lum * 3 / 4)},0,0)`
    }
    return T[c] || T[fallback]
  }

  // value of a widget's path: live if available, otherwise a plausible demo value (SI)
  function sample (w, key = 'path') {
    const p = w[key]
    if (p && S.live && S.values[p] !== undefined) return { v: S.values[p], live: true }
    if (w.t === 'led' || key === 'state') return { v: true, live: false }
    let disp = 6.4
    if (['bar', 'slider', 'dial'].includes(w.t)) disp = w.min + (w.max - w.min) * 0.62
    if (w.unit === 'angle' && w.t !== 'dial') disp = -42
    if (w.unit === 'bearing') disp = 212
    if (w.unit === '%' && w.t === 'value') disp = 78
    if (!p) return { v: undefined, live: false }
    return { v: MDL.toSI(w.unit || 'raw', disp), live: false }
  }

  function fmt (w, v) {
    if (v === undefined || v === null) return { text: '--', side: 0 }
    if (typeof v === 'string') return { text: v.slice(0, 31), side: 0 }
    if (typeof v === 'boolean') return { text: v ? 'ON' : 'OFF', side: 0 }
    if (typeof v !== 'number') return { text: '…', side: 0 }
    return MDL.format(w.unit || 'raw', w.dec === undefined ? 1 : w.dec, v)
  }

  // for Instruments: values by path (live, or a demo value), the colors of the palette in use
  function drawEnv (w) {
    const live = p => S.live && S.values[p] !== undefined
    return {
      T: Instruments.palette(theme(), S.night, c => colorOf(c)),
      fg: colorOf(w.color, 'fg'),
      accent: colorOf(w.color, 'accent'),
      now: Date.now(),
      color: (c, slot) => colorOf(c, slot),
      pages: S.compiled ? S.compiled.layout.pages : [],
      page: S.pageIdx,
      plans: S.compiled ? S.compiled.layout.plans || [] : [],
      get: p => {
        if (live(p)) return S.values[p]
        if (w.t === 'select') return MDL.literal(w.vals[0])
        if (w.t === 'switch' && w.vals) return MDL.literal(w.vals[0])
        const d = Instruments.demo(p)
        if (w.t === 'autopilot') return d
        return d !== undefined || /\.message$/.test(p) ? d : MDL.toSI(w.unit || 'raw', w.unit === 'angle' ? -42 : w.unit === 'bearing' ? 212 : 14.8)
      },
      hist: p => live(p) ? S.hist[p] || [] : null
    }
  }

  function labelPx (hh) { return hh >= 240 ? 40 : hh >= 140 ? 28 : 20 }

  const badge = w => h('div', { class: 'badge-ev', title: 'Active: ' + [...(w.ev || []), w.goto ? 'goto ' + w.goto : ''].filter(Boolean).join(', ') }, '☝')

  function renderWidget (w) {
    const T = theme()
    const fg = colorOf(w.color, 'fg')
    const el = h('div', { class: 'w', 'data-id': w.id, style: { left: w.x + 'px', top: w.y + 'px', width: w.w + 'px', height: w.h + 'px', borderRadius: (w.radius || 0) + 'px' } })
    if (w.bg) el.style.background = colorOf(w.bg, 'panel')
    if (w.sep) el.style.borderBottom = `3px solid ${T.line}`
    const lp = labelPx(w.h)
    const sideColor = s => s < 0 ? T.port : s > 0 ? T.stbd : fg
    const layer = body => {
      const d = h('div', { style: { position: 'absolute', inset: 0, pointerEvents: 'none' } })
      d.innerHTML = `<svg width="${w.w}" height="${w.h}" style="position:absolute;left:0;top:0">${body}</svg>`
      return d
    }
    // the zone a number is in: its color; the whole box in the alarm zone
    const zoneAt = v => typeof v === 'number' && w.zones ? MDL.zoneOf(w.zones, MDL.toDisplay(w.unit || 'raw', v)) : 0
    const warn = colorOf('#ffb000')
    const fill = z => { if (z === 3) el.style.background = T.port; return z === 3 ? T.bg : T.dim }

    if (Instruments.types.includes(w.t)) {
      el.append(layer(Instruments.draw(w, drawEnv(w))))
      if (w.ev || w.goto) el.append(badge(w))
      return el
    }

    if (w.t === 'value') {
      const { v } = sample(w)
      const f = fmt(w, v)
      const z = zoneAt(v)
      const dim = fill(z)
      const env = drawEnv(w)
      if (w.mins) el.append(layer(Instruments.spark(w, env, 14, 14, w.w - 28, w.h - 28)))
      el.append(h('div', { class: 'lbl', style: { fontSize: lp + 'px', color: dim } }, w.label || ''))
      el.append(h('div', { class: 'unit', style: { fontSize: lp + 'px', color: dim } }, MDL.UNIT_LABELS[w.unit || 'raw'] || ''))
      const mp = w.minmax ? labelPx(w.h / 2) : 0
      if (w.minmax && typeof v === 'number') {
        const seen = (env.hist(w.path) || [{ v: v * 0.84 }, { v: v * 1.16 }]).map(p => p.v)
        const t = x => fmt(w, x).text
        el.append(h('div', { style: { position: 'absolute', left: 0, right: 0, bottom: '14px', textAlign: 'center', fontSize: mp + 'px', color: dim } }, `min ${t(Math.min(...seen, v))}   max ${t(Math.max(...seen, v))}`))
      }
      const avail = w.h - 28 - lp * 1.2 - mp * 1.2
      let px = NUM_SIZES.find(s => s * 0.77 <= avail) || 80
      while (px > 80 && textWidth(f.text, px, NUM_FAMILY) > w.w - 28) px = NUM_SIZES[NUM_SIZES.indexOf(px) + 1] || 80
      el.append(h('div', { class: 'num', style: { fontSize: px + 'px', top: `calc(50% + ${(lp - mp) / 2}px - ${px * 0.5}px)`, color: f.text === '--' ? T.line : z === 3 ? T.bg : z === 2 ? warn : z === 1 ? T.stbd : sideColor(f.side) } }, f.text))
    } else if (w.t === 'text') {
      const { v } = sample(w)
      const txt = w.path ? fmt(w, v).text : (w.text || '')
      const just = w.align === 'right' ? 'flex-end' : w.align === 'center' ? 'center' : 'flex-start'
      el.append(h('div', { class: 'center', style: { justifyContent: just, padding: '0 14px', fontSize: (w.font || 28) + 'px', color: fg } }, txt))
    } else if (w.t === 'button') {
      const on = w.state ? !!sample(w, 'state').v : false
      el.style.background = on ? T.accent : colorOf(w.bg, 'panel')
      el.style.border = `3px solid ${T.line}`
      el.style.borderRadius = (w.radius || 16) + 'px'
      const just = w.align === 'right' ? 'flex-end' : w.align === 'left' ? 'flex-start' : 'center'
      el.append(h('div', { class: 'center', style: { justifyContent: just, padding: '0 24px', fontSize: (w.font || (w.h >= 150 ? 40 : 28)) + 'px', color: fg } }, w.text || w.label || ''))
    } else if (w.t === 'bar' || w.t === 'slider') {
      const { v } = sample(w)
      const f = fmt(w, v)
      const frac = typeof v === 'number' ? Math.max(0, Math.min(1, (MDL.toDisplay(w.unit || 'raw', v) - w.min) / (w.max - w.min))) : 0
      const z = w.t === 'bar' ? zoneAt(v) : 0
      const barColor = z === 3 ? T.bg : z === 2 ? warn : colorOf(w.color, 'accent')
      const narrow = w.vert && w.w < 280
      const mid = narrow ? { left: 0, right: 0, textAlign: 'center' } : {}
      el.append(h('div', { class: 'lbl', style: Object.assign({ fontSize: lp + 'px', color: fill(z) }, mid) }, w.label || ''))
      el.append(h('div', { class: 'unit', style: Object.assign({ fontSize: lp + 'px', color: z === 3 ? T.bg : fg }, mid, narrow ? { top: 10 + lp * 1.15 + 'px' } : {}) }, f.text))
      if (w.vert) {
        const bw = Math.min(w.t === 'slider' ? 60 : 160, Math.max(24, Math.floor(w.w / 3)))
        const len = Math.max(bw + 2, w.h - 28 - lp * 1.15 * (narrow ? 2 : 1) - 8 - (w.t === 'slider' ? bw / 2 : 0))
        const low = 14 + (w.t === 'slider' ? bw / 4 : 0)
        el.append(h('div', { class: 'track', style: { left: (w.w - bw) / 2 + 'px', right: 'auto', width: bw + 'px', height: len + 'px', bottom: low + 'px', background: T.line } },
          h('div', { class: 'fill', style: { position: 'absolute', bottom: 0, width: '100%', height: frac * 100 + '%', background: barColor } })))
        if (w.t === 'slider') el.append(h('div', { class: 'knob', style: { width: bw * 1.5 + 'px', height: bw * 1.5 + 'px', left: (w.w - bw * 1.5) / 2 + 'px', bottom: low + frac * len - bw * 0.75 + 'px', background: fg } }))
        if (w.zones) el.append(layer(Instruments.zoneBar(w, drawEnv(w).T, (w.w - bw) / 2 - 20, w.h - 14 - len, 12, len)))
        if (w.ev || w.goto) el.append(badge(w))
        return el
      }
      let bh = Math.max(24, Math.floor(w.h / 3))
      if (w.t === 'slider') bh = Math.min(bh, 60)
      const track = h('div', { class: 'track', style: { height: bh + 'px', background: T.line, bottom: (w.t === 'slider' ? 14 + bh / 3 : 14) + 'px', left: w.t === 'slider' ? '6%' : '14px', right: w.t === 'slider' ? '6%' : '14px', overflow: 'visible' } },
        h('div', { class: 'fill', style: { width: frac * 100 + '%', background: barColor } }))
      if (w.t === 'slider') {
        const k = bh * 1.5
        track.append(h('div', { class: 'knob', style: { width: k + 'px', height: k + 'px', top: (bh - k) / 2 + 'px', left: `calc(${frac * 100}% - ${k / 2}px)`, background: fg } }))
      }
      el.append(track)
      if (w.zones) el.append(layer(Instruments.zoneBar(w, drawEnv(w).T, 14, w.h - 14 - bh - 16, w.w - 28, 10)))
    } else if (w.t === 'dial') {
      const { v } = sample(w)
      const f = fmt(w, v)
      const pad = w.h >= 140 ? 14 : 8
      const d = Math.min(w.w, w.h) - 2 * pad
      const r = d / 2
      const cx = w.w / 2; const cy = w.h / 2
      const sweep = w.sweep || 270; const rot = w.rot === undefined ? 135 : w.rot
      const ticks = w.ticks || 21; const major = w.major || 5
      const min = w.min; const max = w.max
      const ang = val => (rot + (val - min) / (max - min) * sweep) * Math.PI / 180
      let svg = `<svg width="${w.w}" height="${w.h}" style="position:absolute;left:0;top:0">`
      const a0 = rot * Math.PI / 180; const a1 = (rot + sweep) * Math.PI / 180
      if (sweep >= 360) svg += `<circle cx="${cx}" cy="${cy}" r="${r}" fill="none" stroke="${T.line}" stroke-width="4"/>`
      else svg += `<path d="M ${cx + r * Math.cos(a0)} ${cy + r * Math.sin(a0)} A ${r} ${r} 0 ${sweep > 180 ? 1 : 0} 1 ${cx + r * Math.cos(a1)} ${cy + r * Math.sin(a1)}" fill="none" stroke="${T.line}" stroke-width="4"/>`
      if (w.zones) svg += Instruments.zoneArcs(w, drawEnv(w).T, cx, cy, r, Math.floor(r / 14) + 3, min, max, rot, sweep)
      for (let i = 0; i < ticks; i++) {
        if (sweep >= 360 && i === ticks - 1) break
        const a = a0 + (a1 - a0) * i / (ticks - 1)
        const isMajor = i % major === 0
        const len = isMajor ? d / 15 : d / 30
        svg += `<line x1="${cx + r * Math.cos(a)}" y1="${cy + r * Math.sin(a)}" x2="${cx + (r - len) * Math.cos(a)}" y2="${cy + (r - len) * Math.sin(a)}" stroke="${isMajor ? fg : T.dim}" stroke-width="${isMajor ? 6 : 3}"/>`
        if (isMajor && w.labels !== false) {
          const val = Math.round(min + (max - min) * i / (ticks - 1))
          svg += `<text x="${cx + (r - len - 22) * Math.cos(a)}" y="${cy + (r - len - 22) * Math.sin(a) + 7}" fill="${T.dim}" font-size="20" text-anchor="middle">${val}</text>`
        }
      }
      if (typeof v === 'number') {
        const dv = Math.max(min, Math.min(max, MDL.toDisplay(w.unit || 'raw', v)))
        const a = ang(dv)
        const nl = r - d / 12
        svg += `<line x1="${cx}" y1="${cy}" x2="${cx + nl * Math.cos(a)}" y2="${cy + nl * Math.sin(a)}" stroke="${sideColor(f.side)}" stroke-width="${d / 40 + 4}" stroke-linecap="round"/>`
      }
      svg += '</svg>'
      el.innerHTML = svg
      const px = d >= 500 ? 120 : 80
      el.append(h('div', { class: 'num', style: { fontSize: px + 'px', top: (cy + d / 5 - px / 2) + 'px', color: f.text === '--' ? T.line : zoneAt(v) >= 2 ? Instruments.zoneColor(drawEnv(w).T, zoneAt(v)) : sideColor(f.side) } }, f.text))
      el.append(h('div', { style: { position: 'absolute', left: 0, right: 0, textAlign: 'center', top: (cy + d / 5 - px / 2 - 24 - labelPx(d / 2) * 1.2) + 'px', fontSize: labelPx(d / 2) + 'px', color: T.dim } }, w.label || ''))
    } else if (w.t === 'led') {
      const { v } = sample(w)
      const on = !!v
      const sz = Math.min(90, Math.floor(w.h / 2))
      const c = on ? colorOf(w.oncolor, 'stbd') : colorOf(w.offcolor, 'line')
      el.append(h('div', { style: { position: 'absolute', left: '22px', top: `calc(50% - ${sz / 2}px)`, width: sz + 'px', height: sz + 'px', borderRadius: '50%', background: c, boxShadow: on ? `0 0 ${sz / 3}px ${c}` : 'none' } }))
      el.append(h('div', { style: { position: 'absolute', left: (sz + 46) + 'px', top: 0, bottom: 0, display: 'flex', alignItems: 'center', fontSize: lp + 'px', color: fg } }, w.label || w.text || ''))
    }
    if (w.ev || w.goto) el.append(badge(w))
    return el
  }

  let stageScale = 1
  function renderCanvas () {
    const stage = $('stage')
    if (!S.compiled) { stage.replaceChildren(h('p', { class: 'muted' }, 'Nothing to preview yet.')); return }
    const L = S.compiled.layout
    const pIdx = Math.min(S.pageIdx, L.pages.length - 1)
    const P = L.pages[pIdx]
    const srcPage = page()
    const T = theme()
    const availH = stage.clientHeight - 60
    const availW = stage.clientWidth - 60
    stageScale = Math.max(0.15, Math.min(availH / L.h, availW / L.w, 1))
    const screen = h('div', { class: 'screen', id: 'screen', style: { width: L.w + 'px', height: L.h + 'px', background: T.bg, transform: `scale(${stageScale})` } })
    const free = srcPage && (srcPage.layout || {}).mode === 'free'
    if (free) screen.append(h('div', { class: 'free-grid' }))
    if (P) {
      for (const w of P.widgets) {
        const el = renderWidget(w)
        if (S.sel === w.id) {
          el.classList.add('sel')
          if (free) el.append(h('div', { class: 'handle', 'data-handle': '1' }))
        }
        screen.append(el)
      }
      if (L.indicator !== 'off') {
        screen.append(h('div', { class: 'indicator', style: { [L.indicator === 'bottom' ? 'bottom' : 'top']: '8px', color: T.dim } }, `${P.title}  ${pIdx + 1}/${L.pages.length}`))
      }
    }
    const wrap = h('div', { class: 'screen-wrap', style: { width: L.w * stageScale + 'px', height: L.h * stageScale + 'px' } }, screen)
    const info = h('div', { class: 'stage-info' },
      `${L.w}×${L.h} ${L.h > L.w ? 'portrait' : 'landscape'} · ${srcPage ? (srcPage.layout || {}).mode || 'stack' : ''} layout · ` +
      (free ? 'drag to move, corner to resize (10 px snap)' : 'drag a widget onto another to reorder') +
      (S.live && Object.keys(S.values).length ? ' · live values' : ' · demo values'))
    stage.replaceChildren(h('div', { class: 'bezel' }, wrap), info)
    screen.addEventListener('pointerdown', onPointerDown)
  }

  /* drag: move/resize in free layouts, reorder in stack/grid */
  let drag = null
  function onPointerDown (e) {
    const target = e.target.closest('.w')
    if (!target) { S.sel = { kind: 'page' }; changed(true); return }
    const id = target.dataset.id
    const w = findWidget(id)
    if (!w) return
    if (S.sel !== id) { S.sel = id; changed(true) }
    const free = (page().layout || {}).mode === 'free'
    const resize = !!e.target.dataset.handle
    drag = {
      id, free, resize, startX: e.clientX, startY: e.clientY, moved: false, undoPushed: false,
      orig: { x: +w.attrs.x || 0, y: +w.attrs.y || 0, w: +w.attrs.w || 100, h: +w.attrs.h || 100 }
    }
    e.preventDefault()
    window.addEventListener('pointermove', onPointerMove)
    window.addEventListener('pointerup', onPointerUp, { once: true })
  }
  function onPointerMove (e) {
    if (!drag) return
    const dx = (e.clientX - drag.startX) / stageScale
    const dy = (e.clientY - drag.startY) / stageScale
    if (!drag.moved && Math.abs(dx) + Math.abs(dy) < 6) return
    drag.moved = true
    const w = findWidget(drag.id)
    if (drag.free) {
      if (!drag.undoPushed) { pushUndo(); drag.undoPushed = true }
      const snap = v => Math.round(v / 10) * 10
      const L = S.compiled.layout
      if (drag.resize) {
        w.attrs.w = String(Math.max(20, Math.min(L.w - drag.orig.x, snap(drag.orig.w + dx))))
        w.attrs.h = String(Math.max(20, Math.min(L.h - drag.orig.y, snap(drag.orig.h + dy))))
      } else {
        w.attrs.x = String(Math.max(0, Math.min(L.w - drag.orig.w, snap(drag.orig.x + dx))))
        w.attrs.y = String(Math.max(0, Math.min(L.h - drag.orig.h, snap(drag.orig.y + dy))))
      }
      recompile()
      renderCanvas()
      renderInspectorPosition()
    } else {
      // highlight the widget under the pointer as drop target
      const el = document.elementFromPoint(e.clientX, e.clientY)
      const over = el && el.closest('.w')
      for (const n of document.querySelectorAll('.w.drop')) n.classList.remove('drop')
      const src = document.querySelector(`.w[data-id="${drag.id}"]`)
      if (src) src.classList.add('dragging')
      drag.over = over && over.dataset.id !== drag.id ? over.dataset.id : null
      if (drag.over) over.classList.add('drop')
    }
  }
  function onPointerUp () {
    window.removeEventListener('pointermove', onPointerMove)
    const d = drag
    drag = null
    if (!d) return
    if (!d.free && d.over) {
      const ws = page().widgets
      const from = ws.findIndex(x => x.id === d.id)
      const to = ws.findIndex(x => x.id === d.over)
      if (from >= 0 && to >= 0) {
        pushUndo()
        const [w] = ws.splice(from, 1)
        ws.splice(to, 0, w)
      }
    }
    changed(d.moved)
  }

  /* -------------------------------------------------------- inspector -- */

  function field (label, input, help) {
    return h('div', { class: 'field' }, h('label', { title: label }, label), input, help ? h('div', { class: 'help' }, help) : null)
  }

  // text-like input bound to obj[key]; empty removes the key
  function bound (obj, key, opts = {}) {
    const inp = h('input', {
      value: obj[key] !== undefined ? obj[key] : '',
      type: opts.type || 'text',
      list: opts.list,
      placeholder: opts.placeholder || '',
      onfocus: () => pushUndo(),
      oninput: () => {
        const v = inp.value
        if (v === '' && !opts.keepEmpty) delete obj[key]
        else obj[key] = opts.transform ? opts.transform(v) : v
        if (opts.onchange) opts.onchange(v)
        recompile()
        renderCanvas()
        renderSidebar()
        renderTop()
      },
      onchange: () => { if (opts.rerender) renderInspector() }
    })
    return inp
  }

  function selectBound (obj, key, values, opts = {}) {
    const sel = h('select', {
      onfocus: () => pushUndo(),
      onchange: () => {
        if (sel.value === '') delete obj[key]
        else obj[key] = sel.value
        if (opts.onchange) opts.onchange(sel.value)
        changed(!!opts.rerender)
      }
    }, (opts.empty !== false ? [h('option', { value: '' }, opts.empty || '(default)')] : []),
    values.map(v => {
      const [val, label] = Array.isArray(v) ? v : [v, v]
      return h('option', { value: val, selected: String(obj[key]) === String(val) }, label)
    }))
    return sel
  }

  function colorInput (obj, key) {
    const cur = obj[key]
    const isHex = cur && cur.startsWith('#')
    const pick = h('input', { type: 'color', value: isHex ? cur : (theme()[cur] || '#ffffff'), title: 'Custom color' })
    const sel = h('select', {}, h('option', { value: '' }, '(default)'),
      MDL.SLOTS.map(s => h('option', { value: s, selected: cur === s }, 'theme: ' + s)),
      h('option', { value: '#', selected: isHex }, 'custom…'))
    sel.onfocus = () => pushUndo()
    sel.onchange = () => {
      if (sel.value === '') delete obj[key]
      else if (sel.value === '#') obj[key] = pick.value
      else obj[key] = sel.value
      changed(false)
    }
    pick.onfocus = () => pushUndo()
    pick.oninput = () => { obj[key] = pick.value; sel.value = '#'; recompile(); renderCanvas(); renderTop() }
    return h('div', { class: 'colorpick' }, sel, pick)
  }

  function attrInput (w, key) {
    const a = MDL.ATTRS[key]
    const A = w.attrs
    if (key === 'text') return bound(w, 'text')
    switch (a.kind) {
      case 'enum': return selectBound(A, key, a.values)
      case 'bool': return selectBound(A, key, [['on', 'on'], ['off', 'off']])
      case 'color': return colorInput(A, key)
      case 'path': return bound(A, key, { list: 'sk-paths', placeholder: 'e.g. navigation.speedOverGround' })
      case 'int': case 'number': return bound(A, key, { type: 'number' })
      case 'page': return selectBound(A, key, [['next', 'next page'], ['prev', 'previous page'], ...doc().pages.map(p => [p.id, 'page: ' + (p.title || p.id)])], { empty: '(none)' })
      case 'plan': return h('div', { class: 'colorpick' },
        selectBound(A, key, (doc().plans || []).map(p => [p.id, p.title || p.id]), { empty: false }),
        h('button', { class: 'small', id: 'plan-edit', title: 'Edit this drawing', onclick: () => editPlan(A[key], undefined, id => { if (id) A[key] = id }) }, '✎ Edit'))
      default: return bound(A, key)
    }
  }

  let positionBox = null
  function renderInspectorPosition () {
    if (!positionBox) return
    for (const inp of positionBox.querySelectorAll('input[data-k]')) {
      const w = selWidget()
      if (w && document.activeElement !== inp) inp.value = w.attrs[inp.dataset.k] || ''
    }
  }

  function renderInspector () {
    const ins = $('inspector')
    positionBox = null
    if (S.view !== 'layouts') return
    const w = selWidget()
    if (w) return ins.replaceChildren(...widgetInspector(w))
    const kind = S.sel && S.sel.kind
    if (kind === 'display') return ins.replaceChildren(...displayInspector())
    if (kind === 'layout') return ins.replaceChildren(...layoutInspector())
    return ins.replaceChildren(...pageInspector())
  }

  function widgetInspector (w) {
    const p = doc().pages.find(pp => pp.widgets.includes(w))
    const mode = (p.layout || {}).mode || 'stack'
    const A = w.attrs
    const els = []
    const idInput = h('input', {
      value: w.id,
      onfocus: () => pushUndo(),
      onchange: () => {
        const v = idInput.value.trim()
        if (!/^[A-Za-z_][A-Za-z0-9_]{0,14}$/.test(v)) { toast('Id: letters, digits, _ (max 15), not starting with a digit'); idInput.value = w.id; return }
        if (v !== w.id && allIds().has(v)) { toast('This id is already used'); idInput.value = w.id; return }
        w.id = v
        S.sel = v
        changed(true)
      }
    })
    els.push(h('div', { class: 'insp-title' }, h('span', { class: 'tag' }, w.type), h('h2', {}, w.id)))
    els.push(field('Id', idInput, 'Used in events and commands'))

    els.push(h('h3', {}, 'Content'))
    for (const k of MDL.TYPE_MAIN[w.type]) els.push(field(k, attrInput(w, k), MDL.ATTRS[k].help))
    if (MDL.TYPE_MAIN[w.type].includes('zones')) {   // the server may know them (path metadata)
      const info = S.pathInfo.find(i => i.path === A.path)
      const zones = info ? MDL.zonesFromMeta(info.zones, w.type === 'heel' ? 'angle' : A.unit) : ''
      if (zones && zones !== A.zones) els.push(h('button', { class: 'small', id: 'zones-sk', title: zones, onclick: () => { pushUndo(); A.zones = zones; changed(true) } }, 'Use the zones from Signal K'))
    }

    els.push(h('h3', {}, 'Position'))
    const pos = h('div')
    if (mode === 'free') {
      for (const k of ['x', 'y', 'w', 'h']) {
        const inp = bound(A, k, { type: 'number' })
        inp.dataset.k = k
        pos.append(field(k, inp))
      }
    } else if (mode === 'grid') {
      pos.append(field('span', bound(A, 'span', { type: 'number' }), 'Columns'))
      pos.append(field('rowspan', bound(A, 'rowspan', { type: 'number' }), 'Rows'))
    } else {
      pos.append(field('weight', bound(A, 'weight', { type: 'number' }), 'Relative height (default 1)'))
    }
    pos.append(field('Page', selectBound({ p: String(doc().pages.indexOf(p)) }, 'p', doc().pages.map((pp, i) => [String(i), pp.title || pp.id]), {
      empty: false, onchange: v => moveWidgetToPage(w, +v)
    })))
    positionBox = pos
    els.push(pos)

    els.push(h('h3', {}, 'Style'))
    for (const k of ['color', 'bg', 'radius', 'font', 'align']) {
      if (MDL.TYPE_MAIN[w.type].includes(k)) continue
      if ((k === 'font' || k === 'align') && !['text', 'button'].includes(w.type)) continue
      els.push(field(k, attrInput(w, k)))
    }

    // touch
    const buttons = h('div', { class: 'btnrow' },
      h('button', { onclick: duplicateWidget }, '⧉ Duplicate'),
      h('button', { class: 'danger', onclick: deleteWidget }, '✕ Delete'))
    if (w.type === 'autopilot') {
      els.push(h('p', { class: 'muted' }, 'STANDBY works with one tap. A mode or a tack needs a second tap within 4 seconds; the corrections work only while the autopilot is engaged. The plugin sends the commands to the autopilot of the Signal K server.'), buttons)
      return els
    }
    if (w.type === 'timer') {   // its buttons work on the display itself
      els.push(h('p', { class: 'muted' }, 'START / PAUSE, SYNC (to the nearest minute) and RESET work on the display; nothing is sent.'), buttons)
      return els
    }
    if (w.type === 'tabs') {
      els.push(h('p', { class: 'muted' }, 'A tap on a name opens that page on this display.'), buttons)
      return els
    }
    const control = MDL.CONTROLS.includes(w.type)   // sends its own values, to its own path unless told otherwise
    els.push(h('h3', {}, 'Touch'))
    let compiledW = null
    if (S.compiled) for (const pp of S.compiled.layout.pages) for (const cw of pp.widgets) if (cw.id === w.id) compiledW = cw
    const evNow = compiledW && compiledW.ev ? compiledW.ev : []
    const explicit = A.events !== undefined
    const evBox = h('div', { class: 'evs' }, MDL.EVENTS.map(ev => {
      const cb = h('input', {
        type: 'checkbox',
        checked: evNow.includes(ev),
        onchange: () => {
          pushUndo()
          const set = new Set(evNow)
          if (cb.checked) set.add(ev); else set.delete(ev)
          A.events = MDL.EVENTS.filter(x => set.has(x)).join(',')
          if (!A.events) A.events = undefined
          changed(true)
        }
      })
      return h('label', {}, cb, ev)
    }))
    if (!control) els.push(field('Events', evBox, explicit ? 'Sent as displays.<id>.event' : 'Default for this widget (tick to customise)'))

    const action = A.put !== undefined ? 'put' : A.emit !== undefined ? 'emit' : ''
    const actSel = h('select', {
      onfocus: () => pushUndo(),
      onchange: () => {
        const path = A.put || A.emit || A.state || A.path || ''
        delete A.put; delete A.emit
        if (actSel.value) A[actSel.value] = path || 'mastDisplay.' + w.id
        else { w.flags = []; delete A.value; delete A['value.press']; delete A['value.release']; delete A.trigger }
        changed(true)
      }
    }, h('option', { value: '' }, control ? 'PUT its own path' : 'none (event only)'),
    h('option', { value: 'put', selected: action === 'put' }, 'PUT a path'),
    h('option', { value: 'emit', selected: action === 'emit' }, 'publish a delta'))
    els.push(field('Action', actSel, 'What the plugin does on the trigger event'))
    if (action) els.push(field('Path', bound(A, action, { list: 'sk-paths', keepEmpty: true })))
    if (action && w.type !== 'select' && !control) {   // a select sends the value of its option
      const toggle = h('input', {
        type: 'checkbox',
        checked: (w.flags || []).includes('toggle'),
        onchange: () => {
          pushUndo()
          w.flags = toggle.checked ? ['toggle'] : []
          if (toggle.checked) { delete A.value; delete A['value.press']; delete A['value.release'] }
          changed(true)
        }
      })
      els.push(field('Toggle', h('label', {}, toggle, ' send the opposite of the current value')))
      const split = A['value.press'] !== undefined || A['value.release'] !== undefined
      if (!(w.flags || []).includes('toggle')) {
        const splitCb = h('input', {
          type: 'checkbox',
          checked: split,
          onchange: () => {
            pushUndo()
            if (splitCb.checked) { A['value.press'] = 'true'; A['value.release'] = 'false'; delete A.value; delete A.trigger; delete A.events } else { delete A['value.press']; delete A['value.release'] }
            changed(true)
          }
        })
        els.push(field('Press/release', h('label', {}, splitCb, ' different values (e.g. horn)')))
        if (split) {
          els.push(field('value.press', bound(A, 'value.press', { keepEmpty: true })))
          els.push(field('value.release', bound(A, 'value.release', { keepEmpty: true })))
        } else {
          els.push(field('Value', bound(A, 'value', { placeholder: w.type === 'slider' ? '(slider value)' : 'true' }), 'true, false, a number or text'))
          els.push(field('Trigger', selectBound(A, 'trigger', MDL.EVENTS)))
        }
      }
    }
    els.push(field('Go to', attrInput(w, 'goto')))
    if (w.type === 'button' && !MDL.TYPE_MAIN.button.includes('state')) els.push(field('state', attrInput(w, 'state')))

    els.push(buttons)
    return els
  }

  function pageInspector () {
    const p = page()
    if (!p) return [h('p', { class: 'muted' }, 'No page.')]
    const L = p.layout || (p.layout = { mode: 'stack' })
    const els = [h('div', { class: 'insp-title' }, h('span', { class: 'tag' }, 'page'), h('h2', {}, p.title || p.id))]
    const idInput = h('input', {
      value: p.id,
      onfocus: () => pushUndo(),
      onchange: () => {
        const v = idInput.value.trim()
        if (!/^[A-Za-z_][A-Za-z0-9_]{0,14}$/.test(v)) { toast('Id: letters, digits, _ (max 15)'); idInput.value = p.id; return }
        if (v !== p.id && doc().pages.some(x => x.id === v)) { toast('This page id is already used'); idInput.value = p.id; return }
        // keep goto references working
        for (const pp of doc().pages) for (const w of pp.widgets) if (w.attrs.goto === p.id) w.attrs.goto = v
        p.id = v
        changed(true)
      }
    })
    els.push(field('Id', idInput, 'Used by goto= and "page <id>" commands'))
    els.push(field('Title', bound(p, 'title'), 'Shown in the page indicator'))
    els.push(h('h3', {}, 'Layout'))
    els.push(field('Mode', selectBound(L, 'mode', [['stack', 'stack - full-width rows'], ['grid', 'grid - cells'], ['free', 'free - x/y/w/h']], {
      empty: false,
      rerender: true,
      onchange: v => {
        if (v === 'grid' && !L.size) L.size = '2x4'
        if (v !== 'grid') delete L.size
        if (v === 'free') {
          // keep what the user sees: freeze the current positions
          const cp = S.compiled && S.compiled.layout.pages[S.pageIdx]
          for (const w of p.widgets) {
            const cw = cp && cp.widgets.find(x => x.id === w.id)
            if (cw && w.attrs.x === undefined) Object.assign(w.attrs, { x: String(cw.x), y: String(cw.y), w: String(cw.w), h: String(cw.h) })
          }
        }
      }
    })))
    if (L.mode === 'grid') {
      const [c, r] = (L.size || '2x4').split('x')
      const set = (cc, rr) => { L.size = `${cc}x${rr}`; recompile(); renderCanvas(); renderTop() }
      const ci = h('input', { type: 'number', min: 1, max: 8, value: c, onfocus: pushUndo, oninput: () => set(ci.value, ri.value) })
      const ri = h('input', { type: 'number', min: 1, max: 12, value: r, onfocus: pushUndo, oninput: () => set(ci.value, ri.value) })
      els.push(field('Columns', ci))
      els.push(field('Rows', ri))
    }
    els.push(field('Gap', bound(L, 'gap', { type: 'number', placeholder: L.mode === 'grid' ? '12' : '0' })))
    els.push(field('Padding', bound(L, 'pad', { type: 'number', placeholder: L.mode === 'grid' ? '12' : '0' })))
    els.push(h('div', { class: 'btnrow' },
      h('button', { onclick: () => duplicatePage(S.pageIdx) }, '⧉ Duplicate page'),
      h('button', { class: 'danger', onclick: () => deletePage(S.pageIdx) }, '✕ Delete page')))
    els.push(h('p', { class: 'muted' }, 'Tip: click a widget in the preview to edit it, click the background for the page.'))
    return els
  }

  /* Switch a layout between portrait and landscape. Stack and grid pages
     re-flow by themselves; free-layout pages are scaled to the new size. */
  function setOrientation (l, orient) {
    const d = l.doc
    const before = MDL.compile(d).layout
    pushUndo()
    d.display.orientation = orient
    delete d.display.w
    delete d.display.h
    const W = MDL.SIZES[orient].w
    const H = MDL.SIZES[orient].h
    const sx = W / before.w
    const sy = H / before.h
    for (const p of d.pages) {
      if ((p.layout || {}).mode !== 'free') continue
      for (const w of p.widgets) {
        const A = w.attrs
        const r = v => String(Math.round(+v / 10) * 10)
        if (ROUND.includes(w.type)) {
          // keep dials round: scale by the smaller factor and keep the centre
          const k = Math.min(sx, sy)
          const cx = (+A.x + +A.w / 2) * sx
          const cy = (+A.y + +A.h / 2) * sy
          A.w = r(+A.w * k); A.h = r(+A.h * k)
          A.x = r(Math.max(0, cx - +A.w / 2)); A.y = r(Math.max(0, cy - +A.h / 2))
        } else {
          A.x = r(+A.x * sx); A.w = r(+A.w * sx)
          A.y = r(+A.y * sy); A.h = r(+A.h * sy)
        }
      }
    }
    changed(true)
    toast(`Layout is now ${orient}. Check the pages: free layouts were scaled.`, 3500)
  }

  function orientationField (l) {
    const cur = MDL.orientationOf(l.doc)
    const sel = h('select', { onchange: () => { try { setOrientation(l, sel.value) } catch (e) { toast('Fix the layout errors first: ' + e.message, 5000); sel.value = cur } } },
      h('option', { value: 'portrait', selected: cur === 'portrait' }, '▯ portrait (720×1280)'),
      h('option', { value: 'landscape', selected: cur === 'landscape' }, '▭ landscape (1280×720)'))
    return field('Orientation', sel, 'The display rotates itself to match. Mounting upside down is set per display (Displays tab).')
  }

  function displayInspector () {
    const d = doc()
    const D = d.display
    const els = [h('div', { class: 'insp-title' }, h('span', { class: 'tag' }, 'screen'), h('h2', {}, 'Screen settings'))]
    els.push(orientationField(layout()))
    const sz = MDL.SIZES[MDL.orientationOf(d)]
    els.push(field('Width', bound(D, 'w', { type: 'number', placeholder: String(sz.w) }), 'Leave empty for the standard size'))
    els.push(field('Height', bound(D, 'h', { type: 'number', placeholder: String(sz.h) })))
    els.push(field('Swipe', selectBound(D, 'swipe', ['horizontal', 'vertical', 'off'])))
    els.push(field('Indicator', selectBound(D, 'indicator', ['top', 'bottom', 'off']), 'Page title + number'))
    els.push(field('Tap = next', selectBound(D, 'tapnext', [['on', 'on'], ['off', 'off']]), 'Tapping an empty area goes to the next page'))
    els.push(field('Stale after', bound(D, 'stale', { type: 'number', placeholder: '5' }), 'Seconds before a value shows "--"'))
    for (const t of ['day', 'night']) {
      els.push(h('h3', {}, t === 'day' ? 'Day palette' : 'Night palette'))
      const th = d.themes[t] || (d.themes[t] = {})
      for (const s of MDL.SLOTS) {
        const pick = h('input', {
          type: 'color',
          value: th[s] || MDL.DEFAULT_THEMES[t][s],
          onfocus: () => pushUndo(),
          oninput: () => { th[s] = pick.value; recompile(); renderCanvas(); renderTop() }
        })
        const reset = h('button', { class: 'small', title: 'Default', disabled: !th[s], onclick: () => { pushUndo(); delete th[s]; changed(true) } }, '↺')
        els.push(field(s, h('div', { class: 'colorpick' }, pick, reset)))
      }
    }
    return els
  }

  function layoutInspector () {
    const l = layout()
    const els = [h('div', { class: 'insp-title' }, h('span', { class: 'tag' }, 'layout'), h('h2', {}, l.name))]
    els.push(field('Name', bound(l, 'name', { keepEmpty: true })))
    els.push(orientationField(l))
    const idInput = h('input', {
      value: l.id,
      onfocus: () => pushUndo(),
      onchange: () => {
        const v = idInput.value.trim().toLowerCase()
        if (!/^[a-z0-9_-]{1,24}$/.test(v)) { toast('Layout id: a-z, 0-9, _ and -'); idInput.value = l.id; return }
        if (v !== l.id && S.cfg.layouts.some(x => x.id === v)) { toast('Id already used'); idInput.value = l.id; return }
        for (const d of S.cfg.displays) if (d.layout === l.id) d.layout = v
        l.id = v
        S.layoutId = v
        changed(true)
      }
    })
    els.push(field('Id', idInput))
    const used = usedBy(l.id)
    els.push(h('p', { class: 'muted' }, used.length ? 'Shown on: ' + used.join(', ') : 'Not assigned to a display yet (Displays tab).'))
    els.push(h('p', { class: 'muted' }, `${l.doc.pages.length} pages, ${l.doc.pages.reduce((a, p) => a + p.widgets.length, 0)} widgets`))
    return els
  }

  function renderPalette () {
    const icons = { value: '123', text: 'Aa', button: '▢', bar: '▬', dial: '◔', slider: '⊸', led: '●', position: '⌖', clock: '◷', compass: '✥', wind: '➢', heel: '⌒', horizon: '◒', graph: '⩘', select: '☰', timer: '⏱', battery: '▮', alert: '⚠', autopilot: '⎈', tabs: '▔', switch: '◖◗', dimmer: '☼', stepper: '±', card: '▤', flow: '➝', tank: '◫', boat: '⛵' }
    $('palette').replaceChildren(h('span', { class: 'muted' }, 'Add:'),
      ...MDL.TYPES.map(t => h('button', { class: 'small', title: 'Add a ' + t, onclick: () => addWidget(t) }, icons[t] + ' ' + t)))
  }

  /* --------------------------------------------------------- displays -- */

  // widget types of a layout that a display's firmware is too old to draw
  function tooNew (lay, fw) {
    const num = v => (/^(\d+)\.(\d+)\.(\d+)/.exec(v || '') || []).slice(1).reduce((a, x) => a * 1000 + +x, 0)
    if (!lay || !num(fw)) return ''
    const used = MDL.NEW_TYPES.filter(g => num(fw) < num(g.since))
      .map(g => [g.since, g.types.filter(t => lay.doc.pages.some(p => p.widgets.some(w => w.type === t)))]).filter(g => g[1].length)
    return used.length ? `⚠ firmware ${fw} does not show: ` + used.map(([v, t]) => `${t.join(', ')} (needs ${v})`).join('; ') : ''
  }

  function renderDisplays () {
    const box = $('displays')
    if (!S.server) return
    const status = Object.fromEntries(S.server.displays.map(d => [d.id, d]))
    const rows = []
    const configured = S.cfg.displays
    const detected = S.server.displays.filter(d => !configured.some(c => c.id === d.id))
    const layoutOpts = sel => S.cfg.layouts.map(l => h('option', { value: l.id, selected: l.id === sel },
      (MDL.orientationOf(l.doc) === 'landscape' ? '▭ ' : '▯ ') + l.name))
    const fitNote = st => st.fit === 'smaller' ? '⚠ layout smaller than the panel: centred'
      : st.fit === 'larger' ? '⚠ layout larger than the panel: clipped' : ''

    for (const d of configured) {
      const st = status[d.id] || {}
      const nameIn = h('input', { value: d.name || '', onfocus: pushUndo, oninput: () => { d.name = nameIn.value; renderTop() } })
      const laySel = h('select', { onfocus: pushUndo, onchange: () => { d.layout = laySel.value; changed(false) } }, layoutOpts(d.layout))
      const mount = h('select', { title: 'How the screen is mounted', onfocus: pushUndo, onchange: () => { d.flip = mount.value === 'flip'; changed(false) } },
        h('option', { value: 'normal', selected: !d.flip }, 'normal'),
        h('option', { value: 'flip', selected: !!d.flip }, 'upside down'))
      const lay = S.cfg.layouts.find(l => l.id === d.layout)
      const orient = lay ? MDL.orientationOf(lay.doc) : ''
      const cycle = h('input', { type: 'number', min: 0, style: { width: '70px' }, value: d.autoCycleSeconds || 0, onfocus: pushUndo, oninput: () => { d.autoCycleSeconds = Math.max(0, +cycle.value || 0); renderTop() } })
      rows.push(h('tr', {},
        h('td', {}, h('span', { class: 'dot' + (st.online ? ' on' : ''), title: st.lastSeen ? 'Last seen ' + new Date(st.lastSeen).toLocaleString() : 'Never seen' })),
        h('td', {}, h('b', {}, d.id)),
        h('td', {}, nameIn),
        h('td', {}, laySel, h('div', { class: 'muted', style: { fontSize: '12px', marginTop: '3px' } }, [orient, fitNote(st), tooNew(lay, st.fw)].filter(Boolean).join(' · '))),
        h('td', {}, mount),
        h('td', {}, pageControl(d.id, st)),
        h('td', {}, cycle),
        h('td', { class: 'muted', title: st.board || '' }, st.fw ? `fw ${st.fw}${st.touch ? ' · touch' : ''}` : '—',
          st.board ? h('div', { style: { fontSize: '12px' } }, st.board.replace(/-/g, ' ')) : null,
          st.net ? h('div', { style: { fontSize: '12px' } }, st.net === 'wifi' ? `Wi-Fi${st.rssi ? ' ' + st.rssi + ' dBm' : ''}` : st.net === 'ethernet' ? 'Ethernet' : 'no network') : null),
        h('td', {}, renameButton(d.id, st), h('button', { class: 'small danger', onclick: () => { pushUndo(); S.cfg.displays.splice(S.cfg.displays.indexOf(d), 1); changed(false) } }, 'Remove'))))
    }
    for (const st of detected) {
      rows.push(h('tr', { class: 'detected' },
        h('td', {}, h('span', { class: 'dot' + (st.online ? ' on' : '') })),
        h('td', {}, h('b', {}, st.id)),
        h('td', { colspan: 3, class: 'muted' }, `New display - showing "${st.layout}" until you add it`),
        h('td', {}, pageControl(st.id, st)),
        h('td', {}),
        h('td', { class: 'muted' }, st.fw ? `fw ${st.fw}` : ''),
        h('td', {}, renameButton(st.id, st), h('button', { class: 'small primary', onclick: () => { pushUndo(); S.cfg.displays.push({ id: st.id, name: st.id, layout: st.layout, flip: false, autoCycleSeconds: 0 }); changed(false) } }, 'Add'))))
    }

    const newId = h('input', { placeholder: 'display id, e.g. helm', style: { width: '200px' } })
    const nightSel = h('select', { onfocus: pushUndo, onchange: () => { S.cfg.nightMode = nightSel.value; changed(false) } },
      ['auto', 'day', 'night'].map(v => h('option', { value: v, selected: S.cfg.nightMode === v }, v)))

    box.replaceChildren(
      h('div', { class: 'row' }, h('h2', {}, 'Displays'), h('span', { class: 'spacer' }), h('button', { onclick: refreshStatus }, '⟳ Refresh')),
      h('p', { class: 'muted' }, 'Every display has its own id: set in the firmware (menuconfig → Mast display → Display id), on the display (Settings → Display id), or here with Rename while it is online. A display turns itself portrait or landscape to match its layout (▯ / ▭); choose "upside down" if the screen is mounted the other way round. New displays appear here automatically when they connect. Changes to names, layouts and auto-cycle are applied when you press Save; page, night and commands act immediately.'),
      h('table', { class: 'grid' },
        h('thead', {}, h('tr', {}, ['', 'Id', 'Name', 'Layout', 'Mounted', 'Page (live)', 'Auto-cycle s', 'Firmware', ''].map(t => h('th', {}, t)))),
        h('tbody', {}, rows.length ? rows : [h('tr', {}, h('td', { colspan: 9, class: 'muted' }, 'No displays yet.'))])),
      h('div', { class: 'row', style: { marginTop: '12px' } }, newId, h('button', {
        onclick: () => {
          const id = newId.value.trim().toLowerCase()
          if (!/^[a-z0-9_]{1,15}$/.test(id)) return toast('Display id: a-z, 0-9 and _ (max 15)')
          if (S.cfg.displays.some(d => d.id === id)) return toast('Already configured')
          pushUndo()
          S.cfg.displays.push({ id, name: id, layout: S.cfg.layouts[0].id, flip: false, autoCycleSeconds: 0 })
          changed(false)
        }
      }, '+ Add display')),
      h('div', { class: 'card' },
        h('h3', { style: { marginTop: 0 } }, 'Night palette (all displays)'),
        h('div', { class: 'row' }, 'Mode', nightSel,
          h('span', { class: 'muted' }, 'Now: ' + (S.server.night ? 'night' : 'day')),
          h('button', { class: 'small', onclick: () => remote(configured[0] ? configured[0].id : null, 'night', !S.server.night) }, 'Switch now'))),
      splashCard(),
      h('div', { class: 'card' },
        h('h3', { style: { marginTop: 0 } }, 'Send a command'),
        h('p', { class: 'muted' }, 'Nextion-style: bsp.text="hi"; dpt.visible=0; soc.value=0.5; page wind; night on'),
        ...configured.map(d => {
          const inp = h('input', { placeholder: 'command…' })
          const send = () => remote(d.id, 'command', inp.value).then(() => { inp.value = '' })
          inp.onkeydown = e => { if (e.key === 'Enter') send() }
          return h('div', { class: 'row cmd', style: { marginTop: '6px' } }, h('span', { style: { width: '120px' } }, d.name || d.id), inp, h('button', { class: 'small', onclick: send }, 'Send'))
        }))
    )
  }

  /* ----------------------------------------------------------- splash -- */

  // The image every display shows at start, until its first Signal K value or
  // the timeout. Uploading or removing it acts at once (the displays download it
  // and keep it for their next start); the timeout and background need Save.
  function splashCard () {
    const sp = S.cfg.splash
    const info = S.server.splash || { custom: false }
    // preview on a 1280x720 panel at 1/4 scale: the image keeps its pixel size, shrunk only if larger
    const PW = 320; const PH = 180; const k = PW / 1280
    const iw = info.custom ? info.w : 512; const ih = info.custom ? info.h : 512
    const fit = Math.min(1, 1280 / iw, 720 / ih)
    const img = h('img', { id: 'splash-preview-img', alt: 'splash image', src: API + '/splash/image?h=' + (info.hash || 'logo'), style: { width: Math.round(iw * fit * k) + 'px', height: Math.round(ih * fit * k) + 'px', imageRendering: 'auto' } })
    const preview = h('div', { id: 'splash-preview', class: 'splash-preview', style: { width: PW + 'px', height: PH + 'px', background: sp.bg } }, img)
    const file = h('input', { type: 'file', id: 'splash-file', accept: 'image/png,image/bmp,image/gif,image/*', style: { display: 'none' }, onchange: () => { if (file.files[0]) uploadSplash(file.files[0]) } })
    const ms = h('input', { type: 'number', id: 'splash-ms', min: 0, max: MDL.SPLASH.maxMs, step: 500, style: { width: '90px' }, value: sp.timeoutMs, onfocus: pushUndo, oninput: () => { const v = Math.round(+ms.value); sp.timeoutMs = Number.isFinite(v) ? Math.min(MDL.SPLASH.maxMs, Math.max(0, v)) : MDL.SPLASH.defaultMs; renderTop() } })
    const bg = h('input', { type: 'color', id: 'splash-bg', value: sp.bg, onfocus: pushUndo, oninput: () => { sp.bg = bg.value; preview.style.background = bg.value; renderTop() } })
    const what = info.custom
      ? `${info.name || 'image'} · ${info.fmt.toUpperCase()} ${info.w}×${info.h} · ${Math.round(info.size / 1024)} KB`
      : 'Built-in DisplaySK logo (PNG 512×512)'
    return h('div', { class: 'card', id: 'splash-card' },
      h('h3', { style: { marginTop: 0 } }, 'Splash screen (all displays)'),
      h('p', { class: 'muted' }, 'Shown when a display starts, centred on the background colour, until its first Signal K value arrives or the timeout ends; a tap or a key skips it. PNG, BMP (16/24/32-bit, uncompressed) or GIF (animated too), up to 1920×1920 pixels and 1 MB; other images (JPEG, WebP, SVG…) are converted to PNG here. Images larger than the screen are shrunk to fit. A new image goes to the displays at once and is used from their next start; the timeout and background are applied when you press Save.'),
      h('div', { class: 'row', style: { alignItems: 'flex-start', gap: '16px' } },
        preview,
        h('div', {},
          h('div', { id: 'splash-what', style: { marginBottom: '8px' } }, what),
          h('div', { class: 'row' },
            file,
            h('button', { class: 'small primary', id: 'splash-choose', onclick: () => file.click() }, 'Choose image…'),
            h('button', { class: 'small', id: 'splash-default', disabled: !info.custom, onclick: resetSplash }, 'Use the DisplaySK logo')),
          h('div', { class: 'row', style: { marginTop: '8px' } }, 'Timeout', ms, 'ms', h('span', { class: 'muted' }, '(0 = no splash screen)')),
          h('div', { class: 'row', style: { marginTop: '8px' } }, 'Background', bg))))
  }

  // a file the displays cannot decode becomes a PNG (canvas), fitted within 1920x1920
  async function splashBytes (f) {
    let bytes = new Uint8Array(await f.arrayBuffer())
    let name = f.name
    let s = MDL.splashSniff(bytes)
    if (s.error || bytes.length > MDL.SPLASH.maxSize) {
      const url = URL.createObjectURL(f)
      try {
        const im = await new Promise((resolve, reject) => { const i = new Image(); i.onload = () => resolve(i); i.onerror = () => reject(new Error(s.error || 'cannot read the image')); i.src = url })
        const M = MDL.SPLASH.maxPx
        const k = Math.min(1, M / im.naturalWidth, M / im.naturalHeight)
        const c = document.createElement('canvas')
        c.width = Math.max(1, Math.round(im.naturalWidth * k))
        c.height = Math.max(1, Math.round(im.naturalHeight * k))
        c.getContext('2d').drawImage(im, 0, 0, c.width, c.height)
        const blob = await new Promise(resolve => c.toBlob(resolve, 'image/png'))
        bytes = new Uint8Array(await blob.arrayBuffer())
        name = name.replace(/\.[^.]*$/, '') + '.png'
        s = MDL.splashSniff(bytes)
        if (s.error) throw new Error(s.error)
        toast(`Converted to PNG ${c.width}×${c.height}`, 3000)
      } finally { URL.revokeObjectURL(url) }
    }
    if (bytes.length > MDL.SPLASH.maxSize) throw new Error(`the image is ${Math.round(bytes.length / 1024)} KB: at most ${Math.floor(MDL.SPLASH.maxSize / 1024)} KB`)
    return { bytes, name }
  }

  async function uploadSplash (f) {
    try {
      const { bytes, name } = await splashBytes(f)
      const r = await fetch(API + '/splash', { method: 'PUT', credentials: 'same-origin', headers: { 'Content-Type': 'application/octet-stream', 'X-File-Name': encodeURIComponent(name).slice(0, 80) }, body: bytes })
      if (r.status === 401 || r.status === 403) { $('login').classList.remove('hidden'); return }
      const j = await r.json().catch(() => null)
      if (!r.ok || !j || !j.ok) throw new Error((j && j.error) || r.statusText)
      S.server.splash = j.splash
      toast('Splash image sent to the displays')
      renderDisplays()
    } catch (e) { toast('Splash image not used: ' + e.message, 6000) }
  }

  async function resetSplash () {
    try {
      const j = await api('DELETE', '/splash')
      S.server.splash = j.splash
      toast('Back to the DisplaySK logo')
      renderDisplays()
    } catch (e) { toast(e.message, 5000) }
  }

  // tell an online display to take another id; the server moves its settings and scene pages
  function renameButton (id, st) {
    if (!st || !st.online) return null
    if (!st.rename) return h('button', { class: 'small', disabled: true, title: 'This firmware cannot be renamed from here: set the id on its Settings screen' }, 'Rename')
    return h('button', {
      class: 'small',
      title: 'Give this display another id',
      onclick: async () => {
        if (dirty()) return toast('Save or undo your changes first')
        const v = window.prompt(`New id for display "${id}" (a-z, 0-9 and _, max 15).\nIt reconnects under the new id and keeps its layout, mounting and scene pages.`, id)
        if (v === null) return
        const to = v.trim().toLowerCase()
        if (to === id) return
        if (!/^[a-z0-9_]{1,15}$/.test(to)) return toast('Display id: a-z, 0-9 and _ (max 15)')
        try {
          await api('POST', `/displays/${encodeURIComponent(id)}/rename`, { value: to })
          toast(`Renamed ${id} → ${to}`)
          await load()
          setTimeout(refreshStatus, 1500)
        } catch (e) { toast(e.message, 5000) }
      }
    }, 'Rename')
  }

  function pageControl (id, st) {
    if (!st || !st.pages) return h('span', { class: 'muted' }, '—')
    const sel = h('select', { onchange: () => remote(id, 'page', +sel.value) },
      st.pages.map((p, i) => h('option', { value: i, selected: i === st.page }, `${i + 1}. ${p.title}`)))
    return h('div', { class: 'row' },
      h('button', { class: 'small', title: 'Previous page', onclick: () => remote(id, 'page', 'prev') }, '◀'),
      sel,
      h('button', { class: 'small', title: 'Next page', onclick: () => remote(id, 'page', 'next') }, '▶'))
  }

  async function remote (id, what, value) {
    if (!id) return toast('Add a display first')
    try {
      await api('POST', `/displays/${encodeURIComponent(id)}/${what}`, { value })
      toast(what === 'command' ? 'Command sent' : 'Done', 1200)
      setTimeout(refreshStatus, 300)
    } catch (e) { toast(e.message, 5000) }
  }

  /* ----------------------------------------------------------- source -- */

  function renderSource () {
    const l = layout()
    $('source-title').textContent = `MDL source - ${l.name}`
    if (document.activeElement !== $('source')) $('source').value = MDL.print(l.doc)
    $('source-error').classList.add('hidden')
  }

  function applySource () {
    const txt = $('source').value
    let d
    try {
      d = MDL.parse(txt)
      MDL.compile(d)
    } catch (e) {
      $('source-error').textContent = e.message
      $('source-error').classList.remove('hidden')
      return
    }
    pushUndo()
    stripLines(d)
    layout().doc = d
    S.pageIdx = 0
    S.sel = null
    $('source-error').classList.add('hidden')
    toast('Applied to the layout - press Save to publish')
    changed(true)
  }

  /* ------------------------------------------------------------ wiring -- */

  function init () {
    for (const b of $('tabs').querySelectorAll('button')) b.onclick = () => setView(b.dataset.view)
    $('save').onclick = save
    $('undo').onclick = undo
    $('redo').onclick = redo
    $('preview-night').onchange = e => { S.night = e.target.checked; renderCanvas(); if (S.sel && S.sel.kind === 'display') renderInspector() }
    $('live').onchange = e => { S.live = e.target.checked; connectLive(); renderCanvas() }
    $('source-apply').onclick = applySource
    $('source-example').onclick = async () => {
      const r = await fetch(API + '/example', { credentials: 'same-origin' })
      $('source').value = await r.text()
    }
    $('login-retry').onclick = () => open()
    window.addEventListener('resize', () => { if (S.view === 'layouts') renderCanvas() })
    window.addEventListener('beforeunload', e => { if (S.cfg && dirty()) { e.preventDefault(); e.returnValue = '' } })
    document.addEventListener('keydown', e => {
      const typing = /INPUT|TEXTAREA|SELECT/.test(document.activeElement.tagName)
      const mod = e.ctrlKey || e.metaKey
      if (mod && e.key.toLowerCase() === 's') { e.preventDefault(); if (dirty()) save() }
      if (typing) return
      if (mod && e.key.toLowerCase() === 'z') { e.preventDefault(); e.shiftKey ? redo() : undo() }
      if (mod && e.key.toLowerCase() === 'y') { e.preventDefault(); redo() }
      if (mod && e.key.toLowerCase() === 'd') { e.preventDefault(); duplicateWidget() }
      if ((e.key === 'Delete' || e.key === 'Backspace') && selWidget()) { e.preventDefault(); deleteWidget() }
      if (e.key === 'Escape') { S.sel = { kind: 'page' }; changed(true) }
      if (S.view === 'layouts' && selWidget() && (page().layout || {}).mode === 'free' && e.key.startsWith('Arrow')) {
        e.preventDefault()
        const w = selWidget()
        const step = e.shiftKey ? 10 : 1
        pushUndo()
        if (e.key === 'ArrowLeft') w.attrs.x = String(Math.max(0, (+w.attrs.x || 0) - step))
        if (e.key === 'ArrowRight') w.attrs.x = String((+w.attrs.x || 0) + step)
        if (e.key === 'ArrowUp') w.attrs.y = String(Math.max(0, (+w.attrs.y || 0) - step))
        if (e.key === 'ArrowDown') w.attrs.y = String((+w.attrs.y || 0) + step)
        recompile(); renderCanvas(); renderInspectorPosition(); renderTop()
      }
    })
    renderPalette()
    open()
    setInterval(refreshStatus, 10000)
  }

  init()
  window.__editor = S   // for debugging and tests
})()
