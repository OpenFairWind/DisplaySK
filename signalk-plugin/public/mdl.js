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

  const UNITS = ['raw', 'kn', 'm/s', 'km/h', 'deg', 'angle', 'bearing', 'm', 'ft', 'nm', 'C', 'V', 'A', '%', 'W', 'Hz', 'l']
  const UNIT_LABELS = { raw: '', kn: 'kn', 'm/s': 'm/s', 'km/h': 'km/h', deg: '', angle: '', bearing: '', m: 'm', ft: 'ft', nm: 'nm', C: '°C', V: 'V', A: 'A', '%': '%', W: 'W', Hz: 'Hz', l: 'l' }
  const TYPES = ['value', 'text', 'button', 'bar', 'dial', 'slider', 'led',
    'position', 'clock', 'compass', 'wind', 'heel', 'horizon', 'graph', 'select', 'timer', 'battery', 'alert', 'autopilot',
    'tabs', 'switch', 'dimmer', 'stepper', 'card', 'flow', 'tank', 'boat']
  /* widget types that displays older than a firmware version do not draw (they skip them) */
  const NEW_TYPES = [{ since: '0.5.0', types: TYPES.slice(7, 19) }, { since: '0.6.0', types: TYPES.slice(19) }]
  /* widgets that send "change" when touched, and PUT their own path unless told otherwise */
  const CONTROLS = ['switch', 'dimmer', 'stepper']
  const DIRS = ['right', 'left', 'up', 'down']
  const ZONE_STATES = ['nominal', 'warn', 'alarm']
  const CLOCK_FORMATS = ['time', 'hm', 'date', 'datetime']
  const EVENTS = ['click', 'long', 'press', 'release', 'change']
  const SLOTS = ['bg', 'fg', 'dim', 'accent', 'panel', 'port', 'stbd', 'line']
  const FONTS = [20, 28, 40, 48]
  const LIMITS = { pages: 16, widgets: 160, perPage: 32, paths: 128, id: 15, text: 31, label: 15, path: 95, history: 16, selects: 16, options: 6, zones: 4, tabs: 8, rows: 4, plans: 4, shapes: 160, points: 2000, shapePoints: 64 }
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
    minmax: { kind: 'bool', help: 'Show the lowest and highest value since start (command .reset=1 clears them)' },
    minutes: { kind: 'number', min: 1, max: 1440, help: 'Time shown by the graph (value: a small graph behind the number); timer: start length' },
    vertical: { kind: 'bool', help: 'Bar, slider or dimmer that goes upwards' },
    pages: { kind: 'text', help: 'Pages in the tab bar, e.g. overview,lights (default: all, up to 8)' },
    swatch: { kind: 'bool', help: 'Two color dots instead of ON and OFF (offcolor, oncolor), e.g. white and red light' },
    step: { kind: 'number', min: 0, help: 'What − and + add (display units)' },
    rows: { kind: 'text', help: 'Values as path:unit:decimals, separated by commas (up to 4)' },
    dir: { kind: 'enum', values: DIRS, help: 'Where the arrows go when the value is positive' },
    idle: { kind: 'number', min: 0, help: 'No arrows below this value (Signal K units, default 0.1)' },
    capacity: { kind: 'number', min: 0, help: 'Tank size in litres (default: the capacity path of the tank)' },
    since: { kind: 'bool', help: 'Show how much was used or added since the display started (command .reset=1 starts again)' },
    plan: { kind: 'plan', help: 'The drawing to show: a plan of this layout' },
    zones: { kind: 'text', help: 'Colored ranges in display units, e.g. ..3:alarm,3..5:warn (nominal, warn, alarm)' },
    format: { kind: 'enum', values: CLOCK_FORMATS, help: 'time 14:05:09, hm 14:05, date, or datetime' },
    tz: { kind: 'number', min: -12, max: 14, help: 'Hours added to UTC (e.g. 2, -3.5)' },
    options: { kind: 'text', help: 'Choices as Label:value, e.g. Off:0,On:1,Charge:2 (up to 6; autopilot: its modes, up to 4; switch: two, off first)' },
    tacks: { kind: 'bool', help: 'Buttons that tack to port and to starboard (if the autopilot can)' },
    aws: { kind: 'path', help: 'Apparent wind speed' },
    twa: { kind: 'path', help: 'True wind angle' },
    tws: { kind: 'path', help: 'True wind speed' },
    heading: { kind: 'path', help: 'Heading, shown with the wind or the autopilot' },
    tack: { kind: 'int', min: 0, max: 90, help: 'Close-hauled angle: center of the red and green bands (0 = none)' },
    cog: { kind: 'path', help: 'Course over ground marker' },
    waypoint: { kind: 'path', help: 'Bearing to waypoint marker' },
    pitch: { kind: 'path', help: 'Pitch angle (default: from the attitude)' },
    soc: { kind: 'path', help: 'State of charge (default: capacity.stateOfCharge of the battery)' },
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
    value: ['minmax', 'minutes', 'zones'],
    text: [],
    button: ['state'],
    bar: ['min', 'max', 'vertical', 'zones'],
    dial: ['min', 'max', 'sweep', 'rotation', 'ticks', 'major', 'labels', 'zones'],
    slider: ['min', 'max', 'vertical'],
    led: ['oncolor', 'offcolor'],
    position: [],
    clock: ['format', 'tz'],
    compass: ['cog', 'waypoint'],
    wind: ['aws', 'twa', 'tws', 'heading', 'tack'],
    heel: ['max', 'zones'],
    horizon: ['pitch'],
    graph: ['minutes', 'min', 'max', 'zones'],
    select: ['options'],
    timer: ['minutes'],
    battery: ['soc', 'zones', 'since'],
    alert: [],
    autopilot: ['options', 'heading', 'tacks'],
    tabs: ['pages'],
    switch: ['options', 'swatch', 'oncolor', 'offcolor'],
    dimmer: ['vertical'],
    stepper: ['step', 'min', 'max'],
    card: ['rows'],
    flow: ['dir', 'idle'],
    tank: ['capacity', 'since', 'zones'],
    boat: ['plan']
  }
  /* the path a new widget of these types starts from, when path= is left out */
  const DEFAULT_PATH = {
    position: 'navigation.position',
    clock: 'navigation.datetime',
    compass: 'navigation.headingTrue',
    wind: 'environment.wind.angleApparent',
    heel: 'navigation.attitude.roll',
    horizon: 'navigation.attitude',
    autopilot: 'steering.autopilot'
  }
  /* attributes the editor shows first for each type */
  const TYPE_MAIN = {
    value: ['label', 'path', 'unit', 'dec', 'minmax', 'minutes', 'zones'],
    text: ['text', 'path', 'unit', 'dec', 'font', 'align'],
    button: ['text', 'state', 'font'],
    bar: ['label', 'path', 'unit', 'dec', 'min', 'max', 'vertical', 'zones'],
    dial: ['label', 'path', 'unit', 'dec', 'min', 'max', 'sweep', 'rotation', 'ticks', 'major', 'labels', 'zones'],
    slider: ['label', 'path', 'unit', 'dec', 'min', 'max', 'vertical'],
    led: ['label', 'path', 'oncolor', 'offcolor'],
    position: ['label', 'path'],
    clock: ['label', 'path', 'format', 'tz'],
    compass: ['label', 'path', 'cog', 'waypoint'],
    wind: ['label', 'path', 'aws', 'twa', 'tws', 'heading', 'unit', 'dec', 'tack'],
    heel: ['label', 'path', 'max', 'zones'],
    horizon: ['label', 'path', 'pitch'],
    graph: ['label', 'path', 'unit', 'dec', 'minutes', 'min', 'max', 'zones'],
    select: ['label', 'path', 'options'],
    timer: ['label', 'minutes'],
    battery: ['label', 'path', 'soc', 'zones', 'since'],
    alert: ['label', 'path'],
    autopilot: ['label', 'options', 'heading', 'tacks'],
    tabs: ['pages'],
    switch: ['label', 'path', 'options', 'swatch', 'offcolor', 'oncolor'],
    dimmer: ['label', 'path', 'vertical'],
    stepper: ['label', 'path', 'unit', 'dec', 'step', 'min', 'max'],
    card: ['label', 'rows'],
    flow: ['path', 'dir', 'idle'],
    tank: ['label', 'path', 'capacity', 'since', 'zones'],
    boat: ['label', 'plan']
  }
  const ATTR_ORDER = ['label', 'path', 'aws', 'twa', 'tws', 'heading', 'cog', 'waypoint', 'pitch', 'soc', 'plan', 'pages', 'rows', 'state', 'options', 'unit', 'dec',
    'min', 'max', 'step', 'dir', 'idle', 'capacity', 'since', 'swatch', 'minutes', 'minmax', 'vertical', 'zones', 'format', 'tz', 'tack', 'tacks', 'sweep', 'rotation', 'ticks', 'major', 'labels',
    'x', 'y', 'w', 'h', 'weight', 'span', 'rowspan', 'font', 'align', 'color', 'bg', 'oncolor', 'offcolor',
    'radius', 'events', 'put', 'emit', 'value', 'trigger', 'goto']

  /* Drawings of the boat (side and top plans), shown by boat widgets */
  const VIEWS = ['side', 'top', 'other']
  const SHAPES = {
    poly: ['points', 'fill', 'stroke', 'width', 'state', 'oncolor'],
    line: ['points', 'stroke', 'width', 'state', 'oncolor'],
    rect: ['at', 'size', 'fill', 'stroke', 'width', 'state', 'oncolor'],
    circle: ['at', 'r', 'fill', 'stroke', 'width', 'state', 'oncolor'],
    text: ['at', 'color', 'font', 'align', 'state', 'oncolor']
  }
  const PLAN_ORDER = ['view', 'w', 'h', 'at', 'size', 'r', 'points', 'color', 'fill', 'stroke', 'width', 'font', 'align', 'state', 'oncolor']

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
    const doc = { display: {}, themes: { day: {}, night: {} }, plans: [], pages: [] }
    let page = null
    let plan = null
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
        plan = null
        return
      }
      if (kw === 'plan') {
        if (!words[0]) throw new MdlError(`${where}: plan needs an id, e.g. plan side "Side view" view=side`)
        plan = Object.assign({ id: words[0], title: strs[0], attrs, shapes: [], line: lineNo })
        doc.plans.push(plan)
        page = null
        return
      }
      if (kw === 'shape') {
        if (!plan) throw new MdlError(`${where}: "shape" must come after a plan line`)
        const s = { kind: (words[0] || '').toLowerCase(), attrs, line: lineNo }
        if (strs[0] !== undefined) s.text = strs[0]
        plan.shapes.push(s)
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
    for (const P of doc.plans || []) {
      if (out.length) out.push('')
      const a = kvs(P.attrs || {}, PLAN_ORDER)
      out.push(`plan ${P.id}${P.title ? ' ' + quote(P.title) : ''}${a ? ' ' + a : ''}`)
      for (const s of P.shapes || []) {
        const k = kvs(s.attrs || {}, PLAN_ORDER)
        out.push(`  shape ${s.kind}${s.text ? ' ' + quote(s.text) : ''}${k ? ' ' + k : ''}`)
      }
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

  /* "..3:alarm,3..5:warn,14..:warn" -> [[lo, hi, state]], lo or hi null when open */
  function parseZones (v, where) {
    const out = []
    for (const part of String(v).split(',').map(s => s.trim()).filter(Boolean)) {
      const m = /^(-?\d+(?:\.\d+)?)?\.\.(-?\d+(?:\.\d+)?)?:([a-z]+)$/i.exec(part)
      if (!m || (m[1] === undefined && m[2] === undefined)) throw new MdlError(`${where}: zone "${part}": use FROM..TO:state, e.g. ..3:alarm,3..5:warn`)
      const st = m[3].toLowerCase()
      if (!ZONE_STATES.includes(st)) throw new MdlError(`${where}: zone state "${m[3]}" unknown (${ZONE_STATES.join(', ')})`)
      const lo = m[1] === undefined ? null : +m[1]
      const hi = m[2] === undefined ? null : +m[2]
      if (lo !== null && hi !== null && hi <= lo) throw new MdlError(`${where}: zone "${part}": the end must be greater than the start`)
      out.push([lo, hi, st])
    }
    if (out.length > LIMITS.zones) throw new MdlError(`${where}: max ${LIMITS.zones} zones`)
    return out
  }

  /* "Off:0,On:1" -> { opts: ['Off', 'On'], vals: ['0', '1'] }; a label alone is its own value */
  function parseOptions (v, where) {
    const opts = []
    const vals = []
    for (const part of String(v).split(',').map(s => s.trim()).filter(Boolean)) {
      const i = part.lastIndexOf(':')
      const label = (i > 0 ? part.slice(0, i) : part).trim()
      const val = (i > 0 ? part.slice(i + 1) : part).trim()
      if (!label || !val) throw new MdlError(`${where}: option "${part}": use Label:value`)
      if (utf8Len(label) > LIMITS.label || utf8Len(val) > LIMITS.label) throw new MdlError(`${where}: option "${part}": label and value max ${LIMITS.label} characters`)
      opts.push(label)
      vals.push(val)
    }
    if (opts.length < 2 || opts.length > LIMITS.options) throw new MdlError(`${where}: options needs 2 to ${LIMITS.options} choices, e.g. options="Off:0,On:1"`)
    return { opts, vals }
  }

  function utf8Len (s) { return unescape(encodeURIComponent(s)).length }

  /* "a.b:V:1,c.d:A" -> the rows of a card; unit raw and 1 decimal when left out */
  function parseRows (v, where) {
    const rows = []
    for (const part of String(v).split(',').map(s => s.trim()).filter(Boolean)) {
      const [path, unit, dec, more] = part.split(':').map(s => s.trim())
      if (!path || more !== undefined) throw new MdlError(`${where}: row "${part}": use path:unit:decimals`)
      if (unit && !UNITS.includes(unit)) throw new MdlError(`${where}: unit "${unit}" unknown (${UNITS.join(' ')})`)
      rows.push({ path, unit: unit || 'raw', dec: dec ? num(dec, where, { min: 0, max: 3, int: true }) : dec === undefined ? 1 : 0 })
    }
    if (!rows.length || rows.length > LIMITS.rows) throw new MdlError(`${where}: rows needs 1 to ${LIMITS.rows} values, e.g. rows="electrical.ac.shore.voltage:V:0"`)
    return rows
  }

  /* ------------------------------------------------------------- plans -- */

  /* "10,20 30,40~" -> { pts: [10, 20, 30, 40], s: '01' }; ~ marks a point the outline goes
     through as a curve. Coordinates are whole plan units. */
  function parsePoints (v, where) {
    const pts = []
    let s = ''
    for (const part of String(v || '').trim().split(/\s+/).filter(Boolean)) {
      const m = /^(-?\d+(?:\.\d+)?),(-?\d+(?:\.\d+)?)(~?)$/.exec(part)
      if (!m) throw new MdlError(`${where}: point "${part}": use x,y or x,y~ (a curve through the point)`)
      for (const c of [m[1], m[2]]) pts.push(num(c, where, { min: -4096, max: 8192, int: true }))
      s += m[3] ? '1' : '0'
    }
    return { pts, s }
  }

  /* The outline as straight segments: [x, y, ...]. A stretch next to a smooth point is a cubic
     Hermite curve in 8 steps. Same numbers as plan.c plan_flatten(). */
  function planFlatten (pts, s, closed) {
    const n = pts.length / 2
    const out = []
    if (!n) return out
    out.push(pts[0], pts[1])
    const at = (i, c) => pts[((i % n + n) % n) * 2 + c]
    const smooth = i => s[(i + n) % n] === '1' && (closed || (i > 0 && i < n - 1))
    for (let i = 0; i < (closed ? n : n - 1); i++) {
      const j = i + 1
      const a = smooth(i)
      const b = smooth(j % n)
      if (!a && !b) { out.push(at(j, 0), at(j, 1)); continue }
      for (let k = 1; k <= 8; k++) {
        const t = k / 8
        const h1 = t * t * t - 2 * t * t + t
        const h2 = 3 * t * t - 2 * t * t * t
        const h3 = t * t * t - t * t
        for (let c = 0; c < 2; c++) {
          const p0 = at(i, c)
          const p1 = at(j, c)
          const m0 = a ? (p1 - at(i - 1, c)) / 2 : p1 - p0
          const m1 = b ? (at(j + 1, c) - p0) / 2 : p1 - p0
          out.push(p0 * (1 - h2) + p1 * h2 + m0 * h1 + m1 * h3)
        }
      }
    }
    return out
  }

  function pair (v, where, what, opt) {
    const p = String(v === undefined ? '' : v).split(',').map(x => x.trim())
    if (p.length !== 2) throw new MdlError(`${where}: ${what}, got "${v === undefined ? '' : v}"`)
    return p.map(x => num(x, where, Object.assign({ int: true }, opt)))
  }

  /* one shape of a plan -> what the display draws: poly, line or text */
  function compileShape (S, where) {
    const kind = S.kind
    if (!SHAPES[kind]) throw new MdlError(`${where}: unknown shape "${kind}" (${Object.keys(SHAPES).join(', ')})`)
    const A = {}
    for (const [k, v] of Object.entries(S.attrs || {})) {
      if (v === undefined || v === '') continue
      if (!SHAPES[kind].includes(k)) throw new MdlError(`${where}: "${k}" is not an attribute of a ${kind}`)
      A[k] = String(v)
    }
    const o = { k: kind === 'line' || kind === 'text' ? kind : 'poly' }
    const box = { min: -4096, max: 8192 }
    if (kind === 'text') {
      o.pts = pair(A.at, where, 'text needs at=x,y', box)
      o.text = String(S.text || '').slice(0, 15)
      if (!o.text) throw new MdlError(`${where}: a text needs its words, e.g. shape text "SALOON" at=100,50`)
      if (utf8Len(o.text) > 23) throw new MdlError(`${where}: text too long`)
      o.fill = color(A.color || 'dim', where)
      o.font = A.font === undefined ? 20 : num(A.font, where, { int: true })
      if (!FONTS.includes(o.font)) throw new MdlError(`${where}: font must be one of ${FONTS.join(', ')}`)
      if (A.align !== undefined) {
        if (!['left', 'center', 'right'].includes(A.align)) throw new MdlError(`${where}: align must be left, center or right`)
        o.align = A.align
      }
    } else {
      if (kind === 'rect') {
        const [x, y] = pair(A.at, where, 'rect needs at=x,y', box)
        const [w, h] = pair(A.size, where, 'rect needs size=w,h', { min: 1, max: 4096 })
        o.pts = [x, y, x + w, y, x + w, y + h, x, y + h]
      } else if (kind === 'circle') {
        const [x, y] = pair(A.at, where, 'circle needs at=x,y (its center)', box)
        const [rx, ry] = pair(A.r !== undefined && !A.r.includes(',') ? A.r + ',' + A.r : A.r, where, 'circle needs r=radius or r=rx,ry', { min: 1, max: 4096 })
        o.pts = []
        for (let i = 0; i < 12; i++) o.pts.push(Math.round(x + rx * Math.cos(i * Math.PI / 6)), Math.round(y + ry * Math.sin(i * Math.PI / 6)))
        o.s = '1'.repeat(12)
      } else {
        const p = parsePoints(A.points, where)
        const least = kind === 'line' ? 2 : 3
        if (p.s.length < least || p.s.length > LIMITS.shapePoints) throw new MdlError(`${where}: a ${kind} needs ${least} to ${LIMITS.shapePoints} points`)
        o.pts = p.pts
        if (p.s.includes('1')) o.s = p.s
      }
      if (A.fill !== undefined && A.fill !== 'none') o.fill = color(A.fill, where)
      if (A.stroke !== undefined && A.stroke !== 'none') o.stroke = color(A.stroke, where)
      if (kind === 'line' || (!o.fill && !o.stroke && !A.state)) o.stroke = o.stroke || 'fg'
      if (o.stroke) o.sw = A.width === undefined ? 3 : num(A.width, where, { min: 1, max: 100, int: true })
    }
    if (A.state) {
      if (utf8Len(A.state) > LIMITS.path) throw new MdlError(`${where}: path too long`)
      o.state = A.state
      o.on = color(A.oncolor || 'accent', where)
    } else if (A.oncolor) throw new MdlError(`${where}: oncolor needs state=, the path that lights the shape`)
    return o
  }

  /* the drawings of a document: { id: compiled plan } */
  function compilePlans (doc) {
    const out = {}
    for (const P of doc.plans || []) {
      const where = P.line ? `line ${P.line} (plan)` : `plan "${P.id}"`
      if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(P.id || '') || P.id.length > LIMITS.id) throw new MdlError(`${where}: bad plan id "${P.id}" (letters, digits, _; max ${LIMITS.id})`)
      if (Object.prototype.hasOwnProperty.call(out, P.id)) throw new MdlError(`${where}: duplicate plan id "${P.id}"`)
      const A = P.attrs || {}
      for (const k of Object.keys(A)) if (!['view', 'w', 'h'].includes(k)) throw new MdlError(`${where}: unknown key "${k}"`)
      if (A.view !== undefined && !VIEWS.includes(A.view)) throw new MdlError(`${where}: view must be ${VIEWS.join(', ')}`)
      const size = (v, def) => v === undefined || v === '' ? def : num(v, where, { min: 10, max: 4096, int: true })
      out[P.id] = {
        id: P.id, w: size(A.w, 1000), h: size(A.h, A.view === 'side' ? 1200 : 400),
        shapes: (P.shapes || []).map((S, i) => compileShape(S, S.line ? `line ${S.line} (shape)` : `plan "${P.id}" shape ${i + 1}`))
      }
    }
    return out
  }

  /* Is a switch on? 1, 0, or -1 when its state is not known. Same as layout.c layout_switch(). */
  function switchState (w, v) {
    if (v === undefined || v === null || typeof v === 'object') return -1
    if (w && w.vals) return selectIndex(w, v)
    if (typeof v === 'string') return ['', '0', 'off', 'false', 'standby', 'disabled'].includes(v.toLowerCase()) ? 0 : 1
    return v && !Number.isNaN(v) ? 1 : 0
  }

  /* Widgets that show several values: w.path is the first, w.p the others, in the order
     layout.c / widgets.c expects ('' = not set). Every entry is one scalar path. */
  function expandPaths (w, kv, where) {
    if (!w.path && DEFAULT_PATH[w.t]) w.path = DEFAULT_PATH[w.t]
    const base = w.path
    const need = eg => { if (!base) throw new MdlError(`${where}: ${w.t} needs path=, e.g. path=${eg}`) }
    switch (w.t) {
      case 'position': w.path = base + '.latitude'; w.p = [base + '.longitude']; break
      case 'compass': w.p = [kv.cog || '', kv.waypoint || '']; break
      case 'wind': w.p = [kv.aws || '', kv.twa || '', kv.tws || '', kv.heading || '']; break
      case 'horizon':
        if (!kv.pitch && /\.(roll|pitch|yaw)$/.test(base)) throw new MdlError(`${where}: path is the attitude (navigation.attitude), or a roll angle with pitch= as well`)
        w.p = [kv.pitch || base + '.pitch']
        if (!kv.pitch) w.path = base + '.roll'
        break
      case 'battery':
        need('electrical.batteries.house')
        w.path = kv.soc || base + '.capacity.stateOfCharge'
        w.p = [base + '.voltage', base + '.current', base + '.temperature', base + '.capacity.timeRemaining']
        break
      case 'alert':
        need('notifications.navigation.anchor')
        if (!/^notifications\./.test(base)) throw new MdlError(`${where}: an alert shows a notification: path=notifications.…`)
        w.path = base + '.state'
        w.p = [base + '.message']
        break
      case 'autopilot':   // Signal K has one place for it, and the plugin steers that one
        if (base !== 'steering.autopilot') throw new MdlError(`${where}: an autopilot always works on steering.autopilot: leave path= out`)
        w.path = base + '.state'
        w.p = ['.target', '.target.headingMagnetic', '.target.windAngleApparent', '.mode', '.engaged'].map(x => base + x).concat(kv.heading || 'navigation.headingMagnetic')
        break
      case 'switch': need('electrical.switches.cabin.state'); break
      case 'stepper': need('electrical.ac.shore.currentLimit'); break
      case 'flow': need('electrical.batteries.house.current'); break
      case 'dimmer': {
        need('electrical.switches.cabin')
        const b = base.replace(/\.(state|dimmingLevel)$/, '')
        w.path = b + '.dimmingLevel'
        w.p = [b + '.state']
        break
      }
      case 'tank': {
        need('tanks.fuel.0')
        const b = base.replace(/\.currentLevel$/, '')
        w.path = b + '.currentLevel'
        w.p = [w.cap === undefined ? b + '.capacity' : '']
        break
      }
      case 'graph': need('environment.wind.speedTrue'); break
      case 'select': need('electrical.chargers.main.mode'); break
    }
    for (const x of [w.path, ...(w.p || [])]) if (x && utf8Len(x) > LIMITS.path) throw new MdlError(`${where}: path too long`)
  }

  /* ----------------------------------------------------------- compile -- */

  function compile (input) {
    const doc = typeof input === 'string' ? parse(input) : input
    const out = Object.assign({ v: 2 }, DISPLAY_DEFAULTS, { themes: JSON.parse(JSON.stringify(DEFAULT_THEMES)), pages: [] })
    const actions = {}
    const warnings = []
    const ids = new Set()
    let nwidgets = 0
    let nhistory = 0
    let nselects = 0
    const plans = compilePlans(doc)
    const usedPlans = new Set()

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
        if (kv.minmax !== undefined && bool(kv.minmax)) w.minmax = true
        if (kv.vertical !== undefined && bool(kv.vertical)) w.vert = true
        if (kv.zones) w.zones = parseZones(kv.zones, where)
        if (kv.minutes !== undefined) w.mins = num(kv.minutes, where, { min: 1, max: kw === 'timer' ? 60 : 1440 })
        if (kw === 'graph' && w.mins === undefined) w.mins = 10
        if (kw === 'timer' && w.mins === undefined) w.mins = 5
        if (kw === 'clock') {
          w.fmt = kv.format || 'time'
          if (!CLOCK_FORMATS.includes(w.fmt)) throw new MdlError(`${where}: format must be ${CLOCK_FORMATS.join(', ')}`)
          w.tz = kv.tz === undefined ? 0 : Math.round(num(kv.tz, where, { min: -12, max: 14 }) * 60)
        }
        if (kw === 'wind') {
          if (!w.unit) w.unit = 'kn'
          w.tack = kv.tack === undefined ? 40 : num(kv.tack, where, { min: 0, max: 90, int: true })
        }
        if (kw === 'select') {
          if (!kv.options) throw new MdlError(`${where}: select needs options=, e.g. options="Off:0,On:1"`)
          Object.assign(w, parseOptions(kv.options, where))
          if (++nselects > LIMITS.selects) throw new MdlError(`${where}: max ${LIMITS.selects} select and autopilot widgets`)
        }
        if (kw === 'autopilot') {
          Object.assign(w, parseOptions(kv.options || 'Auto:auto,Wind:wind', where))
          if (w.opts.length > 4) throw new MdlError(`${where}: max 4 modes in options=`)
          if (w.vals.some(v => /^(standby|off|disabled|disengaged)$/i.test(v))) throw new MdlError(`${where}: STANDBY has its own button: options= lists the other modes`)
          if (++nselects > LIMITS.selects) throw new MdlError(`${where}: max ${LIMITS.selects} select and autopilot widgets`)
          if (kv.tacks !== undefined && bool(kv.tacks)) w.tacks = true
        }
        if (kw === 'heel') {
          if (w.max === undefined) w.max = 40
          if (w.max < 5 || w.max > 90) throw new MdlError(`${where}: max must be 5 to 90 degrees`)
        }
        if (w.mins !== undefined && kw !== 'timer' && ++nhistory > LIMITS.history) throw new MdlError(`${where}: max ${LIMITS.history} graphs (graph, or value with minutes=)`)
        if (kw === 'slider' && w.vert && w.max === undefined) w.max = 100
        if (kw === 'switch') {
          if (kv.options) {
            Object.assign(w, parseOptions(kv.options, where))
            if (w.opts.length !== 2) throw new MdlError(`${where}: a switch has two options, off first, e.g. options="Off:0,On:1"`)
            if (++nselects > LIMITS.selects) throw new MdlError(`${where}: max ${LIMITS.selects} select and autopilot widgets, and switches with options=`)
          }
          if (kv.swatch !== undefined && bool(kv.swatch)) w.swatch = true
        }
        if (kw === 'stepper') {
          if (w.min === undefined) w.min = 0
          if (w.max === undefined) w.max = 100
          w.step = kv.step === undefined ? 1 : num(kv.step, where, { min: 0.001, max: 1e6 })
        }
        if (kw === 'card') {
          const rows = parseRows(kv.rows || (w.path ? [w.path, w.unit || 'raw', w.dec === undefined ? 1 : w.dec].join(':') : ''), where)
          delete w.unit
          delete w.dec
          w.path = rows[0].path
          w.p = rows.slice(1).map(r => r.path)
          w.units = rows.map(r => r.unit)
          w.decs = rows.map(r => r.dec)
        }
        if (kw === 'flow') {
          w.dir = kv.dir || 'right'
          if (!DIRS.includes(w.dir)) throw new MdlError(`${where}: dir must be ${DIRS.join(', ')}`)
          w.idle = kv.idle === undefined ? 0.1 : num(kv.idle, where, { min: 0 })
        }
        if (kw === 'tank' && kv.capacity !== undefined && kv.capacity !== '') w.cap = num(kv.capacity, where, { min: 0.1, max: 1e6 })
        if (['tank', 'battery'].includes(kw) && kv.since !== undefined && bool(kv.since)) w.since = true
        if (kw === 'boat') {
          if (!kv.plan) throw new MdlError(`${where}: boat needs plan=, the id of a plan of this layout`)
          if (!Object.prototype.hasOwnProperty.call(plans, kv.plan)) throw new MdlError(`${where}: no plan "${kv.plan}"`)
          w.plan = kv.plan
          usedPlans.add(kv.plan)
        }
        expandPaths(w, kv, where)
        if (CONTROLS.includes(kw) && !kv.put && !kv.emit) kv.put = kw === 'dimmer' ? kv.path : w.path

        let events = kv.events !== undefined ? kv.events.split(',').map(s => s.trim()).filter(Boolean) : null
        if (events) for (const e of events) if (!EVENTS.includes(e)) throw new MdlError(`${where}: unknown event "${e}" (${EVENTS.join(', ')})`)
        const doesSomething = kv.put || kv.emit || kv.goto || flags.includes('toggle')
        if (!events && Object.keys(perEvent).length) events = Object.keys(perEvent)
        if (!events) {
          if (kw === 'button') events = ['click']
          else if (kw === 'dimmer') events = ['change', 'switch']
          else if (['slider', 'select', 'switch', 'stepper'].includes(kw)) events = ['change']
          else events = doesSomething ? ['click'] : []
        }
        if (events.length) w.ev = events
        if (kw === 'dimmer' && kv.events !== undefined) throw new MdlError(`${where}: a dimmer always sends "change" and "switch"`)
        if (kw === 'tabs' && (kv.put || kv.emit || kv.goto || events.length)) throw new MdlError(`${where}: tabs change the page: no events, action or goto`)
        if (CONTROLS.includes(kw) && (flags.length || kv.value !== undefined || kv.trigger !== undefined || Object.keys(perEvent).length)) throw new MdlError(`${where}: a ${kw} sends its own values: no toggle, value= or trigger=`)
        if (['slider', 'select', 'switch', 'stepper'].includes(kw) && !events.includes('change')) throw new MdlError(`${where}: a ${kw} must send "change"`)
        if (kw === 'timer' && (kv.put || kv.emit || kv.goto || events.length)) throw new MdlError(`${where}: a timer runs on the display: no events, action or goto`)

        if (kw === 'autopilot' && (kv.put || kv.emit || kv.goto || events.length)) throw new MdlError(`${where}: an autopilot has its own buttons: no events, action or goto`)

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

        const trigger = kv.trigger || (['slider', 'select', ...CONTROLS].includes(kw) ? 'change' : events[0] || 'click')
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
          if (kw === 'dimmer') {   // two paths: the level and the switch
            const b = (kv.put || kv.emit).replace(/\.(state|dimmingLevel)$/, '')
            const a = actions[id]
            a.paths = { change: b + '.dimmingLevel', switch: b + '.state' }
            a.triggers = { change: undefined, switch: undefined }
            a.state = b + '.state'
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

    for (const p of pages) {
      for (const { w, where } of p.items) {
        if (w.t === 'autopilot' && (w.w < 400 || w.h < 300)) warnings.push(`${where}: "${w.id}" is ${w.w}x${w.h}: its buttons are hard to hit below 400x300`)
      }
    }

    // tab bars: the pages they show, by index
    for (const p of pages) {
      for (const it of p.items) {
        if (it.w.t !== 'tabs') continue
        const names = it.kv.pages ? it.kv.pages.split(',').map(s => s.trim()).filter(Boolean) : pages.map(x => x.id)
        for (const g of names) if (!pageIds.has(g)) throw new MdlError(`${it.where}: pages: "${g}" is not a page of this layout`)
        if (names.length > LIMITS.tabs) throw new MdlError(`${it.where}: max ${LIMITS.tabs} tabs: choose the pages with pages=`)
        it.w.pages = pages.map((x, i) => i).filter(i => names.includes(pages[i].id))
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
        for (const x of it.w.p || []) if (x) paths.add(x)
        if (it.w.state) paths.add(it.w.state)
      }
    }
    const drawn = Object.values(plans).filter(P => usedPlans.has(P.id))   // the others stay in the editor
    for (const P of drawn) for (const S of P.shapes) if (S.state) paths.add(S.state)
    if (drawn.length > LIMITS.plans) throw new MdlError(`max ${LIMITS.plans} plans in boat widgets`)
    const nshapes = drawn.reduce((a, P) => a + P.shapes.length, 0)
    const npoints = drawn.reduce((a, P) => a + P.shapes.reduce((b, S) => b + S.pts.length / 2, 0), 0)
    if (nshapes > LIMITS.shapes) throw new MdlError(`too many shapes in the plans (${nshapes}, max ${LIMITS.shapes})`)
    if (npoints > LIMITS.points) throw new MdlError(`too many points in the plans (${npoints}, max ${LIMITS.points})`)
    if (paths.size > LIMITS.paths) throw new MdlError(`too many different Signal K paths (${paths.size}, max ${LIMITS.paths})`)

    const layout = {
      v: 2, w: out.w, h: out.h, orientation: out.orientation, swipe: out.swipe, tapnext: out.tapnext, indicator: out.indicator, stale: out.stale,
      themes: out.themes,
      pages: pages.map(p => ({ id: p.id, title: p.title, widgets: p.items.map(it => it.w) }))
    }
    if (drawn.length) layout.plans = drawn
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

  /* What an autopilot widget shows, from its values: the same rules as layout.c layout_pilot().
     get(path) -> value or undefined. num is the target (rad), or the heading when not engaged. */
  function pilotState (w, get) {
    const str = p => { const v = get(p); return typeof v === 'string' && v ? v : undefined }
    const num = p => { const v = get(p); return typeof v === 'number' && Number.isFinite(v) ? v : undefined }
    const [tgt, tgtHdg, tgtAwa, modePath, engagedPath, head] = w.p
    const st = str(w.path)
    const md = str(modePath)
    const en = typeof get(engagedPath) === 'boolean' ? get(engagedPath) : undefined
    const o = { known: st !== undefined || en !== undefined, engaged: false, opt: -1, wind: false, name: '--', heading: num(head) }
    if (o.known) {
      o.engaged = pilotOff(st) ? false : en !== undefined ? en : true
      if (!o.engaged) o.name = 'STANDBY'
      else {
        let mode = [st, md].find(x => x !== undefined && w.vals.includes(x))
        o.opt = mode === undefined ? -1 : w.vals.indexOf(mode)
        if (mode === undefined) mode = md || st || 'engaged'
        o.name = (o.opt >= 0 ? w.opts[o.opt] : mode).replace(/[a-z]/g, c => c.toUpperCase())
        o.wind = /[wW]ind/.test(mode)
      }
    }
    const t = num(o.wind ? tgtAwa : tgtHdg)
    o.num = !o.engaged ? o.heading : t !== undefined ? t : num(tgt)
    return o
  }
  const pilotOff = s => ['standby', 'off', 'disabled', 'disengaged'].includes(s)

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
      case 'l': return v * 1000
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
      case 'l': return v / 1000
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

  /* ------------------------------------------ values of the new widgets -- */

  /* Signal K sends some values as objects: a position, the attitude, a notification.
     The layout names their members (navigation.position.latitude); objectOf() is the path
     to subscribe to for one, or null. Same rule as layout.c layout_object_path(). */
  function objectOf (path) {
    const m = /^(.+)\.(latitude|longitude|altitude|roll|pitch|yaw)$/.exec(path) || /^(notifications\..+)\.(state|message)$/.exec(path)
    return m ? m[1] : null
  }

  /* the layout's paths and the objects they are members of: what to subscribe to */
  function subscriptions (paths) {
    return [...new Set((paths || []).flatMap(p => [p, objectOf(p)]).filter(Boolean))]
  }

  /* one delta value into values{}: an object also by member; null clears the members */
  function storeValue (values, path, value) {
    values[path] = value
    if (value && typeof value === 'object') {
      for (const [k, v] of Object.entries(value)) if (v === null || typeof v !== 'object') values[path + '.' + k] = v
    } else if (value === null) {
      for (const k of Object.keys(values)) if (objectOf(k) === path) values[k] = null
    }
  }

  /* 0 = in no zone, 1 nominal, 2 warn, 3 alarm: the most severe zone the value is in (display units) */
  function zoneOf (zones, disp) {
    let z = 0
    if (!Number.isFinite(disp)) return 0
    for (const [lo, hi, st] of zones || []) {
      if ((lo === null || disp >= lo) && (hi === null || disp <= hi)) z = Math.max(z, ZONE_STATES.indexOf(st) + 1)
    }
    return z
  }

  /* 40.853333 -> 40°51.200'N */
  function coord (deg, lon) {
    const max = lon ? 180 : 90
    if (typeof deg !== 'number' || !Number.isFinite(deg) || Math.abs(deg) > max) return '--'
    const t = Math.round(Math.abs(deg) * 60000)
    const d = Math.floor(t / 60000)
    const m = t % 60000
    const pad = (n, w) => String(n).padStart(w, '0')
    return `${pad(d, lon ? 3 : 2)}°${pad(Math.floor(m / 1000), 2)}.${pad(m % 1000, 3)}'${deg < 0 ? (lon ? 'W' : 'S') : (lon ? 'E' : 'N')}`
  }

  /* ISO 8601 UTC + offset -> { time, date } text, or null */
  function clock (iso, tzMin, fmt) {
    const m = /^(\d{4})-(\d\d)-(\d\d)T(\d\d):(\d\d):(\d\d)/.exec(typeof iso === 'string' ? iso : '')
    if (!m || +m[2] < 1 || +m[2] > 12 || +m[3] < 1 || +m[3] > 31 || +m[4] > 23 || +m[5] > 59 || +m[6] > 60) return null
    const d = new Date(Date.UTC(+m[1], +m[2] - 1, +m[3], +m[4], +m[5] + (tzMin || 0), +m[6]))
    const p = n => String(n).padStart(2, '0')
    const MON = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec']
    return {
      time: `${p(d.getUTCHours())}:${p(d.getUTCMinutes())}${fmt === 'time' ? ':' + p(d.getUTCSeconds()) : ''}`,
      date: `${d.getUTCDate()} ${MON[d.getUTCMonth()]} ${d.getUTCFullYear()}`
    }
  }

  /* the option a value selects, or -1 (same as layout.c layout_select_index) */
  function selectIndex (w, v) {
    if (v === undefined || v === null || typeof v === 'object') return -1
    return (w.vals || []).findIndex(x => typeof v === 'number' ? x !== '' && Number(x) === v : typeof v === 'boolean' ? (x === String(v) || x === (v ? '1' : '0')) : x === v)
  }

  /* 0 = no alarm, 2 warn, 3 alarm, -1 = unknown state */
  function alertLevel (state) {
    if (['nominal', 'normal'].includes(state)) return 0
    if (['alert', 'warn'].includes(state)) return 2
    if (['alarm', 'emergency'].includes(state)) return 3
    return -1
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
   *   entries: [{ path, units?, kind?, zones? }] or path strings. units is the Signal K
   *            meta unit (m/s, rad, K, ratio, V, A, m, Hz…), kind the value's
   *            type (number, boolean, string, object, null).
   * suggest(entries) -> [{ group, inst, path, type, label, unit, dec, min, max, zones, id }]
   *   one widget per usable path, in display order; warn and alarm zones from the meta.
   *   The position, the date and time and the attitude get their own widgets. Left out:
   *   other strings and objects, the displays' own paths, notifications, the server's and the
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

  /* Signal K meta zones (SI) -> zones= text in the display unit, or '' */
  function zonesFromMeta (zones, unit) {
    const out = []
    for (const z of Array.isArray(zones) ? zones : []) {
      if (!z || typeof z !== 'object') continue
      const st = { alert: 'warn', warn: 'warn', alarm: 'alarm', emergency: 'alarm' }[z.state]
      const b = v => typeof v === 'number' && Number.isFinite(v) ? String(Math.round((['angle', 'bearing'].includes(unit) ? toDisplay('deg', v) : toDisplay(unit || 'raw', v)) * 1000) / 1000) : ''
      const lo = b(z.lower)
      const hi = b(z.upper)
      if (st && (lo !== '' || hi !== '') && !(lo !== '' && hi !== '' && +hi <= +lo) && !/e/.test(lo + hi)) out.push({ st, t: `${lo}..${hi}:${st}` })
    }
    // the alarms first, should there be more than fit
    return out.sort((a, b) => (b.st === 'alarm') - (a.st === 'alarm')).slice(0, LIMITS.zones).map(z => z.t).join(',')
  }

  /* values that are not one number, each shown by a widget of its own */
  const SPECIAL = {
    'navigation.position': { type: 'position', id: 'pos', label: 'POSITION', kind: 'object' },
    'navigation.datetime': { type: 'clock', id: 'utc', label: 'UTC', kind: 'string' },
    'navigation.attitude': { type: 'horizon', id: 'attitude', label: 'ATTITUDE', kind: 'object' }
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
      const sp = SPECIAL[path]
      if (sp) {
        if (e.kind === sp.kind) out.push({ group: 'nav', path, type: sp.type, inst: '', label: sp.label, id: sp.id })
        continue
      }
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
      const zones = ['value', 'bar'].includes(w.type) ? zonesFromMeta(e.zones, w.unit) : ''
      if (zones) w.zones = zones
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
      .map(w => ({ w, known: KNOWN[w.path] ? KNOWN_ORDER.indexOf(w.path) : SPECIAL[w.path] ? 1e5 : 1e6 }))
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

  /* the paths a widget of a doc takes from the display's budget */
  function scalarsOf (w) {
    const a = Object.assign({ path: w.path }, w.attrs || {})
    const c = { t: w.type, path: a.path }
    try { expandPaths(c, a, '') } catch (e) { /* incomplete: the compiler reports it */ }
    return [c.path, ...(c.p || []), a.state].filter(Boolean)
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
    for (const p of doc.pages) for (const w of p.widgets) for (const x of scalarsOf(w)) paths.add(x)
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
          const own = scalarsOf(w).filter(x => !paths.has(x))
          if (nwidgets >= LIMITS.widgets || paths.size + own.length > LIMITS.paths) { skipped.push(w.path); continue }
          const id = uniqueId(w.id || w.label.toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_+|_+$/g, ''), ids)
          ids.add(id)
          for (const x of own) paths.add(x)
          nwidgets++
          const attrs = { label: chunk.inst && w.bare ? w.bare : w.label, path: w.path }
          if (w.unit) attrs.unit = w.unit
          if (w.dec !== undefined) attrs.dec = String(w.dec)
          if (w.min !== undefined) { attrs.min = String(w.min); attrs.max = String(w.max) }
          if (w.zones) attrs.zones = w.zones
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

  /* ---------------------------------------- import from KIP and SKip -- */

  /*
   * KIP (github.com/mxtommy/Kip) and SKip (github.com/halos-org/skip, a fork of KIP 4.8)
   * keep their configuration as { app, theme, dashboards }: the file KIP downloads
   * (KipConfig.json, SkipConfig.json), and the value they save on the server under
   * applicationData/{global|user}/{kip|skip}/11/<name>. A dashboard is
   *   { id, name, icon, configuration: [gridstack node] }
   *   node: { x, y, w, h, selector, input: { widgetProperties: { type, uuid, config } },
   *           subGridOpts?: { children: [node] } }   (a group of widgets)
   * on a 24 x 24 grid that fills the screen. config.paths maps a slot name (numericPath,
   * gaugePath…) to { path, convertUnitTo }, or is an array of { pathID, path } for switch panels.
   *
   * kipInfo(json)  -> { source, version, dashboards: [{ name, widgets }] }  (throws on other JSON)
   * importKip(json, opts) -> { doc, pages, widgets, skipped: [{ dashboard, widget, reason }], notes }
   *   opts: orientation (portrait|landscape), placement (free = KIP's positions, grid, stack),
   *         dashboards (indexes to import; default all), into (a doc to add pages to)
   */
  const KIP_GRID = 24
  const KIP_COLORS = { blue: '#3298ff', green: '#00d000', orange: '#ff9100', yellow: '#ffdf00', pink: '#fc0fc0', purple: '#a020f0', grey: '#b5b5b5' }
  /* KIP/SKip measure (convertUnitTo) -> [SI = v * a + b, DisplaySK unit or null when it has none] */
  const KIP_MEASURES = {
    knots: [0.514444444, 0, 'kn'], 'm/s': [1, 0, 'm/s'], kph: [1 / 3.6, 0, 'km/h'], mph: [0.44704, 0, 'kn'],
    K: [1, 0, 'raw'], celsius: [1, 273.15, 'C'], fahrenheit: [5 / 9, 273.15 - 32 * 5 / 9, 'C'],
    m: [1, 0, 'm'], mm: [0.001, 0, 'm'], feet: [0.3048, 0, 'ft'], inch: [0.0254, 0, 'ft'], fathom: [1.8288, 0, 'm'],
    nm: [1852, 0, 'nm'], km: [1000, 0, 'nm'], mi: [1609.344, 0, 'nm'],
    V: [1, 0, 'V'], mV: [0.001, 0, 'V'], A: [1, 0, 'A'], mA: [0.001, 0, 'A'],
    rad: [1, 0, 'raw'], deg: [Math.PI / 180, 0, 'deg'], 'rad/s': [1, 0, 'raw'], 'deg/s': [Math.PI / 180, 0, 'deg'],
    percent: [0.01, 0, '%'], percentraw: [1, 0, 'raw'], ratio: [1, 0, 'raw'],
    unitless: [1, 0, 'raw'], ' ': [1, 0, 'raw'], '': [1, 0, 'raw']
  }
  /* widgets with several values: the slots shown, with label and unit */
  const KIP_MULTI = {
    'widget-wind-steer': [['appWindAngle', 'AWA', 'angle'], ['appWindSpeed', 'AWS', 'kn'], ['trueWindAngle', 'TWA', 'angle'], ['trueWindSpeed', 'TWS', 'kn']],
    'widget-windtrends-chart': [['trueWindDirection', 'TWD', 'bearing'], ['trueWindSpeed', 'TWS', 'kn']]
  }
  KIP_MULTI['widget-windsteer'] = KIP_MULTI['widget-racesteer'] = KIP_MULTI['widget-wind-steer']
  const KIP_NAMES = {
    'widget-data-chart': 'a data chart',
    'widget-ais-radar': 'an AIS radar', 'widget-freeboardsk': 'a chart plotter', 'widget-iframe': 'a web page',
    'widget-video': 'a video', 'widget-bms': 'a battery monitor', 'widget-solar-charger': 'a solar charger',
    'widget-charger': 'a charger', 'widget-alternator': 'an alternator', 'widget-inverter': 'an inverter', 'widget-ac': 'an AC monitor',
    'widget-anchor-alarm': 'an anchor alarm', 'widget-hoekens-anchor-alarm': 'an anchor alarm', 'widget-zones-state-panel': 'a zones panel',
    'widget-racer-line': 'a start line', 'widget-racer-line-view': 'a start line', 'widget-racer-timer': 'a race timer', 'widget-racetimer': 'a race timer',
    'widget-tutorial': 'the tutorial', 'widget-login': 'a login'
  }

  function kipParse (json) {
    let c = json
    if (typeof c === 'string') {
      try { c = JSON.parse(c) } catch (e) { throw new MdlError('not JSON: ' + e.message) }
    }
    if (!c || typeof c !== 'object') throw new MdlError('not a KIP or SKip configuration')
    if (c.widget && c.layout && !c.dashboards) throw new MdlError('a KIP configuration older than version 11: open it once in KIP (or SKip) to upgrade it, then download it again')
    let dashboards
    if (Array.isArray(c.dashboards)) dashboards = c.dashboards
    else if (Array.isArray(c.configuration)) dashboards = [c]
    else if (Array.isArray(c) && c.some(d => d && Array.isArray(d.configuration))) dashboards = c
    else if (Array.isArray(c) && c.some(n => n && n.selector)) dashboards = [{ name: 'Dashboard', configuration: c }]
    else throw new MdlError('not a KIP or SKip configuration (no dashboards)')
    const version = c.app && Number.isFinite(+c.app.configVersion) ? +c.app.configVersion : null
    // KIP stops at app config version 12; SKip goes on from 13 (and stores gauge scales in SI from 22)
    const source = version === null ? 'KIP or SKip' : version > 12 ? 'SKip' : 'KIP'
    dashboards = dashboards.filter(d => d && typeof d === 'object').map((d, i) => ({
      name: String(d.name || `Dashboard ${i + 1}`),
      nodes: Array.isArray(d.configuration) ? d.configuration.filter(n => n && typeof n === 'object') : []
    }))
    return { source, version, dashboards }
  }

  /* leaf widgets of a dashboard, groups flattened, with their box as fractions of the screen */
  function kipLeaves (nodes, box = { x: 0, y: 0, w: 1, h: 1 }, cols = KIP_GRID, rows = KIP_GRID) {
    const out = []
    const n = v => Number.isFinite(+v) && +v >= 0 ? +v : 0
    for (const nd of nodes) {
      // kept inside the grid, whatever the file says
      const x = Math.min(n(nd.x), cols - 1)
      const y = Math.min(n(nd.y), rows - 1)
      const w = Math.min(n(nd.w) || 1, cols - x)
      const h = Math.min(n(nd.h) || 1, rows - y)
      const b = { x: box.x + box.w * x / cols, y: box.y + box.h * y / rows, w: box.w * w / cols, h: box.h * h / rows }
      const kids = nd.subGridOpts && Array.isArray(nd.subGridOpts.children) ? nd.subGridOpts.children.filter(k => k && typeof k === 'object') : null
      if (kids) {
        // a group: its own grid, as many columns as the group is wide, rows as many as it uses
        const kr = Math.max(h, ...kids.map(k => n(k.y) + (n(k.h) || 1)))
        const kc = Math.max(w, ...kids.map(k => n(k.x) + (n(k.w) || 1)))
        out.push(...kipLeaves(kids, b, kc, kr))
      } else out.push({ node: nd, box: b })
    }
    return out.sort((a, b) => a.box.y - b.box.y || a.box.x - b.box.x)
  }

  function kipPath (p) {
    if (typeof p !== 'string' || !p) return null
    let s = p.trim()
    if (/^vessels\.self\./.test(s)) s = s.slice(13)
    else if (/^self\./.test(s)) s = s.slice(5)
    else if (/^vessels\./.test(s)) return null   // another vessel
    s = s.replace('#/', '.')                       // SKip: a member of an object, navigation.attitude#/roll
    return s && s.length <= LIMITS.path && /^[A-Za-z0-9_.:-]+$/.test(s) ? s : null
  }

  const round3 = v => Math.round(v * 1000) / 1000

  /* DisplaySK unit and decimals for a KIP path slot */
  function kipUnit (path, slot, cfg) {
    const measure = slot && slot.convertUnitTo !== undefined && slot.convertUnitTo !== null ? String(slot.convertUnitTo) : null
    const m = measure !== null ? KIP_MEASURES[measure] : null
    let unit = m ? m[2] : null
    if (unit === 'deg') {
      // KIP shows every angle in degrees; DisplaySK has bearings (0-359) and port/starboard angles
      if (/heading|course|bearing|direction|setTrue|setMagnetic|track/i.test(path)) unit = 'bearing'
      else if (/angle|roll|pitch|rudder|leeway|heel|variation/i.test(path) && !/rate/i.test(path)) unit = 'angle'
    }
    if (!unit) unit = KNOWN[path] ? KNOWN[path][2] : 'raw'
    let dec = Number.isFinite(+cfg.numDecimal) ? Math.round(+cfg.numDecimal) : (KNOWN[path] ? KNOWN[path][3] : 1)
    dec = Math.max(0, Math.min(3, dec))
    // measures DisplaySK shows the same way; any other is shown in the unit chosen here, and reported
    const same = ['knots', 'm/s', 'kph', 'K', 'celsius', 'm', 'feet', 'nm', 'V', 'A', 'rad', 'deg', 'rad/s', 'deg/s', 'percent', 'percentraw', 'ratio', 'unitless', ' ', '']
    const note = measure !== null && !same.includes(measure) ? measure : null
    return { unit, dec, measure, note }
  }

  /* a KIP scale bound in DisplaySK display units */
  function kipBound (v, u, version) {
    if (v === null || v === undefined || v === '' || !Number.isFinite(+v)) return undefined
    v = +v
    const m = u.measure !== null ? KIP_MEASURES[u.measure] : null
    // SKip from config version 22 stores scales in SI; KIP and older SKip in the shown unit
    const si = version !== null && version >= 22 ? v : (m ? v * m[0] + m[1] : v)
    const d = ['angle', 'bearing'].includes(u.unit) ? toDisplay('deg', si) : toDisplay(u.unit, si)
    return round3(d)
  }

  /* one KIP widget -> DisplaySK parts: { type, text?, attrs, flags, cell: { x, y, w, h } fraction of the widget } */
  function kipConvert (node, version) {
    const wp = (node.input && node.input.widgetProperties) || {}
    const sel = String(node.selector || wp.type || '')
    const cfg = (wp.config && typeof wp.config === 'object') ? wp.config : {}
    const paths = cfg.paths || {}
    const slot = k => (!Array.isArray(paths) && paths[k] && typeof paths[k] === 'object') ? paths[k] : null
    const name = String(cfg.displayName || '').trim()
    const lab = s => String(s).slice(0, LIMITS.label)
    const col = KIP_COLORS[String(cfg.color || '').toLowerCase()]
    const notes = []
    const whole = { x: 0, y: 0, w: 1, h: 1 }
    const one = (type, k, extra = {}) => {
      const s = slot(k)
      const path = s && kipPath(s.path)
      if (!path) return { reason: s && s.path ? `path "${s.path}" is not on this vessel` : 'no path set' }
      const attrs = { path }
      if (name) attrs.label = lab(name)
      else if (KNOWN[path]) attrs.label = KNOWN[path][1]
      else attrs.label = labelOf(path)
      if (type !== 'text') {
        const u = kipUnit(path, s, cfg)
        if (u.note) notes.push(`${attrs.label}: unit "${u.note}" shown as ${u.unit === 'raw' ? 'the Signal K value' : u.unit}`)
        attrs.unit = u.unit
        attrs.dec = String(u.dec)
        if (['bar', 'slider', 'dial'].includes(type)) {
          const sc = cfg.displayScale || {}
          let lo = kipBound(sc.lower, u, version)
          let hi = kipBound(sc.upper, u, version)
          if (extra.min !== undefined && lo === undefined) lo = extra.min
          if (extra.max !== undefined && hi === undefined) hi = extra.max
          if (lo === undefined && hi === undefined && type === 'slider' && u.unit === 'raw') { lo = 0; hi = 1 }
          if (lo !== undefined && hi !== undefined && hi > lo) { attrs.min = String(lo); attrs.max = String(hi) } else if (lo !== undefined || hi !== undefined) notes.push(`${attrs.label}: scale ${sc.lower}..${sc.upper} left out`)
        }
      }
      for (const k2 of ['sweep', 'rotation', 'ticks', 'major', 'labels']) if (extra[k2] !== undefined) attrs[k2] = String(extra[k2])
      if (type === 'slider') attrs.put = path
      if (extra.attrs) Object.assign(attrs, extra.attrs)
      if (col) attrs.color = col
      return { parts: [{ type, attrs, flags: [], cell: whole }] }
    }
    // one widget with a fixed set of attributes
    const own = (type, attrs) => ({ parts: [{ type, attrs: Object.assign({ label: lab(name || type) }, attrs, col ? { color: col } : {}), flags: [], cell: whole }] })
    const pathOf = k => { const s = slot(k); return s ? kipPath(s.path) : null }
    const spread = parts => {
      const across = parts.length > 2 ? 2 : ((node.w || 1) > (node.h || 1) ? parts.length : 1)
      const down = Math.ceil(parts.length / across)
      parts.forEach((p, i) => { p.cell = { x: (i % across) / across, y: Math.floor(i / across) / down, w: 1 / across, h: 1 / down } })
      return { parts }
    }
    let r
    switch (sel) {
      case 'widget-numeric': {
        const x = {}
        if (cfg.showMin === true || cfg.showMax === true) x.minmax = 'on'
        if (cfg.showMiniChart === true) x.minutes = '1'
        r = one('value', 'numericPath', { attrs: x })
        break
      }
      case 'widget-position': {
        const path = slot('positionPath') ? pathOf('positionPath') : 'navigation.position'   // KIP: one path per coordinate
        r = path ? own('position', { path }) : { reason: 'no path set' }
        break
      }
      case 'widget-wind-steer':
      case 'widget-windsteer':
      case 'widget-racesteer': {
        const awa = pathOf('appWindAngle')
        if (!awa) break   // the values that are set, below
        const a = { path: awa }
        for (const [k, s] of [['aws', 'appWindSpeed'], ['twa', 'trueWindAngle'], ['tws', 'trueWindSpeed'], ['heading', 'headingPath']]) if (pathOf(s)) a[k] = pathOf(s)
        if (Number.isFinite(+cfg.laylineAngle) && +cfg.laylineAngle > 0 && +cfg.laylineAngle <= 90) a.tack = String(Math.round(+cfg.laylineAngle))
        r = own('wind', a)
        break
      }
      case 'widget-horizon':
      case 'widget-sea-horizon': {
        const roll = pathOf('gaugeRollPath')
        const pitch = pathOf('gaugePitchPath')
        if (!roll && !pitch) { r = { reason: 'no path set' }; break }
        const whole2 = p => !p || !/\.(roll|pitch)$/.test(p)   // the whole attitude object
        r = own('horizon', whole2(roll) && whole2(pitch) ? { path: roll || pitch } : { path: roll || pitch.replace(/pitch$/, 'roll'), pitch: pitch || roll.replace(/roll$/, 'pitch') })
        break
      }
      case 'widget-data-chart': {
        const path = kipPath(cfg.datachartPath)
        if (!path) { r = { reason: 'no path set' }; break }
        const u = kipUnit(path, { convertUnitTo: cfg.convertUnitTo }, cfg)
        const per = { second: 1 / 60, minute: 1, hour: 60 }[cfg.timeScale] || 1
        const mins = Math.max(1, Math.min(1440, Math.round((+cfg.period || 10) * per)))
        r = own('graph', { path, unit: u.unit, dec: String(u.dec), minutes: String(mins) })
        if (!name) r.parts[0].attrs.label = KNOWN[path] ? KNOWN[path][1] : labelOf(path)
        break
      }
      case 'widget-autopilot': r = own('autopilot', {}); break
      case 'widget-racetimer':
        r = own('timer', { minutes: String(Math.max(1, Math.min(60, Math.round(Math.abs(+cfg.timerLength || 300) / 60)))) })
        break
      case 'widget-bms': {
        const ids = [...new Set(((cfg.bms && Array.isArray(cfg.bms.trackedDevices)) ? cfg.bms.trackedDevices : []).map(d => String((d && d.id) || '')).filter(d => /^[A-Za-z0-9_-]+$/.test(d)))]
        if (!ids.length) { r = { reason: 'battery monitor with no batteries chosen' }; break }
        r = spread(ids.map(d => ({ type: 'battery', attrs: { label: lab(words(d)), path: 'electrical.batteries.' + d }, flags: [] })))
        break
      }
      case 'widget-zones-state-panel': {
        const list = Array.isArray(paths) ? paths : []
        const parts = []
        for (const c of Array.isArray(cfg.multiChildCtrls) ? cfg.multiChildCtrls : []) {
          const p = list.find(x => x && c && x.pathID === c.pathID)
          const path = p && kipPath(p.path)
          if (path) parts.push({ type: 'alert', attrs: { label: lab(c.ctrlLabel || labelOf(path)), path: /^notifications\./.test(path) ? path : 'notifications.' + path }, flags: [] })
        }
        r = parts.length ? spread(parts) : { reason: 'zones panel with no paths' }
        break
      }
      case 'widget-text': r = one('text', 'stringPath'); break
      case 'widget-datetime': {
        const f = String(cfg.dateFormat || '')
        const path = pathOf('gaugePath')
        if (!path) { r = { reason: 'no path set' }; break }
        const time = /[Hh]/.test(f)
        const date = /[dy]/.test(f)
        r = own('clock', { path, format: time && date ? 'datetime' : date ? 'date' : /s/.test(f) || !time ? 'time' : 'hm' })
        if (!name) r.parts[0].attrs.label = 'UTC'
        if (cfg.dateTimezone && !/^(UTC|GMT|Etc\/)/i.test(cfg.dateTimezone)) notes.push(`${r.parts[0].attrs.label}: shown in UTC, not ${cfg.dateTimezone} (set tz=)`)
        break
      }
      case 'widget-multi-state-switch': r = one('text', 'controlPath'); break
      case 'widget-heel-gauge': {
        const path = pathOf('angle')
        r = path ? own('heel', { path: /attitude$/.test(path) ? path + '.roll' : path }) : { reason: 'no path set' }
        break
      }
      case 'widget-gauge-ng-radial':
      case 'widget-gauge-steel': r = one('dial', 'gaugePath'); break
      case 'widget-gauge-ng-compass':
      case 'widget-gauge-steel-compass': {
        const path = pathOf('gaugePath')
        r = path ? own('compass', { path }) : { reason: slot('gaugePath') && slot('gaugePath').path ? `path "${slot('gaugePath').path}" is not on this vessel` : 'no path set' }
        break
      }
      case 'widget-gauge-ng-linear':
      case 'widget-simple-linear': r = one('bar', 'gaugePath', { attrs: cfg.gauge && cfg.gauge.subType === 'vertical' ? { vertical: 'on' } : {} }); break
      case 'widget-slider': r = one('slider', 'gaugePath'); break
      case 'widget-label': {
        const t = name || 'Label'
        r = { parts: [{ type: 'text', text: t.slice(0, LIMITS.text), attrs: col ? { color: col } : {}, flags: [], cell: whole }] }
        if (t.length > LIMITS.text) notes.push(`label "${t}" cut to ${LIMITS.text} characters`)
        break
      }
      case 'widget-boolean-switch': {
        const list = Array.isArray(paths) ? paths : Object.entries(paths).map(([k, v]) => Object.assign({ pathID: k }, v))
        const ctrls = Array.isArray(cfg.multiChildCtrls) ? cfg.multiChildCtrls : []
        const parts = []
        const tall = (node.h || 1) >= (node.w || 1)
        ctrls.forEach((c, i) => {
          const p = list.find(x => x && x.pathID === c.pathID)
          const path = p && kipPath(p.path)
          if (!path) return
          const text = String(c.ctrlLabel || labelOf(path))
          const on = c.isNumeric ? '1' : 'true'
          const off = c.isNumeric ? '0' : 'false'
          const ccol = KIP_COLORS[String(c.color || '').toLowerCase()]
          let part
          if (String(c.type) === '3') part = { type: 'led', attrs: { label: lab(text), path }, flags: [] }
          else if (String(c.type) === '2') part = { type: 'button', text: text.slice(0, LIMITS.text), attrs: { state: path, put: path, 'value.press': on, 'value.release': off }, flags: [] }
          else part = { type: 'button', text: text.slice(0, LIMITS.text), attrs: { state: path, put: path }, flags: ['toggle'] }
          if (ccol) part.attrs[part.type === 'led' ? 'oncolor' : 'color'] = ccol
          parts.push(part)
        })
        if (!parts.length) { r = { reason: 'switch panel with no paths' }; break }
        parts.forEach((p, i) => { p.cell = tall ? { x: 0, y: i / parts.length, w: 1, h: 1 / parts.length } : { x: i / parts.length, y: 0, w: 1 / parts.length, h: 1 } })
        r = { parts }
        break
      }
    }
    if (!r && KIP_MULTI[sel]) {
      const trend = sel === 'widget-windtrends-chart'
      const parts = []
      for (const [k, label, unit] of KIP_MULTI[sel]) {
        const path = pathOf(k)
        if (!path) continue
        const attrs = { label, path, unit, dec: unit === 'kn' ? '1' : '0' }
        if (trend) attrs.minutes = '10'
        parts.push({ type: trend ? 'graph' : 'value', attrs, flags: [] })
      }
      r = parts.length ? spread(parts) : { reason: 'no path set' }
    }
    if (!r) r = { reason: KIP_NAMES[sel] ? `${KIP_NAMES[sel]} has no DisplaySK widget` : `unknown widget "${sel || '?'}"` }
    r.notes = notes
    r.name = name || KIP_NAMES[sel] || sel || 'widget'
    return r
  }

  function kipInfo (json) {
    const k = kipParse(json)
    return { source: k.source, version: k.version, dashboards: k.dashboards.map(d => ({ name: d.name, widgets: kipLeaves(d.nodes).length })) }
  }

  function importKip (json, opts = {}) {
    const k = kipParse(json)
    const into = opts.into ? JSON.parse(JSON.stringify(opts.into)) : null
    const orientation = into ? orientationOf(into) : (opts.orientation === 'portrait' ? 'portrait' : 'landscape')
    const placement = ['grid', 'stack'].includes(opts.placement) ? opts.placement : 'free'
    const keep = Array.isArray(opts.dashboards) ? new Set(opts.dashboards.map(Number)) : null
    const doc = into || { display: { orientation }, themes: { day: {}, night: {} }, pages: [] }
    const D = Object.assign({}, DISPLAY_DEFAULTS, SIZES[orientation], doc.display || {})
    const pageIds = new Set(doc.pages.map(p => p.id))
    const ids = new Set(doc.pages.flatMap(p => p.widgets.map(w => w.id)))
    const paths = new Set()
    for (const p of doc.pages) for (const w of p.widgets) for (const x of scalarsOf(w)) paths.add(x)
    let nwidgets = ids.size
    const skipped = []
    const notes = []
    let pages = 0
    let widgets = 0
    // the free canvas: KIP's grid fills the screen below (or above) the page indicator
    const W = +D.w || SIZES[orientation].w
    const H = +D.h || SIZES[orientation].h
    const inset = D.indicator === 'off' ? 0 : 40
    const top = D.indicator === 'top' || D.indicator === undefined ? inset : 0
    const pad = 4
    const ch = H - inset
    // at most 12 widgets a page in grid and stack: 3 x 4 at most
    const gridOf = n => {
      const across = n <= 3 ? 1 : n <= 8 ? 2 : 3
      const along = Math.ceil(n / across)
      return orientation === 'portrait' ? `${across}x${along}` : `${along}x${across}`
    }
    k.dashboards.forEach((d, di) => {
      if (keep && !keep.has(di)) return
      const items = []
      for (const leaf of kipLeaves(d.nodes)) {
        const r = kipConvert(leaf.node, k.version)
        notes.push(...r.notes.map(n => `${d.name}: ${n}`))
        if (r.reason) { skipped.push({ dashboard: d.name, widget: r.name, reason: r.reason }); continue }
        for (const p of r.parts) items.push({ p, leaf, name: r.name })
      }
      if (!items.length) return
      // pages of at most LIMITS.perPage widgets; free pages keep KIP's places, so one page only
      const per = placement === 'free' ? LIMITS.perPage : Math.min(LIMITS.perPage, 12)
      for (let n = 0; n * per < items.length; n++) {
        const chunk = items.slice(n * per, n * per + per)
        if (placement === 'free' && n > 0) { skipped.push(...chunk.map(it => ({ dashboard: d.name, widget: it.name, reason: `more than ${LIMITS.perPage} widgets on a page` }))); continue }
        if (doc.pages.length >= LIMITS.pages) { skipped.push(...chunk.map(it => ({ dashboard: d.name, widget: it.name, reason: `the display holds ${LIMITS.pages} pages` }))); continue }
        const title = (d.name + (n ? ' ' + (n + 1) : '')).slice(0, 23)
        const pid = uniqueId(title.toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_+|_+$/g, '') || 'page', pageIds)
        const pg = { id: pid, title, layout: { mode: placement }, widgets: [] }
        for (const { p, leaf, name } of chunk) {
          const used = scalarsOf(p)
          const fresh = used.filter(x => !paths.has(x))
          if (nwidgets >= LIMITS.widgets) { skipped.push({ dashboard: d.name, widget: name, reason: `the display holds ${LIMITS.widgets} widgets` }); continue }
          if (paths.size + new Set(fresh).size > LIMITS.paths) { skipped.push({ dashboard: d.name, widget: name, reason: `the display holds ${LIMITS.paths} paths` }); continue }
          for (const x of fresh) paths.add(x)
          const base = (p.attrs.label || p.text || p.type).toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_+|_+$/g, '')
          const id = uniqueId(base || p.type, ids)
          ids.add(id)
          nwidgets++
          const attrs = Object.assign({}, p.attrs)
          if (placement === 'free') {
            const b = leaf.box
            const c = p.cell
            const x0 = (b.x + b.w * c.x) * W
            const y0 = top + (b.y + b.h * c.y) * ch
            const x1 = (b.x + b.w * (c.x + c.w)) * W
            const y1 = top + (b.y + b.h * (c.y + c.h)) * ch
            attrs.x = String(Math.round(x0 + pad))
            attrs.y = String(Math.round(y0 + pad))
            attrs.w = String(Math.max(8, Math.round(x1 - x0 - 2 * pad)))
            attrs.h = String(Math.max(8, Math.round(y1 - y0 - 2 * pad)))
          }
          const wd = { type: p.type, id, attrs, flags: p.flags.slice() }
          if (p.text !== undefined) wd.text = p.text
          pg.widgets.push(wd)
        }
        if (!pg.widgets.length) continue
        if (placement === 'grid') pg.layout.size = gridOf(pg.widgets.length)
        pageIds.add(pg.id)
        doc.pages.push(pg)
        pages++
        widgets += pg.widgets.length
      }
    })
    return { doc, pages, widgets, skipped, notes, source: k.source, version: k.version }
  }

  return {
    splashHash, splashSniff, SPLASH,
    parse, print, compile, fromSimplePages, format, toDisplay, toSI, uniqueId, suggest, generate, groupsOf, defaultGroups, kipInfo, importKip,
    objectOf, subscriptions, storeValue, zoneOf, coord, clock, selectIndex, alertLevel, literal, zonesFromMeta,
    pilotState, pilotOff, switchState, planFlatten, parsePoints, compilePlans, compileShape, VIEWS, SHAPES, PLAN_ORDER, CONTROLS, DIRS, NEW_TYPES, ZONE_STATES, CLOCK_FORMATS, DEFAULT_PATH, MdlError, UNITS, UNIT_LABELS, TYPES, EVENTS, SLOTS, FONTS, LIMITS, ATTRS, COMMON, PER_TYPE, TYPE_MAIN,
    DISPLAY_DEFAULTS, DEFAULT_THEMES, SIZES, orientationOf
  }
})
