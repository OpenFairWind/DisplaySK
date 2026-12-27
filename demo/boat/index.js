// The demo's pretend boat, after an X-Yachts X-362 Sport: it answers the buttons of
// signalk-plugin/examples/x362.mdl. Lights go on and draw current, the water pump empties
// a tank, the shore limit limits, the hydraulics follow their targets.
// Demo servers only (demo/run.sh): never install it on a boat.
//
// Published figures: 79 l of fuel, 136 l of water. Everything else here is made up
// (see demo/README.md). Time runs fast where a real boat would be dull to watch.
module.exports = app => {
  const D = Math.PI / 180
  const KN = 0.514444
  const FUEL = 0.079    // m3, published
  const WATER = 0.136   // m3, published
  const HOLDING = 0.05  // m3, estimated
  // lights and pumps: watts at full power, estimated; dim: has a dimmer
  const LOADS = {
    saloon: { w: 24, dim: 0.8, on: true }, forecabin: { w: 12, dim: 0.4 }, galley: { w: 12, dim: 0.55, on: true }, cockpit: { w: 10, dim: 0.25 },
    aftPort: { w: 8 }, aftStarboard: { w: 8 }, head: { w: 6 }, navigation: { w: 6 }, steaming: { w: 3 }, anchor: { w: 2, on: true },
    deck: { w: 20 }, underwater: { w: 40 }, waterPump: { w: 60 }, hydraulicPump: { w: 300 }
  }
  const CABIN = ['saloon', 'forecabin', 'galley', 'cockpit', 'aftPort', 'aftStarboard', 'head']
  let timer = null
  let b = null

  function start () {
    b = { t: 0, sailing: process.env.SCENE === 'sailing', on: {}, dim: {}, color: 'white', mode: 'on', limit: 10, soc: 0.84, fuel: 0.62, water: 0.76, holding: 0.35, backT: 60, vangT: 40, back: 60, vang: 40, speed: 60, release: false, oil: 311 }
    for (const [k, l] of Object.entries(LOADS)) { b.on[k] = !!l.on; if (l.dim) b.dim[k] = l.dim }
    if (b.sailing) Object.assign(b.on, { navigation: true, anchor: false })
  }

  function step () {
    b.t++
    const s = (period, amp) => amp * Math.sin(b.t * 2 * Math.PI / period)
    // water: a litre every four seconds with the pump on; a full tank again when it runs dry
    if (b.on.waterPump && b.water > 0.03) { b.water -= 0.00025 / WATER; b.holding = Math.min(1, b.holding + 0.00015 / HOLDING) } else if (b.on.waterPump) b.on.waterPump = false
    if (b.water <= 0.03) b.water = 0.95
    if (b.holding > 0.95) b.holding = 0.05
    if (b.sailing) b.fuel = Math.max(0.1, b.fuel - 0.00001)
    // hydraulics: up only with the pump, which runs until the targets are reached
    if (b.release) b.backT = b.vangT = 0
    const go = (v, to) => Math.abs(to - v) < 1 ? to : to < v ? Math.max(to, v - 15) : b.on.hydraulicPump ? Math.min(to, v + 15 * Math.max(5, b.speed) / 60) : v
    b.back = go(b.back, b.backT)
    b.vang = go(b.vang, b.vangT)
    b.oil += b.on.hydraulicPump ? (333 - b.oil) / 120 : (295 - b.oil) / 200
    // electricity
    let dc = 14
    for (const [k, l] of Object.entries(LOADS)) if (b.on[k]) dc += l.w * (l.dim ? b.dim[k] : 1)
    const ac = b.mode === 'on' ? 620 + s(37, 60) + s(11, 25) : 0
    const V = 13.1 + b.soc * 0.4
    const shore = b.sailing ? 0 : 231 + s(43, 1.5)
    const available = b.mode === 'off' ? 0 : shore * b.limit
    const charge = Math.max(0, Math.min(1100 * Math.min(1, (1.02 - b.soc) * 5), available - ac))   // W into the battery
    const fromBattery = dc + Math.max(0, ac - available)
    const amps = (charge * 0.9 - fromBattery) / V
    b.soc = Math.max(0.15, Math.min(1, b.soc + amps / (200 * 3600) * 30))   // 200 Ah, 30 times faster
    if (b.soc === 1) b.soc = 0.6
    const shoreA = shore ? Math.min(b.limit, (ac + charge) / shore * (b.mode === 'off' ? 0 : 1)) : 0
    const v = {
      'electrical.ac.shore.phase.single.lineNeutralVoltage': shore,
      'electrical.ac.shore.phase.single.current': shoreA,
      'electrical.ac.shore.phase.single.frequency': shore ? 50 : 0,
      'electrical.ac.shore.currentLimit': b.limit,
      'electrical.ac.loads.phase.single.realPower': ac,
      'electrical.ac.loads.phase.single.current': ac / 230,
      'electrical.inverters.main.mode': b.mode,
      'electrical.batteries.house.voltage': V + amps * 0.004,
      'electrical.batteries.house.current': amps,
      'electrical.batteries.house.temperature': 296,
      'electrical.batteries.house.capacity.stateOfCharge': b.soc,
      'electrical.batteries.house.capacity.timeRemaining': amps < -0.5 ? (b.soc - 0.2) * 200 * 3600 / -amps : null,
      'electrical.batteries.start.voltage': 12.7,
      'electrical.batteries.start.capacity.stateOfCharge': 0.97,
      'electrical.dc.loads.power': dc,
      'electrical.dc.loads.current': dc / V,
      'electrical.alternators.main.current': 0,
      'tanks.fuel.0.currentLevel': b.fuel,
      'tanks.fuel.0.capacity': FUEL,
      'tanks.freshWater.0.currentLevel': b.water,
      'tanks.freshWater.0.capacity': WATER,
      'tanks.blackWater.0.currentLevel': b.holding,
      'tanks.blackWater.0.capacity': HOLDING,
      'rigging.backstay.pressure': b.back,
      'rigging.backstay.targetPressure': b.backT,
      'rigging.vang.pressure': b.vang,
      'rigging.vang.targetPressure': b.vangT,
      'rigging.vang.speed': b.speed / 100,
      'propulsion.hydraulics.temperature': b.oil,
      'navigation.speedThroughWater': b.sailing ? (6.4 + s(19, 0.4)) * KN : 0,
      'environment.wind.speedApparent': ((b.sailing ? 14 : 6) + s(23, 1.5)) * KN,
      'environment.wind.speedTrue': ((b.sailing ? 10.5 : 6) + s(23, 1.2)) * KN,
      'environment.wind.angleTrueWater': (-48 + s(17, 5)) * D,
      'navigation.headingMagnetic': (218 + s(29, 3)) * D,
      'navigation.headingTrue': (221 + s(29, 3)) * D,
      'environment.wind.angleApparent': (-34 + s(17, 6)) * D,
      'environment.depth.belowTransducer': (b.sailing ? 18 : 3.6) + s(61, 0.4),
      'navigation.datetime': new Date().toISOString(),
      'notifications.environment.inside.bilge': { state: 'normal', message: 'Bilge dry', method: [] },
      'electrical.switches.saloon.color': b.color
    }
    for (const k of Object.keys(LOADS)) {
      v[`electrical.switches.${k}.state`] = b.on[k]
      if (k in b.dim) v[`electrical.switches.${k}.dimmingLevel`] = b.dim[k]
    }
    app.handleMessage('displaysk-demo-boat', { updates: [{ values: Object.entries(v).map(([path, value]) => ({ path, value })) }] })
  }

  const number = (lo, hi) => v => { if (typeof v !== 'number' || !(v >= lo && v <= hi)) throw new Error(`a number from ${lo} to ${hi}`); return v }
  const onOff = v => v === true || v === 1 || v === 'on'
  const puts = {
    'electrical.ac.shore.currentLimit': v => { b.limit = number(4, 16)(v) },
    'electrical.inverters.main.mode': v => { if (!['on', 'off', 'charge'].includes(v)) throw new Error('on, off or charge'); b.mode = v },
    'electrical.switches.saloon.color': v => { b.color = v === 'red' ? 'red' : 'white' },
    'electrical.switches.cabinLights.state': v => { for (const k of CABIN) b.on[k] = onOff(v) },
    'rigging.backstay.targetPressure': v => { b.backT = number(0, 200)(v) },
    'rigging.vang.targetPressure': v => { b.vangT = number(0, 200)(v) },
    'rigging.vang.speed': v => { b.speed = number(0, 1)(v) * 100 },
    'rigging.release.state': v => { b.release = onOff(v) }
  }
  for (const [k, l] of Object.entries(LOADS)) {
    puts[`electrical.switches.${k}.state`] = v => { b.on[k] = onOff(v) }
    if (l.dim) puts[`electrical.switches.${k}.dimmingLevel`] = v => { b.dim[k] = number(0, 1)(v); b.on[k] = v > 0 }
  }

  return {
    id: 'displaysk-demo-boat',
    name: 'DisplaySK demo boat',
    schema: { type: 'object', properties: {} },
    start () {
      start()
      for (const [path, set] of Object.entries(puts)) {
        app.registerPutHandler('vessels.self', path, (context, p, value) => {
          try { set(value) } catch (e) { return { state: 'COMPLETED', statusCode: 400, message: e.message } }
          step()   // the display hears it at once
          return { state: 'COMPLETED', statusCode: 200 }
        })
      }
      app.setPluginStatus && app.setPluginStatus(b.sailing ? 'Sailing' : 'At the quay, on shore power')
      timer = setInterval(step, 1000)
      step()
    },
    stop () { clearInterval(timer) }
  }
}
