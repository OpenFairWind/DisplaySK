/*
 * From a picture of a boat's side or top view to the shapes of a plan (see MDL.md, "plan").
 * Pixels in, points out: no DOM, no network. Used by plan-import.js and by Node (test.js).
 *
 *   Trace.gray(rgba, w, h)       -> { w, h, d }   brightness 0-255, see-through parts as white
 *   Trace.ink(gray, level)       -> { w, h, d, level }   1 = drawn; level: contrast with the paper, 0 = automatic
 *   Trace.views(ink)             -> [{ x, y, w, h, view }]   the separate drawings of a sheet, largest first
 *   Trace.trace(ink, options)    -> { shapes: [{ role, pts: [{ x, y, s }] }], box }   in pixels
 *   Trace.plan(traced, options)  -> { w, h, scale, x, y, shapes }   shapes of an editor document, 1 unit = 1 cm
 *
 * role: outline (the silhouette), area (a part closed by lines), solid (a part drawn filled), line
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory(require('./mdl.js'))
  else root.Trace = factory(root.MDL)
})(typeof self !== 'undefined' ? self : this, function (MDL) {
  'use strict'

  const DEFAULTS = { outline: true, areas: true, lines: false, detail: 6, gap: 1, small: 0.5, maxShapes: 60, maxPoints: 700 }
  const POINTS = MDL.LIMITS.shapePoints

  function gray (rgba, w, h) {
    const d = new Uint8Array(w * h)
    for (let i = 0; i < d.length; i++) {
      const a = rgba[i * 4 + 3] / 255
      d[i] = Math.round((0.299 * rgba[i * 4] + 0.587 * rgba[i * 4 + 1] + 0.114 * rgba[i * 4 + 2]) * a + 255 * (1 - a))
    }
    return { w, h, d }
  }

  /* The paper is the most common brightness; what differs enough from it is ink. The limit is
     Otsu's, lowered because thin lines are paler than they were drawn. */
  function ink (g, level) {
    const hist = new Float64Array(256)
    for (const v of g.d) hist[v]++
    let paper = 0; let best = -1
    for (let v = 0; v < 256; v++) {
      let n = 0
      for (let k = Math.max(0, v - 6); k <= Math.min(255, v + 6); k++) n += hist[k]
      if (n > best) { best = n; paper = v }
    }
    if (!level) {
      const far = new Float64Array(256)
      for (let v = 0; v < 256; v++) far[Math.abs(v - paper)] += hist[v]
      const total = g.d.length
      let sum = 0
      for (let v = 0; v < 256; v++) sum += v * far[v]
      let n0 = 0; let s0 = 0; let top = -1; let cut = 60
      for (let v = 0; v < 255; v++) {
        n0 += far[v]; s0 += v * far[v]
        const n1 = total - n0
        if (!n0 || !n1) continue
        const between = n0 * n1 * (s0 / n0 - (sum - s0) / n1) ** 2
        if (between > top) { top = between; cut = v }
      }
      level = Math.max(24, Math.min(120, Math.round(cut * 0.8)))
    }
    const d = new Uint8Array(g.d.length)
    for (let i = 0; i < d.length; i++) d[i] = Math.abs(g.d[i] - paper) > level ? 1 : 0
    return { w: g.w, h: g.h, d, level }
  }

  function crop (m, b) {
    const d = new Uint8Array(b.w * b.h)
    for (let y = 0; y < b.h; y++) d.set(m.d.subarray((y + b.y) * m.w + b.x, (y + b.y) * m.w + b.x + b.w), y * b.w)
    return { w: b.w, h: b.h, d }
  }
  function pad (m, r) {
    const o = { w: m.w + 2 * r, h: m.h + 2 * r }
    o.d = new Uint8Array(o.w * o.h)
    for (let y = 0; y < m.h; y++) o.d.set(m.d.subarray(y * m.w, (y + 1) * m.w), (y + r) * o.w + r)
    return o
  }

  /* 1 where a 1 is within r pixels (a square), in two passes */
  function grow (m, r) {
    if (!r) return m
    const pass = (src, n, len, step, next) => {
      const out = new Uint8Array(src.length)
      for (let i = 0; i < n; i++) {
        let last = -1e9
        for (let k = 0; k < len; k++) { const p = i * next + k * step; if (src[p]) last = k; if (k - last <= r) out[p] = 1 }
        last = 1e9
        for (let k = len - 1; k >= 0; k--) { const p = i * next + k * step; if (src[p]) last = k; if (last - k <= r) out[p] = 1 }
      }
      return out
    }
    return { w: m.w, h: m.h, d: pass(pass(m.d, m.h, m.w, 1, m.w), m.w, m.h, m.w, 1) }
  }
  const not = m => ({ w: m.w, h: m.h, d: m.d.map(v => v ? 0 : 1) })
  const shrink = (m, r) => r ? not(grow(not(m), r)) : m
  const open = (m, r) => grow(shrink(m, r), r)          // what is thinner than 2r goes away

  /* the connected parts of a mask: { label, parts: [{ n, area, x, y, w, h, start }] } */
  function parts (m) {
    const label = new Int32Array(m.d.length)
    const out = []
    const stack = []
    for (let i = 0; i < label.length; i++) {
      if (!m.d[i] || label[i]) continue
      const n = out.length + 1
      let area = 0; let x0 = m.w; let x1 = 0; let y1 = 0
      label[i] = n
      stack.push(i)
      while (stack.length) {
        const p = stack.pop(); const x = p % m.w; const y = (p - x) / m.w
        area++
        if (x < x0) x0 = x
        if (x > x1) x1 = x
        if (y > y1) y1 = y
        if (x && m.d[p - 1] && !label[p - 1]) { label[p - 1] = n; stack.push(p - 1) }
        if (x < m.w - 1 && m.d[p + 1] && !label[p + 1]) { label[p + 1] = n; stack.push(p + 1) }
        if (y && m.d[p - m.w] && !label[p - m.w]) { label[p - m.w] = n; stack.push(p - m.w) }
        if (y < m.h - 1 && m.d[p + m.w] && !label[p + m.w]) { label[p + m.w] = n; stack.push(p + m.w) }
      }
      const y0 = Math.floor(i / m.w)
      out.push({ n, area, x: x0, y: y0, w: x1 - x0 + 1, h: y1 - y0 + 1, start: i })
    }
    return { label, parts: out }
  }

  /* what cannot be reached from outside without crossing ink; gaps up to 2 * gap are closed */
  function silhouette (m, gap) {
    const wall = grow(m, gap)
    const free = not(wall)
    const L = parts(free)
    const out = { w: m.w, h: m.h, d: new Uint8Array(m.d.length) }
    const outside = L.label[0]                          // the picture is padded: a corner is outside
    for (let i = 0; i < out.d.length; i++) out.d[i] = L.label[i] === outside && outside ? 1 : 0
    const back = grow(out, gap)
    for (let i = 0; i < out.d.length; i++) out.d[i] = back.d[i] && !m.d[i] ? 0 : 1
    return out
  }

  function views (m) {
    const k = Math.max(1, Math.ceil(Math.max(m.w, m.h) / 500))
    const s = { w: Math.ceil(m.w / k), h: Math.ceil(m.h / k) }
    s.d = new Uint8Array(s.w * s.h)
    for (let y = 0; y < m.h; y++) for (let x = 0; x < m.w; x++) if (m.d[y * m.w + x]) s.d[Math.floor(y / k) * s.w + Math.floor(x / k)] = 1
    const r = Math.max(1, Math.round(Math.max(s.w, s.h) * 0.008))
    const P = pad(s, r + 1)
    let boxes = parts(grow(P, r)).parts.map(b => ({ x: b.x, y: b.y, w: b.w, h: b.h }))
    for (let again = true; again;) {                    // parts within one another's box are one drawing
      again = false
      for (let i = 0; i < boxes.length && !again; i++) {
        for (let j = i + 1; j < boxes.length; j++) {
          const a = boxes[i]; const b = boxes[j]
          const w = Math.min(a.x + a.w, b.x + b.w) - Math.max(a.x, b.x); const h = Math.min(a.y + a.h, b.y + b.h) - Math.max(a.y, b.y)
          if (w <= 0 || h <= 0 || w * h < 0.3 * Math.min(a.w * a.h, b.w * b.h)) continue
          const x = Math.min(a.x, b.x); const y = Math.min(a.y, b.y)
          boxes[i] = { x, y, w: Math.max(a.x + a.w, b.x + b.w) - x, h: Math.max(a.y + a.h, b.y + b.h) - y }
          boxes.splice(j, 1)
          again = true
          break
        }
      }
    }
    boxes.sort((a, b) => b.w * b.h - a.w * a.h)
    boxes = boxes.filter(b => b.w * b.h > 0.06 * boxes[0].w * boxes[0].h && Math.max(b.w, b.h) > 0.12 * Math.max(s.w, s.h)).slice(0, 6)
    return boxes.map(b => {
      const f = silhouette(pad(crop(P, b), 2), 1)
      const same = (fx, fy) => {                        // how much of it stays when mirrored
        let both = 0; let any = 0
        for (let y = 0; y < f.h; y++) {
          for (let x = 0; x < f.w; x++) {
            const a = f.d[y * f.w + x]; const c = f.d[(fy ? f.h - 1 - y : y) * f.w + (fx ? f.w - 1 - x : x)]
            both += a & c
            any += a | c
          }
        }
        return any ? both / any : 0
      }
      const view = b.w > 1.5 * b.h && same(false, true) > 0.85 ? 'top' : b.h > b.w * 0.6 && same(true, false) > 0.85 ? 'other' : 'side'
      const x = Math.max(0, (b.x - 1) * k - (r + 1) * k + r * k); const y = Math.max(0, (b.y - 1) * k - (r + 1) * k + r * k)
      return { x, y, w: Math.min(m.w - x, (b.w - 2 * r + 2) * k), h: Math.min(m.h - y, (b.h - 2 * r + 2) * k), view }
    })
  }

  /* the outer edge of a part, clockwise, between the pixels */
  function contour (L, w, h, part) {
    const is = (x, y) => x >= 0 && y >= 0 && x < w && y < h && L.label[y * w + x] === part.n
    const x0 = part.start % w; const y0 = Math.floor(part.start / w)
    const out = []
    let x = x0; let y = y0; let d = 0                    // right, down, left, up
    const DX = [1, 0, -1, 0]; const DY = [0, 1, 0, -1]
    do {
      out.push({ x: x + DX[d] / 2, y: y + DY[d] / 2 })
      x += DX[d]
      y += DY[d]
      const right = d === 0 ? is(x, y) : d === 1 ? is(x - 1, y) : d === 2 ? is(x - 1, y - 1) : is(x, y - 1)
      const left = d === 0 ? is(x, y - 1) : d === 1 ? is(x, y) : d === 2 ? is(x - 1, y) : is(x - 1, y - 1)
      if (!right) d = (d + 1) % 4
      else if (left) d = (d + 3) % 4
    } while (x !== x0 || y !== y0 || d !== 0)
    return out
  }

  const away = (p, a, b) => {                           // distance of p from the segment a-b
    const dx = b.x - a.x; const dy = b.y - a.y; const l = dx * dx + dy * dy
    const t = l ? Math.max(0, Math.min(1, ((p.x - a.x) * dx + (p.y - a.y) * dy) / l)) : 0
    return Math.hypot(p.x - a.x - t * dx, p.y - a.y - t * dy)
  }

  /* indexes of the points that keep the path within tol (Douglas-Peucker) */
  function keep (c, tol, closed) {
    const n = c.length
    const flags = new Uint8Array(n + 1)
    const at = i => c[i % n]
    let far = n - 1
    if (closed) { let best = -1; for (let i = 0; i < n; i++) { const d = Math.hypot(c[i].x - c[0].x, c[i].y - c[0].y); if (d > best) { best = d; far = i } } }
    flags[0] = flags[far] = 1
    const todo = closed ? [[0, far], [far, n]] : [[0, far]]
    while (todo.length) {
      const [a, b] = todo.pop()
      let best = tol; let k = -1
      for (let i = a + 1; i < b; i++) { const d = away(at(i), at(a), at(b)); if (d > best) { best = d; k = i } }
      if (k >= 0) { flags[k] = 1; todo.push([a, k], [k, b]) }
    }
    const out = []
    for (let i = 0; i < n; i++) if (flags[i]) out.push(i)
    // the start is wherever the scan met the part: drop it when it is not a corner of its own
    if (closed && out.length > 3 && away(at(0), at(out[out.length - 1]), at(out[1])) < tol) out.shift()
    return out
  }

  /* A path as few points, round where a curve follows it better than a corner. */
  function simplify (raw, tol, closed) {
    let c = raw
    if (closed && raw.length > 12) {
      c = raw.map((p, i) => {                           // the steps of the pixels, evened out
        let x = 0; let y = 0
        for (let k = -2; k <= 2; k++) { const q = raw[(i + k + raw.length) % raw.length]; x += q.x; y += q.y }
        return { x: x / 5, y: y / 5 }
      })
    }
    let ix = keep(c, tol, closed)
    for (let t = tol; ix.length > POINTS;) { t *= 1.3; ix = keep(c, t, closed) }
    const point = i => ({ x: c[i].x, y: c[i].y, s: false })
    const dir = (a, b) => Math.atan2(b.y - a.y, b.x - a.x)
    const sharp = new Set()                             // a curve did not fit there
    for (let round = 0; ; round++) {
      const n = ix.length
      const pts = ix.map(point)
      if (n < 3) return pts
      pts.forEach((p, i) => {
        if (sharp.has(ix[i]) || (!closed && (i === 0 || i === n - 1))) return
        const t = dir(p, pts[(i + 1) % n]) - dir(pts[(i + n - 1) % n], p)
        p.s = Math.abs(Math.atan2(Math.sin(t), Math.cos(t))) < 0.75
      })
      if (round === 8) return pts
      // where the curve leaves the picture: first one more point, then a corner
      const flat = MDL.planFlatten(pts.flatMap(p => [p.x, p.y]), pts.map(p => p.s ? '1' : '0').join(''), closed)
      let f = 0; let changed = false
      const more = []
      for (let i = 0; i < (closed ? n : n - 1); i++) {
        const j = (i + 1) % n
        const steps = pts[i].s || pts[j].s ? 8 : 1
        const from = ix[i]; const to = ix[j] > from ? ix[j] : ix[j] + c.length
        const every = Math.max(1, Math.floor((to - from) / 60))
        let worst = 0
        for (let k = 1; k < steps; k++) {
          const p = { x: flat[(f + k) * 2], y: flat[(f + k) * 2 + 1] }
          let near = 1e9
          for (let q = from; q < to; q += every) near = Math.min(near, away(p, c[q % c.length], c[Math.min(q + every, to) % c.length]))
          worst = Math.max(worst, near)
        }
        f += steps
        if (worst <= tol) continue
        if (round < 3 && n + more.length < POINTS && to - from > 12) more.push(Math.floor((from + to) / 2) % c.length)
        else for (const e of [i, j]) if (pts[e].s) { sharp.add(ix[e]); changed = true }
      }
      if (more.length) { ix = ix.concat(more).sort((p, q) => p - q); changed = true }
      if (!changed) return pts
    }
  }

  /* lines one pixel wide (Zhang and Suen), then the paths between their ends and crossings */
  function lines (m, least) {
    const { w, h } = m
    const d = m.d.slice()
    const N = [-w, -w + 1, 1, w + 1, w, w - 1, -1, -w - 1]
    let list = []
    for (let y = 1; y < h - 1; y++) for (let x = 1; x < w - 1; x++) if (d[y * w + x]) list.push(y * w + x)
    for (let changed = true; changed;) {
      changed = false
      for (const odd of [0, 1]) {
        const gone = []
        for (const p of list) {
          let b = 0; let a = 0
          for (let k = 0; k < 8; k++) { const v = d[p + N[k]]; b += v; if (!v && d[p + N[(k + 1) % 8]]) a++ }
          if (b < 2 || b > 6 || a !== 1) continue
          const n = d[p - w]; const e = d[p + 1]; const s = d[p + w]; const o = d[p - 1]
          if (odd ? (n && e && o) || (n && s && o) : (n && e && s) || (e && s && o)) continue
          gone.push(p)
        }
        for (const p of gone) d[p] = 0
        if (gone.length) { changed = true; list = list.filter(p => d[p]) }
      }
    }
    const near = p => N.map(k => p + k).filter(q => d[q])
    const used = new Uint8Array(d.length)
    const out = []
    const walk = (p, q) => {
      const path = [p, q]
      used[p] = used[q] = 1
      for (;;) {
        const l = path[path.length - 1]
        const next = near(l).filter(r => !used[r])
        if (!next.length) break
        // straight on at a crossing
        const back = path[Math.max(0, path.length - 6)]
        const dx = l % w - back % w; const dy = Math.floor(l / w) - Math.floor(back / w)
        next.sort((a, b) => ((b % w - l % w) * dx + (Math.floor(b / w) - Math.floor(l / w)) * dy) - ((a % w - l % w) * dx + (Math.floor(a / w) - Math.floor(l / w)) * dy))
        used[next[0]] = 1
        path.push(next[0])
      }
      return path
    }
    const go = p => {
      if (used[p]) return
      const q = near(p).find(r => !used[r])
      if (q === undefined) return
      let path = walk(p, q)
      const r = near(p).find(x => !used[x])
      if (r !== undefined) path = walk(p, r).reverse().concat(path.slice(1))
      if (path.length >= least) out.push(path.map(i => ({ x: i % w + 0.5, y: Math.floor(i / w) + 0.5 })))
    }
    for (const p of list) if (near(p).length === 1) go(p)
    for (const p of list) go(p)
    return out.sort((a, b) => b.length - a.length)
  }

  function trace (picture, options) {
    const o = Object.assign({}, DEFAULTS, options)
    const b = o.box || { x: 0, y: 0, w: picture.w, h: picture.h }
    const P = 12                                        // free space all around, so the outside is one part
    const m = pad(crop(picture, b), P)
    const size = Math.max(b.w, b.h)
    const thick = Math.max(1, Math.round(size / 500))   // wires, rails and texts are thinner than twice this
    const sil = silhouette(m, o.gap)
    const body = open(sil, thick)
    const B = parts(body)
    const biggest = B.parts.reduce((a, p) => Math.max(a, p.area), 0)
    if (!biggest) return { shapes: [], box: null }
    const hulls = B.parts.filter(p => p.area > 0.03 * biggest).sort((a, c) => c.area - a.area)
    const least = Math.max(20, o.small / 100 * biggest)
    const found = []
    const edges = new Uint8Array(m.d.length)            // where something is drawn already
    const take = (role, L, p) => {
      const c = contour(L, m.w, m.h, p)
      for (const q of c) edges[Math.min(m.h - 1, Math.floor(q.y)) * m.w + Math.min(m.w - 1, Math.floor(q.x))] = 1
      found.push({ role, c, size: p.area })
    }
    if (o.outline) for (const p of hulls) take('outline', B, p)
    if (o.areas) {
      const inside = { w: m.w, h: m.h, d: new Uint8Array(m.d.length) }
      for (let i = 0; i < m.d.length; i++) inside.d[i] = sil.d[i] && !m.d[i] ? 1 : 0
      const all = []
      for (const [role, mask] of [['area', open(inside, Math.max(1, Math.round(size / 700)))], ['solid', open(m, thick + 1)]]) {
        const L = parts(mask)
        for (const p of L.parts) {
          if (p.area < least) continue
          const c = contour(L, m.w, m.h, p); const edge = c.length
          // a deck with its cabins cut out, as large as the outline, is the outline again
          const whole = c.reduce((a, q, i) => { const r = c[(i + 1) % edge]; return a + q.x * r.y - r.x * q.y }, 0) / 2
          if (o.outline && whole > 0.9 * hulls[0].area) continue
          if (4 * Math.PI * p.area / (edge * edge) > 0.025) all.push([role, L, p])     // not the slits of a hatching
        }
      }
      all.sort((a, c) => c[2].area - a[2].area)
      for (const a of all.slice(0, o.maxShapes)) take(...a)
    }
    if (o.lines) {
      const thin = { w: m.w, h: m.h, d: m.d.slice() }
      const solid = grow(open(m, thick + 1), 1)
      const near = grow({ w: m.w, h: m.h, d: edges }, thick + 2)
      for (let i = 0; i < thin.d.length; i++) if (solid.d[i] || (o.outline || o.areas ? near.d[i] : 0)) thin.d[i] = 0
      for (const c of lines(thin, Math.max(12, size * 0.04))) found.push({ role: 'line', c, size: 0 })
    }
    const order = { outline: 0, area: 1, solid: 1, line: 2 }
    found.sort((a, c) => order[a.role] - order[c.role] || c.size - a.size || c.c.length - a.c.length)
    found.length = Math.min(found.length, Math.max(0, o.maxShapes))
    // fewer details until the points fit on the display
    let tol = Math.max(1.2, size / 1000 * (0.5 + (10 - o.detail) * 0.35))      // the steps of the pixels are no corners
    let shapes
    for (let i = 0; i < 14; i++, tol *= 1.25) {
      shapes = found.map(f => ({ role: f.role, pts: simplify(f.c, tol, f.role !== 'line') })).filter(s => s.pts.length >= (s.role === 'line' ? 2 : 3))
      if (shapes.reduce((a, s) => a + s.pts.length, 0) <= o.maxPoints) break
    }
    for (let n = shapes.reduce((a, s) => a + s.pts.length, 0); n > o.maxPoints && shapes.length;) n -= shapes.pop().pts.length
    const off = p => ({ x: p.x - P + b.x, y: p.y - P + b.y, s: p.s })
    const x0 = Math.min(...hulls.map(p => p.x)); const y0 = Math.min(...hulls.map(p => p.y))
    return {
      shapes: shapes.map(s => ({ role: s.role, pts: s.pts.map(off) })),
      box: { x: x0 - P + b.x, y: y0 - P + b.y, w: Math.max(...hulls.map(p => p.x + p.w)) - x0, h: Math.max(...hulls.map(p => p.y + p.h)) - y0 }
    }
  }

  const LOOK = {
    outline: { fill: 'line', stroke: 'fg', width: '6' },
    area: { fill: 'panel', stroke: 'dim', width: '3' },
    solid: { fill: 'dim' },
    line: { stroke: 'dim', width: '3' }
  }

  /* options: length (metres from end to end of the outline), view. x, y: the pixel of the plan's 0,0 */
  function plan (t, options) {
    const o = Object.assign({ length: 10, view: 'side' }, options)
    if (!t.box) return null
    const margin = 40
    const scale = Math.min(o.length * 100 / t.box.w, (4096 - 2 * margin) / Math.max(t.box.w, t.box.h))
    const x = t.box.x - margin / scale; const y = t.box.y - margin / scale
    const w = Math.max(10, Math.round(t.box.w * scale + 2 * margin)); const h = Math.max(10, Math.round(t.box.h * scale + 2 * margin))
    const shapes = []
    for (const s of t.shapes) {
      const seen = []
      for (const p of s.pts) {
        const q = [Math.round((p.x - x) * scale), Math.round((p.y - y) * scale)]
        const l = seen[seen.length - 1]
        if (!l || l[0] !== q[0] || l[1] !== q[1]) seen.push([q[0], q[1], p.s])
      }
      if (seen.length < (s.role === 'line' ? 2 : 3)) continue
      const look = Object.assign({}, LOOK[s.role], s.role === 'outline' && o.view === 'top' ? { fill: 'bg' } : {})
      shapes.push({ kind: s.role === 'line' ? 'line' : 'poly', attrs: Object.assign({ points: seen.map(p => `${p[0]},${p[1]}${p[2] ? '~' : ''}`).join(' ') }, look) })
    }
    return { w, h, scale, x, y, shapes }
  }

  return { DEFAULTS, gray, ink, views, trace, plan }
})
