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
  assert.ok(!by['navigation.position'] && !by['navigation.datetime'] && !by['displays.mast.page'] && !by['notifications.mob'] && !by['design.length'] && !by['providers.nmea.deltaRate'])
  assert.strictEqual(sug.filter(w => w.path === 'navigation.speedOverGround').length, 1)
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
  assert.strictEqual(g.pages, 9); assert.strictEqual(g.widgets, 14); assert.deepStrictEqual(g.skipped, [])
  assert.deepStrictEqual(g.doc.pages.map(p => p.layout.size), ['1x2', '1x2', '1x1', '1x1', '1x2', '1x1', '1x2', '1x2', '1x1'], 'grid sized to the page')
  const five = [1, 2, 3, 4, 5].map(i => ({ path: `electrical.batteries.b${i}.voltage`, units: 'V', kind: 'number' }))
  assert.deepStrictEqual(mdl.generate(five, { perPage: 8 }).doc.pages.map(p => p.layout.size), ['2x3'])
  assert.deepStrictEqual(mdl.generate(five, { perPage: 4 }).doc.pages.map(p => p.layout.size), ['2x3'], 'a single value left over joins the page before')
  const six = [1, 2, 3, 4, 5, 6].map(i => ({ path: `electrical.batteries.b${i}.voltage`, units: 'V', kind: 'number' }))
  assert.deepStrictEqual(mdl.generate(six, { perPage: 4 }).doc.pages.map(p => p.layout.size), ['2x2', '1x2'])
  assert.deepStrictEqual(mdl.generate(five, { perPage: 8, orientation: 'landscape' }).doc.pages.map(p => p.layout.size), ['3x2'])
  assert.deepStrictEqual(c.layout.pages[0].widgets.map(w => [w.id, w.unit]), [['sog', 'kn'], ['cog', 'bearing']])
  assert.deepStrictEqual(c.warnings, [])
  // round trip through MDL text
  assert.deepStrictEqual(mdl.compile(mdl.print(g.doc)).layout, c.layout)
  // landscape stack, groups filter, 1 per page -> more pages per group (a single value never joins a page of 1)
  const l = mdl.generate(entries, { orientation: 'landscape', style: 'stack', perPage: 1, groups: ['nav', 'wind'] })
  const lc = mdl.compile(l.doc).layout
  assert.deepStrictEqual([lc.w, lc.h], [1280, 720])
  assert.deepStrictEqual(lc.pages.map(p => [p.id, p.title]), [['nav', 'Navigation'], ['nav2', 'Navigation 2'], ['wind', 'Wind'], ['wind2', 'Wind 2']])
  const ls = mdl.generate(entries, { orientation: 'landscape', perPage: 6, groups: ['nav', 'wind', 'batteries'] }).doc.pages
  assert.deepStrictEqual(ls.map(p => p.layout.size), ['2x1', '2x1', '2x1'])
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

/* ------------------------------------------------ import from KIP / SKip -- */
{
  const KIP = fs.readFileSync(__dirname + '/examples/kip-config.json', 'utf8')
  const info = mdl.kipInfo(KIP)
  assert.deepStrictEqual(info, { source: 'KIP', version: 12, dashboards: [{ name: 'Sailing', widgets: 5 }, { name: 'Boat', widgets: 7 }, { name: 'Chart', widgets: 2 }] })
  // free placement (default, landscape): KIP's 24 x 24 grid below the page indicator
  const r = mdl.importKip(KIP)
  const c = mdl.compile(r.doc)
  assert.deepStrictEqual(c.warnings, [])
  assert.deepStrictEqual([c.layout.w, c.layout.h], [1280, 720])
  assert.deepStrictEqual(c.layout.pages.map(p => [p.id, p.title]), [['sailing', 'Sailing'], ['boat', 'Boat']])
  assert.strictEqual(r.pages, 2); assert.strictEqual(r.widgets, 17)
  assert.deepStrictEqual(r.skipped.map(s => [s.dashboard, s.reason]), [['Chart', 'a chart plotter has no DisplaySK widget'], ['Chart', 'a position has no DisplaySK widget']])
  assert.deepStrictEqual(r.notes, ['Boat: Air: unit "fahrenheit" shown as C'])
  const sail = Object.fromEntries(c.layout.pages[0].widgets.map(w => [w.id, w]))
  assert.deepStrictEqual(['t', 'path', 'unit', 'dec', 'x', 'y', 'w', 'h'].map(k => sail.sog[k]), ['value', 'navigation.speedOverGround', 'kn', 1, 4, 44, 312, 219], '"self." dropped, knots -> kn, box from x=0 y=0 w=6 h=8')
  assert.strictEqual(sail.stw.color, '#3298ff', 'KIP colour names')
  // the wind steer widget: its four wind values in a 2 x 2 block of its box; the unset COG slot left out
  assert.deepStrictEqual(['awa', 'aws', 'twa', 'tws'].map(id => [sail[id].unit, sail[id].x, sail[id].y]), [['angle', 644, 44], ['kn', 964, 44], ['angle', 644, 271], ['kn', 964, 271]])
  assert.deepStrictEqual([sail.heading.t, sail.heading.unit, sail.heading.min, sail.heading.max, sail.heading.sweep, sail.heading.labels, sail.heading.major], ['dial', 'bearing', 0, 360, 360, false, 9], 'compass -> 360 dial, no numbers')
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
  assert.strictEqual(mdl.compile(mdl.importKip(KIP, { placement: 'stack' }).doc).layout.pages[0].widgets.length, 8)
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
  h.call = (route, body, params) => new Promise(resolve => {
    const res = { code: 200, headers: {}, status (c) { this.code = c; return this }, json (j) { resolve({ code: this.code, body: j }) }, type (t) { this.headers.type = t; return this }, set (k, v) { this.headers[k] = v; return this }, send (s) { resolve({ code: this.code, body: s, type: this.headers.type }) }, sendFile (f) { resolve({ code: this.code, file: f }) } }
    h.routes[route]({ body, params: params || {}, get: () => undefined }, res)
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
      { id: 'helm', name: 'Helm', mdl: 'page main "Main"\n  value sog label=SOG path=navigation.speedOverGround unit=kn\n  button lt "LIGHT" put=a.light toggle' }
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

  // a broken stored layout falls back to the example and reports the error
  const hb = harness({ layouts: [{ id: 'b', mdl: 'page a\n  bogus' }], displays: [{ id: 'mast', layout: 'b' }] })
  assert.strictEqual(hb.last('displays.mast.config').pages.length, 4)
  assert.match(hb.errors.join(), /error in layout b/)
  hb.plugin.stop()

  console.log('compiler + plugin tests passed')
})().catch(e => { console.error(e); process.exit(1) })
