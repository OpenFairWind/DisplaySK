/*
 * The editor's preview of the drawn widgets (wind, compass, graph, ...): the same
 * geometry as firmware/main/widgets.c, as SVG. Browser only; needs mdl.js.
 *
 *   Instruments.draw(w, env) -> SVG text for the inside of widget w (compiled JSON)
 *   Instruments.zoneArcs / zoneBar -> the zones of a dial or a bar
 *   Instruments.demo(path) -> a plausible value for a path (SI), or undefined
 *
 *   Instruments.plan(P, env) -> the shapes of a compiled plan (the drawing of a boat)
 *
 * env: { T: theme colors, night, get(path), hist(path) -> [{ t, v }] or null, now, fg, accent,
 *        color(c, slot): a color of the layout, or the theme's slot; pages, page (index), plans }
 * Everything that comes from the layout or from Signal K is escaped (esc) or a number.
 */
(function () {
  'use strict'

  const WARN = '#ffb000'
  const NUM = '"DejaVu Sans Condensed", "Arial Narrow", "Roboto Condensed", sans-serif'
  const TXT = '"DejaVu Sans", "Montserrat", sans-serif'
  const TEXT_PX = [48, 40, 28, 20]
  const NUM_PX = [220, 160, 120, 80]
  const D = Math.PI / 180

  const esc = s => String(s).replace(/[&<>"']/g, c => '&#' + c.charCodeAt(0) + ';')
  const n = v => Number.isFinite(v) ? Math.round(v * 100) / 100 : 0
  let ctx = null
  function width (t, f) {
    if (!ctx) ctx = document.createElement('canvas').getContext('2d')
    ctx.font = `${f.num ? 700 : 400} ${f.px}px ${f.num ? NUM : TXT}`
    return ctx.measureText(t).width
  }
  const lineH = f => f.px * (f.num ? 0.86 : 1.12)
  const T = px => ({ px, num: false })
  const fitText = (t, w, h) => TEXT_PX.map(T).find(f => lineH(f) <= h && width(t, f) <= w) || T(20)
  const fitNum = (t, w, h) => (/^[0-9.\-+ PS°:'NEW]*$/.test(t) && NUM_PX.map(px => ({ px, num: true })).find(f => lineH(f) <= h && width(t, f) <= w)) || fitText(t, w, h)
  const labelFont = h => T(h >= 240 ? 40 : h >= 140 ? 28 : 20)

  const line = (x1, y1, x2, y2, c, w) => `<line x1="${n(x1)}" y1="${n(y1)}" x2="${n(x2)}" y2="${n(y2)}" stroke="${c}" stroke-width="${n(w)}" stroke-linecap="round"/>`
  const poly = (pts, c) => `<polygon points="${pts.map(p => n(p[0]) + ',' + n(p[1])).join(' ')}" fill="${c}"/>`
  const rect = (x, y, w, h, c, r = 0, border = 0, bc = 'none', op = 1) => w <= 0 || h <= 0 ? '' :
    `<rect x="${n(x + border / 2)}" y="${n(y + border / 2)}" width="${n(Math.max(0, w - border))}" height="${n(Math.max(0, h - border))}" rx="${n(Math.min(r, w / 2, h / 2))}" fill="${c}" fill-opacity="${op}" stroke="${bc}" stroke-width="${border}"/>`
  const text = (t, f, c, x, y, al = 1, extra = '') => t === '' ? '' :
    `<text x="${n(x)}" y="${n(y)}" fill="${c}" font-family='${f.num ? NUM : TXT}' font-weight="${f.num ? 700 : 400}" font-size="${f.px}" text-anchor="${['start', 'middle', 'end'][al]}" dominant-baseline="central" ${extra}>${esc(t)}</text>`
  /* r is the outer radius, as in LVGL */
  function arc (cx, cy, r, a0, a1, c, w) {
    const m = r - w / 2
    if (m <= 0 || a1 - a0 < 0.5) return ''
    if (a1 - a0 >= 360) return `<circle cx="${n(cx)}" cy="${n(cy)}" r="${n(m)}" fill="none" stroke="${c}" stroke-width="${n(w)}"/>`
    return `<path d="M ${n(cx + m * Math.cos(a0 * D))} ${n(cy + m * Math.sin(a0 * D))} A ${n(m)} ${n(m)} 0 ${a1 - a0 > 180 ? 1 : 0} 1 ${n(cx + m * Math.cos(a1 * D))} ${n(cy + m * Math.sin(a1 * D))}" fill="none" stroke="${c}" stroke-width="${n(w)}"/>`
  }
  function pointer (cx, cy, a, rt, rb, hw, c) {
    const s = Math.sin(a * D); const k = Math.cos(a * D)
    return poly([[cx + rt * k, cy + rt * s], [cx + rb * k - hw * s, cy + rb * s + hw * k], [cx + rb * k + hw * s, cy + rb * s - hw * k]], c)
  }
  function ringText (t, f, c, cx, cy, r, a) {
    const s = Math.sin(a * D); const k = Math.cos(a * D)
    const rr = r - Math.abs(k) * width(t, f) * 0.5 - Math.abs(s) * lineH(f) * 0.42 - 6
    return text(t, f, c, cx + rr * k, cy + rr * s)
  }
  function ring (th, cx, cy, r, off) {
    let o = arc(cx, cy, r, 0, 360, th.line, 4)
    for (let a = 0; a < 360; a += 10) {
      const major = a % 30 === 0
      const s = Math.sin((a + off - 90) * D); const k = Math.cos((a + off - 90) * D)
      const e = r - 4 - (major ? r / 8 : r / 16)
      o += line(cx + (r - 4) * k, cy + (r - 4) * s, cx + e * k, cy + e * s, major ? th.fg : th.dim, major ? 5 : 2)
    }
    return o
  }
  const zoneColor = (th, z, def) => z === 3 ? th.port : z === 2 ? th.warn : z === 1 ? th.stbd : def
  const STATE = { nominal: 1, warn: 2, alarm: 3 }
  const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v))

  function zoneArcs (w, th, cx, cy, r, wd, lo, hi, a0, sweep) {
    let o = ''
    for (const [a, b, st] of [...(w.zones || [])].sort((x, y) => STATE[x[2]] - STATE[y[2]])) {
      const f0 = a === null ? 0 : clamp((a - lo) / (hi - lo), 0, 1); const f1 = b === null ? 1 : clamp((b - lo) / (hi - lo), 0, 1)
      if (f1 <= f0) continue
      const x = a0 + f0 * sweep; const y = a0 + f1 * sweep
      o += arc(cx, cy, r, Math.min(x, y), Math.max(x, y), zoneColor(th, STATE[st]), wd)
    }
    return o
  }
  function zoneBar (w, th, x, y, wd, ht) {
    let o = ''
    for (const [a, b, st] of [...(w.zones || [])].sort((p, q) => STATE[p[2]] - STATE[q[2]])) {
      const f0 = a === null ? 0 : clamp((a - w.min) / (w.max - w.min), 0, 1); const f1 = b === null ? 1 : clamp((b - w.min) / (w.max - w.min), 0, 1)
      if (f1 <= f0) continue
      o += w.vert ? rect(x, y + ht * (1 - f1), wd, ht * (f1 - f0), zoneColor(th, STATE[st])) : rect(x + wd * f0, y, wd * (f1 - f0), ht, zoneColor(th, STATE[st]))
    }
    return o
  }

  /* a number from a path in a unit: { ok, v, text, side } */
  function num (env, path, unit, dec) {
    const si = path ? env.get(path) : undefined
    const has = !!path
    const x = typeof si === 'boolean' ? +si : si
    if (typeof x !== 'number' || !Number.isFinite(x)) return { ok: false, has, v: 0, text: '--', side: 0 }
    const f = MDL.format(unit, dec, x)
    return { ok: f.text !== '--', has, v: MDL.toDisplay(unit, x), text: f.text, side: f.side }
  }
  const sideColor = (th, q, def) => !q.ok ? th.line : q.side < 0 ? th.port : q.side > 0 ? th.stbd : def

  /* points of a graph, display units, oldest first, 120 of them */
  function points (w, env) {
    const N = 120
    const u = w.unit || 'raw'
    const span = w.mins * 60000
    const live = env.hist(w.path)
    if (live) {
      const out = new Array(N).fill(null)
      for (const p of live) {
        const i = Math.floor((p.t - (env.now - span)) / span * N)
        if (i >= 0 && i < N) out[i] = MDL.toDisplay(u, p.v)
      }
      let last = null   // the editor hears only changes
      return out.map(v => v === null ? last : (last = v))
    }
    const q = num(env, w.path, u, 1)
    if (!q.ok) return []
    const amp = ['angle', 'bearing'].includes(u) ? 9 : Math.abs(q.v) * 0.16
    return Array.from({ length: N }, (_, i) => q.v + amp * (0.7 * Math.sin((i - N) / 9) + 0.3 * Math.sin((i - N) / 2.3)))
  }
  function scale (w, pts, fixed) {
    if (fixed) return [w.min, w.max]
    const ok = pts.filter(v => v !== null && Number.isFinite(v))
    if (!ok.length) return [0, 1]
    const lo = Math.min(...ok); const hi = Math.max(...ok)
    const least = 10 * Math.pow(10, -(w.dec === undefined ? 1 : w.dec)); const pad = (hi - lo) * 0.08; const mid = (lo + hi) / 2
    return hi - lo + 2 * pad < least ? [mid - least / 2, mid + least / 2] : [lo - pad, hi + pad]
  }
  function plot (w, pts, x, y, wd, ht, lo, hi, c) {
    const wrap = ['angle', 'bearing'].includes(w.unit)
    let d = ''; let prev = null
    pts.forEach((v, i) => {
      if (v === null || !Number.isFinite(v)) { prev = null; return }
      const px = x + wd * i / (pts.length - 1); const py = y + ht * (1 - clamp((v - lo) / (hi - lo), 0, 1))
      d += `${prev === null || (wrap && Math.abs(v - prev) > 180) ? 'M' : 'L'}${n(px)} ${n(py)}`
      prev = v
    })
    return d ? `<path d="${d}" fill="none" stroke="${c}" stroke-width="4" stroke-linejoin="round"/>` : ''
  }
  /* behind the number of a value: { svg, min, max } */
  function spark (w, env, x, y, wd, ht) {
    const pts = points(w, env)
    const [lo, hi] = scale(w, pts, false)
    return `<g opacity="0.5">${plot(w, pts, x, y, wd, ht, lo, hi, env.accent)}</g>`
  }

  /* ----------------------------------------------------------- widgets -- */

  const DRAW = {
    position (w, b, env, th, head) {
      const la = env.get(w.path); const lo = env.get((w.p || [])[0])
      const t = [MDL.coord(la, false), MDL.coord(lo, true)]
      const rh = (b.h - head.h) / 2
      const f = fitNum(t[1] !== '--' ? t[1] : t[0], b.w, rh)
      return head.svg + t.map((s, i) => text(s, f, s === '--' ? th.line : env.fg, b.x + b.w / 2, b.y + head.h + rh * (i + 0.5))).join('')
    },

    clock (w, b, env, th, head) {
      const c = MDL.clock(env.get(w.path), w.tz, w.fmt)
      const col = c ? env.fg : th.line
      const cx = b.x + b.w / 2; const y = b.y + head.h; const hh = b.h - head.h
      const time = c ? c.time : '--'; const date = c ? c.date : '--'
      if (w.fmt === 'date') return head.svg + text(date, fitText(date, b.w, hh), col, cx, y + hh / 2)
      let dh = 0; let o = head.svg
      if (w.fmt === 'datetime' && c) {
        const f = fitText(date, b.w, hh / 3)
        dh = lineH(f)
        o += text(date, f, th.dim, cx, b.y + b.h - dh / 2)
      }
      return o + text(time, fitNum(time, b.w, hh - dh), col, cx, y + (hh - dh) / 2)
    },

    compass (w, b, env, th) {
      const hdg = num(env, w.path, 'bearing', 0); const cog = num(env, w.p[0], 'bearing', 0); const wpt = num(env, w.p[1], 'bearing', 0)
      const r = Math.min(b.w, b.h) / 2 - 2; const cx = b.x + b.w / 2; const cy = b.y + b.h / 2
      let o = text(w.label || '', labelFont(b.h / 2), th.dim, b.x, b.y + 16, 0) + ring(th, cx, cy, r, -hdg.v)
      const fl = T(r >= 220 ? 40 : r >= 130 ? 28 : 20)
      ;['N', '30', '60', 'E', '120', '150', 'S', '210', '240', 'W', '300', '330'].forEach((s, i) => {
        const car = i % 3 === 0
        if (!car && r < 130) return
        o += ringText(s, car ? fl : T(r >= 220 ? 28 : 20), !hdg.ok ? th.line : i === 0 ? th.port : car ? th.fg : th.dim, cx, cy, r * 0.875 - 4, i * 30 - hdg.v - 90)
      })
      if (hdg.ok && cog.ok) o += pointer(cx, cy, cog.v - hdg.v - 90, r * 0.97, r * 0.82, r * 0.07, th.accent)
      if (hdg.ok && wpt.ok) o += pointer(cx, cy, wpt.v - hdg.v - 90, r * 0.97, r * 0.82, r * 0.07, th.stbd)
      o += pointer(cx, cy, -90, r * 0.84, r, r * 0.08, hdg.ok ? env.fg : th.line)
      return o + text(hdg.text, fitNum('000°', r * 0.95, r * 0.75), hdg.ok ? env.fg : th.line, cx, cy)
    },

    wind (w, b, env, th) {
      const u = w.unit || 'kn'; const dec = w.dec === undefined ? 1 : w.dec
      const [aws, twa, tws, hdg] = [num(env, w.p[0], u, dec), num(env, w.p[1], 'angle', 0), num(env, w.p[2], u, dec), num(env, w.p[3], 'bearing', 0)]
      const awa = num(env, w.path, 'angle', 0)
      const r = Math.min(b.w, b.h) / 2 - 2; const cx = b.x + b.w / 2; const cy = b.y + b.h / 2
      let o = ''
      if (w.tack) {
        const t0 = Math.max(0, w.tack - 20); const t1 = w.tack + 20
        o += arc(cx, cy, r, -90 - t1, -90 - t0, th.port, r / 9) + arc(cx, cy, r, -90 + t0, -90 + t1, th.stbd, r / 9)
      }
      o += ring(th, cx, cy, r, 0)
      if (r >= 130) for (let a = 30; a < 360; a += 30) o += ringText(String(a > 180 ? 360 - a : a), T(r >= 220 ? 28 : 20), th.dim, cx, cy, r * 0.875 - 4, a - 90)
      const fa = T(r >= 180 ? 28 : 20)
      for (const [q, k] of [[twa, 1], [awa, 0]]) {
        if (!q.ok) continue
        const a = q.v - 90
        o += pointer(cx, cy, a, r * (k ? 0.64 : 0.55), r * 0.98, r * (k ? 0.10 : 0.13), k ? th.accent : env.fg)
        if (r >= 100) o += text(k ? 'T' : 'A', fa, k ? th.on : th.bg, cx + r * 0.87 * Math.cos(a * D), cy + r * 0.87 * Math.sin(a * D))
      }
      const m = aws.has ? aws : awa
      o += text(m.text, fitNum(m.text.length < 4 ? '00.0' : m.text, r * 0.96, r * 0.6), sideColor(th, m, env.fg), cx, cy)
      o += text(aws.has ? 'AWS ' + (MDL.UNIT_LABELS[u] || '') : 'AWA', T(r >= 220 ? 28 : 20), th.dim, cx, cy + r * 0.32)
      if (aws.has) o += corner(b, th, env, cy, r, awa, 'AWA', false, false)
      return o + corner(b, th, env, cy, r, twa, 'TWA', true, false) + corner(b, th, env, cy, r, tws, 'TWS', false, true) + corner(b, th, env, cy, r, hdg, 'HDG', true, true)
    },

    heel (w, b, env, th, head) {
      const q = num(env, w.path, 'angle', 0)
      const z = q.ok ? MDL.zoneOf(w.zones, q.v) : 0
      const fine = b.h >= 260 ? 54 : 0
      const room = b.h - head.h - fine - 10
      const r = Math.min(b.w / 1.8, room); const cx = b.x + b.w / 2; const cy = b.y + b.h - 4 - r - (room - r) / 2
      let o = head.svg
      if (fine) {
        const fw = b.w * 0.42; const fy = b.y + head.h + 30 + (room - r) / 4
        o += rect(cx - fw, fy - 5, 2 * fw, 10, th.line, 5)
        for (let i = -5; i <= 5; i++) o += line(cx + i * fw / 5, fy - (i % 5 ? 9 : 16), cx + i * fw / 5, fy + (i % 5 ? 9 : 16), th.dim, i % 5 ? 2 : 4)
        if (q.ok) o += `<circle cx="${n(cx + clamp(q.v / 5, -1, 1) * fw)}" cy="${n(fy)}" r="13" fill="${sideColor(th, q, env.fg)}"/>`
      }
      const band = Math.floor(r / 14) + 4; const nz = (w.zones || []).length
      o += arc(cx, cy, r, 90, 150, th.port, band) + arc(cx, cy, r, 30, 90, th.stbd, band)
      if (nz) o += zoneArcs(w, th, cx, cy, r - band - 3, band, -w.max, w.max, 150, -120)
      const step = w.max <= 15 ? 5 : w.max <= 50 ? 10 : 30
      const fl = T(r >= 220 ? 28 : 20); const inr = r - band * (nz ? 2 : 1) - 6
      for (let t = -Math.floor(w.max / step) * step; t <= w.max; t += step) {
        const s = Math.sin((90 - t / w.max * 60) * D); const k = Math.cos((90 - t / w.max * 60) * D)
        o += line(cx + inr * k, cy + inr * s, cx + (inr - r / 14) * k, cy + (inr - r / 14) * s, th.fg, 4)
        const rr = inr - r / 14 - lineH(fl) * 0.6
        o += text(String(Math.abs(t)), fl, th.dim, cx + rr * k, cy + rr * s)
      }
      if (q.ok) o += pointer(cx, cy, 90 - clamp(q.v, -w.max, w.max) / w.max * 60, r, r * 0.74, r * 0.055, env.fg)
      return o + text(q.text, fitNum('00°S', r * 0.9, r * 0.5), z >= 2 ? zoneColor(th, z) : sideColor(th, q, env.fg), cx, cy + r * 0.3)
    },

    horizon (w, b, env, th) {
      const roll = num(env, w.path, 'angle', 0); const pitch = num(env, w.p[0], 'deg', 0)
      const r = Math.min(b.w, b.h) / 2 - 2; const cx = b.x + b.w / 2; const cy = b.y + b.h / 2
      let o = ''
      if (!roll.ok && !pitch.ok) {
        o = arc(cx, cy, r, 0, 360, th.line, 6) + text('--', fitNum('--', r, r), th.line, cx, cy)
      } else {
        const px = r / 30; const p = clamp(pitch.v * px, -r * 0.92, r * 0.92)
        let g = rect(-2 * r, -2 * r, 4 * r, 4 * r, th.sky) + rect(-2 * r, p, 4 * r, 4 * r, th.land) + line(-r, p, r, p, th.fg, 4)
        for (let t = -20; t <= 20; t += 5) {
          const q = p - t * px; const l = r * (t % 10 ? 0.12 : 0.24)
          if (t && q * q + l * l <= r * r * 0.6) g += line(-l, q, l, q, th.fg, 3)
        }
        o = `<svg x="${n(cx - r)}" y="${n(cy - r)}" width="${n(2 * r)}" height="${n(2 * r)}" viewBox="${n(-r)} ${n(-r)} ${n(2 * r)} ${n(2 * r)}" style="border-radius:50%;clip-path:circle(50%)"><g transform="rotate(${n(-roll.v)})">${g}</g></svg>`
        o += arc(cx, cy, r, 0, 360, th.line, 6)
        for (let t = -60; t <= 60; t += 10) {
          const k = Math.cos((t - 90) * D); const s = Math.sin((t - 90) * D); const l = t % 30 ? r * 0.06 : r * 0.11
          o += line(cx + (r - 6) * k, cy + (r - 6) * s, cx + (r - 6 - l) * k, cy + (r - 6 - l) * s, th.fg, 3)
        }
        o += pointer(cx, cy, -90 - roll.v, r * 0.88, r * 0.76, r * 0.05, th.warn)
        o += line(cx - r * 0.42, cy, cx - r * 0.14, cy, th.warn, 8) + line(cx + r * 0.14, cy, cx + r * 0.42, cy, th.warn, 8) + `<circle cx="${n(cx)}" cy="${n(cy)}" r="6" fill="${th.warn}"/>`
      }
      return o + text(w.label || '', labelFont(b.h / 2), th.dim, b.x, b.y + 16, 0) +
        corner(b, th, env, cy, r, roll, 'HEEL', false, true) + corner(b, th, env, cy, r, pitch, 'PITCH', true, true)
    },

    graph (w, b, env, th) {
      const u = w.unit || 'raw'; const dec = w.dec === undefined ? 1 : w.dec
      const q = num(env, w.path, u, dec); const z = q.ok ? MDL.zoneOf(w.zones, q.v) : 0
      const f = labelFont(w.h); const fs = T(20); const hh = lineH(f) + 6; const fh = lineH(fs)
      const pts = points(w, env)
      const [lo, hi] = scale(w, pts, w.min !== undefined && w.max !== undefined)
      const ul = MDL.UNIT_LABELS[u] || ''
      let o = text([w.label, ul].filter(Boolean).join('  '), f, th.dim, b.x, b.y + hh / 2 - 3, 0)
      o += text(q.text, f, z >= 2 ? zoneColor(th, z) : sideColor(th, q, th.fg), b.x + b.w, b.y + hh / 2 - 3, 2)
      const ls = lo.toFixed(dec); const hs = hi.toFixed(dec)
      const foot = b.h >= 180 ? fh + 4 : 0
      const x = b.x + Math.max(width(ls, fs), width(hs, fs)) + 12; const y = b.y + hh + 4
      const wd = b.x + b.w - x - 4; const ht = b.y + b.h - y - foot - 4
      if (wd < 20 || ht < 20) return o
      for (const [a, e, st] of w.zones || []) {
        const f0 = a === null ? 0 : clamp((a - lo) / (hi - lo), 0, 1); const f1 = e === null ? 1 : clamp((e - lo) / (hi - lo), 0, 1)
        o += rect(x, y + ht * (1 - f1), wd, ht * (f1 - f0), zoneColor(th, STATE[st]), 0, 0, 'none', 0.3)
      }
      for (let i = 0; i <= 2; i++) o += line(x, y + ht * i / 2, x + wd, y + ht * i / 2, th.line, 2)
      o += text(hs, fs, th.dim, x - 10, y + fh / 2 - 4, 2) + text(ls, fs, th.dim, x - 10, y + ht - fh / 2 + 4, 2)
      if (foot) o += text(`-${w.mins} min`, fs, th.dim, x, b.y + b.h - fh / 2, 0) + text('now', fs, th.dim, x + wd, b.y + b.h - fh / 2, 2)
      return o + plot(w, pts, x, y, wd, ht, lo, hi, env.accent)
    },

    select (w, b, env, th, head) {
      return head.svg + buttons(w, b, th, w.opts, MDL.selectIndex(w, env.get(w.path)))
    },

    timer (w, b, env, th, head) {
      const bh = clamp(b.h * 0.3, 48, 110); const room = b.h - bh - head.h
      const t = `${w.mins}:00`
      return head.svg + text(t, fitNum(t, b.w, room), env.fg, b.x + b.w / 2, b.y + head.h + room / 2) + buttons(w, b, th, ['START', 'SYNC', 'RESET'], -1)
    },

    battery (w, b, env, th, head) {
      const soc = num(env, w.path, '%', 0)
      const z = !soc.ok ? 0 : (w.zones || []).length ? MDL.zoneOf(w.zones, soc.v) : soc.v <= 20 ? 3 : soc.v <= 40 ? 2 : 0
      const cells = []
      for (const [i, u, dec, suf] of [[0, 'V', 1, ' V'], [1, 'A', 1, ' A'], [2, 'C', 0, ' °C']]) {
        const q = num(env, w.p[i], u, dec)
        if (q.ok) cells.push([q.text + suf, i === 1 && q.v > 0 ? th.stbd : env.fg])
      }
      const left = env.get(w.p[3])
      if (typeof left === 'number' && left > 0 && left < 360000) cells.push([`${Math.floor(left / 3600)} h ${String(Math.floor(left / 60) % 60).padStart(2, '0')}`, env.fg])
      const since = sinceText(w, env, w.path, 100, '%')
      let sh = since ? lineH(T(20)) + 4 : 0
      if (b.h - head.h - 6 - sh < 60) sh = 0
      const h = b.h - head.h - 6 - sh; const y = b.y + head.h + 6
      const fh = h >= 200 ? 52 : h >= 90 ? 36 : 0
      let rows = cells.length > 2 && b.w < 520 ? 2 : 1
      if (!cells.length || h - fh * rows < 40) rows = h - fh < 40 || !cells.length ? 0 : 1
      const nub = b.w * 0.025 + 4; const bw = b.w - nub; const bh = Math.min(h - fh * rows, bw * 0.6)
      const f = soc.ok ? clamp(soc.v / 100, 0, 1) : 0; const edge = b.x + 9 + (bw - 18) * f
      let o = head.svg + rect(b.x + bw - 2, y + bh * 0.3, nub, bh * 0.4, th.line, 4) + rect(b.x, y, bw, bh, th.bg, 14, 5, th.line)
      o += rect(b.x + 9, y + 9, (bw - 18) * f, bh - 18, zoneColor(th, z, th.stbd), 8)
      const t = soc.ok ? soc.text + '%' : '--'; const fp = fitNum(t, bw - 40, bh - 10)
      const id = 'clip-' + esc(w.id)
      o += `<clipPath id="${id}"><rect x="${n(b.x)}" y="${n(y)}" width="${n(edge - b.x)}" height="${n(bh)}"/></clipPath>`
      o += text(t, fp, soc.ok ? env.fg : th.line, b.x + bw / 2, y + bh / 2) + `${f ? rect(Math.max(b.x + 9, b.x + bw / 2 - bw * 0.4), y + 14, Math.max(0, Math.min(edge, b.x + bw / 2 + bw * 0.4) - Math.max(b.x + 9, b.x + bw / 2 - bw * 0.4)), bh - 28, zoneColor(th, z, th.stbd)) : ''}<g clip-path="url(#${id})">${text(t, fp, th.bg, b.x + bw / 2, y + bh / 2)}</g>`
      if (sh) o += text(since, T(20), th.dim, b.x + b.w / 2, b.y + b.h - sh / 2)
      const amps = num(env, w.p[1], 'A', 1)
      if (amps.ok && amps.v > 0.05 && bh >= 40) {   // charging
        const u = Math.min(34, bh * 0.3); const x = b.x + bw - 16 - u * 0.5; const m = y + bh / 2
        const bolt = c => poly([[x + u * 0.15, m - u], [x - u * 0.45, m + u * 0.18], [x + u * 0.1, m + u * 0.18]], c) + poly([[x - u * 0.15, m + u], [x + u * 0.45, m - u * 0.18], [x - u * 0.1, m - u * 0.18]], c)
        // two colors, where the charge is behind it and where it is not
        o += `<clipPath id="${id}-r"><rect x="${n(edge)}" y="${n(y)}" width="${n(Math.max(0, b.x + bw - edge))}" height="${n(bh)}"/></clipPath><g clip-path="url(#${id}-r)">${bolt(th.warn)}</g><g clip-path="url(#${id})">${bolt(th.bg)}</g>`
      }
      if (!rows || !fh) return o
      const per = Math.ceil(cells.length / rows); const cw = b.w / per
      const fc = TEXT_PX.slice(fh >= 52 ? 1 : 2).map(T).find(ff => cells.every(c => width(c[0], ff) + 10 <= cw)) || T(20)
      cells.forEach((c, i) => { o += text(c[0], fc, c[1], b.x + cw * (i % per + 0.5), y + bh + fh * (Math.floor(i / per) + 0.5)) })
      return o
    },

    autopilot (w, b, env, th, head) {
      const p = MDL.pilotState(w, env.get)
      const fl = labelFont(w.h); const hh = head.h || lineH(fl)
      const n = w.opts.length; const rows = w.tacks ? 3 : 2; const rh = clamp(b.h * (w.tacks ? 0.16 : 0.2), 40, 110)
      const rowY = r => b.y + b.h - rh * (rows - r) - 10 * (rows - r - 1)
      const room = rowY(0) - b.y - hh - 6; const fh = room >= 170 ? 48 : room >= 96 ? 28 : 0; const nh = room - 2 * fh
      const fs = T(fh === 48 ? 40 : 20); const cx = b.x + b.w / 2; const top = b.y + hh
      const q = p.num === undefined ? { text: '--', side: 0 } : MDL.format(p.wind ? 'angle' : 'bearing', 0, p.num)
      let o = head.svg + text(p.name, fl, !p.known ? th.line : p.engaged ? th.stbd : env.fg, b.x + b.w, b.y + hh / 2, 2)
      if (fh) o += text(!p.engaged ? 'HEADING' : p.wind ? 'WIND TARGET' : 'TARGET', fs, th.dim, cx, top + fh / 2)
      o += text(q.text, fitNum(q.text, b.w, nh), p.num === undefined ? th.line : q.side < 0 ? th.port : q.side > 0 ? th.stbd : env.fg, cx, top + fh + nh / 2)
      if (fh && w.text) o += text(w.text, fitText(w.text, b.w, fh), th.warn, cx, rowY(0) - 6 - fh / 2)
      else if (fh && p.engaged && p.heading !== undefined) o += text('HDG ' + MDL.format('bearing', 0, p.heading).text, fs, th.dim, cx, rowY(0) - 6 - fh / 2)
      const row = (r, names, lit, off, safe) => {
        const bw = (b.w - 10 * (names.length - 1)) / names.length
        return names.map((t, i) => {
          const x = b.x + i * (bw + 10); const on = i === lit; const s = safe && i === 0
          return rect(x, rowY(r), bw, rh, on ? th.accent : th.panel, 14, s ? 5 : 3, s ? th.port : on ? th.accent : th.line) +
            text(t, r === 0 ? fitText('+10', bw - 16, rh - 4) : words, on ? th.on : off ? th.line : th.fg, x + bw / 2, rowY(r) + rh / 2)
        }).join('')
      }
      const tack = w.tacks ? ['TACK PORT', 'TACK STBD'] : []; const last = ['STANDBY', ...w.opts]
      const wide = k => (b.w - 10 * (k - 1)) / k - 16
      const words = T(Math.min(40, ...last.map(t => fitText(t, wide(n + 1), rh - 4).px), ...tack.map(t => fitText(t, wide(2), rh - 4).px)))
      o += row(0, ['-10', '-1', '+1', '+10'], -1, !p.engaged)
      if (w.tacks) o += row(1, tack, -1, !p.engaged)
      return o + row(rows - 1, last, !p.known ? -1 : p.engaged ? (p.opt < 0 ? -1 : p.opt + 1) : 0, false, true)
    },

    alert (w, b, env, th) {
      const state = env.get(w.path); const msg = env.get(w.p[0])
      const level = state === null ? 0 : MDL.alertLevel(state)
      const bad = level >= 2; const pad = 12
      let o = bad || !w.bg ? rect(b.x, b.y, b.w, b.h, bad ? zoneColor(th, level) : th.panel, 14, bad ? 0 : 3, th.line) : ''
      const fl = labelFont(w.h); const lh = w.label ? lineH(fl) : 0
      o += text(w.label || '', fl, bad ? th.bg : th.dim, b.x + pad, b.y + pad + lh / 2, 0)
      const room = b.h - 2 * pad - lh; const m = bad && typeof msg === 'string' ? msg.slice(0, 63) : ''; const mh = m ? room / 2 : 0
      const t = bad ? String(state).toUpperCase() : level === 0 ? 'OK' : '--'
      o += text(t, fitText(t, b.w - 2 * pad, room - mh), bad ? th.bg : level < 0 ? th.line : th.stbd, b.x + b.w / 2, b.y + pad + lh + (room - mh) / 2)
      if (!m) return o
      let lines = []; let f = T(20)
      for (const px of [40, 28, 20]) {
        f = T(px); lines = ['']
        for (const word of m.split(' ')) {
          const next = lines[lines.length - 1] ? lines[lines.length - 1] + ' ' + word : word
          if (width(next, f) <= b.w - 2 * pad || !lines[lines.length - 1]) lines[lines.length - 1] = next; else lines.push(word)
        }
        if (lines.length * lineH(f) <= mh) break
      }
      lines.forEach((l, i) => { o += text(l, f, th.bg, b.x + b.w / 2, b.y + b.h - pad - mh / 2 + (i - (lines.length - 1) / 2) * lineH(f)) })
      return o
    },

    tabs (w, b, env, th) {
      const names = w.pages.map(i => (env.pages[i] || {}).title || '')
      const bw = b.w / names.length
      const f = T(Math.min(40, ...names.map(t => fitText(t, bw - 12, b.h - 8).px)))
      let o = line(b.x, b.y + b.h - 2, b.x + b.w, b.y + b.h - 2, th.line, 2)
      names.forEach((t, i) => {
        const x = b.x + i * bw; const on = w.pages[i] === env.page
        if (on) o += rect(x + 4, b.y + b.h - 6, bw - 8, 6, th.accent, 3)
        o += text(t, f, on ? th.fg : th.dim, x + bw / 2, b.y + (b.h - 6) / 2)
      })
      return o
    },

    switch (w, b, env, th) {
      const cur = MDL.switchState(w, env.get(w.path)); const on = cur === 1
      const label = w.label || ''; const t = cur < 0 ? '--' : w.opts ? w.opts[cur] : on ? 'ON' : 'OFF'
      let ph; let pw; let px; let py; let o
      if (b.h < 90) {
        ph = Math.min(64, b.h); pw = Math.min(b.w * 0.5, ph * 2.4)
        px = label ? b.x + b.w - pw : b.x + (b.w - pw) / 2; py = b.y + (b.h - ph) / 2
        o = text(label, fitText(label, b.w - pw - 12, Math.min(34, b.h)), th.fg, b.x, b.y + b.h / 2, 0)
      } else {
        const lh = label ? (b.h >= 160 ? 40 : 28) : 0; const room = b.h - lh - (lh ? 8 : 0)
        ph = Math.min(90, room); pw = Math.min(b.w, ph * 2.4)
        px = b.x + (b.w - pw) / 2; py = b.y + b.h - room + (room - ph) / 2
        o = text(label, fitText(label, b.w, lh), th.fg, b.x + b.w / 2, b.y + lh / 2)
      }
      const c = [env.color(w.offcolor, w.swatch ? 'fg' : 'panel'), env.color(w.oncolor, w.swatch ? 'port' : 'accent')]
      if (w.swatch) {
        const r = Math.min(ph / 2, pw / 4 - 4)
        for (let i = 0; i < 2; i++) {
          const cx = px + pw * (i ? 0.75 : 0.25); const cy = py + ph / 2; const q = r - 9
          if (i === cur) o += rect(cx - r, cy - r, 2 * r, 2 * r, 'none', r, 4, th.fg)
          o += rect(cx - q, cy - q, 2 * q, 2 * q, c[i], q, 2, th.line)
        }
        return o
      }
      o += rect(px, py, pw, ph, on ? c[1] : c[0], ph / 2, 3, on ? c[1] : th.line)
      if (cur < 0) return o + text(t, fitText(t, pw, ph), th.line, px + pw / 2, py + ph / 2)
      const k = ph - 14
      return o + rect(on ? px + pw - 7 - k : px + 7, py + 7, k, k, on ? th.on : th.dim, k / 2) +
        text(t, fitText(t, pw - k - 34, ph - 6), on ? th.on : th.dim, on ? px + (pw - k) / 2 : px + (pw + k) / 2, py + ph / 2)
    },

    stepper (w, b, env, th, head) {
      const q = num(env, w.path, w.unit || 'raw', w.dec === undefined ? 1 : w.dec)
      const lh = w.label ? head.h + 4 : 0; const room = b.h - lh
      const h = Math.min(110, room); const y = b.y + lh + (room - h) / 2; const bw = Math.min(b.w * 0.28, h * 1.2)
      let o = head.svg
      for (const x of [b.x, b.x + b.w - bw]) {
        const l = Math.min(bw, h) * 0.22; const cx = x + bw / 2; const cy = y + h / 2; const c = q.ok ? th.fg : th.line
        o += rect(x, y, bw, h, th.panel, 14, 3, th.line) + line(cx - l, cy, cx + l, cy, c, 6) + (x > b.x ? line(cx, cy - l, cx, cy + l, c, 6) : '')
      }
      const u = MDL.UNIT_LABELS[w.unit || 'raw'] || ''; const fu = T(h >= 70 ? 28 : 20); const uw = u ? width(u, fu) + 8 : 0
      const f = fitNum(q.text, b.w - 2 * bw - 20 - uw, h); const nw = width(q.text, f); const x0 = b.x + (b.w - nw - uw) / 2
      return o + text(q.text, f, q.ok ? env.fg : th.line, x0, y + h / 2, 0) + text(u, fu, th.dim, x0 + nw + 8, y + h / 2 + lineH(f) * 0.2, 0)
    },

    dimmer (w, b, env, th, head) {
      const q = num(env, w.path, '%', 0); let cur = MDL.switchState(null, env.get(w.p[0]))
      if (cur < 0 && q.ok) cur = q.v > 0 ? 1 : 0
      const on = cur === 1; const lh = w.label ? head.h + 4 : 0; const hh = b.h - lh; const top = b.y + lh
      let o; let s; let t
      if (w.vert) {
        const f = b.w < 130 ? 20 : labelFont(w.h).px
        o = text(w.label || '', T(Math.min(f, fitText(w.label || '', b.w, lineH(T(f)) + 1).px)), th.dim, b.x + b.w / 2, b.y + lineH(T(f)) / 2)
        const bh = clamp(hh * 0.2, 44, 72); const tw = Math.min(160, b.w); const x = b.x + (b.w - tw) / 2
        s = [x, top + hh - bh, tw, bh]; t = [x, top, tw, hh - bh - 10]
      } else {
        const h = Math.min(110, hh); const y = top + (hh - h) / 2; const bw = Math.min(130, b.w * 0.28)
        o = head.svg
        s = [b.x, y, bw, h]; t = [b.x + bw + 10, y, b.w - bw - 10, h]
      }
      o += rect(...s, on ? th.accent : th.panel, 14, 3, on ? th.accent : th.line)
      o += text(cur < 0 ? '--' : on ? 'ON' : 'OFF', fitText('OFF', s[2] - 12, s[3] - 4), on ? th.on : cur < 0 ? th.line : th.fg, s[0] + s[2] / 2, s[1] + s[3] / 2)
      const f = q.ok ? clamp(q.v / 100, 0, 1) : 0; const iw = t[2] - 16; const ih = t[3] - 16
      o += rect(...t, th.panel, 14, 3, th.line)
      o += w.vert ? rect(t[0] + 8, t[1] + 8 + ih * (1 - f), iw, ih * f, on ? th.accent : th.line, 8) : rect(t[0] + 8, t[1] + 8, iw * f, ih, on ? th.accent : th.line, 8)
      return o + text(q.ok ? q.text + '%' : '--', fitText('100%', t[2] - 16, t[3] - 8), q.ok ? env.fg : th.line, t[0] + t[2] / 2, t[1] + t[3] / 2)
    },

    card (w, b, env, th, head) {
      const hh = head.h ? head.h + 4 : 0
      const rows = [w.path, ...(w.p || [])].map((p, i) => {
        const v = env.get(p); const u = MDL.UNIT_LABELS[w.units[i]] || ''
        if (typeof v === 'boolean') return [v ? 'ON' : 'OFF', true]
        if (typeof v === 'string' && v) return [v.slice(0, 31), true]
        const q = num(env, p, w.units[i], w.decs[i])
        return [q.ok && u ? q.text + (u === '%' ? '' : ' ') + u : q.text, q.ok]
      })
      const rh = (b.h - hh) / rows.length
      const f = T(Math.min(...rows.map(r => fitText(r[0], b.w, rh).px)))
      return head.svg + rows.map((r, i) => text(r[0], f, r[1] ? env.fg : th.line, b.x + b.w / 2, b.y + hh + rh * (i + 0.5))).join('')
    },

    flow (w, b, env, th) {
      const q = num(env, w.path, 'raw', 0); const cur = q.ok && q.v !== 0 && Math.abs(q.v) >= w.idle ? Math.sign(q.v) : 0
      const vert = ['up', 'down'].includes(w.dir); const cx = b.x + b.w / 2; const cy = b.y + b.h / 2; const r = 7
      const len = (vert ? b.h : b.w) - 2 * r - 2; const a0 = (vert ? b.y : b.x) + r + 1; const c = cur ? env.accent : th.line
      if (len < 4) return ''
      const at = (p, q2) => vert ? [cx + q2, p] : [p, cy + q2]
      let o = line(...at(a0, 0), ...at(a0 + len, 0), c, 4)
      for (const p of [a0, a0 + len]) o += rect(at(p, 0)[0] - r, at(p, 0)[1] - r, 2 * r, 2 * r, c, r)
      if (!cur) return o
      const way = (['right', 'down', undefined].includes(w.dir) ? 1 : -1) * cur; const hw = Math.min(11, (vert ? b.w : b.h) / 2)
      const k = Math.floor(len / 48) + 1; const seq = Math.floor(env.now / 200) % 5
      for (let i = 0; i < k; i++) {
        let p = (i * len / k + seq * (len / k) / 5) % len
        p = a0 + (way < 0 ? len - p : p)
        if (p >= a0 + 14 && p <= a0 + len - 14) o += poly([at(p + way * 10, 0), at(p - way * 8, -hw), at(p - way * 8, hw)], th.fg)
      }
      return o
    },

    tank (w, b, env, th) {
      const q = num(env, w.path, '%', 0); const z = q.ok ? MDL.zoneOf(w.zones, q.v) : 0
      const path = (w.p || [])[0]; const m3 = path ? env.get(path) : undefined
      const cap = w.cap || (typeof m3 === 'number' && m3 > 0 ? m3 * 1000 : 0)
      const fl = labelFont(w.h); const hh = lineH(fl)
      let o = text(w.label || '', fl, th.dim, b.x, b.y + hh / 2, 0) + text(q.ok ? q.text + '%' : '--', fl, !q.ok ? th.line : z >= 2 ? zoneColor(th, z) : env.fg, b.x + b.w, b.y + hh / 2, 2)
      let y = b.y + hh + 4; const room = b.h - hh - 4; const fs = T(room >= 130 ? 28 : 20); const lh = lineH(fs) + 2
      const litres = cap > 0 && room >= lh + 12
      const st = sinceText(w, env, w.path, cap || 100, cap ? ' l' : '%'); const since = st && room >= lh * (litres ? 2 : 1) + 12
      const bh = Math.min(48, room - lh * (litres + !!since) - 6)
      if (litres) { o += text(`${q.ok ? Math.round(q.v / 100 * cap) : '--'} / ${Math.round(cap)} l`, fs, env.fg, b.x, y + lh / 2, 0); y += lh }
      const r = bh / 2 > 8 ? 8 : bh / 2
      o += rect(b.x, y, b.w, bh, th.line, r) + rect(b.x, y, b.w * (q.ok ? clamp(q.v / 100, 0, 1) : 0), bh, zoneColor(th, z, env.accent), r)
      return since ? o + text(st, fs, th.dim, b.x, y + bh + 4 + lh / 2, 0) : o
    },

    boat (w, b, env, th, head) {
      const P = (env.plans || []).find(p => p.id === w.plan)
      if (!P) return head.svg + text('--', T(48), th.line, b.x + b.w / 2, b.y + b.h / 2)
      const k = Math.min(b.w / P.w, (b.h - head.h) / P.h)
      const x = b.x + (b.w - P.w * k) / 2; const y = b.y + head.h + (b.h - head.h - P.h * k) / 2
      return head.svg + `<svg x="${n(x)}" y="${n(y)}" width="${n(P.w * k)}" height="${n(P.h * k)}" viewBox="0 0 ${n(P.w)} ${n(P.h)}">${plan(P, env, k)}</svg>`
    }
  }

  /* used or added since the start: the display remembers its first value, the editor what it has heard */
  function sinceText (w, env, path, scale, unit) {
    if (!w.since) return ''
    const h = env.hist(path); const v = env.get(path)
    if (h && (!h.length || typeof v !== 'number')) return ''
    const d = h ? (v - h[0].v) * scale : -0.12 * scale
    return `Since start ${Math.abs(d) < 0.5 ? '0' : (d > 0 ? '+' : '') + d.toFixed(0)}${unit}`
  }

  /* one shape of a compiled plan, in plan units; k: pixels per unit (for the size of texts) */
  function shapeSvg (s, env, k) {
    const on = s.state ? MDL.switchState(null, env.get(s.state)) === 1 : false
    if (s.k === 'text') return text(s.text, T((s.font || 20) / k), env.color(on ? s.on : s.fill, 'dim'), s.pts[0], s.pts[1], s.align === 'left' ? 0 : s.align === 'right' ? 2 : 1)
    const closed = s.k === 'poly'
    const xy = MDL.planFlatten(s.pts, s.s || '', closed)
    let p = ''
    for (let i = 0; i < xy.length; i += 2) p += `${n(xy[i])},${n(xy[i + 1])} `
    const fill = closed && (on || s.fill) ? env.color(on ? s.on : s.fill, 'accent') : 'none'
    const stroke = !closed ? env.color(on ? s.on : s.stroke, 'fg') : s.stroke ? env.color(s.stroke, 'fg') : 'none'
    return `<${closed ? 'polygon' : 'polyline'} points="${p.trim()}" fill="${fill}" stroke="${stroke}" stroke-width="${n(s.sw || 0)}" stroke-linejoin="round" stroke-linecap="round"/>`
  }
  const plan = (P, env, k = 1) => P.shapes.map(s => shapeSvg(s, env, k)).join('')

  function corner (b, th, env, cy, r, q, label, right, bottom) {
    if (!q.has) return ''
    const lh = lineH(T(20))
    let f = T(20)
    for (const px of TEXT_PX) {
      const hh = lh + lineH(T(px)); const dy = bottom ? b.y + b.h - hh - cy : cy - (b.y + hh)
      const room = b.w / 2 - (dy >= r ? 0 : dy <= 0 ? r : Math.sqrt(r * r - dy * dy))
      if (width(q.text, T(px)) + 6 <= room) { f = T(px); break }
    }
    const x = right ? b.x + b.w : b.x; const y = bottom ? b.y + b.h - lh - lineH(f) : b.y
    return text(label, T(20), th.dim, x, y + lh / 2, right ? 2 : 0) + text(q.text, f, sideColor(th, q, env.fg), x, y + lh + lineH(f) / 2, right ? 2 : 0)
  }

  function buttons (w, b, th, names, cur) {
    const k = names.length; let gap = 10; let top = b.y; let hh = b.h; let col = false
    if (w.t === 'timer') { hh = clamp(b.h * 0.3, 48, 110); top = b.y + b.h - hh } else {
      const lh = w.label ? lineH(labelFont(w.h)) + 6 : 0
      top += lh; hh -= lh
      col = hh > b.w * 0.8 || names.some(t => hh / k >= 34 && width(t, T(20)) + 12 > b.w / k)
      if (col && hh / k < 60) gap = 4
    }
    const bw = col ? b.w : (b.w - gap * (k - 1)) / k; const bh = col ? (hh - gap * (k - 1)) / k : hh
    const f = T(Math.min(...names.map(t => fitText(t, bw - 16, Math.min(bh - 4, 46)).px)))
    return names.map((t, i) => {
      const x = col ? b.x : b.x + i * (bw + gap); const y = col ? top + i * (bh + gap) : top; const on = i === cur
      return rect(x, y, bw, bh, on ? th.accent : th.panel, 14, 3, on ? th.accent : th.line) + text(t, f, on ? th.on : th.fg, x + bw / 2, y + bh / 2)
    }).join('')
  }

  /* the theme with the colors that are not theme slots, as widgets.c takes them */
  function palette (theme, night, tint) {
    return Object.assign({}, theme, { warn: tint(WARN), sky: night ? theme.bg : tint('#1c6fb8'), land: tint('#7a4a1e'), on: night ? theme.bg : theme.fg })
  }

  function draw (w, env) {
    const pad = w.h >= 140 ? 14 : 8
    const b = { x: pad, y: pad, w: w.w - 2 * pad, h: w.h - 2 * pad }
    if (w.t === 'flow' || w.t === 'boat') Object.assign(b, { x: 0, y: 0, w: w.w, h: w.h })   // these fill their box
    else if (b.w < 40 || b.h < 24) return ''
    const f = labelFont(w.h); const hh = w.label ? lineH(f) : 0
    const head = { h: hh, svg: w.label ? text(w.label, f, env.T.dim, b.x, b.y + hh / 2, 0) : '' }
    return DRAW[w.t] ? DRAW[w.t](w, b, env, env.T, head) : ''
  }

  const DEMO = [
    ['.capacity', 0.12], ['.currentLevel', 0.62], ['.dimmingLevel', 0.7], ['.lineNeutralVoltage', 231], ['.frequency', 50], ['.realPower', 840], ['.single.current', 3.7],
    ['autopilot.state', 'auto'], ['autopilot.target.headingMagnetic', 215 * D], ['autopilot.target.windAngleApparent', -35 * D], ['autopilot.target', 215 * D],
    ['angleApparent', -34 * D], ['angleTrueWater', -52 * D], ['angleTrueGround', -52 * D], ['wind.speedApparent', 9.4], ['wind.speedTrue', 7.6],
    ['headingMagnetic', 212 * D], ['headingTrue', 212 * D], ['courseOverGroundTrue', 221 * D], ['courseOverGroundMagnetic', 221 * D], ['earingTrue', 254 * D],
    ['.latitude', 40.853333], ['.longitude', 14.26812], ['.roll', 14 * D], ['.pitch', 4 * D],
    ['tateOfCharge', 0.84], ['.voltage', 13.2], ['.current', -6.4], ['.temperature', 295.15], ['.timeRemaining', 51000],
    ['datetime', '2026-07-14T10:42:07.000Z'], ['.state', true]
  ]
  function demo (path) {
    if (/^notifications\..*\.state$/.test(path)) return 'normal'
    const e = DEMO.find(([end]) => String(path).endsWith(end))
    if (e) return e[1]
  }

  window.Instruments = { draw, plan, shapeSvg, palette, spark, zoneArcs, zoneBar, zoneColor, demo, types: Object.keys(DRAW) }
})()
