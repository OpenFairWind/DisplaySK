// Pretends to be an ESP32 display: announces itself, subscribes, logs what it gets.
const WebSocket = require(process.env.WS_MODULE || 'ws')
const id = process.argv[2] || 'mast'
const ws = new WebSocket(`ws://localhost:${process.env.SK_PORT || 3000}/signalk/v1/stream?subscribe=none`)
let n = 0
const put = (path, value) => ws.send(JSON.stringify({ context: 'vessels.self', requestId: id + '-' + (++n), put: { path, value } }))
ws.on('open', () => {
  ws.send(JSON.stringify({ context: 'vessels.self', subscribe: [{ path: `displays.${id}.*`, policy: 'instant' }] }))
  put('displays.announce', { id, fw: '0.3.0', w: 1280, h: 720, touch: true, board: id === 'mast' ? 'olimex-esp32-p4-pc' : 'waveshare-esp32-p4-module-devkit', net: id === 'mast' ? 'ethernet' : 'wifi', rssi: id === 'mast' ? undefined : -58 })
  setInterval(() => put('displays.announce', { id, fw: '0.3.0', w: 1280, h: 720, touch: true, board: id === 'mast' ? 'olimex-esp32-p4-pc' : 'waveshare-esp32-p4-module-devkit', net: id === 'mast' ? 'ethernet' : 'wifi', rssi: id === 'mast' ? undefined : -58 }), 20000)
})
ws.on('message', m => {
  const j = JSON.parse(m)
  for (const u of j.updates || []) for (const v of u.values || []) {
    const s = v.path.endsWith('.config')
      ? `config: ${v.value.w}x${v.value.h} rot ${v.value.rot}, ${v.value.pages.length} pages [${v.value.pages.map(p => p.id).join(',')}]`
      : JSON.stringify(v.value)
    console.log(new Date().toISOString().slice(11, 19), id, v.path, s)
  }
  if (j.statusCode && j.statusCode >= 300) console.log('PUT reply', JSON.stringify(j))
})
