/*
 * "Import a drawing": a picture of a boat's side or top view, from a file, the clipboard or
 * another window, traced into the shapes of a plan. Browser only; needs mdl.js, trace.js.
 * The picture is read here and never sent anywhere.
 *
 *   PlanImport.open({ box, h, toast, picture, room, done, closed })
 *     box: an empty overlay element; picture: what a former call gave to done, to go on with it;
 *     room: { shapes, points } left on the display;
 *     done({ view, plan, behind, picture }): the drawing (Trace.plan), and the picture that
 *     belongs behind it: { url, x, y, w, h } in units of the drawing, or null; closed(): no drawing
 */
/* global MDL, Trace */
(function () {
  'use strict'

  const SITES = [
    ['Drawing Database', 'https://drawingdatabase.com/category/watercraft/yacht/'],
    ['The-Blueprints', 'https://www.the-blueprints.com/blueprints/ships/yachts/'],
    ['SailboatData', 'https://sailboatdata.com/']]
  const NS = 'http://www.w3.org/2000/svg'
  const WORK = 1400                                     // pixels of the longer side while tracing
  const COLORS = { outline: '#0a84ff', area: '#30d158', solid: '#ffb020', line: '#ff5ac8' }

  const load = url => new Promise((resolve, reject) => {
    const i = new Image()
    i.onload = () => resolve(i)
    i.onerror = () => reject(new Error('This is not a picture the browser can read. Use PNG, JPEG, GIF, WebP or SVG; for a PDF, take a screenshot of the page'))
    i.src = url
  })

  // a picture file -> a canvas, on white, not larger than needed
  async function read (blob) {
    const url = URL.createObjectURL(blob)
    try {
      const i = await load(url)
      let w = i.naturalWidth; let h = i.naturalHeight
      if (!w || !h) { w = 1600; h = 1200 }              // an SVG without a size
      let k = Math.min(1, 4000 / Math.max(w, h))
      if (/svg/.test(blob.type)) k = 2400 / Math.max(w, h)
      const c = document.createElement('canvas')
      c.width = Math.max(1, Math.round(w * k))
      c.height = Math.max(1, Math.round(h * k))
      const g = c.getContext('2d')
      g.fillStyle = '#fff'
      g.fillRect(0, 0, c.width, c.height)
      g.drawImage(i, 0, 0, c.width, c.height)
      return c
    } finally { URL.revokeObjectURL(url) }
  }

  // a part of a canvas at another size
  function part (c, b, k) {
    const o = document.createElement('canvas')
    o.width = Math.max(1, Math.round(b.w * k))
    o.height = Math.max(1, Math.round(b.h * k))
    const g = o.getContext('2d', { willReadFrequently: true })
    g.imageSmoothingQuality = 'high'
    g.drawImage(c, b.x, b.y, b.w, b.h, 0, 0, o.width, o.height)
    return o
  }
  const grayOf = c => Trace.gray(c.getContext('2d').getImageData(0, 0, c.width, c.height).data, c.width, c.height)

  function open (o) {
    const { box, h, toast } = o
    const opt = Object.assign({}, Trace.DEFAULTS, { level: 0, length: 10, behind: true })
    let pic = null                                      // the canvas, turned as the user wants it
    let found = []                                      // the drawings on the sheet
    let sel = null                                      // the one to trace: { x, y, w, h }, in pixels of pic
    let view = 'side'
    let out = null                                      // { traced, plan, k }
    let timer = 0; let over = false

    const canvas = h('canvas', {})
    const svg = document.createElementNS(NS, 'svg')
    const sheet = h('div', { class: 'imp-sheet', id: 'imp-sheet' }, canvas, svg)
    const drop = h('div', { class: 'imp-drop', id: 'imp-drop' },
      h('p', {}, 'Paste a picture (Ctrl+V), drop one here, or choose a file.'),
      h('p', { class: 'muted' }, 'On a web page: right-click the drawing, Copy image, then paste it here.'))
    const stage = h('div', { class: 'imp-stage' }, drop, sheet)
    const status = h('div', { class: 'plan-status muted', id: 'imp-status' })
    const side = h('div', { class: 'plan-side' })
    const file = h('input', { type: 'file', id: 'imp-file', accept: 'image/*', onchange: () => { if (file.files[0]) take(file.files[0]) } })

    async function take (blob) {
      try {
        const c = await read(blob)
        if (over) return
        pic = c
        fresh()
      } catch (e) { toast(e.message, 6000) }
    }

    // a new picture, or the same one turned: look for its drawings again
    function fresh () {
      const k = Math.min(1, 1000 / Math.max(pic.width, pic.height))
      const whole = { x: 0, y: 0, w: pic.width, h: pic.height }
      found = Trace.views(Trace.ink(grayOf(part(pic, whole, k)))).map(v => ({ x: v.x / k, y: v.y / k, w: v.w / k, h: v.h / k, view: v.view }))
      sel = found[0] || whole
      view = sel.view || 'side'
      opt.level = 0
      render()
    }

    function turn (kind) {
      const c = document.createElement('canvas')
      const g = c.getContext('2d')
      if (kind === 'mirror') {
        c.width = pic.width; c.height = pic.height
        g.translate(c.width, 0); g.scale(-1, 1)
      } else {
        c.width = pic.height; c.height = pic.width
        g.translate(c.width, 0); g.rotate(Math.PI / 2)
      }
      g.drawImage(pic, 0, 0)
      const s = sel; const W = pic.width; const H = pic.height
      const move = b => Object.assign({}, b, kind === 'mirror' ? { x: W - b.x - b.w } : { x: H - b.y - b.h, y: b.x, w: b.h, h: b.w })
      pic = c
      found = found.map(move)
      sel = move(s)
      render()
    }

    function trace () {
      clearTimeout(timer)
      out = null
      if (!pic || !sel) return
      const k = Math.min(1, WORK / Math.max(sel.w, sel.h))
      const ink = Trace.ink(grayOf(part(pic, sel, k)), opt.level)
      const room = o.room || MDL.LIMITS
      const traced = Trace.trace(ink, Object.assign({}, opt, { maxShapes: Math.min(opt.maxShapes, room.shapes), maxPoints: Math.min(opt.maxPoints, room.points) }))
      const plan = Trace.plan(traced, { length: opt.length, view })
      out = plan && plan.shapes.length ? { traced, plan, k, level: ink.level } : null
      draw()
    }
    const later = () => { clearTimeout(timer); timer = setTimeout(trace, 120) }

    function draw () {
      drop.classList.toggle('hidden', !!pic)
      sheet.classList.toggle('hidden', !pic)
      make.disabled = !out
      if (!pic) { status.textContent = 'The picture stays in this browser.'; return }
      const k = Math.max(0.02, Math.min((stage.clientWidth - 12) / pic.width, (stage.clientHeight - 12) / pic.height, 2))
      const w = Math.round(pic.width * k); const hh = Math.round(pic.height * k)
      const dpr = window.devicePixelRatio || 1
      canvas.width = Math.round(w * dpr); canvas.height = Math.round(hh * dpr)
      canvas.style.width = sheet.style.width = w + 'px'
      canvas.style.height = sheet.style.height = hh + 'px'
      const g = canvas.getContext('2d')
      g.imageSmoothingQuality = 'high'
      g.drawImage(pic, 0, 0, canvas.width, canvas.height)
      svg.setAttribute('viewBox', `0 0 ${pic.width} ${pic.height}`)
      const put = (tag, a) => { const e = document.createElementNS(NS, tag); for (const [n, v] of Object.entries(a)) e.setAttribute(n, v); return e }
      const els = []
      const S = sel
      els.push(put('path', { d: `M0 0H${pic.width}V${pic.height}H0ZM${S.x} ${S.y}V${S.y + S.h}H${S.x + S.w}V${S.y}Z`, fill: '#000a' }))
      found.forEach((b, i) => { if (b !== sel) els.push(put('rect', { x: b.x, y: b.y, width: b.w, height: b.h, class: 'imp-found', 'data-v': i, 'stroke-width': 1.5 / k })) })
      els.push(put('rect', { x: S.x, y: S.y, width: S.w, height: S.h, fill: 'none', stroke: '#fff', 'stroke-width': 1.5 / k, 'stroke-dasharray': `${6 / k}` }))
      if (out) {
        for (const s of out.traced.shapes) {
          const f = MDL.planFlatten(s.pts.flatMap(p => [p.x, p.y]), s.pts.map(p => p.s ? '1' : '0').join(''), s.role !== 'line')
          let t = ''
          for (let i = 0; i < f.length; i += 2) t += `${(f[i] / out.k + S.x).toFixed(1)},${(f[i + 1] / out.k + S.y).toFixed(1)} `
          els.push(put(s.role === 'line' ? 'polyline' : 'polygon', { points: t, class: 'imp-traced', fill: s.role === 'area' || s.role === 'solid' ? COLORS[s.role] + '30' : 'none', stroke: COLORS[s.role], 'stroke-width': (s.role === 'outline' ? 3 : 1.5) / k }))
        }
      }
      svg.replaceChildren(...els)
      const points = out ? out.plan.shapes.reduce((a, s) => a + s.attrs.points.split(' ').length, 0) : 0
      status.textContent = out ? `${out.plan.shapes.length} shapes, ${points} points, ${(out.plan.w / 100).toFixed(1)} × ${(out.plan.h / 100).toFixed(1)} m. Drag on the picture to choose another part of it`
        : 'Nothing to trace here: drag around one drawing, or change Contrast'
    }

    /* ---- choosing a part: a click on one that was found, or a drag ---- */
    let from = null
    const at = e => {
      const r = svg.getBoundingClientRect()
      return { x: Math.max(0, Math.min(pic.width, (e.clientX - r.left) / r.width * pic.width)), y: Math.max(0, Math.min(pic.height, (e.clientY - r.top) / r.height * pic.height)) }
    }
    svg.addEventListener('pointerdown', e => {
      if (e.button) return
      e.preventDefault()
      from = Object.assign(at(e), { hit: e.target.dataset.v, old: sel, cx: e.clientX, cy: e.clientY })
      try { svg.setPointerCapture(e.pointerId) } catch (err) { /* the pointer is gone */ }
    })
    svg.addEventListener('pointermove', e => {
      if (!from || (!from.drag && Math.hypot(e.clientX - from.cx, e.clientY - from.cy) < 6)) return
      from.drag = true
      const q = at(e)
      sel = { x: Math.min(q.x, from.x), y: Math.min(q.y, from.y), w: Math.max(1, Math.abs(q.x - from.x)), h: Math.max(1, Math.abs(q.y - from.y)) }
      out = null
      draw()
    })
    svg.addEventListener('pointerup', () => {
      const f = from
      from = null
      if (!f) return
      if (f.drag) {
        if (sel.w < 20 || sel.h < 20) sel = f.old
        sel = Object.assign({}, sel, { x: Math.floor(sel.x), y: Math.floor(sel.y), w: Math.floor(sel.w), h: Math.floor(sel.h) })
        trace()
      } else if (f.hit !== undefined) choose(+f.hit)
    })
    svg.addEventListener('pointercancel', () => { if (from) { sel = from.old; from = null; trace() } })
    const choose = i => { sel = found[i]; view = sel.view; render() }

    /* ---- the settings ---- */
    const field = (label, el, help) => h('div', { class: 'field' }, h('label', {}, label), el, help ? h('div', { class: 'help' }, help) : null)
    const range = (id, key, min, max, step, value) => h('input', { type: 'range', id, min, max, step, value: String(value === undefined ? opt[key] : value), oninput: e => { opt[key] = +e.target.value; later() } })
    const check = (id, key, text) => h('label', { class: 'toggle' }, h('input', { type: 'checkbox', id, checked: opt[key], onchange: e => { opt[key] = e.target.checked; trace() } }), text)

    function render () {
      const els = [h('h3', {}, 'Picture'), file,
        h('div', { class: 'help' }, 'Drawings of yachts: ', SITES.flatMap(([t, u], i) => [i ? ', ' : '', h('a', { href: u, target: '_blank', rel: 'noopener noreferrer' }, t)]),
          '. Most are under copyright: use them for your own display, and ask before you share the layout.')]
      if (pic) {
        els.push(h('h3', {}, 'What to trace'))
        if (found.length > 1) els.push(h('div', { class: 'btnrow', id: 'imp-views' }, found.map((b, i) => h('button', { class: 'small' + (b === sel ? ' primary' : ''), onclick: () => choose(i) }, `${i + 1}: ${b.view}`))))
        els.push(field('View', h('select', { id: 'imp-view', onchange: e => { view = e.target.value; trace() } }, MDL.VIEWS.map(v => h('option', { value: v, selected: v === view }, v)))),
          field('Bow', h('div', { class: 'btnrow' }, h('button', { class: 'small', id: 'imp-turn', onclick: () => turn('right') }, '⟳ Turn'), h('button', { class: 'small', id: 'imp-mirror', onclick: () => turn('mirror') }, '⇋ Mirror')), 'The bow goes to the right'),
          field('Length, m', h('input', { type: 'number', id: 'imp-length', min: '1', max: '100', step: '0.01', value: String(opt.length), oninput: e => { const v = +e.target.value; if (v >= 1 && v <= 100) { opt.length = v; later() } } }), 'From end to end of the outline; one unit of the drawing is then 1 cm'),
          h('h3', {}, 'Shapes'),
          h('div', { class: 'imp-checks' }, check('imp-outline', 'outline', 'Outline'), check('imp-areas', 'areas', 'Areas'), check('imp-lines', 'lines', 'Lines')),
          field('Detail', range('imp-detail', 'detail', 1, 10, 1)),
          field('Smallest', range('imp-small', 'small', 0.1, 5, 0.1), 'Leaves out the smaller areas'),
          field('Contrast', range('imp-level', 'level', 10, 200, 2, opt.level || (out ? out.level : 60)), 'To the left: pale lines count too'),
          field('Close gaps', range('imp-gap', 'gap', 0, 12, 1), 'When the outline has holes'),
          check('imp-behind', 'behind', 'Keep the picture, to draw over it'))
      }
      const old = side.scrollTop
      side.replaceChildren(...els)
      side.scrollTop = old
      trace()
      draw()
    }

    /* ---- open and close ---- */
    const make = h('button', {
      class: 'primary',
      id: 'imp-create',
      onclick: () => {
        trace()                                         // a slider may have moved a moment ago
        if (!out) return
        const P = out.plan
        const done = behind => { close(); o.done({ view, plan: { w: P.w, h: P.h, shapes: P.shapes }, behind, picture: pic }) }
        if (!opt.behind) return done(null)
        const k = Math.min(1, 1600 / Math.max(sel.w, sel.h))
        const S = P.scale / out.k                       // units of the drawing for one pixel of the picture
        part(pic, sel, k).toBlob(b => done(b ? { url: URL.createObjectURL(b), x: -P.x * P.scale, y: -P.y * P.scale, w: sel.w * S, h: sel.h * S } : null), 'image/png')
      }
    }, 'Create drawing')
    const cancel = () => { close(); o.closed() }

    function onKey (e) {
      e.stopPropagation()
      if (e.key === 'Escape') { e.preventDefault(); cancel() } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 's') e.preventDefault()
    }
    function onPaste (e) {
      const f = [...(e.clipboardData ? e.clipboardData.files : [])].find(x => /^image\//.test(x.type))
      if (f) { e.preventDefault(); take(f) } else if (!/INPUT|TEXTAREA/.test(document.activeElement.tagName)) toast('No picture in the clipboard: on the web page, right-click the drawing and choose Copy image')
    }
    async function onDrop (e) {
      e.preventDefault()
      const f = [...e.dataTransfer.files].find(x => /^image\//.test(x.type))
      if (f) return take(f)
      toast('Only pictures can be dropped here. If this one came from a web page, copy it there and paste it', 5000)
    }
    const onDrag = e => e.preventDefault()
    const onSize = () => draw()
    window.addEventListener('keydown', onKey, true)
    window.addEventListener('paste', onPaste, true)
    window.addEventListener('resize', onSize)
    box.addEventListener('dragover', onDrag)
    box.addEventListener('drop', onDrop)
    function close () {
      over = true
      clearTimeout(timer)
      window.removeEventListener('keydown', onKey, true)
      window.removeEventListener('paste', onPaste, true)
      window.removeEventListener('resize', onSize)
      box.removeEventListener('dragover', onDrag)
      box.removeEventListener('drop', onDrop)
      box.classList.add('hidden')
      box.replaceChildren()
    }

    box.replaceChildren(h('div', { class: 'dialog plan-dialog' },
      h('div', { class: 'plan-top' }, h('h2', {}, 'Import a drawing'), h('span', { class: 'spacer' }), h('button', { id: 'imp-cancel', onclick: cancel }, 'Cancel'), make),
      h('div', { class: 'plan-main' }, h('div', { class: 'plan-center' }, stage, status), side)))
    box.classList.remove('hidden')
    if (o.picture) { pic = o.picture; fresh() } else render()
  }

  window.PlanImport = { open }
})()
