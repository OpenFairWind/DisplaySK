// A pretend boat for the drawn widgets: gives a display the example with all of them
// (examples/instruments.mdl) on a test Signal K server (security on: SK_TOKEN of an admin), and sends the
// values it shows once a second. It is also the charger: when the display's CHARGER
// select sends an event, the mode changes. For the players and the real boards.
//
//   WS_MODULE=.../node_modules/ws SK_PORT=3300 node boat.js <display id> [layout.mdl]
//
// It replaces the layout "instruments" and that display's entry in the plugin's
// configuration: never point it at the server of a real boat.
const fs = require('fs')
const http = require('http')
const path = require('path')
const WebSocket = require(process.env.WS_MODULE || 'ws')
const port = process.env.SK_PORT || 3300
const id = process.argv[2] || 'mast'
const auth = process.env.SK_TOKEN ? { Authorization: 'Bearer ' + process.env.SK_TOKEN } : {}
const mdl = fs.readFileSync(process.argv[3] || path.join(__dirname, '..', 'examples', 'instruments.mdl'), 'utf8')

function api (method, url, body) {
  return new Promise((resolve, reject) => {
    const r = http.request({ host: 'localhost', port, method, path: '/plugins/displaysk-editor/api' + url, headers: { 'Content-Type': 'application/json', ...auth } }, res => {
      let s = ''
      res.on('data', c => { s += c })
      res.on('end', () => res.statusCode < 300 ? resolve(JSON.parse(s || '{}')) : reject(new Error(`HTTP ${res.statusCode} ${s}`)))
    })
    r.on('error', reject)
    r.end(body && JSON.stringify(body))
  })
}

const D = Math.PI / 180
let mode = 'on'
const t0 = Date.now()
function values () {
  const t = (Date.now() - t0) / 1000
  const s = (period, amp) => amp * Math.sin(t * 2 * Math.PI / period)
  return {
    'environment.wind.angleApparent': (-34 + s(17, 6)) * D,
    'environment.wind.speedApparent': 9.4 + s(23, 1.1),
    'environment.wind.angleTrueWater': (-52 + s(17, 7)) * D,
    'environment.wind.speedTrue': 7.6 + s(31, 1.4),
    'navigation.headingMagnetic': (212 + s(29, 5)) * D,
    'steering.rudderAngle': s(11, 6) * D,
    'navigation.courseOverGroundTrue': (221 + s(29, 4)) * D,
    'navigation.courseGreatCircle.nextPoint.bearingTrue': 254 * D,
    'navigation.speedThroughWater': 3.3 + s(19, 0.3),
    'navigation.position': { latitude: 40.8372 + t * 1e-5, longitude: 14.2501 - t * 1e-5 },
    'navigation.datetime': new Date().toISOString(),
    'navigation.attitude': { roll: (14 + s(7, 5)) * D, pitch: (2 + s(5, 3)) * D, yaw: 0 },
    'environment.depth.belowTransducer': 4.1 + s(20, 2),          // in and out of its zones
    'electrical.batteries.house.capacity.stateOfCharge': 0.84,
    'electrical.batteries.house.capacity.timeRemaining': 51000,
    'electrical.batteries.house.voltage': 13.2 + s(11, 0.1),
    'electrical.batteries.house.current': -6.4 + s(9, 2),
    'electrical.batteries.house.temperature': 295.15,
    'electrical.batteries.start.capacity.stateOfCharge': 0.52,
    'electrical.batteries.start.voltage': 12.4,
    'tanks.fuel.0.currentLevel': 0.62,
    'tanks.freshWater.0.currentLevel': 0.26,
    'electrical.chargers.main.mode': mode,
    'notifications.navigation.anchor': { state: 'normal', message: 'Anchor holding', method: [] },
    'notifications.environment.inside.bilge': { state: 'alarm', message: 'Water in the bilge', method: ['visual', 'sound'] }
  }
}

async function main () {
  const cfg = (await api('GET', '/state')).config
  const layouts = cfg.layouts.filter(l => l.id !== 'instruments').concat({ id: 'instruments', name: 'Instruments', mdl })
  const displays = cfg.displays.filter(d => d.id !== id).concat({ id, name: id, layout: 'instruments' })
  await api('PUT', '/config', { nightMode: 'day', layouts, displays })
  console.log(`layout "instruments" given to ${id}`)
  await new Promise(resolve => setTimeout(resolve, 1500))          // the plugin restarts
  const ws = new WebSocket(`ws://localhost:${port}/signalk/v1/stream?subscribe=none`, { headers: auth })
  const send = () => ws.send(JSON.stringify({ context: 'vessels.self', updates: [{ source: { label: 'boat' }, timestamp: new Date().toISOString(), values: Object.entries(values()).map(([path, value]) => ({ path, value })) }] }))
  ws.on('open', () => {
    ws.send(JSON.stringify({ context: 'vessels.self', subscribe: [{ path: `displays.${id}.event`, policy: 'instant' }, { path: `displays.${id}.page`, policy: 'instant' }] }))
    send()
    setInterval(send, 1000)
    console.log('sending')
  })
  ws.on('message', m => {
    for (const u of JSON.parse(m).updates || []) {
      for (const v of u.values || []) {
        console.log(v.path, JSON.stringify(v.value))
        if (v.path.endsWith('.page') && v.value === 0) { mode = 'on'; send() }      // a new run
        if (v.path.endsWith('.event') && v.value && v.value.id === 'mode') { mode = String(v.value.value); send() }
      }
    }
  })
  ws.on('close', () => { console.log('connection closed'); process.exit(1) })
}
main().catch(e => { console.error(e.message); process.exit(1) })
