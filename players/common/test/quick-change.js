// Two changes 50 ms apart: the display must end on the second one. About 25 s:
//   WS_MODULE=/path/to/node_modules/ws node quick-change.js <player binary> <out dir> <host:port>
// Needs a real signalk-server with the plugin (its subscriptions are what is tested), security off, a TEST
// server: it adds the layout and the display "quick" to the plugin's configuration. signalk-server throws
// away what comes too soon after the value before ("minPeriod"), and nothing repeats a switch's last change.
// The screen after each case is compared with the screen after the same values sent calmly.
const { spawn } = require('child_process')
const fs = require('fs')
const path = require('path')
const WebSocket = require(process.env.WS_MODULE || 'ws')

const [bin, outArg, server] = process.argv.slice(2)
if (!server) { console.error('usage: node quick-change.js <player binary> <out dir> <host:port>'); process.exit(2) }
const out = path.resolve(outArg)
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms))
const LAMP = 'electrical.switches.quick.state'
const LEVEL = 'tanks.fuel.quick.currentLevel'
const mdl = `display orientation=landscape swipe=horizontal indicator=off stale=600
page quick "Quick"
  layout free
  switch lamp  x=20 y=20 w=600 h=300 label=Lamp path=${LAMP}
  value  level x=660 y=20 w=600 h=300 label=LEVEL path=${LEVEL} unit=% dec=0
`

async function until (what, fn, ms = 45000) {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) { const v = fn(); if (v) return v }
  throw new Error('timeout: ' + what)
}

async function main () {
  fs.rmSync(out, { recursive: true, force: true })
  fs.mkdirSync(out, { recursive: true })
  const api = `http://${server}/plugins/displaysk-editor/api`
  let state
  for (let i = 0; !state; i++) {
    try { state = await (await fetch(api + '/state')).json() } catch (e) { if (i === 20) throw e; await sleep(1000) }
  }
  const cfg = state.config
  cfg.layouts = cfg.layouts.filter(l => l.id !== 'quick').concat({ id: 'quick', name: 'Quick', mdl })
  cfg.displays = cfg.displays.filter(d => d.id !== 'quick').concat({ id: 'quick', name: 'quick', layout: 'quick' })
  const r = await fetch(api + '/config', { method: 'PUT', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(cfg) })
  if (!r.ok) throw new Error('the plugin refused the layout: ' + await r.text())
  await sleep(1500)                          // the plugin restarts
  const ws = new WebSocket(`ws://${server}/signalk/v1/stream?subscribe=none`)
  await new Promise((resolve, reject) => ws.on('open', resolve).on('error', reject))
  const send = (p, value, label = 'quick') => ws.send(JSON.stringify({ context: 'vessels.self', updates: [{ source: { label }, values: [{ path: p, value }] }] }))
  send(LAMP, false); send(LEVEL, 0.7)

  let log = ''
  const player = spawn(bin, ['--backend', 'sdl', '--server', server, '--id', 'quick', '--data-dir', path.join(out, 'data'), '--test-stdin', 'yes'],
    { env: { ...process.env, QT_QPA_PLATFORM: 'offscreen', SDL_VIDEODRIVER: 'dummy' }, stdio: ['pipe', 'pipe', 'pipe'] })
  for (const s of [player.stdout, player.stderr]) s.on('data', d => { log += d; fs.appendFileSync(path.join(out, 'player.log'), d) })
  const screen = async name => {
    await sleep(1500)
    const f = path.join(out, name + '.ppm')
    player.stdin.write(`snap ${f}\n`)
    let size = -1
    await until('picture ' + name, () => { const n = fs.existsSync(f) ? fs.statSync(f).size : 0; const done = n > 0 && n === size; size = n; return done }, 20000)
    return fs.readFileSync(f)
  }
  let failed = 0
  try {
    await until('the layout', () => /new layout: 1 pages, 2 widgets/.test(log))
    await until('the splash screen closes', () => /splash closed/.test(log))
    send(LAMP, true); send(LEVEL, 0.5)
    const other = await screen('on-50')
    send(LAMP, false); send(LEVEL, 0.7)
    const want = await screen('off-70')
    if (want.equals(other)) throw new Error('the display does not show the values')
    const check = async (what, name, first, second) => {
      let bad = 0
      for (let i = 0; i < 2; i++) {
        first(); await sleep(50); second()
        if (!want.equals(await screen(name + i))) bad++
        send(LAMP, false); send(LEVEL, 0.7); await sleep(500)       // calm again
      }
      console.log(`${bad ? 'FAIL' : 'ok  '}  ${what}`)
      failed += bad
    }
    await check('a switch on and off again', 'lamp', () => send(LAMP, true), () => send(LAMP, false))
    await check('a switch that two sources report, the newer one off', 'sources', () => send(LAMP, true, 'old'), () => send(LAMP, false, 'new'))
    await check('a number', 'level', () => send(LEVEL, 0.5), () => send(LEVEL, 0.7))
    player.stdin.write('quit\n')
    await until('the player quits', () => player.exitCode !== null)
    if (player.exitCode) throw new Error('exit code ' + player.exitCode)
    if (failed) throw new Error('the display kept the first of two quick changes')
    console.log('quick-change test passed')
  } catch (e) {
    console.log('FAIL: ' + e.message)
    console.log(log.split('\n').slice(-15).join('\n'))
    process.exitCode = 1
  }
  if (player.exitCode === null) player.kill()
  setTimeout(() => process.exit(), 500)
}
main().catch(e => { console.log('FAIL: ' + e.message, e.cause || ''); process.exit(1) })
