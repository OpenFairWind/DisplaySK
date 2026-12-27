// The page the user chose stays, whatever the server still says about the old one, about 15 s:
//   WS_MODULE=/path/to/node_modules/ws node page-jump.js <player binary> <out dir>      PORT (3330)
//   SETTLE=2000    ms for a page to slide in, on a slow machine (QEMU)
// A pretend Signal K server that answers late on purpose: the plugin's answer to an announce carries
// the page it knew before, and may cross a page change on its way. The display's page is read from its
// next page change: the right arrow key sends the page after the one it shows.
const { spawn } = require('child_process')
const fs = require('fs')
const http = require('http')
const path = require('path')
const { WebSocketServer } = require(process.env.WS_MODULE || 'ws')

const [bin, outArg] = process.argv.slice(2)
if (!outArg) { console.error('usage: node page-jump.js <player binary> <out dir>'); process.exit(2) }
const out = path.resolve(outArg)
const PORT = +(process.env.PORT || 3330)
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms))
const page = (id) => ({ id, title: id.toUpperCase(), widgets: [{ id: 'w' + id, t: 'text', x: 100, y: 200, w: 400, h: 100, text: id }] })
const theme = { bg: '#000000', fg: '#ffffff', dim: '#888888', accent: '#00aaff', panel: '#222222', port: '#ff0000', stbd: '#00ff00', line: '#444444' }
const layout = { v: 2, w: 1280, h: 720, orientation: 'landscape', swipe: 'h', tapnext: false, indicator: true, stale: 10, rot: 0,
  themes: { day: theme, night: theme }, pages: ['a', 'b', 'c', 'd', 'e', 'f'].map(page), splash: { ms: 0, bg: '#000000', hash: '', fmt: '', size: 0 } }

let ws, puts = [], config = false
const send = o => ws.send(JSON.stringify(o))
const delta = (k, value) => send({ context: 'vessels.self', updates: [{ values: [{ path: 'displays.jump.' + k, value }] }] })
const reply = put => send({ requestId: put.requestId, state: 'COMPLETED', statusCode: 200 })
const server = http.createServer((q, r) => { r.statusCode = 404; r.end('{}') })      // no access requests: security is off
new WebSocketServer({ server }).on('connection', s => {
  ws = s
  s.on('error', () => {})
  s.on('message', t => {
    const m = JSON.parse(t)
    if (!m.put) return
    const p = { requestId: m.requestId, path: m.put.path, value: m.put.value }
    if (p.path === 'displays.announce') { reply(p); if (!config) { config = true; delta('config', layout); delta('page', 0) } } else if (p.path === 'displays.jump.page') puts.push(p)
    else reply(p)
  })
})

async function until (what, fn, ms = 20000) {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) { const v = fn(); if (v) return v }
  throw new Error('timeout: ' + what)
}

async function main () {
  fs.rmSync(out, { recursive: true, force: true })
  fs.mkdirSync(out, { recursive: true })
  await new Promise(resolve => server.listen(PORT, resolve))
  let log = ''
  const player = spawn(bin, ['--backend', 'sdl', '--server', 'localhost:' + PORT, '--id', 'jump', '--data-dir', path.join(out, 'data'), '--test-stdin', 'yes'],
    { env: { ...process.env, QT_QPA_PLATFORM: 'offscreen', SDL_VIDEODRIVER: 'dummy' }, stdio: ['pipe', 'pipe', 'pipe'] })
  for (const s of [player.stdout, player.stderr]) s.on('data', d => { log += d; fs.appendFileSync(path.join(out, 'player.log'), d) })
  const next = async (what, want) => {      // the right arrow; returns the page change the display sends
    puts = []
    player.stdin.write('key 19\n')
    const p = await until(what, () => puts[0])
    if (p.value !== want) throw new Error(`${what}: the display went to page ${p.value}, not ${want}`)
    console.log('- ' + what)
    return p
  }
  const settle = () => sleep(+(process.env.SETTLE || 700))   // a page slides in; the display looks at its page every 100 ms or so
  try {
    await until('the layout', () => /new layout: 6 pages/.test(log), 45000)
    player.stdin.write('key 19\n')          // the first key only closes the splash screen
    await until('the splash screen closes', () => /splash closed/.test(log))
    await settle()
    let p = await next('a page change is sent', 1)
    delta('page', 0)                        // the late answer: the page from before
    await settle()
    p = await next('the old page, arriving late, is not shown', 2)
    delta('page', 1); delta('page', 2); reply(p)
    await settle()
    delta('page', 4)                        // the remote, a scene
    await settle()
    p = await next('a page chosen elsewhere is shown', 5)
    delta('page', 5); reply(p)
    await settle()
    p = await next('round to the first page', 0)          // to and fro, faster than the server
    puts = []
    player.stdin.write('key 19\n'); await until('second change', () => puts[0]); const p1 = puts[0]
    player.stdin.write('key 20\n'); await until('third change', () => puts[1]); const p2 = puts[1]
    delta('page', 0); reply(p); delta('page', 1); reply(p1)
    await settle()
    delta('page', 0); reply(p2)
    await settle()
    p = await next('to and fro ends where the user left it', 1)
    reply(p)                                 // done, but its page value never comes
    await sleep(6000)
    delta('page', 3)
    await settle()
    p = await next('after 5 s without an answer the server is believed again', 4)
    delta('page', 4); reply(p)
    await settle()
    puts = []
    const downs = () => (log.match(/sk: disconnected/g) || []).length, before = downs()
    ws.close()                               // a proper close frame; the user goes on without a link
    await until('the link is down', () => downs() > before)
    await sleep(300)
    player.stdin.write('key 19\n')
    await until('connected again', () => ws.readyState === 1)
    delta('page', 4)
    p = await until('the page changed meanwhile is sent', () => puts[0])
    if (p.value !== 5) throw new Error('sent page ' + p.value + ', not 5')
    delta('page', 5); reply(p)
    await settle()
    p = await next('a page changed without a link stays', 0)
    player.stdin.write('quit\n')
    await until('the player quits', () => player.exitCode !== null)
    if (player.exitCode) throw new Error('exit code ' + player.exitCode)
    console.log('page-jump test passed')
  } catch (e) {
    console.log('FAIL: ' + e.message)
    console.log(log.split('\n').slice(-25).join('\n'))
    process.exitCode = 1
  }
  if (player.exitCode === null) player.kill()
  server.close()
  setTimeout(() => process.exit(), 500)
}
main()
