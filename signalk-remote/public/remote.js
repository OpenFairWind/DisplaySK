/*
 * DisplaySK Remote - Signal K web app for the displaysk-editor plugin.
 *
 * Only standard Signal K is used, so any user with write access can use it
 * (no admin rights needed):
 *   subscribe  displays.list, displays.scenes, displays.activeScene
 *   PUT        displays.<id>.page    page id
 *              displays.scene        scene id
 *              displays.scenes       full scene list (edit mode)
 *              displays.<id>.night   true/false
 */
(function () {
  'use strict'

  const $ = id => document.getElementById(id)
  const h = (tag, props, ...children) => {
    const el = document.createElement(tag)
    for (const [k, v] of Object.entries(props || {})) {
      if (v === undefined || v === null || v === false) continue
      if (k === 'class') el.className = v
      else if (k.startsWith('on')) el.addEventListener(k.slice(2), v)
      else if (k === 'value') el.value = v
      else el.setAttribute(k, v === true ? '' : v)
    }
    for (const c of children.flat()) if (c !== null && c !== undefined && c !== false) el.append(c.nodeType ? c : document.createTextNode(String(c)))
    return el
  }

  const SUGGESTED = [
    ['Anchoring', '⚓'], ['Navigation', '🧭'], ['Sailing', '⛵'], ['Starting', '🏁'], ['Windward', '⬆️'],
    ['Running', '⬇️'], ['Motoring', '⚙️'], ['Night watch', '🌙'], ['Harbour', '⚓'], ['Racing', '🏆']
  ]
  const ICONS = ['⚓', '🧭', '⛵', '🏁', '⬆️', '⬇️', '↗️', '⚙️', '🌙', '🏠', '🏆', '🎣', '🌊', '💨', '🔋', '🚨']

  const S = {
    list: [],          // displays.list
    scenes: [],        // displays.scenes
    active: null,      // displays.activeScene
    connected: false,
    edit: false,
    pending: {},       // displayId -> page id requested
    busyScene: null,
    gotData: false
  }

  /* ------------------------------------------------------- Signal K -- */

  let ws = null
  function connect () {
    ws = new WebSocket((location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/signalk/v1/stream?subscribe=none')
    ws.onopen = () => {
      S.connected = true
      ws.send(JSON.stringify({
        context: 'vessels.self',
        subscribe: ['displays.list', 'displays.scenes', 'displays.activeScene'].map(path => ({ path, policy: 'instant' }))
      }))
      render()
      setTimeout(() => { if (!S.gotData) loadRest() }, 2500)
    }
    ws.onmessage = ev => {
      let m
      try { m = JSON.parse(ev.data) } catch (e) { return }
      for (const u of m.updates || []) for (const v of u.values || []) take(v.path, v.value)
    }
    ws.onclose = () => { S.connected = false; render(); setTimeout(connect, 3000) }
  }

  function take (path, value) {
    if (path === 'displays.list' && Array.isArray(value)) {
      S.list = value
      S.gotData = true
      for (const d of value) if (S.pending[d.id] === d.pageId) delete S.pending[d.id]
    } else if (path === 'displays.scenes' && Array.isArray(value)) {
      S.scenes = value
    } else if (path === 'displays.activeScene') {
      S.active = value
    } else return
    render()
  }

  // first load without waiting for a delta (also tells us if the plugin is missing)
  async function loadRest () {
    try {
      const r = await fetch('/signalk/v1/api/vessels/self/displays', { credentials: 'same-origin' })
      if (r.status === 401 || r.status === 403) return notice('login')
      if (!r.ok) return notice('plugin')
      const t = await r.json()
      if (t.list && t.list.value) take('displays.list', t.list.value)
      if (t.scenes && t.scenes.value) take('displays.scenes', t.scenes.value)
      if (t.activeScene && t.activeScene.value) take('displays.activeScene', t.activeScene.value)
      if (!S.gotData) notice('plugin')
    } catch (e) { notice('plugin') }
  }

  async function put (path, value) {
    const r = await fetch('/signalk/v1/api/vessels/self/' + path.split('.').join('/'), {
      method: 'PUT',
      credentials: 'same-origin',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ value })
    })
    let j = null
    try { j = await r.json() } catch (e) { /* empty */ }
    if (r.status === 401 || r.status === 403) { notice('login'); throw new Error('not allowed - log in with a user that can write') }
    const code = (j && j.statusCode) || r.status
    if (code >= 300) throw new Error((j && j.message) || r.statusText || 'failed')
    return j
  }

  function notice (kind) {
    const n = $('notice')
    n.replaceChildren(kind === 'login'
      ? h('span', {}, 'Signal K needs you to log in with a user that has write access. ', h('a', { href: '/admin/#/login' }, 'Log in'))
      : h('span', {}, 'No displays found: is the "DisplaySK Editor" plugin installed and enabled?'))
    n.classList.remove('hidden')
  }

  let toastTimer = null
  function toast (msg, ms = 2500) {
    const t = $('toast')
    t.textContent = msg
    t.classList.remove('hidden')
    clearTimeout(toastTimer)
    toastTimer = setTimeout(() => t.classList.add('hidden'), ms)
  }

  /* --------------------------------------------------------- actions -- */

  async function setPage (d, pageId) {
    S.pending[d.id] = pageId
    render()
    try {
      await put(`displays.${d.id}.page`, pageId)
    } catch (e) {
      delete S.pending[d.id]
      render()
      toast(`${d.name}: ${e.message}`, 4000)
    }
  }

  function step (d, delta) {
    const n = d.pages.length
    const i = d.pages.findIndex(p => p.id === (S.pending[d.id] || d.pageId))
    setPage(d, d.pages[((i + delta) % n + n) % n].id)
  }

  async function applyScene (sc) {
    S.busyScene = sc.id
    render()
    try {
      await put('displays.scene', sc.id)
      toast(`${sc.icon || ''} ${sc.name}`.trim(), 1500)
    } catch (e) {
      toast(e.message, 5000)
    }
    S.busyScene = null
    render()
  }

  async function saveScenes (list, msg) {
    try {
      await put('displays.scenes', list)
      S.scenes = list
      render()
      if (msg) toast(msg)
      return true
    } catch (e) {
      toast('Not saved: ' + e.message, 5000)
      return false
    }
  }

  /* --------------------------------------------------- scene matching -- */

  // a scene is "on" when every display it names shows its page right now
  function sceneState (sc) {
    const entries = Object.entries(sc.pages || {})
    if (!entries.length) return 'empty'
    let match = 0
    let known = 0
    for (const [id, pageId] of entries) {
      const d = S.list.find(x => x.id === id)
      if (!d) continue
      known++
      if (d.pageId === pageId) match++
    }
    if (known && match === known) return 'on'
    if (match) return 'partial'
    return 'off'
  }

  function pageTitle (d, pageId) {
    const p = d && d.pages.find(x => x.id === pageId)
    return p ? p.title : null
  }

  /* ---------------------------------------------------------- render -- */

  function render () {
    $('conn').classList.toggle('on', S.connected)
    $('edit-btn').textContent = S.edit ? 'Done' : 'Edit scenes'
    const night = S.list.some(d => d.night)
    document.body.classList.toggle('night', night)
    $('night-btn').textContent = night ? '☀️' : '🌙'
    $('night-btn').title = night ? 'Day palette on all displays' : 'Night palette on all displays'
    renderScenes()
    renderDisplays()
  }

  function renderScenes () {
    const box = $('scenes')
    const tiles = S.scenes.map((sc, i) => {
      const st = sceneState(sc)
      const n = Object.keys(sc.pages || {}).length
      const tile = h('button', {
        class: 'scene' + (st === 'on' ? ' active' : st === 'partial' ? ' partial' : '') + (S.busyScene === sc.id ? ' busy' : ''),
        title: Object.entries(sc.pages || {}).map(([id, p]) => {
          const d = S.list.find(x => x.id === id)
          return `${d ? d.name : id} → ${pageTitle(d, p) || p}`
        }).join('\n'),
        onclick: () => S.edit ? openEditor(i) : applyScene(sc)
      },
      h('span', { class: 'icon' }, sc.icon || '▶'),
      h('span', {}, sc.name),
      h('span', { class: 'sub' }, st === 'on' ? 'active' : `${n} display${n === 1 ? '' : 's'}`))
      if (S.edit) {
        tile.append(h('span', { class: 'tools' },
          h('button', { title: 'Move left', disabled: i === 0, onclick: e => { e.stopPropagation(); moveScene(i, -1) } }, '◀'),
          h('button', { title: 'Move right', disabled: i === S.scenes.length - 1, onclick: e => { e.stopPropagation(); moveScene(i, 1) } }, '▶')))
      }
      return tile
    })
    if (S.edit || !S.scenes.length) {
      tiles.push(h('button', { class: 'scene add', onclick: () => openEditor(-1) },
        h('span', { class: 'icon' }, '＋'), h('span', {}, S.scenes.length ? 'New scene' : 'Create your first scene'),
        h('span', { class: 'sub' }, 'from the pages shown now')))
    }
    box.replaceChildren(...tiles)
    const a = S.active
    const aName = a ? ((S.scenes.find(x => x.id === a.id) || a).name) : ''
    $('active-scene').textContent = a ? `last: ${aName} · ${new Date(a.time).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' })}` +
      (a.skipped && a.skipped.length ? ` (${a.skipped.length} skipped)` : '') : ''
  }

  function renderDisplays () {
    const box = $('displays')
    const online = S.list.filter(d => d.online).length
    $('display-count').textContent = S.list.length ? `${online}/${S.list.length} online` : ''
    if (!S.list.length) {
      box.replaceChildren(h('p', { class: 'muted' }, S.connected ? 'Waiting for displays…' : 'Connecting to Signal K…'))
      return
    }
    box.replaceChildren(...S.list.map(d => {
      const want = S.pending[d.id]
      const shown = want || d.pageId
      return h('div', { class: 'disp' + (d.online ? '' : ' offline') },
        h('div', { class: 'disp-head' },
          h('span', { class: 'dot' + (d.online ? ' on' : ''), title: d.online ? 'online' : 'offline' }),
          h('h3', {}, d.name),
          d.net === 'wifi' ? h('span', { class: 'orient', title: 'Wi-Fi signal' }, `Wi-Fi ${d.rssi ? d.rssi + ' dBm' : ''}`.trim()) : null,
          h('span', { class: 'orient', title: d.orientation }, d.orientation === 'landscape' ? '▭ landscape' : '▯ portrait'),
          d.online ? null : h('span', { class: 'muted' }, 'offline')),
        h('div', { class: 'current' },
          h('button', { title: 'Previous page', onclick: () => step(d, -1) }, '◀'),
          h('div', { class: 'title' }, pageTitle(d, shown) || shown),
          h('button', { title: 'Next page', onclick: () => step(d, 1) }, '▶')),
        h('div', { class: 'pages' }, d.pages.map(p => h('button', {
          class: (p.id === d.pageId && !want ? 'cur' : '') + (p.id === want ? ' pending' : ''),
          onclick: () => setPage(d, p.id)
        }, p.title))))
    }))
  }

  /* ---------------------------------------------------- scene editor -- */

  function sceneIdFor (name, taken) {
    let base = String(name).toLowerCase().normalize('NFD').replace(/[\u0300-\u036f]/g, '').replace(/[^a-z0-9]+/g, '_').replace(/^_+|_+$/g, '').slice(0, 20) || 'scene'
    if (!taken.has(base)) return base
    for (let i = 2; ; i++) if (!taken.has(base + '_' + i)) return base + '_' + i
  }

  function openEditor (index) {
    const isNew = index < 0
    const orig = isNew ? null : S.scenes[index]
    // new scenes start from what the displays show now
    const draft = isNew
      ? { name: '', icon: '', pages: Object.fromEntries(S.list.map(d => [d.id, d.pageId])) }
      : JSON.parse(JSON.stringify(orig))

    const body = $('sheet-body')
    const name = h('input', { value: draft.name, placeholder: 'e.g. Anchoring', maxlength: 40 })
    const iconChips = h('div', { class: 'chips' })
    const drawIcons = () => iconChips.replaceChildren(...ICONS.map(ic => h('button', {
      class: draft.icon === ic ? 'sel' : '', onclick: () => { draft.icon = draft.icon === ic ? '' : ic; drawIcons() }
    }, ic)))
    drawIcons()
    const used = new Set(S.scenes.filter((x, i) => i !== index).map(x => x.name.toLowerCase()))
    const suggestions = h('div', { class: 'chips' }, SUGGESTED.filter(([n]) => !used.has(n.toLowerCase())).map(([n, ic]) =>
      h('button', { onclick: () => { name.value = n; if (!draft.icon) { draft.icon = ic; drawIcons() } } }, `${ic} ${n}`)))

    // one row per display: page or "don't change"; displays named by the scene but not present are kept
    const ids = [...new Set([...S.list.map(d => d.id), ...Object.keys(draft.pages)])]
    const rows = ids.map(id => {
      const d = S.list.find(x => x.id === id)
      const sel = h('select', {
        onchange: () => { if (sel.value) draft.pages[id] = sel.value; else delete draft.pages[id] }
      }, h('option', { value: '' }, '— don\'t change —'),
      (d ? d.pages : []).map(p => h('option', { value: p.id, selected: draft.pages[id] === p.id }, p.title)),
      d && draft.pages[id] && !d.pages.some(p => p.id === draft.pages[id])
        ? h('option', { value: draft.pages[id], selected: true }, `⚠ ${draft.pages[id]} (missing)`) : null,
      !d && draft.pages[id] ? h('option', { value: draft.pages[id], selected: true }, draft.pages[id]) : null)
      return h('div', { class: 'assign' },
        h('div', { class: 'name' }, h('span', { class: 'dot' + (d && d.online ? ' on' : '') }), d ? d.name : id,
          d ? null : h('span', { class: 'warn' }, ' (not connected)')),
        sel)
    })

    const save = async () => {
      const n = name.value.trim()
      if (!n) { toast('Give the scene a name'); name.focus(); return }
      if (!Object.keys(draft.pages).length) { toast('Choose a page for at least one display'); return }
      const list = S.scenes.slice()
      const taken = new Set(list.filter((x, i) => i !== index).map(x => x.id))
      const sc = { id: isNew ? sceneIdFor(n, taken) : orig.id, name: n, icon: draft.icon, pages: draft.pages }
      if (isNew) list.push(sc); else list[index] = sc
      if (await saveScenes(list, `Scene "${n}" saved`)) close()
    }
    const del = async () => {
      if (!confirm(`Delete the scene "${orig.name}"?`)) return
      const list = S.scenes.slice()
      list.splice(index, 1)
      if (await saveScenes(list, 'Scene deleted')) close()
    }
    const close = () => $('sheet').classList.add('hidden')

    body.replaceChildren(
      h('h3', {}, isNew ? 'New scene' : `Edit "${orig.name}"`),
      h('div', { class: 'field' }, h('label', {}, 'Name'), name, suggestions),
      h('div', { class: 'field' }, h('label', {}, 'Icon'), iconChips),
      h('div', { class: 'field' }, h('label', {}, 'Page on each display'), ...rows),
      h('div', { class: 'sheet-actions' },
        isNew ? null : h('button', { class: 'danger', onclick: del }, 'Delete'),
        h('button', { onclick: () => { for (const d of S.list) draft.pages[d.id] = d.pageId; openEditorWith(draft) } }, 'Use pages shown now'),
        h('span', { class: 'spacer' }),
        h('button', { onclick: close }, 'Cancel'),
        h('button', { class: 'primary', onclick: save }, 'Save')))
    $('sheet').classList.remove('hidden')
    if (isNew) name.focus()

    // refresh the selects after "use pages shown now"
    function openEditorWith (dr) {
      for (const row of body.querySelectorAll('.assign')) {
        const sel = row.querySelector('select')
        const id = ids[[...body.querySelectorAll('.assign')].indexOf(row)]
        sel.value = dr.pages[id] || ''
      }
    }
  }

  async function moveScene (i, d) {
    const list = S.scenes.slice()
    const [sc] = list.splice(i, 1)
    list.splice(i + d, 0, sc)
    await saveScenes(list)
  }

  /* ----------------------------------------------------------- start -- */

  $('edit-btn').onclick = () => { S.edit = !S.edit; render() }
  $('night-btn').onclick = async () => {
    const d = S.list[0]
    if (!d) return
    try { await put(`displays.${d.id}.night`, !S.list.some(x => x.night)) } catch (e) { toast(e.message, 4000) }
  }
  $('sheet').onclick = e => { if (e.target === $('sheet')) $('sheet').classList.add('hidden') }
  document.addEventListener('keydown', e => { if (e.key === 'Escape') $('sheet').classList.add('hidden') })
  render()
  connect()
  window.__remote = S   // for tests
})()
