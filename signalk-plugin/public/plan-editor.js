/*
 * The editor of a boat's drawings (side plan, top plan): shapes drawn, moved and bound to
 * Signal K switches with the mouse or a finger. Browser only; needs mdl.js, plans.js, instruments.js, plan-import.js.
 *
 *   PlanEditor.open({ box, doc, id, view, paths, env, h, toast, done })
 *     box: the overlay element; doc: the layout's document (not changed);
 *     id: the plan to edit, or null with view: 'side' | 'top' to start a new one, or 'import' to trace a picture;
 *     env: colors and values, as Instruments wants them;
 *     done(plans, renamed): the new plans; renamed: { old id: new id }
 */
/* global MDL, Plans, Instruments, PlanImport */
(function () {
  'use strict'

  const TOOLS = [['select', '↖ Select', 'Select and move shapes and points'], ['poly', '⬠ Area', 'Closed shape: click its corners, double-click the last'],
    ['line', '╱ Line', 'Open line: click its points, double-click the last'], ['rect', '▭ Box', 'Drag from corner to corner'],
    ['circle', '◯ Circle', 'Drag from the center'], ['text', 'Aa Text', 'Click where the text goes']]
  const PLAN_ATTRS = { poly: ['fill', 'stroke', 'width'], rect: ['fill', 'stroke', 'width'], circle: ['fill', 'stroke', 'width'], line: ['stroke', 'width'], text: ['color', 'font', 'align'] }
  const NS = 'http://www.w3.org/2000/svg'
  const copy = o => JSON.parse(JSON.stringify(o))
  const lim = v => Math.max(-4096, Math.min(8192, Math.round(v)))

  // the points of a shape as [{x, y, s}], and back
  function getPoints (s) {
    const pair = (v, d) => { const p = String(v || d).split(',').map(Number); return [p[0] || 0, p[1] === undefined ? p[0] || 0 : p[1] || 0] }
    if (s.kind === 'text' || s.kind === 'circle' || s.kind === 'rect') {
      const [x, y] = pair(s.attrs.at, '0,0')
      if (s.kind === 'text') return [{ x, y }]
      const [a, b] = pair(s.kind === 'rect' ? s.attrs.size : s.attrs.r, '10')
      return [{ x, y }, { x: x + a, y: y + b }]
    }
    return String(s.attrs.points || '').trim().split(/\s+/).filter(Boolean).map(t => {
      const [x, y] = t.replace('~', '').split(',').map(Number)
      return { x, y, s: t.endsWith('~') }
    })
  }
  function setPoints (s, p) {
    if (s.kind === 'poly' || s.kind === 'line') { s.attrs.points = p.map(q => `${lim(q.x)},${lim(q.y)}${q.s ? '~' : ''}`).join(' '); return }
    s.attrs.at = `${lim(p[0].x)},${lim(p[0].y)}`
    if (s.kind === 'rect') s.attrs.size = `${Math.max(1, lim(p[1].x - p[0].x))},${Math.max(1, lim(p[1].y - p[0].y))}`
    if (s.kind === 'circle') s.attrs.r = `${Math.max(1, lim(p[1].x - p[0].x))},${Math.max(1, lim(p[1].y - p[0].y))}`
  }

  function open (o) {
    const { box, h, toast, env } = o
    let plans = copy(o.doc.plans || [])
    const from = new Map(plans.map(p => [p, p.id]))    // the ids they had, for the widgets that show them
    let cur = plans.find(p => p.id === o.id) || null
    let tool = 'select'
    let sel = -1; let pt = -1                          // selected shape and point
    let draft = null                                   // the shape being drawn
    let zoom = 1; let lit = false; let grid = 10
    let trace = null                                   // { url, op, x, y, w, h, id }: a picture to draw over, never saved; id: its drawing
    let picture = null                                 // the last one imported: a sheet often has several views
    let importing = false
    let undo = []; let redo = []
    let drag = null

    const attr = (k, d) => +(cur.attrs[k] || d)
    const W = () => attr('w', 1000)
    const H = () => attr('h', cur.attrs.view === 'side' ? 1200 : 400)
    const usedBy = p => o.doc.pages.flatMap(pg => pg.widgets).filter(w => w.type === 'boat' && w.attrs.plan === from.get(p)).map(w => w.id)
    const snapshot = () => JSON.stringify({ plans, from: plans.map(p => from.get(p) || null), cur: plans.indexOf(cur) })
    const mark = () => { undo.push(snapshot()); if (undo.length > 100) undo.shift(); redo = [] }
    const restore = t => {
      const s = JSON.parse(t)
      plans = s.plans
      from.clear()
      plans.forEach((p, i) => { if (s.from[i]) from.set(p, s.from[i]) })
      cur = plans[s.cur] || plans[0] || null
      sel = pt = -1
      draft = null
      render()
    }
    const doUndo = () => { if (undo.length) { redo.push(snapshot()); restore(undo.pop()) } }
    const doRedo = () => { if (redo.length) { undo.push(snapshot()); restore(redo.pop()) } }
    const shape = () => cur && cur.shapes[sel]

    function addPlan (view, boat, blank) {
      if (plans.length) mark()
      const id = MDL.uniqueId(view, new Set(plans.map(p => p.id)))
      const p = Plans.make(view === 'other' ? 'top' : view, Plans.BOATS[boat], id)
      p.attrs.view = view
      if (blank) { p.shapes = []; p.title = view[0].toUpperCase() + view.slice(1) }
      plans.push(p)
      cur = p
      sel = pt = -1
    }
    if (!cur) {
      if (plans.length && !o.view) cur = plans[0]
      else if (o.view !== 'import') addPlan(o.view || 'side', 'sloop')
    }

    /* ---- keys: only while the dialog is open ---- */
    function onKey (e) {
      if (importing || box.classList.contains('hidden')) return
      e.stopPropagation()
      const typing = /INPUT|SELECT|TEXTAREA/.test(document.activeElement.tagName) && document.activeElement.type !== 'checkbox'
      const mod = e.ctrlKey || e.metaKey; const k = e.key.toLowerCase()
      if (mod && k === 's') { e.preventDefault(); return }
      if (typing) return
      if (mod && k === 'z') { e.preventDefault(); e.shiftKey ? doRedo() : doUndo() } else if (mod && k === 'y') { e.preventDefault(); doRedo() } else if (mod && k === 'd') { e.preventDefault(); duplicate() } else if (k === 'escape') {
        if (draft) { draft = null; draw() } else { sel = pt = -1; tool = 'select'; render() }
      } else if (k === 'enter' && draft) finish()
      else if (k === 'delete' || k === 'backspace') { e.preventDefault(); remove() } else if (k.startsWith('arrow') && shape()) {
        e.preventDefault()
        mark()
        const d = e.shiftKey ? 10 : 1
        const dx = k === 'arrowleft' ? -d : k === 'arrowright' ? d : 0; const dy = k === 'arrowup' ? -d : k === 'arrowdown' ? d : 0
        const p = getPoints(shape())
        p.forEach((q, i) => { if (pt < 0 || i === pt) { q.x += dx; q.y += dy } })
        setPoints(shape(), p)
        draw()
      }
    }
    window.addEventListener('keydown', onKey, true)

    // A field reports its change when something else is pressed. Drawing the panels again right
    // then would take away what is being pressed, and its click with it: wait until it is over.
    let down = false; let closed = false
    const onDown = () => { down = true }
    const onUp = () => { down = false }
    window.addEventListener('pointerdown', onDown, true)
    window.addEventListener('pointerup', onUp, true)
    window.addEventListener('pointercancel', onUp, true)
    const settle = () => {
      if (!down) return render()
      window.addEventListener('pointerup', () => setTimeout(() => { if (!closed) render() }, 0), { once: true })
    }
    const close = () => { closed = true; window.removeEventListener('pointerdown', onDown, true); window.removeEventListener('pointerup', onUp, true); window.removeEventListener('pointercancel', onUp, true); window.removeEventListener('keydown', onKey, true); if (trace) URL.revokeObjectURL(trace.url); box.classList.add('hidden'); box.replaceChildren() }

    /* ---- a drawing traced from a picture ---- */
    const behind = () => trace && (!trace.id || (cur && trace.id === cur.id)) ? trace : null
    function setTrace (t) {
      if (trace) URL.revokeObjectURL(trace.url)
      trace = t
    }
    const layer = h('div', { class: 'overlay hidden', id: 'plan-import' })
    function importPicture () {
      const L = MDL.LIMITS
      const used = plans.flatMap(p => p.shapes)
      const room = { shapes: L.shapes - used.length, points: L.points - used.reduce((a, s) => { try { return a + MDL.compileShape(s, '').pts.length / 2 } catch (e) { return a } }, 0) }
      if (room.shapes < 1 || room.points < 8) return toast('The drawings are full: delete shapes or a drawing first')
      draft = null
      importing = true
      PlanImport.open({
        box: layer,
        h,
        toast,
        room,
        picture,
        closed: () => { importing = false },
        done: r => {
          importing = false
          mark()
          const p = { id: MDL.uniqueId(r.view, new Set(plans.map(x => x.id))), title: r.view[0].toUpperCase() + r.view.slice(1) + ' view', attrs: { view: r.view, w: String(r.plan.w), h: String(r.plan.h) }, shapes: r.plan.shapes }
          plans.push(p)
          cur = p
          sel = pt = -1
          tool = 'select'
          picture = r.picture
          if (r.behind) setTrace(Object.assign({ op: 0.4, id: p.id }, r.behind))
          render()
        }
      })
    }

    /* ---- shapes ---- */
    function remove () {
      const s = shape()
      if (!s) return
      mark()
      const p = getPoints(s)
      if (pt >= 0 && ['poly', 'line'].includes(s.kind) && p.length > (s.kind === 'poly' ? 3 : 2)) { p.splice(pt, 1); setPoints(s, p) } else { cur.shapes.splice(sel, 1); sel = -1 }
      pt = -1
      render()
    }
    function duplicate () {
      if (!shape()) return
      mark()
      const c = copy(shape())
      const p = getPoints(c)
      p.forEach(q => { q.x += 20; q.y += 20 })
      setPoints(c, p)
      cur.shapes.splice(++sel, 0, c)
      render()
    }
    function order (d) {
      if (!shape() || sel + d < 0 || sel + d >= cur.shapes.length) return
      mark()
      const [s] = cur.shapes.splice(sel, 1)
      sel += d
      cur.shapes.splice(sel, 0, s)
      render()
    }
    function add (s) {
      mark()
      cur.shapes.push(s)
      sel = cur.shapes.length - 1
      pt = -1
      tool = 'select'
      render()
    }
    function finish () {
      const s = draft
      draft = null
      if (!s) return
      const p = getPoints(s)
      if (p.length < (s.kind === 'poly' ? 3 : 2)) return draw()
      add(s)
    }

    /* ---- the drawing ---- */
    const canvas = document.createElementNS(NS, 'svg')
    canvas.id = 'plan-canvas'
    const scroll = h('div', { class: 'plan-scroll' }, canvas)
    const status = h('div', { class: 'plan-status muted', id: 'plan-status' })

    function at (e, snap) {
      const m = canvas.getScreenCTM().inverse()
      const x = e.clientX * m.a + m.e; const y = e.clientY * m.d + m.f
      const g = snap && !e.altKey ? grid : 1
      return { x: Math.round(x / g) * g, y: Math.round(y / g) * g }
    }

    // the plan as the display draws it: what does not compile is left out and reported
    function compiled () {
      const out = { w: W(), h: H(), shapes: [] }
      const errors = []
      cur.shapes.forEach((s, i) => { try { out.shapes[i] = MDL.compileShape(s, `shape ${i + 1}`) } catch (e) { errors.push(e.message) } })
      return { out, errors }
    }

    function problems () {
      try {
        const all = Object.values(MDL.compilePlans({ plans }))
        const shapes = all.reduce((a, p) => a + p.shapes.length, 0)
        const points = all.reduce((a, p) => a + p.shapes.reduce((b, s) => b + s.pts.length / 2, 0), 0)
        const L = MDL.LIMITS
        const over = shapes > L.shapes ? `At most ${L.shapes} shapes in all the drawings` : points > L.points ? `At most ${L.points} points in all the drawings` : ''
        return { text: `${shapes} of ${L.shapes} shapes, ${points} of ${L.points} points`, error: over }
      } catch (e) { return { text: '', error: e.message } }
    }

    function draw () {
      if (!cur) return
      const m = Math.round(Math.max(W(), H()) * 0.04)
      const vb = [-m, -m, W() + 2 * m, H() + 2 * m]
      const fit = Math.min((scroll.clientWidth - 8) / vb[2], (scroll.clientHeight - 8) / vb[3])
      const k = Math.max(0.05, (fit > 0 ? fit : 0.5) * zoom)
      canvas.setAttribute('viewBox', vb.join(' '))
      canvas.setAttribute('width', vb[2] * k)
      canvas.setAttribute('height', vb[3] * k)
      const E = Object.assign({}, env(), lit ? { get: () => true } : {})
      const { out, errors } = compiled()
      const esc = t => String(t).replace(/[&<>"']/g, c => '&#' + c.charCodeAt(0) + ';')
      const n = v => Number.isFinite(+v) ? +v : 0
      let s = `<defs><pattern id="plan-grid" width="100" height="100" patternUnits="userSpaceOnUse"><path d="M100 0H0V100" fill="none" stroke="#ffffff22" stroke-width="${1 / k}"/></pattern></defs>`
      s += `<rect x="0" y="0" width="${W()}" height="${H()}" fill="${esc(E.T.bg)}" stroke="#4a5a6a" stroke-width="${1 / k}"/>`
      const b = behind()
      const picture = b && `<image href="${esc(b.url)}" x="${n(b.x)}" y="${n(b.y)}" width="${b.w ? n(b.w) : W()}" height="${b.h ? n(b.h) : H()}" opacity="${n(b.op)}" preserveAspectRatio="${b.w ? 'none' : 'xMidYMid meet'}" pointer-events="none"/>`
      if (b && !b.w) s += picture
      if (grid > 1) s += `<rect x="0" y="0" width="${W()}" height="${H()}" fill="url(#plan-grid)" pointer-events="none"/>`
      out.shapes.forEach((c, i) => { if (c) s += `<g data-i="${i}" class="plan-shape">${Instruments.shapeSvg(c, E, k)}</g>` })
      if (b && b.w) s += picture                        // over the traced shapes, which would cover it
      const r = 7 / k
      const dot = (q, a, cls) => `<circle cx="${n(q.x)}" cy="${n(q.y)}" r="${r}" ${a} class="${cls}" stroke-width="${2 / k}"/>`
      const act = draft || shape()
      if (act) {
        const p = getPoints(act)
        const open2 = ['poly', 'line'].includes(act.kind)
        if (draft || open2) {
          const flat = MDL.planFlatten(p.flatMap(q => [q.x, q.y]), p.map(q => q.s ? '1' : '0').join(''), act.kind === 'poly' && !draft)
          let t = ''
          for (let i = 0; i < flat.length; i += 2) t += `${n(flat[i])},${n(flat[i + 1])} `
          s += `<${act.kind === 'poly' && !draft ? 'polygon' : 'polyline'} points="${t}" fill="none" stroke="#0a84ff" stroke-width="${2 / k}" stroke-dasharray="${6 / k}" pointer-events="none"/>`
        } else if (act.kind !== 'text') {
          const [a, b] = p
          s += act.kind === 'rect' ? `<rect x="${n(a.x)}" y="${n(a.y)}" width="${n(b.x - a.x)}" height="${n(b.y - a.y)}" fill="none" stroke="#0a84ff" stroke-width="${2 / k}" pointer-events="none"/>`
            : `<ellipse cx="${n(a.x)}" cy="${n(a.y)}" rx="${n(Math.abs(b.x - a.x))}" ry="${n(Math.abs(b.y - a.y))}" fill="none" stroke="#0a84ff" stroke-width="${2 / k}" pointer-events="none"/>`
        }
        if (!draft && tool === 'select') {
          if (open2 && p.length < MDL.LIMITS.shapePoints) {   // a click between two points adds one
            p.forEach((q, i) => {
              const j = act.kind === 'poly' ? (i + 1) % p.length : i + 1
              if (p[j]) s += dot({ x: (q.x + p[j].x) / 2, y: (q.y + p[j].y) / 2 }, `data-mid="${i}"`, 'plan-mid')
            })
          }
          p.forEach((q, i) => { s += dot(q, `data-pt="${i}"`, 'plan-pt' + (q.s ? ' smooth' : '') + (i === pt ? ' sel' : '')) })
        }
      }
      canvas.innerHTML = s
      canvas.setAttribute('class', 'tool-' + tool)
      const pr = problems()
      const err = errors[0] || pr.error
      status.textContent = err || `${pr.text}. ` + (draft ? 'Click to add a point; Enter or a double click ends the shape, Esc drops it' : tool !== 'select' ? TOOLS.find(t => t[0] === tool)[2] : shape() ? 'Drag to move; a small dot adds a point; double-click a point to make it round or sharp; Alt: off the grid' : 'Click a shape to change it, or pick a tool to draw')
      status.classList.toggle('err-text', !!err)
      doneBtn.disabled = !!err
      undoBtn.disabled = !undo.length
      redoBtn.disabled = !redo.length
    }

    // no dblclick event here: the first click draws the shapes again, and browsers send none
    // when what was clicked is gone
    let last = { t: -1e9, x: 0, y: 0 }
    function twice (e) {
      const d = e.timeStamp - last.t < 400 && Math.hypot(e.clientX - last.x, e.clientY - last.y) < 6
      last = { t: d ? -1e9 : e.timeStamp, x: e.clientX, y: e.clientY }
      return d
    }
    canvas.addEventListener('pointerdown', e => {
      if (e.button) return
      e.preventDefault()
      const again = twice(e)
      if (again && draft && !draft.attrs.at) return finish()
      if (again && tool === 'select' && pt >= 0 && shape() && ['poly', 'line'].includes(shape().kind)) {
        mark()
        const p = getPoints(shape())
        p[pt].s = !p[pt].s
        setPoints(shape(), p)
        return render()
      }
      if (document.activeElement && document.activeElement !== document.body) document.activeElement.blur()
      const q = at(e, true)
      if (tool === 'poly' || tool === 'line') {
        if (!draft) draft = { kind: tool, attrs: tool === 'poly' ? { fill: 'panel', stroke: 'fg', width: '4' } : { stroke: 'fg', width: '4' } }
        const p = getPoints(draft)
        if (p.length >= MDL.LIMITS.shapePoints) return toast(`At most ${MDL.LIMITS.shapePoints} points in a shape`)
        p.push(q)
        setPoints(draft, p)
        return draw()
      }
      if (tool === 'text') { add({ kind: 'text', text: 'TEXT', attrs: { at: `${q.x},${q.y}`, color: 'dim', font: '20' } }); return }
      if (tool === 'rect' || tool === 'circle') {
        draft = { kind: tool, attrs: { at: `${q.x},${q.y}`, [tool === 'rect' ? 'size' : 'r']: '1,1', fill: 'panel', stroke: 'fg', width: '4' } }
        drag = { make: true, from: q }
      } else {
        const d = e.target.dataset
        const g = e.target.closest('[data-i]')
        if (d.pt !== undefined) { pt = +d.pt; drag = { point: pt, from: q } } else if (d.mid !== undefined) {
          mark()
          const p = getPoints(shape()); const i = +d.mid
          const j = (i + 1) % p.length
          p.splice(i + 1, 0, { x: Math.round((p[i].x + p[j].x) / 2), y: Math.round((p[i].y + p[j].y) / 2), s: p[i].s && p[j].s })
          setPoints(shape(), p)
          pt = i + 1
          drag = { point: pt, from: q, marked: true }
        } else if (g) {
          sel = +g.dataset.i
          pt = -1
          drag = { from: at(e, false), orig: getPoints(shape()) }
        } else { sel = pt = -1 }
        render()
      }
      try { canvas.setPointerCapture(e.pointerId) } catch (err) { /* the pointer is gone */ }
    })
    canvas.addEventListener('pointermove', e => {
      if (!drag) return
      const q = at(e, true)
      if (drag.make) {
        const dx = q.x - drag.from.x; const dy = q.y - drag.from.y
        if (draft.kind === 'rect') setPoints(draft, [{ x: Math.min(q.x, drag.from.x), y: Math.min(q.y, drag.from.y) }, { x: Math.max(q.x, drag.from.x), y: Math.max(q.y, drag.from.y) }])
        else { const r = Math.round(Math.hypot(dx, dy)); setPoints(draft, [drag.from, { x: drag.from.x + r, y: drag.from.y + r }]) }
        return draw()
      }
      if (!shape()) return
      if (!drag.marked) {
        if (Math.abs(q.x - drag.from.x) + Math.abs(q.y - drag.from.y) < 1) return
        mark()
        drag.marked = true
      }
      const p = getPoints(shape())
      if (drag.point !== undefined) {
        const m = p[drag.point]
        if (drag.point === 0 && ['rect', 'circle'].includes(shape().kind)) { p[1].x += q.x - m.x; p[1].y += q.y - m.y }
        m.x = q.x
        m.y = q.y
      } else {
        const g = e.altKey ? 1 : grid; const c = at(e, false)
        const dx = Math.round((c.x - drag.from.x) / g) * g; const dy = Math.round((c.y - drag.from.y) / g) * g
        p.forEach((a, i) => { a.x = drag.orig[i].x + dx; a.y = drag.orig[i].y + dy })
      }
      setPoints(shape(), p)
      draw()
    })
    const up = () => {
      const d = drag
      drag = null
      if (d && d.make) {
        const s = draft
        const [a, b] = getPoints(s)
        draft = null
        if (b.x - a.x < 4 || b.y - a.y < 4) return draw()   // a click, not a drag
        add(s)
      }
    }
    canvas.addEventListener('pointerup', up)
    canvas.addEventListener('pointercancel', up)
    /* ---- the panels ---- */
    const undoBtn = h('button', { id: 'plan-undo', title: 'Undo (Ctrl+Z)', onclick: doUndo }, '↶')
    const redoBtn = h('button', { title: 'Redo (Ctrl+Y)', onclick: doRedo }, '↷')
    const doneBtn = h('button', {
      class: 'primary',
      id: 'plan-done',
      onclick: () => {
        const renamed = {}
        for (const p of plans) if (from.get(p) && from.get(p) !== p.id) renamed[from.get(p)] = p.id
        const shown = cur ? cur.id : null
        close()
        o.done(plans, renamed, shown)
      }
    }, 'Done')
    const top = h('div', { class: 'plan-top' })
    const side = h('div', { class: 'plan-side' })
    const field = (label, el, help) => h('div', { class: 'field' }, h('label', {}, label), el, help ? h('div', { class: 'help' }, help) : null)
    const input = (obj, key, opts = {}) => {
      let marked = false
      const i = h('input', {
        id: opts.id,
        value: obj[key] === undefined ? '' : obj[key],
        type: opts.type || 'text',
        list: opts.list,
        placeholder: opts.placeholder,
        oninput: () => {
          if (!marked) { mark(); marked = true }
          if (i.value === '' && !opts.keep) delete obj[key]; else obj[key] = i.value
          draw()
        },
        onchange: () => { marked = false; settle() }
      })
      return i
    }
    const pick = (obj, key, values, empty, id) => {
      const s = h('select', { id, onchange: () => { mark(); if (s.value === '') delete obj[key]; else obj[key] = s.value; render() } },
        empty === undefined ? null : h('option', { value: '' }, empty), values.map(v => h('option', { value: v, selected: String(obj[key]) === v }, v)))
      return s
    }
    const colorPick = (obj, key, empty) => {
      const v = obj[key]; const hex = /^#[0-9a-f]{6}$/i.test(v || '')
      const c = h('input', { type: 'color', value: hex ? v : /^#[0-9a-f]{6}$/i.test(env().T[v] || '') ? env().T[v] : '#ffffff', title: 'Another color' })
      let marked = false
      c.oninput = () => { if (!marked) { mark(); marked = true } obj[key] = c.value; draw() }
      c.onchange = () => render()
      const s = h('select', { 'data-k': key, onchange: () => { mark(); if (s.value === '') delete obj[key]; else obj[key] = s.value === '#' ? c.value : s.value; render() } },
        h('option', { value: '' }, empty), MDL.SLOTS.map(x => h('option', { value: x, selected: x === v }, 'theme: ' + x)), h('option', { value: '#', selected: hex }, 'custom…'))
      return h('div', { class: 'colorpick' }, s, c)
    }

    function renderTop () {
      const idIn = h('input', {
        id: 'plan-id',
        value: cur ? cur.id : '',
        title: 'Id, used by plan= of a boat widget',
        onchange: () => {
          const v = idIn.value.trim()
          if (!/^[A-Za-z_][A-Za-z0-9_]{0,14}$/.test(v) || plans.some(p => p !== cur && p.id === v)) { toast('Id: letters, digits and _ (max 15), not used by another drawing'); idIn.value = cur.id; return }
          mark()
          if (trace && trace.id === cur.id) trace.id = v
          cur.id = v
          settle()
        }
      })
      const add2 = h('select', { id: 'plan-add', onchange: () => {
        const [boat, view] = add2.value.split(':')
        addPlan(view, boat, boat === 'blank')
        render()
      } }, h('option', { value: '' }, '+ Drawing…'),
      Object.entries(Plans.BOATS).flatMap(([k, b]) => ['side', 'top'].map(v => h('option', { value: `${k}:${v}` }, `${b.name}, ${v}`))),
      ['side', 'top', 'other'].map(v => h('option', { value: `blank:${v}` }, `empty, ${v}`)))
      top.replaceChildren(
        h('h2', {}, 'Boat drawings'),
        h('select', { id: 'plan-pick', onchange: e => { cur = plans[+e.target.value]; sel = pt = -1; draft = null; render() } }, plans.map((p, i) => h('option', { value: String(i), selected: p === cur }, p.title || p.id))),
        add2, h('button', { id: 'plan-import-open', title: 'Trace a side or top view from a picture', onclick: importPicture }, '⇪ Import…'), idIn,
        h('button', {
          class: 'danger',
          id: 'plan-delete',
          title: 'Delete this drawing',
          disabled: plans.length < 1 || !cur,
          onclick: () => {
            const used = from.has(cur) ? usedBy(cur) : []
            if (used.length) return toast(`This drawing is shown by ${used.join(', ')}: delete the widget or choose another drawing there first`, 5000)
            mark()
            plans.splice(plans.indexOf(cur), 1)
            cur = plans[0] || null
            sel = pt = -1
            render()
          }
        }, '✕'),
        h('span', { class: 'spacer' }),
        h('label', { class: 'toggle', title: 'Show every light as if it were on' }, h('input', { type: 'checkbox', id: 'plan-lit', checked: lit, onchange: e => { lit = e.target.checked; draw() } }), 'All lit'),
        undoBtn, redoBtn,
        h('button', { onclick: () => { if (!undo.length || window.confirm('Drop the changes to the drawings?')) close() }, id: 'plan-cancel' }, 'Cancel'), doneBtn)
    }

    function renderSide () {
      const els = []
      const s = shape()
      if (s) {
        els.push(h('div', { class: 'insp-title' }, h('span', { class: 'tag' }, s.kind), h('h2', {}, `Shape ${sel + 1}`)))
        if (s.kind === 'text') els.push(field('Text', input(s, 'text', { id: 'plan-text', keep: true })))
        for (const k of PLAN_ATTRS[s.kind]) {
          els.push(field(k, k === 'width' ? input(s.attrs, k, { type: 'number', placeholder: '3' }) : k === 'font' ? pick(s.attrs, k, MDL.FONTS.map(String), '20') : k === 'align' ? pick(s.attrs, k, ['left', 'center', 'right'], 'center') : colorPick(s.attrs, k, k === 'fill' || (k === 'stroke' && s.kind !== 'line') ? 'none' : '(default)')))
        }
        if (pt >= 0 && ['poly', 'line'].includes(s.kind)) {
          const p = getPoints(s)
          els.push(field('Point', h('label', {}, h('input', { type: 'checkbox', id: 'plan-smooth', checked: !!(p[pt] && p[pt].s), onchange: e => { mark(); p[pt].s = e.target.checked; setPoints(s, p); render() } }), ' round')))
        }
        els.push(h('h3', {}, 'Lights up'))
        const st = input(s.attrs, 'state', { list: 'sk-paths', id: 'plan-state', placeholder: 'electrical.switches.saloon.state' })
        st.addEventListener('change', () => { if (!s.attrs.state) { delete s.attrs.oncolor; draw() } })
        els.push(field('Path', st, 'The shape takes the color below while this path is on'))
        if (s.attrs.state) els.push(field('Color on', colorPick(s.attrs, 'oncolor', '(accent)')))
        els.push(h('div', { class: 'btnrow' },
          h('button', { class: 'small', title: 'Behind', onclick: () => order(-1) }, '▼ Back'), h('button', { class: 'small', title: 'In front', onclick: () => order(1) }, '▲ Front'),
          h('button', { class: 'small', onclick: duplicate }, '⧉'), h('button', { class: 'small danger', id: 'plan-remove', onclick: remove }, pt >= 0 && ['poly', 'line'].includes(s.kind) ? '✕ Point' : '✕ Shape')))
      } else if (cur) {
        els.push(h('h3', {}, 'Drawing'), field('Title', input(cur, 'title')), field('View', pick(cur.attrs, 'view', MDL.VIEWS)),
          field('Width', input(cur.attrs, 'w', { type: 'number' })), field('Height', input(cur.attrs, 'h', { type: 'number' }), 'In units of the drawing; the display scales it to its widget'))
        const g = h('select', { onchange: () => { grid = +g.value; draw() } }, [1, 5, 10, 20, 50].map(v => h('option', { value: String(v), selected: v === grid }, v === 1 ? 'off' : String(v))))
        const file = h('input', { type: 'file', id: 'plan-trace', accept: 'image/*', onchange: () => {
          const f = file.files[0]
          if (!f) return
          setTrace({ url: URL.createObjectURL(f), op: 0.4 })
          render()
        } })
        els.push(field('Grid', g), field('Picture', file, 'To draw over by hand. It stays in this browser and is not saved. Import… traces one for you'))
        if (behind()) {
          els.push(field('Opacity', h('input', { type: 'range', min: '0.1', max: '1', step: '0.1', value: String(trace.op), oninput: e => { trace.op = +e.target.value; draw() } })),
            h('button', { class: 'small', onclick: () => { setTrace(null); render() } }, 'Remove the picture'))
        }
      }
      if (cur) {
        els.push(h('h3', {}, 'Shapes, front to back'))
        els.push(h('ul', { class: 'list plan-shapes' }, cur.shapes.map((x, i) => h('li', { class: i === sel ? 'sel' : '', onclick: () => { sel = i; pt = -1; tool = 'select'; draft = null; render() } },
          h('span', { class: 'tag' }, x.kind), h('span', { class: 'name' }, x.text || (x.attrs.state ? '💡 ' + x.attrs.state.replace(/^electrical\.switches\./, '').replace(/\.state$/, '') : `shape ${i + 1}`)))).reverse()))
      }
      const old = side.scrollTop
      side.replaceChildren(...els)
      side.scrollTop = old
    }

    const tools = h('div', { class: 'plan-tools' })
    function renderTools () {
      tools.replaceChildren(...TOOLS.map(([k, t, tip]) => h('button', { class: 'small' + (k === tool ? ' primary' : ''), 'data-tool': k, title: tip, onclick: () => { tool = k; draft = null; sel = k === 'select' ? sel : -1; pt = -1; render() } }, t)),
        h('span', { class: 'spacer' }),
        ...[['−', 1 / 1.4], ['Fit', 0], ['+', 1.4]].map(([t, f]) => h('button', { class: 'small', onclick: () => { zoom = f ? Math.max(0.5, Math.min(12, zoom * f)) : 1; draw() } }, t)))
    }

    function render () { renderTop(); renderTools(); renderSide(); canvas.style.display = cur ? '' : 'none'; if (cur) draw(); else { status.textContent = 'No drawing: add one above'; doneBtn.disabled = false } }

    box.replaceChildren(h('div', { class: 'dialog plan-dialog' }, top, h('div', { class: 'plan-main' }, h('div', { class: 'plan-center' }, tools, scroll, status), side)), layer)
    box.classList.remove('hidden')
    render()
    if (o.view === 'import') importPicture()
  }

  window.PlanEditor = { open, getPoints, setPoints }
})()
