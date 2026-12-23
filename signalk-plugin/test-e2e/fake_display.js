// Pretends to be an ESP32 display: announces itself, subscribes, logs what it gets,
// follows displays.<id>.rename as the firmware does (new id, subscribe, announce),
// and downloads a new splash image named in its config, as the firmware does.
const http = require(process.env.TLS === '1' ? 'https' : 'http')
const WebSocket = require(process.env.WS_MODULE || 'ws')
let id = process.argv[2] || 'mast'
const board = id === 'mast' ? 'olimex-esp32-p4-pc' : 'waveshare-esp32-p4-module-devkit'
const net = id === 'mast' ? 'ethernet' : 'wifi'
// cockpit has not been updated yet: the editor says what it cannot show
const fw = id === 'cockpit' ? '0.4.4' : '0.5.0'
const rssi = id === 'mast' ? undefined : -58
// SECURITY=1: this display's device token; TLS=1: wss and https, the server's self-signed certificate accepted
// (the firmware pins it instead: docs/tls.md)
const tls = process.env.TLS === '1'
const host = `localhost:${process.env.SK_PORT || 3000}`
const opts = { rejectUnauthorized: false, headers: {} }
if (process.env.SECURITY === '1') opts.headers.Authorization = 'Bearer ' + JSON.parse(require('fs').readFileSync(process.env.CONF + '/e2e-auth.json')).devices[id]
const ws = new WebSocket(`${tls ? 'wss' : 'ws'}://${host}/signalk/v1/stream?subscribe=none`, opts)
let n = 0
const put = (path, value) => ws.send(JSON.stringify({ context: 'vessels.self', requestId: id + '-' + (++n), put: { path, value } }))
const announce = () => put('displays.announce', { id, fw, w: 1280, h: 720, touch: true, board, net, rssi, rename: true })
const subscribe = () => {
  ws.send(JSON.stringify({ context: '*', unsubscribe: [{ path: '*' }] }))
  ws.send(JSON.stringify({ context: 'vessels.self', subscribe: [{ path: `displays.${id}.*`, policy: 'instant' }] }))
}
ws.on('open', () => {
  subscribe()
  announce()
  setInterval(announce, 20000)
})
let splashHave = ''
function splash (sp) {
  if (!sp || sp.hash === splashHave) return
  splashHave = sp.hash
  if (!sp.hash) return console.log('splash: built-in logo, ms', sp.ms, 'bg', sp.bg)
  http.get(`${tls ? 'https' : 'http'}://${host}/plugins/displaysk-editor/splash/${sp.hash}`, opts, res => {
    let n = 0
    res.on('data', c => { n += c.length })
    res.on('end', () => console.log(`splash ${sp.hash}: HTTP ${res.statusCode}, ${n} bytes (${sp.fmt}, ${sp.size} announced), ms ${sp.ms} bg ${sp.bg}`))
  }).on('error', e => console.log('splash download failed:', e.message))
}
ws.on('message', m => {
  const j = JSON.parse(m)
  for (const u of j.updates || []) for (const v of u.values || []) {
    const s = v.path.endsWith('.config')
      ? `config: ${v.value.w}x${v.value.h} rot ${v.value.rot}, ${v.value.pages.length} pages [${v.value.pages.map(p => p.id).join(',')}]`
      : JSON.stringify(v.value)
    console.log(new Date().toISOString().slice(11, 19), id, v.path, s)
    if (v.path === `displays.${id}.config`) splash(v.value.splash)
    if (v.path === `displays.${id}.rename` && v.value && typeof v.value.to === 'string' && v.value.to !== id) {
      console.log('renamed', id, '->', v.value.to)
      id = v.value.to
      subscribe()
      announce()
    }
  }
  if (j.statusCode && j.statusCode >= 300) console.log('PUT reply', JSON.stringify(j))
})
