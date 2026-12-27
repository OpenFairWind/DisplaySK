// Tests with a fake Signal K app: `node test.js`
const assert = require('assert')
const fs = require('fs')
const os = require('os')
const path = require('path')
const mdl = require('./public/mdl.js')
const factory = require('./index')

const EXAMPLE = fs.readFileSync(__dirname + '/examples/default.mdl', 'utf8')

/* ------------------------------------------------------------- compiler -- */
const ex = mdl.compile(EXAMPLE)
assert.strictEqual(ex.layout.pages.length, 4)
assert.deepStrictEqual(ex.warnings, [])
const sail = ex.layout.pages[0].widgets
assert.deepStrictEqual(sail.map(w => [w.y, w.h]), [[0, 320], [320, 320], [640, 320], [960, 320]])
assert.strictEqual(sail[0].sep, true)
assert.strictEqual(sail[3].sep, undefined)
const boat = ex.layout.pages[3].widgets
assert.deepStrictEqual(boat.find(w => w.id === 'soc'), {
  id: 'soc', t: 'bar', label: 'HOUSE', path: 'electrical.batteries.house.stateOfCharge', unit: '%', dec: 0, min: 0, max: 100,
  x: 12, y: 543, w: 696, h: 234, bg: 'panel', radius: 16
})
assert.deepStrictEqual(boat.find(w => w.id === 'horn').ev, ['press', 'release'])
assert.deepStrictEqual(ex.actions.horn.triggers, { press: true, release: false })
assert.strictEqual(boat.find(w => w.id === 'back').goto, 'sail')

// examples/boat-data.mdl: a real boat's layout at the firmware's page limit
{
  const src = fs.readFileSync(__dirname + '/examples/boat-data.mdl', 'utf8')
  const r = mdl.compile(src)
  assert.deepStrictEqual(r.warnings, [])
  assert.deepStrictEqual([r.layout.w, r.layout.h, r.layout.orientation], [720, 1280, 'portrait'])
  assert.strictEqual(r.layout.pages.length, mdl.LIMITS.pages)
  const ws = r.layout.pages.flatMap(p => p.widgets)
  assert.strictEqual(ws.length, 80)
  assert.ok(r.paths.length <= mdl.LIMITS.paths)
  assert.strictEqual(new Set(ws.map(w => w.id)).size, ws.length)
  for (const w of ws) assert.ok(w.label.length <= mdl.LIMITS.label, w.label)
  assert.deepStrictEqual(r.layout.pages.map(p => p.title), ['Navigation', 'Wind', 'Depth', 'Under keel', 'Steering', 'Course', 'Course 2',
    'Bow thruster battery', 'House battery', 'Starter battery', 'Solar', 'Tanks', 'Engine & charging', 'Outside', 'Cabin', 'Tide'])
  // the visual editor's round trip keeps it
  assert.deepStrictEqual(mdl.compile(mdl.print(mdl.parse(src))).layout, r.layout)
}

const err = src => { try { mdl.compile(src); return null } catch (e) { return e.message } }
assert.match(err('value x path=a'), /after a page/)
assert.match(err('page a\n  wobble x'), /unknown keyword/)
assert.match(err('page a\n  value v\n  value v'), /line 3.*duplicate widget id/)
assert.match(err('page a\n  layout grid 1x1\n  value v\n  value w'), /no room left/)
assert.match(err('page a\n  layout free\n  value v x=0 y=0 w=10'), /needs x, y, w and h/)
assert.match(err('page a\n  button b goto=nowhere'), /not a page/)
assert.match(err('page a\n  value v unit=furlong'), /unknown/)
assert.match(err('page a\n  value v color=pink'), /not a color/)
assert.match(err('page a\n  text t "unterminated'), /closing quote/)
assert.match(err('page a\n  value v toggle'), /need put= or emit=/)
assert.match(err('page a\n  slider s events=click'), /must send "change"/)
assert.match(err('page a'), /no widgets/)
assert.match(err('display colour=red\npage a\n  value v'), /unknown key/)
const q = mdl.compile('page a\n  text t "Hello # not a comment" color=#f80 # comment')
assert.strictEqual(q.layout.pages[0].widgets[0].text, 'Hello # not a comment')
assert.strictEqual(q.layout.pages[0].widgets[0].color, '#ff8800')

/* parse -> print -> parse round trip gives the same compiled layout */
const round = mdl.print(mdl.parse(EXAMPLE))
assert.deepStrictEqual(mdl.compile(round).layout, ex.layout)
assert.deepStrictEqual(mdl.compile(round).actions, ex.actions)
assert.strictEqual(mdl.print(mdl.parse(round)), round, 'print is stable')
const tricky = { pages: [{ id: 'a', title: 'Say "hi"', layout: { mode: 'grid', size: '2x2', gap: '4' }, widgets: [
  { type: 'text', id: 't', text: 'a "b" \\ c', attrs: { label: 'two words', color: '#123456' }, flags: [] },
  { type: 'button', id: 'b', text: 'GO', attrs: { put: 'a.b', 'value.press': 'true', 'value.release': 'false' }, flags: [] },
  { type: 'button', id: 'c', attrs: { put: 'a.c' }, flags: ['toggle'] }
] }] }
const back = mdl.parse(mdl.print(tricky))
assert.strictEqual(back.pages[0].title, 'Say "hi"')
assert.strictEqual(back.pages[0].widgets[0].text, 'a "b" \\ c')
assert.strictEqual(back.pages[0].widgets[0].attrs.label, 'two words')
assert.deepStrictEqual(back.pages[0].layout, { mode: 'grid', size: '2x2', gap: '4' })
assert.deepStrictEqual(back.pages[0].widgets[2].flags, ['toggle'])
assert.deepStrictEqual(mdl.compile(tricky).actions.b.triggers, { press: true, release: false })
/* the editor's doc (no line numbers) reports errors by page/widget */
assert.match(err({ pages: [{ id: 'p', widgets: [{ type: 'value', id: 'v', attrs: { dec: '9' } }] }] }), /page "p" value "v"/)

/* formatting shared with the firmware */
assert.deepStrictEqual(mdl.format('angle', 0, -42 / 57.29577951308232), { text: '42°P', side: -1 })
assert.deepStrictEqual(mdl.format('bearing', 0, 359.7 / 57.29577951308232), { text: '0°', side: 0 })
assert.strictEqual(mdl.format('kn', 1, 3).text, '5.8')
// hostile values: must return (no hang) and match layout.c unit_format
assert.match(mdl.format('angle', 0, 1e20).text, /°/)
assert.deepStrictEqual(mdl.format('angle', 0, -Infinity), { text: '--', side: 0 })
assert.deepStrictEqual(mdl.format('bearing', 0, NaN), { text: '--', side: 0 })
assert.deepStrictEqual(mdl.format('kn', 1, Infinity), { text: '--', side: 0 })
assert.deepStrictEqual(mdl.format('angle', 0, (-42 - 3600) / 57.29577951308232), { text: '42°P', side: -1 })
assert.deepStrictEqual(mdl.format('angle', 0, 540 / 57.29577951308232), { text: '180°', side: 0 })
assert.ok(Math.abs(mdl.toDisplay('angle', 181 / 57.29577951308232) + 179) < 1e-9)
assert.ok(Math.abs(mdl.toSI('kn', mdl.toDisplay('kn', 4.2)) - 4.2) < 1e-12)
assert.strictEqual(mdl.uniqueId('value', new Set(['value', 'value2'])), 'value3')

/* ----------------------------------------------- generate from paths -- */
{
  const entries = [
    { path: 'navigation.position', kind: 'object' },
    { path: 'navigation.datetime', kind: 'string' },
    { path: 'navigation.courseOverGroundTrue', units: 'rad', kind: 'number' },
    { path: 'navigation.speedOverGround', units: 'm/s', kind: 'number' },
    { path: 'environment.wind.angleApparent', units: 'rad', kind: 'number' },
    { path: 'environment.wind.speedApparent', units: 'm/s', kind: 'number' },
    { path: 'environment.depth.belowTransducer', units: 'm', kind: 'number' },
    { path: 'environment.water.temperature', units: 'K', kind: 'number' },
    { path: 'electrical.batteries.house.voltage', units: 'V', kind: 'number' },
    { path: 'electrical.batteries.house.stateOfCharge', units: 'ratio', kind: 'number' },
    { path: 'electrical.switches.deck.state', kind: 'boolean' },
    { path: 'tanks.fuel.0.currentLevel', units: 'ratio', kind: 'number' },
    { path: 'propulsion.port.revolutions', units: 'Hz', kind: 'number' },
    { path: 'propulsion.port.temperature', units: 'K', kind: 'number' },
    { path: 'steering.rudderAngle', units: 'rad', kind: 'number' },
    { path: 'environment.current.setTrue', units: 'rad', kind: 'number' },
    { path: 'displays.mast.page', kind: 'number' },
    { path: 'notifications.mob', kind: 'object' },
    { path: 'design.length', kind: 'object' },
    { path: 'providers.nmea.deltaRate', units: 'Hz', kind: 'number' },
    'navigation.speedOverGround'                       // duplicate, as a plain string
  ]
  const sug = mdl.suggest(entries)
  const by = Object.fromEntries(sug.map(w => [w.path, w]))
  assert.ok(!by['displays.mast.page'] && !by['notifications.mob'] && !by['design.length'] && !by['providers.nmea.deltaRate'])
  assert.strictEqual(sug.filter(w => w.path === 'navigation.speedOverGround').length, 1)
  assert.deepStrictEqual([by['navigation.position'].type, by['navigation.datetime'].type], ['position', 'clock'], 'not numbers: widgets of their own')
  assert.deepStrictEqual(sug.slice(0, 2).map(w => w.path), ['navigation.speedOverGround', 'navigation.courseOverGroundTrue'], 'well-known paths first, in a fixed order')
  assert.deepStrictEqual([by['navigation.speedOverGround'].label, by['navigation.speedOverGround'].unit, by['navigation.speedOverGround'].dec], ['SOG', 'kn', 1])
  assert.strictEqual(by['environment.wind.angleApparent'].unit, 'angle')
  assert.strictEqual(by['environment.current.setTrue'].unit, 'bearing')
  assert.strictEqual(by['steering.rudderAngle'].unit, 'angle')
  assert.deepStrictEqual([by['environment.water.temperature'].unit, by['propulsion.port.temperature'].unit, by['propulsion.port.temperature'].label], ['C', 'C', 'PORT TEMP'])
  assert.deepStrictEqual([by['propulsion.port.revolutions'].label, by['propulsion.port.revolutions'].unit], ['PORT REV Hz', 'raw'], 'raw values name their unit')
  assert.deepStrictEqual([by['electrical.batteries.house.voltage'].label, by['electrical.batteries.house.voltage'].unit], ['HOUSE VOLTS', 'V'])
  assert.deepStrictEqual(by['electrical.batteries.house.stateOfCharge'], { group: 'batteries', inst: 'house', path: 'electrical.batteries.house.stateOfCharge', type: 'bar', label: 'HOUSE SOC', bare: 'SOC', unit: '%', dec: 0, min: 0, max: 100 })
  assert.strictEqual(by['tanks.fuel.0.currentLevel'].label, 'FUEL', 'one fuel tank: no number')
  assert.strictEqual(by['electrical.switches.deck.state'].type, 'led')
  assert.deepStrictEqual(mdl.groupsOf(sug).map(g => g.id), ['nav', 'wind', 'depth', 'steering', 'batteries', 'tanks', 'engine', 'outside', 'elec'])
  for (const w of sug) assert.ok(w.label.length <= mdl.LIMITS.label, w.label)

  // portrait grid, 4 per page: compiles, one page per group, ids unique
  const g = mdl.generate(entries, { orientation: 'portrait', perPage: 4 })
  const c = mdl.compile(g.doc)
  assert.deepStrictEqual(c.layout.pages.map(p => p.id), ['nav', 'wind', 'depth', 'steering', 'batteries', 'tanks', 'engine', 'outside', 'elec'])
  assert.deepStrictEqual(c.layout.pages.map(p => p.title).slice(0, 2), ['Navigation', 'Wind'])
  assert.strictEqual(g.pages, 9); assert.strictEqual(g.widgets, 16); assert.deepStrictEqual(g.skipped, [])
  assert.deepStrictEqual(g.doc.pages.map(p => p.layout.size), ['2x2', '1x2', '1x1', '1x1', '1x2', '1x1', '1x2', '1x2', '1x1'], 'grid sized to the page')
  const five = [1, 2, 3, 4, 5].map(i => ({ path: `electrical.batteries.b${i}.voltage`, units: 'V', kind: 'number' }))
  assert.deepStrictEqual(mdl.generate(five, { perPage: 8 }).doc.pages.map(p => p.layout.size), ['2x3'])
  assert.deepStrictEqual(mdl.generate(five, { perPage: 4 }).doc.pages.map(p => p.layout.size), ['2x3'], 'a single value left over joins the page before')
  const six = [1, 2, 3, 4, 5, 6].map(i => ({ path: `electrical.batteries.b${i}.voltage`, units: 'V', kind: 'number' }))
  assert.deepStrictEqual(mdl.generate(six, { perPage: 4 }).doc.pages.map(p => p.layout.size), ['2x2', '1x2'])
  assert.deepStrictEqual(mdl.generate(five, { perPage: 8, orientation: 'landscape' }).doc.pages.map(p => p.layout.size), ['3x2'])
  assert.deepStrictEqual(c.layout.pages[0].widgets.map(w => [w.id, w.unit]), [['sog', 'kn'], ['cog', 'bearing'], ['utc', undefined], ['pos', undefined]])
  assert.deepStrictEqual(c.warnings, [])
  // round trip through MDL text
  assert.deepStrictEqual(mdl.compile(mdl.print(g.doc)).layout, c.layout)
  // landscape stack, groups filter, 1 per page -> more pages per group (a single value never joins a page of 1)
  const l = mdl.generate(entries, { orientation: 'landscape', style: 'stack', perPage: 1, groups: ['nav', 'wind'] })
  const lc = mdl.compile(l.doc).layout
  assert.deepStrictEqual([lc.w, lc.h], [1280, 720])
  assert.deepStrictEqual(lc.pages.map(p => [p.id, p.title]), [['nav', 'Navigation'], ['nav2', 'Navigation 2'], ['nav3', 'Navigation 3'], ['nav4', 'Navigation 4'], ['wind', 'Wind'], ['wind2', 'Wind 2']])
  const ls = mdl.generate(entries, { orientation: 'landscape', perPage: 6, groups: ['nav', 'wind', 'batteries'] }).doc.pages
  assert.deepStrictEqual(ls.map(p => p.layout.size), ['2x2', '2x1', '2x1'])
  assert.deepStrictEqual(mdl.generate([{ path: 'navigation.headingTrue', units: 'rad', kind: 'null' }, { path: 'x.y', kind: 'null' }]).doc.pages[0].widgets.map(w => w.id), ['hdg'], 'null with a unit counts')
  // add pages to an existing layout: its pages and ids are kept, new ids do not clash
  const base = mdl.parse(EXAMPLE)
  const before = mdl.compile(base).layout
  const a = mdl.generate(entries, { into: base, perPage: 8 })
  const ac = mdl.compile(a.doc).layout
  assert.deepStrictEqual(ac.pages.slice(0, before.pages.length), before.pages)
  assert.strictEqual(ac.pages.length, before.pages.length + a.pages)
  assert.ok(ac.pages.some(p => p.id === 'wind2'), 'the example already has a "wind" page')
  assert.strictEqual(base.pages.length, before.pages.length, 'the doc given as into is not changed')
  // limits: many paths -> at most 16 pages, 160 widgets, 128 paths; the rest is reported
  const many = []
  for (let i = 0; i < 300; i++) many.push({ path: `tanks.fuel.${i}.currentLevel`, units: 'ratio', kind: 'number' })
  const m = mdl.generate(many, { perPage: 8 })
  const mc = mdl.compile(m.doc)
  assert.strictEqual(mc.layout.pages.length, 16)
  assert.strictEqual(m.widgets, 128)
  assert.strictEqual(m.skipped.length, 300 - 128)
  assert.strictEqual(mdl.generate([], {}).pages, 0)
  assert.strictEqual(mdl.generate(entries, { groups: [] }).pages, 0)
}

/* --------------------------- switch panel widgets, the boat's drawings (0.6.0) -- */
{
  const PLAN = '\nplan p "Boat" view=top w=200 h=100\n  shape poly points="0,0 100,0~ 100,50 0,50" fill=panel stroke=fg width=4 state=a.state oncolor=#ffe9a8\n  shape circle at=50,50 r=10,20\n  shape rect at=1,2 size=3,4 fill=line\n  shape line points="0,0 9,9"\n  shape text "SALOON" at=10,20 align=left state=a.state\n'
  const page = (line, plan = '') => mdl.compile(`display orientation=landscape\n${plan}\npage a "A"\n  layout stack\n  ${line}\npage b "B"\n  layout stack\n  value other path=x.y\n`)
  const one = (line, plan) => page(line, plan).layout.pages[0].widgets[0]
  const bad = (line, re, plan) => assert.throws(() => page(line, plan), re, line)
  // the demo boat uses every one of them, without warnings, and survives print and parse
  const X = fs.readFileSync(__dirname + '/examples/x362.mdl', 'utf8')
  const xc = mdl.compile(X)
  assert.deepStrictEqual(xc.warnings, [])
  assert.deepStrictEqual(mdl.NEW_TYPES[1].types.filter(t => !xc.layout.pages.some(p => p.widgets.some(w => w.t === t))), [], 'every new type is in the example')
  assert.deepStrictEqual(mdl.compile(mdl.print(mdl.parse(X))).layout, xc.layout)
  assert.ok(JSON.stringify(xc.layout).length < 40000, 'well under the 96 KB the firmware receives')
  assert.deepStrictEqual(xc.layout.plans.map(p => p.id), ['side', 'top'])
  for (const p of ['electrical.switches.steaming.state', 'electrical.switches.deck.state']) assert.ok(xc.paths.includes(p), 'the lights of a drawing are subscribed: ' + p)
  // the same boat on a small screen: large targets, inside the panel, nothing on top of anything
  const small = mdl.compile(fs.readFileSync(__dirname + '/examples/x362-small.mdl', 'utf8'))
  assert.deepStrictEqual([small.warnings, small.layout.w, small.layout.h, small.layout.pages.length], [[], 1280, 768, 5])
  assert.deepStrictEqual(small.layout.plans, xc.layout.plans.filter(p => p.id === 'top'))
  for (const p of small.layout.pages) {
    for (const w of p.widgets) {
      assert.ok(w.x >= 0 && w.y >= 0 && w.x + w.w <= 1280 && w.y + w.h <= 768 && w.h >= 96, w.id)
      for (const o of p.widgets) assert.ok(o === w || o.x >= w.x + w.w || w.x >= o.x + o.w || o.y >= w.y + w.h || w.y >= o.y + o.h, w.id + ' ' + o.id)
    }
  }
  // its drawings are what plans.js makes of the measures
  const Plans = require('./public/plans.js')
  for (const v of ['side', 'top']) {
    assert.deepStrictEqual(mdl.compilePlans({ plans: [Plans.make(v, Plans.BOATS.x362)] })[v], xc.layout.plans.find(p => p.id === v))
    for (const b of Object.values(Plans.BOATS)) assert.ok(mdl.compilePlans({ plans: [Plans.make(v, b)] })[v].shapes.length > 10)
  }
  // a sheet with both of its drawings, as the black lines of a scan, traced back into plans
  const Trace = require('./public/trace.js')
  const paper = (w, h, v = 255) => ({ w, h, d: new Uint8ClampedArray(w * h * 4).fill(v) })
  const pen = (P, pts, s, closed, k, x0, y0, th, v = 0) => {
    const f = mdl.planFlatten(pts, s || '0'.repeat(pts.length / 2), closed)
    for (let i = 0; i + 3 < f.length; i += 2) {
      const n = Math.ceil(Math.hypot(f[i + 2] - f[i], f[i + 3] - f[i + 1]) * k * 2) + 1
      for (let j = 0; j <= n; j++) {
        const x = Math.round(x0 + (f[i] + (f[i + 2] - f[i]) * j / n) * k); const y = Math.round(y0 + (f[i + 1] + (f[i + 3] - f[i + 1]) * j / n) * k)
        for (let a = 0; a < th; a++) for (let b = 0; b < th; b++) { const p = ((y + b) * P.w + x + a) * 4; P.d[p] = P.d[p + 1] = P.d[p + 2] = v }
      }
    }
  }
  const both = xc.layout.plans
  const isHull = c => c.k === 'poly' && c.stroke === 'fg' && c.sw >= 6
  const sheet = (bg, fg) => {
    const P = paper(1300, 1500, bg)
    for (let i = 3; i < P.d.length; i += 4) P.d[i] = 255
    // from the side: the hull, keel and rudder; from above: the hull and its cabins
    for (const c of both[0].shapes) if (c.k === 'poly' && (isHull(c) || (c.fill === 'dim' && !c.state))) pen(P, c.pts, c.s, true, 1, 40, -1200, 2, fg)
    for (const c of both[1].shapes) if (c.k === 'poly' && c.stroke && c.sw >= 3 && (isHull(c) || c.state)) pen(P, c.pts, c.s, true, 1, 60, 950, 2, fg)
    return Trace.ink(Trace.gray(P.d, P.w, P.h))
  }
  for (const [bg, fg] of [[255, 0], [245, 120], [20, 230]]) {          // black on white, pale pencil, a blueprint
    const I = sheet(bg, fg)
    const V = Trace.views(I)
    assert.deepStrictEqual(V.map(v => v.view).sort(), ['side', 'top'], JSON.stringify(V))
    for (const v of V) {
      const t = Trace.trace(I, { box: v })
      const p = Trace.plan(t, { length: 10.73, view: v.view })
      const c = mdl.compilePlans({ plans: [{ id: 'p', attrs: { view: v.view, w: String(p.w), h: String(p.h) }, shapes: p.shapes }] }).p
      assert.ok(Math.abs(p.w - 1153) <= 3 && t.shapes[0].role === 'outline' && t.shapes.filter(s => s.role === 'outline').length === 1, `${v.view} ${p.w}`)
      for (const s of t.shapes) assert.ok(s.pts.length <= mdl.LIMITS.shapePoints)
      if (v.view !== 'top') { assert.ok(p.h > 200 && p.h < 420, 'hull, keel and rudder: ' + p.h); continue }
      // the traced hull lies on the drawn one: both have the same frame, 40 units around a boat 1 cm to the unit
      const hull = both[1].shapes.find(isHull); const want = mdl.planFlatten(hull.pts, hull.s, true); const got = mdl.planFlatten(c.shapes[0].pts, c.shapes[0].s, true)
      const seg = (x, y, f) => { let m = 1e9; for (let i = 0; i + 3 < f.length; i += 2) { const dx = f[i + 2] - f[i]; const dy = f[i + 3] - f[i + 1]; const u = Math.max(0, Math.min(1, ((x - f[i]) * dx + (y - f[i + 1]) * dy) / (dx * dx + dy * dy || 1))); m = Math.min(m, Math.hypot(x - f[i] - u * dx, y - f[i + 1] - u * dy)) } return m }
      for (let i = 0; i < got.length; i += 2) assert.ok(seg(got[i], got[i + 1], want) < 6, `off by ${seg(got[i], got[i + 1], want)} at ${got[i]},${got[i + 1]}`)
      for (let i = 0; i < want.length; i += 2) assert.ok(seg(want[i], want[i + 1], got) < 6, 'a part of the hull is missing')
      assert.ok(c.shapes.length === 7, 'the hull and its six cabins: ' + c.shapes.length)
      assert.ok(Trace.trace(I, { box: v, small: 8 }).shapes.length < c.shapes.length, 'small areas left out')
      assert.strictEqual(Trace.trace(I, { box: v, areas: false }).shapes.length, 1)
      const tight = Trace.trace(I, { box: v, maxShapes: 4, maxPoints: 40 })
      assert.ok(tight.shapes.length <= 4 && tight.shapes.reduce((a, s) => a + s.pts.length, 0) <= 40, 'what still fits on the display')
      assert.deepStrictEqual(Trace.trace(I, { box: v }), t, 'the same picture gives the same drawing')
    }
  }
  // a gap in the outline, a single line, an empty and a tiny picture
  const G = paper(400, 200)
  pen(G, [20, 20, 380, 20, 380, 180, 20, 180, 20, 30], '', false, 1, 0, 0, 2)
  const gI = Trace.ink(Trace.gray(G.d, 400, 200))
  assert.ok(!Trace.trace(gI, { gap: 1 }).shapes.some(s => s.role === 'outline' && s.pts.length === 4))
  assert.strictEqual(Trace.trace(gI, { gap: 6, areas: false }).shapes[0].pts.length, 4, 'a closed box has four corners')
  const S = paper(300, 100)
  pen(S, [10, 50, 290, 50], '', false, 1, 0, 0, 8); pen(S, [50, 10, 250, 20], '', false, 1, 0, 0, 1)
  const one1 = Trace.trace(Trace.ink(Trace.gray(S.d, 300, 100)), { areas: false, lines: true }).shapes.filter(s => s.role === 'line')
  assert.ok(one1.length === 1 && one1[0].pts.length <= 4, JSON.stringify(one1))
  for (const [w, h] of [[50, 50], [1, 1]]) {
    const e = Trace.ink(Trace.gray(paper(w, h).d, w, h))
    assert.deepStrictEqual([Trace.views(e), Trace.trace(e).shapes, Trace.plan(Trace.trace(e))], [[], [], null])
  }
  assert.deepStrictEqual([...Trace.gray(new Uint8ClampedArray([0, 0, 0, 0, 0, 0, 0, 255]), 2, 1).d], [255, 0], 'see-through is paper')
  // compiled keys
  assert.deepStrictEqual([one('tabs t').pages, one('tabs t pages=b').pages, one('tabs t').ev], [[0, 1], [1], undefined])
  assert.deepStrictEqual([one('switch s path=a.state').ev, one('switch s path=a.state').vals], [['change'], undefined])
  const tint = one('switch s path=a.color options="White:white,Red:red" swatch=on')
  assert.deepStrictEqual([tint.opts, tint.vals, tint.swatch], [['White', 'Red'], ['white', 'red'], true])
  const dm = one('dimmer d path=electrical.switches.x vertical=on')
  assert.deepStrictEqual([dm.path, dm.p, dm.ev, dm.vert], ['electrical.switches.x.dimmingLevel', ['electrical.switches.x.state'], ['change', 'switch'], true])
  const st = one('stepper s path=a.b unit=A step=0.5')
  assert.deepStrictEqual([st.step, st.min, st.max], [0.5, 0, 100])
  const cd = one('card c rows="a.v:V:0,a.p:W,a.s"')
  assert.deepStrictEqual([cd.path, cd.p, cd.units, cd.decs.length], ['a.v', ['a.p', 'a.s'], ['V', 'W', 'raw'], 3])
  assert.deepStrictEqual([one('flow f path=a.b').dir, one('flow f path=a.b').idle], ['right', 0.1])
  assert.deepStrictEqual([one('tank t path=tanks.fuel.0').path, one('tank t path=tanks.fuel.0').p, one('tank t path=tanks.fuel.0 capacity=80 since=on').cap], ['tanks.fuel.0.currentLevel', ['tanks.fuel.0.capacity'], 80])
  bad('tabs t pages=zz', /zz/); bad('tabs t goto=b', /tabs/); bad('switch s', /needs path/); bad('switch s path=a options="A:1,B:2,C:3"', /two|2/)
  bad('dimmer d path=a events=click', /dimmer/); bad('switch s path=a toggle', /own values/); bad('switch s path=a value=1', /own values/); bad('stepper s path=a step=0', /range/)
  bad('flow f path=a dir=sideways', /dir/); bad('card c rows="a:V,b:V,c:V,d:V,e:V"', /4/); bad('boat b', /plan=/); bad('boat b plan=zz', /no plan/)
  // drawings
  const P = page('boat b plan=p', PLAN).layout.plans[0]
  assert.deepStrictEqual([P.w, P.h, P.shapes.map(s => s.k)], [200, 100, ['poly', 'poly', 'poly', 'line', 'text']])
  assert.deepStrictEqual(P.shapes[0], { k: 'poly', pts: [0, 0, 100, 0, 100, 50, 0, 50], s: '0100', fill: 'panel', stroke: 'fg', sw: 4, state: 'a.state', on: '#ffe9a8' })
  assert.deepStrictEqual([P.shapes[1].pts.length, P.shapes[1].s, P.shapes[1].stroke, P.shapes[2].pts], [24, '111111111111', 'fg', [1, 2, 4, 2, 4, 6, 1, 6]])
  assert.strictEqual(page('value v path=x.y', PLAN).layout.plans, undefined, 'a drawing nobody shows is not sent')
  const shp = s => `plan p "P"\n  shape ${s}\n`
  bad('boat b plan=p', /points/, shp('poly points="0,0 1,1"')); bad('boat b plan=p', /unknown shape/, shp('blob at=1,1')); bad('boat b plan=p', /not an attribute|unknown/, shp('line points="0,0 1,1" fill=fg'))
  bad('boat b plan=p', /state=/, shp('rect at=1,1 size=2,2 oncolor=fg')); bad('boat b plan=p', /words/, shp('text at=1,1')); bad('boat b plan=p', /points/, shp(`line points="${'1,1 '.repeat(65)}"`))
  bad('boat b plan=p', /max 160/, 'plan p "P"\n' + '  shape line points="0,0 1,1"\n'.repeat(161))
  bad('boat b plan=p', /duplicate/, shp('line points="0,0 1,1"').repeat(2))
  // the same numbers as test_plan.c and test_layout.c
  const f = mdl.planFlatten([0, 0, 100, 0, 100, 50, 0, 50], '0100', false)
  assert.deepStrictEqual([f.length / 2, f[8], f[9], f[16], f[17]], [18, 56.25, -3.125, 100, 0])
  assert.deepStrictEqual([undefined, true, false, 0, 'off', 'OFF', '0', 'standby', 1, 'on', 0.4, 'charge', {}].map(v => mdl.switchState(null, v)), [-1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, -1])
  assert.deepStrictEqual(['white', 'red', 'blue'].map(v => mdl.switchState(tint, v)), [0, 1, -1])
  assert.deepStrictEqual([mdl.format('W', 0, 840.4).text, mdl.format('l', 0, 0.136).text], ['840', '136'])
}

/* ----------------------------------------- drawn widgets, zones, graphs -- */
{
  const one = (line, extra = '') => mdl.compile(`display orientation=landscape\npage a "A"\n  layout stack\n  ${line}\n${extra}`).layout.pages[0].widgets[0]
  const bad = (line, re) => assert.throws(() => one(line), re, line)
  // the example with every new type: compiles without warnings, survives print and parse
  const INST = fs.readFileSync(__dirname + '/examples/instruments.mdl', 'utf8')
  const ic = mdl.compile(INST)
  assert.deepStrictEqual(ic.warnings, [])
  assert.deepStrictEqual(mdl.NEW_TYPES[0].types.filter(t => !ic.layout.pages.some(p => p.widgets.some(w => w.t === t))), [], 'every new type is in the example')
  assert.deepStrictEqual(mdl.compile(mdl.print(mdl.parse(INST))).layout, ic.layout)
  // paths: one scalar per entry, in the order widgets.c expects
  assert.deepStrictEqual([one('position p').path, one('position p').p], ['navigation.position.latitude', ['navigation.position.longitude']])
  assert.deepStrictEqual(one('compass c waypoint=x.y').p, ['', 'x.y'])
  assert.deepStrictEqual([one('wind w aws=a.b heading=c.d').p, one('wind w').unit, one('wind w').tack], [['a.b', '', '', 'c.d'], 'kn', 40])
  assert.deepStrictEqual([one('horizon h').path, one('horizon h').p], ['navigation.attitude.roll', ['navigation.attitude.pitch']])
  assert.deepStrictEqual([one('battery b path=electrical.batteries.1 soc=x.soc').path, one('battery b path=electrical.batteries.1').p.length], ['x.soc', 4])
  assert.deepStrictEqual([one('graph g path=a.b').mins, one('timer t').mins, one('heel h').max, one('clock c tz=-3.5').tz], [10, 5, 40, -210])
  bad('graph g', /needs path/); bad('battery b', /needs path/); bad('alert a path=a.b', /notifications/); bad('horizon h path=navigation.attitude.roll', /pitch=/)
  // autopilot: fixed paths, its modes, no actions of its own
  const ap = one('autopilot ap tacks=on')
  assert.deepStrictEqual([ap.path, ap.p, ap.opts, ap.vals, ap.tacks, ap.ev], ['steering.autopilot.state',
    ['steering.autopilot.target', 'steering.autopilot.target.headingMagnetic', 'steering.autopilot.target.windAngleApparent', 'steering.autopilot.mode', 'steering.autopilot.engaged', 'navigation.headingMagnetic'],
    ['Auto', 'Wind'], ['auto', 'wind'], true, undefined])
  assert.deepStrictEqual([one('autopilot ap').tacks, one('autopilot ap heading=a.b').p[5]], [undefined, 'a.b'])
  bad('autopilot ap path=a.b', /steering\.autopilot/); bad('autopilot ap put=a.b', /own buttons/); bad('autopilot ap events=click', /own buttons/); bad('autopilot ap goto=next', /own buttons/)
  bad('autopilot ap options="Off:standby,Auto:auto"', /STANDBY/); bad('autopilot ap options="A:a,B:b,C:c,D:d,E:e"', /max 4/)
  assert.match(mdl.compile('page a "A"\n  layout free\n  autopilot ap x=0 y=0 w=300 h=300').warnings.join(), /hard to hit/)
  const ps = vals => { const s = mdl.pilotState(ap, p => vals[p.replace('steering.autopilot.', '')]); return [s.name, s.engaged, s.opt, s.wind, s.num] }
  assert.deepStrictEqual(ps({}), ['--', false, -1, false, undefined], 'same cases as test_layout.c')
  assert.deepStrictEqual(ps({ state: 'auto', target: 1, 'target.headingMagnetic': 2 }), ['AUTO', true, 0, false, 2])
  assert.deepStrictEqual(ps({ state: 'wind', target: 1 }), ['WIND', true, 1, true, 1])
  assert.deepStrictEqual(ps({ state: 'standby', engaged: true, target: 1, 'navigation.headingMagnetic': 3 }), ['STANDBY', false, -1, false, 3])
  assert.deepStrictEqual(ps({ state: 'enabled', mode: 'wind', engaged: true }), ['WIND', true, 1, true, undefined])
  assert.deepStrictEqual(ps({ state: 'enabled', mode: 'gps' }), ['GPS', true, -1, false, undefined])
  assert.deepStrictEqual(ps({ engaged: false }), ['STANDBY', false, -1, false, undefined])
  // KIP's autopilot head becomes one
  const kap = JSON.parse(fs.readFileSync(__dirname + '/examples/kip-config.json', 'utf8'))
  const kc = kap.dashboards[0].configuration[0]
  kc.selector = 'widget-autopilot'; kc.input.widgetProperties = { type: 'widget-autopilot', uuid: 'x', config: { displayName: 'Pilot' } }
  assert.ok(mdl.compile(mdl.importKip(JSON.stringify(kap)).doc).layout.pages.some(p => p.widgets.some(w => w.t === 'autopilot' && w.label === 'Pilot')))
  bad('timer t minutes=61', /range/); bad('timer t put=a.b', /timer/); bad('heel h max=2', /max/); bad('clock c format=roman', /format/); bad('clock c tz=20', /range/)
  // zones
  assert.deepStrictEqual(one('value v path=a.b zones="..3:alarm, 3..5.5:warn,-2..:nominal"').zones, [[null, 3, 'alarm'], [3, 5.5, 'warn'], [-2, null, 'nominal']])
  bad('value v path=a.b zones=5..3:warn', /greater/); bad('value v path=a.b zones=..:warn', /FROM\.\.TO/); bad('value v path=a.b zones=1..2:red', /unknown/)
  bad('value v path=a.b zones=1..2:warn,2..3:warn,3..4:warn,4..5:warn,5..6:warn', /max 4/); bad('led l path=a.b zones=1..2:warn', /zones/)
  const z = one('value v path=a.b zones="..3:alarm,3..5:warn"').zones
  assert.deepStrictEqual([-50, 3, 4, 6, NaN].map(v => mdl.zoneOf(z, v)), [3, 3, 2, 0, 0], 'same as test_layout.c')
  assert.strictEqual(mdl.zonesFromMeta([{ upper: 3, state: 'alarm' }, { lower: 0, upper: 1, state: 'nominal' }, { lower: 283.15, upper: 293.15, state: 'alert' }, null, { state: 'warn' }, { lower: NaN, state: 'warn' }], 'C'), '..-270.15:alarm,10..20:warn')
  assert.strictEqual(mdl.zonesFromMeta('junk'), '')
  const gz = mdl.generate([{ path: 'environment.depth.belowTransducer', units: 'm', kind: 'number', zones: [{ upper: 2, state: 'alarm' }] }])
  assert.strictEqual(gz.doc.pages[0].widgets[0].attrs.zones, '..2:alarm', 'zones from the server')
  mdl.compile(gz.doc)
  // select
  const sel = 'select s path=a.b put=a.b options='
  assert.deepStrictEqual([one(sel + '"Off:0,On,Eco mode:eco"').opts, one(sel + '"Off:0,On,Eco mode:eco"').vals, one(sel + '"A:0,B:1"').ev], [['Off', 'On', 'Eco mode'], ['0', 'On', 'eco'], ['change']])
  bad('select s path=a.b', /options/); bad(sel + 'A:0', /2 to 6/); bad(sel + 'A,B,C,D,E,F,G', /2 to 6/); bad(sel + '"A label that is long:1,B"', /max 15/); bad(sel + 'A,B events=click', /change/)
  const w = { vals: ['0', '1', 'eco', 'true'] }
  assert.deepStrictEqual([undefined, 1, 'eco', false, 7, '1', {}].map(v => mdl.selectIndex(w, v)), [-1, 1, 2, 0, -1, 1, -1])
  // limits: 16 graphs, 16 selects; paths of every kind count
  const many = (n, f) => mdl.compile(`display orientation=landscape\npage a "A"\n  layout grid 6x5\n${Array.from({ length: n }, (_, i) => '  ' + f(i)).join('\n')}`)
  many(16, i => `graph g${i} path=a.b${i}`)
  assert.throws(() => many(17, i => i % 2 ? `graph g${i} path=a.b${i}` : `value g${i} path=a.b${i} minutes=5`), /max 16 graphs/)
  assert.throws(() => many(17, i => `select g${i} path=a.b${i} options=A,B`), /max 16 select/)
  assert.throws(() => many(26, i => `battery g${i} path=a.b${i}`), /128/)
  // objects: what to subscribe to, members in and out
  assert.deepStrictEqual(['navigation.position.latitude', 'notifications.a.b.message', 'electrical.switches.a.state', 'notifications.state', 'roll'].map(mdl.objectOf), ['navigation.position', 'notifications.a.b', null, null, null])
  assert.deepStrictEqual(mdl.subscriptions(['a.b', 'navigation.position.latitude', 'navigation.position.longitude']), ['a.b', 'navigation.position.latitude', 'navigation.position', 'navigation.position.longitude'])
  const vals = {}
  mdl.storeValue(vals, 'notifications.a', { state: 'alarm', message: 'M', method: ['visual'] })
  assert.deepStrictEqual([vals['notifications.a.state'], vals['notifications.a.message'], 'notifications.a.method' in vals], ['alarm', 'M', false])
  mdl.storeValue(vals, 'notifications.a', null)
  assert.strictEqual(vals['notifications.a.state'], null)
  assert.deepStrictEqual(['normal', 'nominal', 'alert', 'warn', 'alarm', 'emergency', 'odd', undefined].map(mdl.alertLevel), [0, 0, 2, 2, 3, 3, -1, -1])
  // texts: the same as test_layout.c
  assert.deepStrictEqual([mdl.coord(40.853333, false), mdl.coord(-14.26812, true), mdl.coord(9.9999999, false), mdl.coord(91, false), mdl.coord(NaN, true)], ["40°51.200'N", "014°16.087'W", "10°00.000'N", '--', '--'])
  assert.deepStrictEqual(mdl.clock('2026-12-31T23:30:05.123Z', 60, 'time'), { time: '00:30:05', date: '1 Jan 2027' })
  assert.deepStrictEqual(mdl.clock('2028-03-01T00:10:00Z', -210, 'hm'), { time: '20:40', date: '29 Feb 2028' })
  assert.deepStrictEqual([mdl.clock('2026-13-01T00:00:00Z', 0, 'hm'), mdl.clock('yesterday'), mdl.clock(null)], [null, null, null])
}

/* ------------------------------------------------ import from KIP / SKip -- */
{
  const KIP = fs.readFileSync(__dirname + '/examples/kip-config.json', 'utf8')
  const info = mdl.kipInfo(KIP)
  assert.deepStrictEqual(info, { source: 'KIP', version: 12, dashboards: [{ name: 'Sailing', widgets: 5 }, { name: 'Boat', widgets: 7 }, { name: 'Chart', widgets: 2 }, { name: 'Instruments', widgets: 7 }] })
  // free placement (default, landscape): KIP's 24 x 24 grid below the page indicator
  const r = mdl.importKip(KIP)
  const c = mdl.compile(r.doc)
  assert.deepStrictEqual(c.warnings, [])
  assert.deepStrictEqual([c.layout.w, c.layout.h], [1280, 720])
  assert.deepStrictEqual(c.layout.pages.map(p => [p.id, p.title]), [['sailing', 'Sailing'], ['boat', 'Boat'], ['chart', 'Chart'], ['instruments', 'Instruments']])
  assert.strictEqual(r.pages, 4); assert.strictEqual(r.widgets, 22)
  assert.deepStrictEqual(r.skipped.map(s => [s.dashboard, s.reason]), [['Chart', 'a chart plotter has no DisplaySK widget']])
  assert.deepStrictEqual(r.notes, ['Boat: Air: unit "fahrenheit" shown as C'])
  const sail = Object.fromEntries(c.layout.pages[0].widgets.map(w => [w.id, w]))
  assert.deepStrictEqual(['t', 'path', 'unit', 'dec', 'x', 'y', 'w', 'h'].map(k => sail.sog[k]), ['value', 'navigation.speedOverGround', 'kn', 1, 4, 44, 312, 219], '"self." dropped, knots -> kn, box from x=0 y=0 w=6 h=8')
  assert.strictEqual(sail.stw.color, '#3298ff', 'KIP colour names')
  assert.deepStrictEqual([sail.wind.t, sail.wind.path, sail.wind.p, sail.wind.x], ['wind', 'environment.wind.angleApparent', ['environment.wind.speedApparent', 'environment.wind.angleTrueWater', 'environment.wind.speedTrue', 'navigation.headingTrue'], 644])
  assert.deepStrictEqual([sail.heading.t, sail.heading.path], ['compass', 'navigation.headingTrue'])
  assert.deepStrictEqual([c.layout.pages[2].widgets[0].t, c.layout.pages[2].widgets[0].path], ['position', 'navigation.position.latitude'])
  const inst = Object.fromEntries(c.layout.pages[3].widgets.map(w => [w.id, w]))
  assert.deepStrictEqual(Object.values(inst).map(w => w.t), ['horizon', 'heel', 'timer', 'graph', 'battery', 'clock', 'alert'])
  assert.deepStrictEqual([inst.attitude.path, inst.attitude.p], ['navigation.attitude.roll', ['navigation.attitude.pitch']])
  assert.deepStrictEqual([inst.start.mins, inst.wind2.mins, inst.wind2.unit, inst.utc.fmt, inst.house.path], [5, 10, 'kn', 'datetime', 'electrical.batteries.house.capacity.stateOfCharge'])
  assert.deepStrictEqual([inst.bilge2.path, inst.bilge2.p], ['notifications.environment.inside.bilge.state', ['notifications.environment.inside.bilge.message']])
  const boat = Object.fromEntries(c.layout.pages[1].widgets.map(w => [w.id, w]))
  assert.deepStrictEqual(c.actions.nav_lights, { page: 'boat', put: 'electrical.switches.nav.state', emit: undefined, toggle: true, state: 'electrical.switches.nav.state', triggers: { click: undefined } }, 'switch -> toggle button')
  assert.deepStrictEqual(c.actions.horn.triggers, { press: true, release: false }, 'push button -> press/release')
  assert.deepStrictEqual([boat.bilge.t, boat.bilge.oncolor], ['led', '#fc0fc0'], 'light -> led')
  assert.deepStrictEqual([boat.house_soc.t, boat.house_soc.unit, boat.house_soc.min, boat.house_soc.max], ['dial', '%', 0, 100])
  assert.deepStrictEqual([boat.house_v.t, boat.house_v.min, boat.house_v.max], ['bar', 10, 15])
  assert.deepStrictEqual([boat.cabin.t, boat.cabin.min, boat.cabin.max, c.actions.cabin.put], ['slider', 0, 1, 'electrical.switches.cabin.dimmingLevel'])
  assert.deepStrictEqual([boat.water.y, boat.air.x, boat.air.unit], [554, 431, 'C'], 'widgets inside a group placed in the group')
  assert.deepStrictEqual([boat.from_kip.t, boat.from_kip.text], ['text', 'From KIP'])
  for (const p of c.layout.pages) for (const w of p.widgets) assert.ok(w.x >= 0 && w.y >= 40 && w.x + w.w <= 1280 && w.y + w.h <= 720, w.id)
  // MDL round trip
  assert.deepStrictEqual(mdl.compile(mdl.print(r.doc)).layout, c.layout)
  // grid and stack, portrait; only the dashboards asked for
  const g = mdl.importKip(KIP, { placement: 'grid', orientation: 'portrait', dashboards: [1] })
  const gc = mdl.compile(g.doc).layout
  assert.deepStrictEqual([gc.w, gc.h, gc.pages.length, g.doc.pages[0].layout.size], [720, 1280, 1, '3x3'])
  assert.deepStrictEqual(g.skipped, [])
  assert.strictEqual(mdl.compile(mdl.importKip(KIP, { placement: 'stack' }).doc).layout.pages[0].widgets.length, 5)
  // added to an existing layout: its pages kept, no id clashes, the doc given is not changed
  const base = mdl.parse(EXAMPLE)
  const before = mdl.compile(base).layout
  const a = mdl.importKip(KIP, { into: base, placement: 'grid' })
  const ac = mdl.compile(a.doc).layout
  assert.deepStrictEqual(ac.pages.slice(0, before.pages.length), before.pages)
  assert.ok(ac.pages.some(p => p.id === 'boat2'), 'the example already has a "boat" page')
  assert.strictEqual(base.pages.length, before.pages.length)
  // SKip from config version 22: scales in SI; vessels.self. prefix; other vessels and empty paths skipped
  const skip = {
    app: { configVersion: 25 },
    dashboards: [{ id: 'x', name: 'Engine room with a long name', configuration: [
      { x: 0, y: 0, w: 24, h: 12, selector: 'widget-gauge-ng-radial', input: { widgetProperties: { type: 'widget-gauge-ng-radial', config: { displayName: 'Coolant temperature', paths: { gaugePath: { path: 'vessels.self.propulsion.main.coolantTemperature', convertUnitTo: 'celsius' } }, displayScale: { lower: 273.15, upper: 393.15 }, numDecimal: 0 } } } },
      { x: 0, y: 12, w: 12, h: 12, selector: 'widget-numeric', input: { widgetProperties: { type: 'widget-numeric', config: { paths: { numericPath: { path: 'vessels.urn:mrn:imo:mmsi:123.navigation.speedOverGround' } } } } } },
      { x: 12, y: 12, w: 12, h: 12, selector: 'widget-numeric', input: { widgetProperties: { type: 'widget-numeric', config: { paths: { numericPath: { path: null } } } } } },
      { x: 0, y: 0, w: 1, h: 1, selector: 'widget-from-the-future' }
    ] }]
  }
  const s = mdl.importKip(JSON.stringify(skip), { orientation: 'portrait' })
  assert.strictEqual(s.source, 'SKip')
  const sw = mdl.compile(s.doc).layout.pages[0]
  assert.strictEqual(sw.title, 'Engine room with a long'.slice(0, 23))
  assert.deepStrictEqual([sw.widgets[0].label, sw.widgets[0].unit, sw.widgets[0].min, sw.widgets[0].max], ['Coolant tempera', 'C', 0, 120])
  assert.deepStrictEqual(s.skipped.map(x => x.reason), ['unknown widget "widget-from-the-future"', 'path "vessels.urn:mrn:imo:mmsi:123.navigation.speedOverGround" is not on this vessel', 'no path set'], 'in reading order')
  // KIP (version <= 12) keeps scales in the unit shown
  skip.app.configVersion = 12
  skip.dashboards[0].configuration[0].input.widgetProperties.config.displayScale = { lower: 0, upper: 120 }
  assert.deepStrictEqual(mdl.compile(mdl.importKip(skip).doc).layout.pages[0].widgets.map(w => [w.min, w.max]), [[0, 120]])
  // other input: a bare dashboard list, one dashboard; refused: old KIP, other JSON, broken JSON
  assert.strictEqual(mdl.kipInfo(skip.dashboards).dashboards.length, 1)
  assert.strictEqual(mdl.kipInfo(skip.dashboards[0]).source, 'KIP or SKip')
  assert.throws(() => mdl.kipInfo({ app: {}, widget: { widgets: [] }, layout: {} }), /older than version 11/)
  assert.throws(() => mdl.kipInfo({ pages: [] }), /not a KIP or SKip configuration/)
  assert.throws(() => mdl.kipInfo('{oops'), /not JSON/)
  assert.throws(() => mdl.kipInfo(null), /not a KIP or SKip/)
  // limits: 40 widgets on one dashboard -> 32 on the free page, the rest reported; grid splits into pages of 12
  const big = { dashboards: [{ name: 'Big', configuration: Array.from({ length: 40 }, (_, i) => ({ x: i % 24, y: Math.floor(i / 24), w: 1, h: 1, selector: 'widget-numeric', input: { widgetProperties: { config: { paths: { numericPath: { path: `electrical.batteries.b${i}.voltage`, convertUnitTo: 'V' } } } } } })) }] }
  const bf = mdl.importKip(big)
  assert.deepStrictEqual([bf.widgets, bf.skipped.length], [32, 8])
  mdl.compile(bf.doc)
  const bg = mdl.importKip(big, { placement: 'grid' })
  assert.deepStrictEqual([bg.pages, bg.widgets, bg.doc.pages.map(p => p.title).join()], [4, 40, 'Big,Big 2,Big 3,Big 4'])
  mdl.compile(bg.doc)
  // hostile values: NaN boxes, a huge label, no crash
  const odd = { dashboards: [{ name: '', configuration: [{ x: 'a', y: -3, w: 1e9, h: null, selector: 'widget-label', input: { widgetProperties: { config: { displayName: 'x'.repeat(200) } } } }] }] }
  const oc = mdl.compile(mdl.importKip(odd).doc).layout.pages[0]
  assert.strictEqual(oc.widgets[0].text.length, mdl.LIMITS.text)
}

/* a boat with many sensors: housekeeping left out, instances on their own pages, the page budget */
{
  const v = (path, units, kind = 'number') => ({ path, units, kind })
  const boat = [
    v('navigation.speedOverGround', 'm/s'), v('navigation.headingTrue', 'rad'),
    v('navigation.course.calcValues.distance', 'm'), v('navigation.course.calcValues.bearingTrue', 'rad'),
    v('navigation.course.calcValues.timeToGo', 's', 'null'), v('navigation.course.calcValues.calcMethod', undefined, 'string'),
    v('navigation.course.calcValues.previousPoint.distance'), v('navigation.distanceToShore'), v('navigation.shore.bearingTrue'),
    v('environment.inside.saloon.temperature', 'K'), v('environment.inside.saloon.relativeHumidity', 'ratio'),
    v('environment.inside.freezer.temperature', 'K'), v('environment.inside.freezer.battery', 'ratio'), v('environment.inside.freezer.linkQuality', 'ratio'),
    v('environment.inside.refrigerator.temperature', 'K'), v('environment.inside.engineRoom.temperature', 'K'),
    v('environment.outside.pressure', 'Pa'), v('environment.outside.battery', 'ratio'),
    v('environment.rpi.cpu.temperature'), v('environment.rpi.uptime'),
    v('environment.tide.heightNow', 'm'), v('environment.tide.timeHigh', 'RFC 3339 (UTC)', 'string'),
    v('electrical.batteries.house.voltage', 'V'), v('electrical.batteries.house.current', 'A'), v('electrical.batteries.house.temperature', 'K'),
    v('electrical.batteries.house.capacity.stateOfCharge', 'ratio'), v('electrical.batteries.house.capacity.remaining', 'J'),
    v('electrical.batteries.house.capacity.timeRemaining', 's'),
    v('electrical.batteries.bowThruster.voltage', 'V'), v('electrical.batteries.bowThruster.current', 'A'),
    v('electrical.batteries.bowThruster.capacity.stateOfCharge', 'ratio'),
    v('electrical.solar.deckStarboard.voltage', 'V'), v('electrical.solar.deckStarboard.current', 'A'), v('electrical.solar.deckStarboard.panelPower', 'W'),
    v('electrical.solar.deckStarboard.yieldToday', 'J'), v('electrical.chargers.orion.inputVoltage'), v('electrical.chargers.orion.voltage', 'V'),
    v('tanks.freshWater.0.currentLevel', 'ratio'), v('tanks.freshWater.1.currentLevel', 'ratio'), v('tanks.blackWater.0.currentLevel', 'ratio'),
    v('steering.autopilot.engaged', undefined, 'boolean'), v('steering.autopilot.target')
  ]
  const sug = mdl.suggest(boat)
  const by = Object.fromEntries(sug.map(w => [w.path, w]))
  for (const p of ['environment.inside.freezer.battery', 'environment.inside.freezer.linkQuality', 'environment.outside.battery',
    'environment.rpi.cpu.temperature', 'environment.rpi.uptime', 'electrical.batteries.house.capacity.remaining',
    'electrical.solar.deckStarboard.yieldToday', 'electrical.chargers.orion.inputVoltage',
    'navigation.course.calcValues.previousPoint.distance', 'navigation.course.calcValues.calcMethod', 'environment.tide.timeHigh']) {
    assert.ok(!by[p], p + ' is left out')
  }
  const label = p => by[p].label
  assert.strictEqual(label('environment.inside.refrigerator.temperature'), 'FRIDGE TEMP')
  assert.strictEqual(label('environment.inside.engineRoom.temperature'), 'ENG ROOM TEMP', 'ENGINE ROOM TEMP is 16: shortened one word at a time')
  assert.strictEqual(label('electrical.batteries.house.capacity.stateOfCharge'), 'HOUSE SOC', '"capacity" is structure, not a name')
  assert.strictEqual(label('electrical.batteries.bowThruster.voltage'), 'BOW THR VOLTS')
  assert.strictEqual(label('electrical.solar.deckStarboard.panelPower'), 'STBD POWER W', 'raw unit named, words shortened, then the first dropped')
  assert.strictEqual(label('environment.outside.pressure'), 'BARO Pa')
  assert.strictEqual(label('navigation.course.calcValues.distance'), 'DIST WPT')
  assert.strictEqual(by['navigation.course.calcValues.timeToGo'].label, 'TTG s', 'no value yet, unit known: kept')
  assert.deepStrictEqual([label('navigation.distanceToShore'), by['navigation.shore.bearingTrue'].unit], ['TO SHORE', 'bearing'], 'no meta: units from the path')
  assert.deepStrictEqual(['tanks.freshWater.0.currentLevel', 'tanks.freshWater.1.currentLevel', 'tanks.blackWater.0.currentLevel'].map(label), ['FRESH WATER 1', 'FRESH WATER 2', 'BLACK WATER'])
  assert.deepStrictEqual([label('steering.autopilot.engaged'), by['steering.autopilot.engaged'].type], ['AUTOPILOT', 'led'])
  const labels = sug.map(w => w.label)
  assert.strictEqual(new Set(labels).size, labels.length, 'no two widgets share a label: ' + labels)

  const g = mdl.generate(boat, { perPage: 4 })
  const titles = g.doc.pages.map(p => p.title)
  assert.deepStrictEqual(titles, ['Navigation', 'Steering', 'Course', 'Bow thruster battery', 'House battery', 'Tanks',
    'Outside', 'Tide', 'Under keel', 'Deck starboard solar', 'Charging', 'Cabin', 'Cabin 2'])
  const house = g.doc.pages.find(p => p.title === 'House battery').widgets
  assert.deepStrictEqual(house.map(w => w.attrs.label), ['SOC', 'VOLTS', 'AMPS', 'TEMP', 'TIME LEFT s'], 'one battery on one page (up to 8), ordered, without its name')
  assert.strictEqual(g.doc.pages.find(p => p.title === 'Charging').widgets[0].attrs.label, 'ORION VOLTS', 'a small instance shares a page and keeps its name')
  mdl.compile(g.doc)

  // default groups: the most useful ones that fit in the 16 pages, Other never
  const big = []
  for (const b of ['house', 'starter', 'bow', 'stern', 'aux', 'spare', 'gen', 'lights', 'pumps', 'fridge', 'radio', 'nav', 'winch', 'davit', 'tender', 'spare2'])
    for (const q of ['voltage', 'current', 'temperature']) big.push(v(`electrical.batteries.${b}.${q}`, q === 'voltage' ? 'V' : q === 'current' ? 'A' : 'K'))
  const all = [...boat, ...big, v('sails.area.total', 'm2')]
  const sa = mdl.suggest(all)
  assert.ok(mdl.groupsOf(sa).some(g => g.id === 'other'))
  const dg = mdl.defaultGroups(sa, { perPage: 4 })
  assert.ok(!dg.includes('other') && dg.includes('nav') && !dg.includes('batteries'), dg)
  const gd = mdl.generate(all, { perPage: 4, groups: dg })
  assert.ok(gd.pages <= 16 && gd.skipped.length === 0, `${gd.pages} pages, ${gd.skipped.length} skipped`)
  assert.deepStrictEqual(mdl.defaultGroups(sa, { perPage: 4, into: { pages: new Array(16).fill({}) } }), [], 'a full layout has no room')
}

/* --------------------------------------------------------------- plugin -- */
function harness (opts, extra) {
  const h = { deltas: [], puts: {}, putSelf: [], self: {}, routes: {}, access: {}, restarted: null, errors: [] }
  h.dir = (extra && extra.dir) || fs.mkdtempSync(path.join(os.tmpdir(), 'dsk-test-'))
  h.app = {
    getDataDirPath: () => h.dir,
    selfId: 'urn:mrn:signalk:uuid:test',
    handleMessage: (id, d) => h.deltas.push(d.updates[0].values[0]),
    registerPutHandler: (ctx, p, fn) => { h.puts[p] = fn },
    savePluginOptions: (o, cb) => cb(),
    setPluginStatus: m => { h.status = m },
    setPluginError: m => { h.errors.push(m) },
    error: m => { h.errors.push(m) },
    getSelfPath: p => h.self[p],
    putSelfPath: (p, v, cb) => { h.putSelf.push([p, v]); cb({ state: 'COMPLETED', statusCode: 200 }) }
  }
  h.plugin = factory(h.app)
  const router = {}
  for (const m of ['get', 'put', 'post', 'delete']) router[m] = (p, fn) => { h.routes[m.toUpperCase() + ' ' + p] = fn }
  if (extra && extra.access) {   // signalk-server >= 2.31: per-route permissions
    router.access = level => ({ get: (p, fn) => { h.access['GET ' + p] = level; router.get(p, fn) } })
  }
  h.plugin.registerWithRouter(router)
  h.plugin.start(opts, c => { h.restarted = c })
  h.last = p => [...h.deltas].reverse().find(v => v.path === p)?.value
  h.put = (p, v) => new Promise(resolve => {
    const r = h.puts[p]('vessels.self', p, v, resolve)
    if (r.state !== 'PENDING') resolve(r)
  })
  h.call = (route, body, params, query) => new Promise(resolve => {
    const res = { code: 200, headers: {}, status (c) { this.code = c; return this }, json (j) { resolve({ code: this.code, body: j }) }, type (t) { this.headers.type = t; return this }, set (k, v) { this.headers[k] = v; return this }, send (s) { resolve({ code: this.code, body: s, type: this.headers.type }) }, sendFile (f) { resolve({ code: this.code, file: f }) } }
    h.routes[route]({ body, params: params || {}, query: query || {}, get: () => undefined }, res)
  })
  return h
}

;(async () => {
  /* v0.2 settings migrate to layout "default" on display "mast" */
  {
    const h = harness({ layout: 'page a "A"\n  value v path=x.y', nightMode: 'day' })
    const st = h.plugin._state()
    assert.deepStrictEqual(st.config.layouts.map(l => l.id), ['default'])
    assert.deepStrictEqual(st.config.displays.map(d => [d.id, d.layout]), [['mast', 'default']])
    assert.strictEqual(h.last('displays.mast.config').pages[0].id, 'a')
    h.plugin.stop()
  }

  const h = harness({
    nightMode: 'day',
    layouts: [
      { id: 'sailing', name: 'Sailing', mdl: EXAMPLE },
      { id: 'helm', name: 'Helm', mdl: 'page main "Main"\n  value sog label=SOG path=navigation.speedOverGround unit=kn\n  button lt "LIGHT" put=a.light toggle\n  select mode put=a.mode path=a.mode options="Off:0,Auto:auto,Yes:true"' }
    ],
    displays: [
      { id: 'mast', name: 'Mast', layout: 'sailing' },
      { id: 'helm', name: 'Helm', layout: 'helm' }
    ]
  })
  // each display gets its own layout and page
  assert.strictEqual(h.last('displays.mast.config').pages.length, 4)
  assert.strictEqual(h.last('displays.helm.config').pages[0].id, 'main')
  assert.strictEqual((await h.put('displays.mast.page', 'boat')).statusCode, 200)
  assert.strictEqual(h.last('displays.mast.page'), 3)
  assert.strictEqual(h.last('displays.helm.page'), 0)
  await h.put('displays.mast.page', 'next')
  assert.strictEqual(h.last('displays.mast.page'), 0)
  assert.strictEqual((await h.put('displays.mast.page', 9)).statusCode, 400)

  // events run the action of the layout that display shows
  h.self['electrical.switches.navLights.state'] = { value: false }
  assert.strictEqual((await h.put('displays.mast.event', { page: 'boat', id: 'navl', event: 'click' })).statusCode, 200)
  assert.deepStrictEqual(h.putSelf.pop(), ['electrical.switches.navLights.state', true])
  assert.strictEqual(h.last('displays.mast.event').display, 'mast')
  await h.put('displays.helm.event', { page: 'main', id: 'lt', event: 'click' })
  assert.deepStrictEqual(h.putSelf.pop(), ['a.light', true])
  await h.put('displays.mast.event', { page: 'boat', id: 'horn', event: 'press' })
  assert.strictEqual(h.last('mastDisplay.horn'), true)
  await h.put('displays.mast.event', { page: 'boat', id: 'horn', event: 'release' })
  assert.strictEqual(h.last('mastDisplay.horn'), false)
  await h.put('displays.mast.event', { page: 'boat', id: 'dim', event: 'change', value: 0.4 })
  assert.deepStrictEqual(h.putSelf.pop(), ['electrical.switches.cabinDimmer.dimmingLevel', 0.4])
  assert.strictEqual((await h.put('displays.mast.event', 'junk')).statusCode, 400)
  // a select sends the index of the option; its value is put and published
  for (const [i, v] of [[0, 0], [1, 'auto'], [2, true]]) {
    await h.put('displays.helm.event', { page: 'main', id: 'mode', event: 'change', value: i })
    assert.deepStrictEqual(h.putSelf.pop(), ['a.mode', v])
    assert.strictEqual(h.last('displays.helm.event').value, v)
  }
  const nput = h.putSelf.length
  for (const v of [3, -1, 0.5, 'auto', undefined]) assert.match((await h.put('displays.helm.event', { page: 'main', id: 'mode', event: 'change', value: v })).message, /no option/)
  assert.strictEqual(h.putSelf.length, nput)
  // .reset: extremes, graph, timer
  assert.strictEqual((await h.put('displays.helm.command', 'sog.reset=1')).statusCode, 200)
  assert.deepStrictEqual(h.last('displays.helm.command').cmds, [{ id: 'sog', prop: 'reset', value: 1 }])

  // commands are per display
  assert.strictEqual((await h.put('displays.mast.command', 'sog.text="hi"; dpt.visible=0; soc.value=0.5; page wind; night on')).statusCode, 200)
  assert.deepStrictEqual(h.last('displays.mast.command').cmds, [
    { id: 'sog', prop: 'text', value: 'hi' },
    { id: 'dpt', prop: 'visible', value: false },
    { id: 'soc', prop: 'value', value: 0.5 }
  ])
  assert.strictEqual(h.last('displays.mast.page'), 1)
  assert.strictEqual(h.last('displays.helm.night'), true, 'night is global')
  assert.match((await h.put('displays.helm.command', 'soc.value=1')).message, /unknown widget/)

  // a new display announces itself: it gets the first layout and its own paths
  assert.strictEqual((await h.put('displays.announce', { id: 'cockpit', fw: '0.3.0', w: 720, h: 1280, touch: true })).statusCode, 200)
  assert.strictEqual(h.last('displays.cockpit.config').pages.length, 4)
  assert.ok(h.puts['displays.cockpit.page'])
  assert.strictEqual((await h.put('displays.announce', { id: 'Bad-Id' })).statusCode, 400)
  await h.put('displays.announce', { id: 'mast', fw: '0.3.0', w: 720, h: 1280, touch: true, board: 'waveshare-esp32-p4-module-devkit', net: 'wifi', rssi: -61 })

  // REST: state for the editor
  const st = (await h.call('GET /api/state')).body
  const byId = Object.fromEntries(st.displays.map(d => [d.id, d]))
  assert.strictEqual(byId.mast.online, true)
  assert.strictEqual(byId.mast.fw, '0.3.0')
  assert.deepStrictEqual([byId.mast.board, byId.mast.net, byId.mast.rssi], ['waveshare-esp32-p4-module-devkit', 'wifi', -61])
  assert.strictEqual(h.last('displays.list').find(d => d.id === 'mast').net, 'wifi')
  assert.strictEqual(byId.helm.online, true, 'events count as activity')
  assert.strictEqual(byId.helm.fw, undefined)
  assert.strictEqual(byId.cockpit.configured, false)
  assert.strictEqual(byId.cockpit.layout, 'sailing')
  assert.strictEqual(byId.mast.page, 1)
  assert.strictEqual(byId.mast.pages.length, 4)

  // orientation: portrait layouts rotate the landscape panel by 90, flip adds 180
  assert.strictEqual(h.last('displays.mast.config').rot, 90)
  assert.strictEqual(byId.mast.orientation, 'portrait')
  assert.strictEqual(byId.mast.fit, 'exact')
  {
    const hl = harness({
      layouts: [{ id: 'land', mdl: 'display orientation=landscape\npage a\n  layout grid 2x2\n  value v path=a.b\n  value w path=a.c' }],
      displays: [{ id: 'nav', layout: 'land' }, { id: 'mast', layout: 'land', flip: true }]
    })
    const cn = hl.last('displays.nav.config')
    assert.deepStrictEqual([cn.w, cn.h, cn.orientation, cn.rot], [1280, 720, 'landscape', 0])
    assert.strictEqual(hl.last('displays.mast.config').rot, 180)
    await hl.put('displays.announce', { id: 'nav', w: 1280, h: 720 })
    await hl.put('displays.announce', { id: 'mast', w: 1280, h: 800 })
    const s2 = Object.fromEntries(hl.plugin._state().displays.map(d => [d.id, d]))
    assert.strictEqual(s2.nav.fit, 'exact')
    assert.strictEqual(s2.mast.fit, 'smaller')
    assert.strictEqual(s2.mast.flip, true)
    hl.plugin.stop()
  }
  const pf = harness({ layouts: [{ id: 'p', mdl: 'page a\n  value v' }], displays: [{ id: 'mast', layout: 'p', flip: true }] })
  assert.strictEqual(pf.last('displays.mast.config').rot, 270, 'portrait upside down')
  pf.plugin.stop()
  assert.match((await h.call('PUT /api/config', { layouts: [{ id: 'x', mdl: 'page a\n  value v' }], displays: [{ id: 'mast', layout: 'x', flip: 'yes' }] })).body.errors[0].message, /flip/)

  // remote control: directory of displays with their pages and current page
  {
    const list = h.last('displays.list')
    const m = list.find(d => d.id === 'mast')
    assert.deepStrictEqual(m.pages.map(p => p.id), ['sail', 'wind', 'nav', 'boat'])
    assert.strictEqual(m.pageId, 'wind')
    assert.strictEqual(m.online, true)
    assert.ok(list.find(d => d.id === 'cockpit' && !d.configured))
    await h.put('displays.mast.page', 'nav')
    assert.strictEqual(h.last('displays.list').find(d => d.id === 'mast').pageId, 'nav', 'list follows page changes')
  }
  // scenes: define over PUT (no admin), apply by id or name
  assert.strictEqual((await h.put('displays.scenes', [
    { id: 'anchoring', name: 'Anchoring', icon: '⚓', pages: { mast: 'boat', helm: 'main', ghost: 'x' } },
    { id: 'sailing', name: 'Sailing', pages: { mast: 'sail', cockpit: 'wind' } }
  ])).statusCode, 200)
  assert.strictEqual(h.last('displays.scenes').length, 2)
  assert.strictEqual((await h.put('displays.scene', 'Anchoring')).statusCode, 200)
  assert.strictEqual(h.last('displays.mast.page'), 3)
  assert.strictEqual(h.last('displays.helm.page'), 0)
  const act = h.last('displays.activeScene')
  assert.strictEqual(act.id, 'anchoring')
  assert.strictEqual(act.applied, 2)
  assert.deepStrictEqual(act.skipped, ['ghost: display unknown'])
  await h.put('displays.scene', 'sailing')
  assert.strictEqual(h.last('displays.mast.page'), 0)
  assert.strictEqual(h.last('displays.cockpit.page'), 1)
  assert.strictEqual((await h.put('displays.scene', 'nope')).statusCode, 404)
  assert.match((await h.put('displays.scenes', [{ id: 'Bad Id', name: 'x' }])).message, /id/)
  assert.match((await h.put('displays.scenes', [{ id: 'a', name: 'A' }, { id: 'a', name: 'B' }])).message, /duplicate/)
  assert.strictEqual((await h.put('displays.announce', { id: 'list' })).statusCode, 400, 'reserved id')
  assert.strictEqual(h.plugin._state().config.scenes.length, 2)

  // REST: compile + config validation + save (restart with the new config)
  assert.strictEqual((await h.call('POST /api/compile', { mdl: 'page a\n  value v' })).body.ok, true)
  assert.match((await h.call('POST /api/compile', { mdl: 'page a\n  bogus v' })).body.error, /line 2/)
  const badCfg = await h.call('PUT /api/config', {
    layouts: [{ id: 'x', mdl: 'page a\n  bogus v' }, { id: 'x', mdl: 'page a\n  value v' }],
    displays: [{ id: 'mast', layout: 'nope' }, { id: 'Mast!', layout: 'x' }]
  })
  assert.strictEqual(badCfg.code, 400)
  const msgs = badCfg.body.errors.map(e => e.where + ': ' + e.message).join('\n')
  assert.match(msgs, /layout x: line 2/)
  assert.match(msgs, /duplicate layout id/)
  assert.match(msgs, /layout "nope" does not exist/)
  assert.match(msgs, /display Mast!: id/)
  assert.strictEqual(h.restarted, null)
  const good = { nightMode: 'auto', layouts: [{ id: 'x', name: 'X', mdl: 'page a\n  value v path=p.q' }], displays: [{ id: 'mast', layout: 'x' }, { id: 'cockpit', name: 'Cockpit', layout: 'x' }] }
  assert.strictEqual((await h.call('PUT /api/config', good)).body.ok, true)
  assert.deepStrictEqual(h.restarted.displays.map(d => d.id), ['mast', 'cockpit'])
  assert.strictEqual(h.restarted.scenes.length, 2, 'saving from the layout editor keeps the scenes')
  assert.strictEqual(h.restarted.displays[1].name, 'Cockpit')

  // REST: remote control
  assert.strictEqual((await h.call('POST /api/displays/:id/:what', { value: 'nav' }, { id: 'mast', what: 'page' })).body.ok, true)
  assert.strictEqual(h.last('displays.mast.page'), 2)
  assert.strictEqual((await h.call('POST /api/displays/:id/:what', { value: 'x' }, { id: 'nobody', what: 'page' })).code, 404)

  // restart keeps page state and status (closure state)
  h.plugin.stop()
  h.plugin.start(h.restarted)
  const st2 = h.plugin._state()
  assert.deepStrictEqual(st2.config.layouts.map(l => l.id), ['x'])
  assert.strictEqual(st2.displays.find(d => d.id === 'mast').online, true)
  assert.strictEqual(h.last('displays.mast.config').pages[0].id, 'a')
  h.plugin.stop()

  // rename: the display is told its new id, its settings and scene pages move with it
  {
    let saved = null
    const hr = harness({
      layouts: [{ id: 'x', mdl: 'page a "A"\n  value v path=p.q\npage b "B"\n  value w path=p.r' }],
      displays: [{ id: 'mast', name: 'mast', layout: 'x', flip: true }, { id: 'helm', name: 'Helm', layout: 'x' }],
      scenes: [{ id: 's', name: 'S', pages: { mast: 'b', helm: 'a' } }]
    })
    hr.app.savePluginOptions = (o, cb) => { saved = JSON.parse(JSON.stringify(o)); cb() }
    const R = (id, v) => hr.call('POST /api/displays/:id/:what', { value: v }, { id, what: 'rename' })
    assert.strictEqual((await R('mast', 'deck')).code, 409, 'offline')
    await hr.put('displays.announce', { id: 'mast', fw: '0.3.0', w: 1280, h: 720 })
    assert.match((await R('mast', 'deck')).body.error, /Settings screen/, 'old firmware: no remote rename')
    await hr.put('displays.announce', { id: 'mast', fw: '0.4.0', w: 1280, h: 720, rename: true })
    await hr.put('displays.helm.page', 'b')
    await hr.put('displays.mast.page', 'b')
    assert.strictEqual(hr.plugin._state().displays.find(d => d.id === 'mast').rename, true)
    assert.strictEqual((await R('mast', 'Deck!')).code, 400)
    assert.strictEqual((await R('mast', 'scenes')).code, 400, 'reserved')
    assert.strictEqual((await R('mast', 'mast')).code, 400, 'same id')
    assert.strictEqual((await R('mast', 'helm')).code, 409, 'configured for another display')
    assert.strictEqual(saved, null)
    const rot0 = hr.last('displays.mast.config').rot
    hr.deltas.length = 0
    assert.strictEqual((await hr.put('displays.mast.rename', 'deck')).statusCode, 200)   /* PUT works as the REST route */
    const order = hr.last('displays.mast.rename')
    assert.strictEqual(order.to, 'deck')
    assert.ok(order.seq > 0)
    assert.strictEqual(hr.last('displays.deck.config').rot, rot0, 'the new id gets the layout (and mounting) at once')
    assert.strictEqual(hr.last('displays.deck.page'), 1)
    const st = hr.plugin._state()
    assert.deepStrictEqual(st.config.displays.map(d => [d.id, d.name, d.flip]), [['deck', 'deck', true], ['helm', 'Helm', false]])
    assert.ok(!st.displays.some(d => d.id === 'mast'), 'no ghost under the old id')
    assert.deepStrictEqual(st.config.scenes[0].pages, { helm: 'a', deck: 'b' })
    assert.deepStrictEqual(saved.displays.map(d => d.id), ['deck', 'helm'])
    assert.deepStrictEqual(saved.scenes[0].pages, { helm: 'a', deck: 'b' })
    assert.strictEqual(hr.restarted, null, 'no plugin restart')
    assert.strictEqual((await hr.put('displays.mast.page', 0)).statusCode, 404, 'old id is gone')
    assert.ok(hr.last('displays.list').some(d => d.id === 'deck'))
    // the display comes back under its new id: the order is cleared
    await hr.put('displays.announce', { id: 'deck', fw: '0.4.0', w: 1280, h: 720, rename: true })
    assert.strictEqual(hr.last('displays.mast.rename'), null)
    assert.strictEqual((await hr.put('displays.deck.page', 'a')).statusCode, 200)
    await hr.put('displays.scene', 's')
    assert.strictEqual(hr.last('displays.deck.page'), 1)
    // a detected display (not configured) can be renamed too: nothing to save
    saved = null
    await hr.put('displays.announce', { id: 'spare', w: 1280, h: 720, rename: true })
    assert.strictEqual((await R('spare', 'bow')).body.ok, true)
    assert.strictEqual(hr.last('displays.spare.rename').to, 'bow')
    assert.strictEqual(saved, null, 'not configured, not in a scene: nothing to save')
    hr.plugin.stop()
  }

  /* splash screen: image upload, what the displays get, the download route */
  {
    const logo = fs.readFileSync(path.join(__dirname, '..', 'firmware', 'main', 'splash', 'displaysk.png'))
    assert.strictEqual(mdl.splashHash(logo), '7b7647f7', 'same hash as host-test/test_splash.c')
    assert.strictEqual(mdl.splashHash(Buffer.from('a')), 'e40c292c')
    assert.deepStrictEqual(mdl.splashSniff(logo), { fmt: 'png', w: 512, h: 512 })
    const bmp = (w, h, bpp, comp) => {
      const row = Math.floor((bpp * w + 31) / 32) * 4
      const b = Buffer.alloc(54 + row * Math.abs(h))
      b.write('BM', 0); b.writeUInt32LE(b.length, 2); b.writeUInt32LE(54, 10); b.writeUInt32LE(40, 14)
      b.writeInt32LE(w, 18); b.writeInt32LE(h, 22); b.writeUInt16LE(1, 26); b.writeUInt16LE(bpp, 28); b.writeUInt32LE(comp, 30)
      return b
    }
    assert.deepStrictEqual(mdl.splashSniff(bmp(10, 4, 24, 0)), { fmt: 'bmp', w: 10, h: 4 })
    assert.match(mdl.splashSniff(bmp(10, 4, 8, 0)).error, /bits per pixel/)
    assert.match(mdl.splashSniff(bmp(10, -4, 24, 0)).error, /top-down/)
    assert.match(mdl.splashSniff(bmp(10, 4, 24, 1)).error, /compressed/)
    assert.match(mdl.splashSniff(bmp(10, 4, 24, 0).subarray(0, 60)).error, /truncated/)
    assert.deepStrictEqual(mdl.splashSniff(Buffer.from('GIF89a\x80\x02\xe0\x01\x00\x00\x00', 'latin1')), { fmt: 'gif', w: 640, h: 480 })
    assert.match(mdl.splashSniff(Buffer.from('GIF89a\x81\x07\x01\x00\x00\x00\x00', 'latin1')).error, /at most 1920/)
    assert.match(mdl.splashSniff(Buffer.from([0xff, 0xd8, 0xff, 0xe0])).error, /not a PNG, BMP or GIF/)

    const hs = harness({ layouts: [{ id: 'l', mdl: EXAMPLE }], displays: [{ id: 'mast', layout: 'l' }] }, { access: true })
    // the display's token reads the image: the route is registered read-only
    assert.strictEqual(hs.access['GET /splash/:hash'], 'readonly')
    // nothing uploaded: the built-in logo, 5 s, white
    assert.deepStrictEqual(hs.last('displays.mast.config').splash, { ms: 15000, bg: '#ffffff', hash: '', fmt: '', size: 0 })
    assert.strictEqual((await hs.call('GET /splash/:hash', null, { hash: '7b7647f7' })).code, 404)
    assert.match((await hs.call('GET /api/splash/image')).file, /splash-default\.png$/)
    // an upload goes to every display at once (no restart) and survives a restart
    hs.plugin._saveSplash(logo, 'logo.png')
    assert.deepStrictEqual(hs.last('displays.mast.config').splash, { ms: 15000, bg: '#ffffff', hash: '7b7647f7', fmt: 'png', size: logo.length })
    const got = await hs.call('GET /splash/:hash', null, { hash: '7b7647f7' })
    assert.strictEqual(got.code, 200)
    assert.strictEqual(got.type, 'image/png')
    assert.ok(Buffer.compare(got.body, logo) === 0)
    assert.strictEqual((await hs.call('GET /splash/:hash', null, { hash: '00000000' })).code, 404, 'an old hash')
    assert.deepStrictEqual(hs.plugin._state().splash, { custom: true, hash: '7b7647f7', fmt: 'png', size: logo.length, w: 512, h: 512, name: 'logo.png', timeoutMs: 15000, bg: '#ffffff' })
    assert.throws(() => hs.plugin._saveSplash(Buffer.from('not an image')), /not a PNG, BMP or GIF/)
    assert.throws(() => hs.plugin._saveSplash(Buffer.alloc(mdl.SPLASH.maxSize + 1)), /at most/)
    hs.plugin.stop()
    // timeout and background: saved with the configuration; bad values refused
    const cfgOf = s => ({ layouts: [{ id: 'l', mdl: EXAMPLE }], displays: [{ id: 'mast', layout: 'l' }], splash: s })
    hs.plugin.start(cfgOf({ timeoutMs: 2500, bg: '#0A1B2C' }))
    assert.deepStrictEqual(hs.last('displays.mast.config').splash, { ms: 2500, bg: '#0a1b2c', hash: '7b7647f7', fmt: 'png', size: logo.length })
    for (const bad of [{ timeoutMs: -1 }, { timeoutMs: 60001 }, { timeoutMs: 1.5 }, { bg: 'red' }, 'x']) {
      const r = await hs.call('PUT /api/config', cfgOf(bad))
      assert.strictEqual(r.code, 400, JSON.stringify(bad))
      assert.strictEqual(r.body.errors[0].where, 'splash')
    }
    assert.strictEqual((await hs.call('PUT /api/config', cfgOf({ timeoutMs: 0, bg: '#000000' }))).code, 200, '0 = no splash screen')
    // back to the built-in logo
    assert.strictEqual((await hs.call('DELETE /api/splash')).body.splash.custom, false)
    assert.strictEqual(hs.last('displays.mast.config').splash.hash, '')
    assert.strictEqual((await hs.call('GET /splash/:hash', null, { hash: '7b7647f7' })).code, 404)
    hs.plugin.stop()
    // an older server (no router.access): the route is still there (admin only with security on)
    const ho = harness({}, { dir: hs.dir })
    assert.ok(ho.routes['GET /splash/:hash'])
    ho.plugin.stop()
  }

  /* ---------------------------------- switches, dimmers, steppers (0.6.0) -- */
  {
    const PM = 'page p "P"\n  switch lamp path=e.lamp.state\n  switch tint path=e.tint options="White:white,Red:red"\n  dimmer dim path=e.dim\n  dimmer pub path=e.pub emit=x.pub.dimmingLevel\n  stepper lim path=e.lim unit=A min=4 max=16\n  stepper temp path=e.temp unit=C min=5 max=30\n'
    const hc = harness({ layouts: [{ id: 'l', mdl: PM }], displays: [{ id: 'mast', layout: 'l' }] })
    const send = (id, event, value) => hc.put('displays.mast.event', { page: 'p', id, event, value })
    for (const [id, e, v] of [['lamp', 'change', 1], ['lamp', 'change', 0], ['tint', 'change', 1], ['dim', 'change', 0.4], ['dim', 'change', 7], ['dim', 'switch', 0], ['lim', 'change', 11], ['lim', 'change', 99], ['lim', 'change', -1]]) assert.strictEqual((await send(id, e, v)).statusCode, 200, `${id} ${v}`)
    assert.deepStrictEqual(hc.putSelf, [['e.lamp.state', true], ['e.lamp.state', false], ['e.tint', 'red'], ['e.dim.dimmingLevel', 0.4], ['e.dim.dimmingLevel', 1], ['e.dim.state', false], ['e.lim', 11], ['e.lim', 16], ['e.lim', 4]])
    assert.strictEqual(hc.last('displays.mast.event').value, 4, 'others hear the checked value')
    hc.putSelf.length = 0
    await send('temp', 'change', 400)
    assert.ok(Math.abs(hc.putSelf[0][1] - 303.15) < 1e-9, 'limits are display units, values SI')
    // nonsense reaches nothing
    hc.putSelf.length = 0
    for (const [id, e, v] of [['lamp', 'change', 2], ['lamp', 'change', 'on'], ['lamp', 'change'], ['tint', 'change', 'red'], ['dim', 'change', null], ['dim', 'change', '0.4'], ['dim', 'switch', 0.5], ['lim', 'change', {}]]) assert.strictEqual((await send(id, e, v)).statusCode, 400, `${id} ${JSON.stringify(v)}`)
    assert.deepStrictEqual(hc.putSelf, [])
    // an example to start a layout from: only the names we ship
    assert.strictEqual((await hc.call('GET /api/example', null, {}, { name: '../index' })).code, 404)
    hc.plugin.stop()
  }

  /* ------------------------------------------------------- autopilot -- */
  {
    const PM = 'page p "P"\n  autopilot ap options="Auto:auto,Wind:wind" tacks=on\n  autopilot plain\n'
    const hp = harness({ layouts: [{ id: 'l', mdl: PM }], displays: [{ id: 'mast', layout: 'l' }] })
    const press = (event, value, id = 'ap') => new Promise(resolve => hp.puts['displays.mast.event']('vessels.self', 'displays.mast.event', { page: 'p', id, event, value }, resolve))
    const note = () => hp.last('displays.mast.command').cmds[0]
    const set = (state, rest = {}) => { hp.self = {}; for (const [k, v] of Object.entries({ state, ...rest })) hp.self['steering.autopilot.' + k] = { value: v } }
    // no v2 API: PUT the paths of @signalk/signalk-autopilot
    set('auto')
    for (const [e, v] of [['standby'], ['mode', 1], ['adjust', -10], ['tack', 1], ['tack', -1]]) assert.strictEqual((await press(e, v)).statusCode, 200, e)
    assert.deepStrictEqual(hp.putSelf, [['steering.autopilot.state', 'standby'], ['steering.autopilot.state', 'wind'], ['steering.autopilot.actions.adjustHeading', -10],
      ['steering.autopilot.actions.tack', 'starboard'], ['steering.autopilot.actions.tack', 'port']])
    assert.strictEqual(hp.last('displays.mast.event').value, -1)
    // nonsense never reaches the pilot
    hp.putSelf.length = 0
    for (const [e, v, id] of [['mode', 2], ['mode', -1], ['mode', 'wind'], ['mode', 0.5], ['adjust', 90], ['adjust', '10'], ['adjust', null], ['tack', 0], ['tack', 1, 'plain'], ['click'], ['constructor']]) assert.strictEqual((await press(e, v, id)).statusCode, 400, `${e} ${v}`)
    // engaged is checked on the server too; standby always goes
    for (const st of ['standby', undefined]) {
      set(st)
      assert.match((await press('adjust', 1)).message, /not engaged/)
      assert.match((await press('tack', 1)).message, /not engaged/)
    }
    assert.deepStrictEqual(note(), { id: 'ap', prop: 'text', value: 'Autopilot is not engaged' })
    assert.deepStrictEqual(hp.putSelf, [])
    await press('standby')
    assert.deepStrictEqual(hp.putSelf.pop(), ['steering.autopilot.state', 'standby'])
    // refused, or nobody there
    set('auto')
    const put = hp.app.putSelfPath
    hp.app.putSelfPath = (p, v, cb) => Promise.resolve({ state: 'COMPLETED', statusCode: 405, message: 'PUT not supported for ' + p })
    assert.strictEqual((await press('mode', 0)).statusCode, 400)
    assert.strictEqual(note().value, 'No autopilot on the server')
    hp.app.putSelfPath = put
    // the v2 API: the provider the server uses
    const calls = []
    const fn = name => async (...a) => { calls.push([name, ...a]) }
    const info = { options: { states: [{ name: 'standby' }, { name: 'auto' }], modes: [] }, engaged: true }
    const prov = { getData: async () => info, setState: fn('setState'), setMode: fn('setMode'), engage: fn('engage'), disengage: fn('disengage'), adjustTarget: fn('adjust'), tack: fn('tack') }
    hp.app.autopilotApi = { autopilotProviders: new Map([['px', prov]]), defaultProviderId: 'px', defaultDeviceId: 'dev' }
    hp.putSelf.length = 0
    await press('mode', 0); await press('adjust', 10); await press('tack', -1); await press('standby')
    assert.deepStrictEqual(calls.map(c => c[0]), ['setState', 'adjust', 'tack', 'disengage'])
    assert.deepStrictEqual([calls[0].slice(1), calls[2].slice(1), calls[3].slice(1)], [['auto', 'dev'], ['port', 'dev'], ['dev']])
    assert.ok(Math.abs(calls[1][1] - 10 * Math.PI / 180) < 1e-12)
    for (const d of [-10, -1, 1, 10]) assert.strictEqual(Math.floor(d * Math.PI / 180 * 180 / Math.PI), d, 'signalk-autopilot rounds down')
    assert.deepStrictEqual(hp.putSelf, [])
    assert.match((await press('mode', 1)).message, /no mode wind/)
    // a pilot with modes besides its states
    Object.assign(info, { options: { states: [{ name: 'enabled' }, { name: 'disabled' }], modes: ['auto', 'wind'] }, engaged: false })
    calls.length = 0
    await press('mode', 1)
    assert.deepStrictEqual(calls, [['setMode', 'wind', 'dev'], ['engage', 'dev']])
    // standby: when the API fails, the PUT path is tried
    prov.disengage = async () => { throw new Error('bus down') }
    assert.strictEqual((await press('standby')).statusCode, 200)
    assert.deepStrictEqual(hp.putSelf.pop(), ['steering.autopilot.state', 'standby'])
    prov.tack = async () => { throw { message: 'Unsupported' } }   // eslint-disable-line no-throw-literal
    await press('tack', 1)
    assert.strictEqual(note().value, 'Unsupported')
    hp.plugin.stop()
    assert.strictEqual(note().value, '', 'the message does not stay when the plugin stops')
  }

  // a broken stored layout falls back to the example and reports the error
  const hb = harness({ layouts: [{ id: 'b', mdl: 'page a\n  bogus' }], displays: [{ id: 'mast', layout: 'b' }] })
  assert.strictEqual(hb.last('displays.mast.config').pages.length, 4)
  assert.match(hb.errors.join(), /error in layout b/)
  hb.plugin.stop()

  console.log('compiler + plugin tests passed')
})().catch(e => { console.error(e); process.exit(1) })
