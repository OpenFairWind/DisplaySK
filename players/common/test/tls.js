// A player and a signalk-server with SSL and security on (docs/tls.md), about a minute:
//   node tls.js <player binary> <signalk-server> <out dir>     HTTP_PORT / SSL_PORT (3310 / 3453)
// Starts its own server in <out dir>/conf (mDNS off, random admin password, the server's own
// self-signed certificate) and drives the player with --test-stdin, headless:
//   1. wss:// with no certificate known: trusted and saved; the access request is made over
//      https, approved here, and the plugin's layout arrives
//   2. a restart uses the saved certificate and token
//   3. the server gets another certificate: refused, the token is not sent; "Trust new
//      certificate" by keyboard in Settings, connected again
//   4. the display's device is deleted in the admin: the 401 drops the stored token, access is
//      asked for again and approved; the same when it expires; a server that is away for a while does not
//   5. ws:// to the http port, which only redirects: the display says that SSL is on
//   6. a proxy that must be told its name (SNI), as Caddy: connected, https requests too. BY_ADDRESS=1 leaves
//      this out: the player reaches this computer by its address, which has no name to send (QEMU, Android)
const { spawn } = require('child_process')
const crypto = require('crypto')
const fs = require('fs')
const https = require('https')
const path = require('path')
const tls = require('tls')

const [bin, skBin, outArg] = process.argv.slice(2)
if (!outArg) { console.error('usage: node tls.js <player binary> <signalk-server> <out dir>'); process.exit(2) }
const out = path.resolve(outArg)
const conf = path.join(out, 'conf')
const HTTP = process.env.HTTP_PORT || '3310'
const SSL = process.env.SSL_PORT || '3453'
const PROXY = process.env.PROXY_PORT || String(+SSL + 100)
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms))
const write = (f, o) => { fs.mkdirSync(path.dirname(path.join(conf, f)), { recursive: true }); fs.writeFileSync(path.join(conf, f), JSON.stringify(o, null, 2), { mode: 0o600 }) }
let server, player
const log = []   // everything the players printed

function setup () {
  fs.mkdirSync(path.join(conf, 'node_modules'), { recursive: true })
  const plugin = path.resolve(__dirname, '../../../signalk-plugin')
  const link = path.join(conf, 'node_modules', 'displaysk-editor')
  if (!fs.existsSync(link)) fs.symlinkSync(plugin, link, 'junction')
  const req = require('module').createRequire(fs.realpathSync(skBin))
  const password = crypto.randomBytes(12).toString('hex')
  write('package.json', { name: 'tlsconf', version: '1.0.0', dependencies: { 'displaysk-editor': 'file:' + plugin } })
  write('settings.json', { mdns: false, ssl: true, pipedProviders: [], interfaces: {}, security: { strategy: './tokensecurity' } })
  write('plugin-config-data/displaysk-editor.json', { enabled: true, configuration: {} })
  write('security.json', {
    users: [{ username: 'admin', type: 'admin', password: req('bcryptjs').hashSync(password, 8) }], devices: [],
    secretKey: crypto.randomBytes(64).toString('hex'), allow_readonly: false, expiration: '1d', acls: [],
    immutableConfig: false, allowDeviceAccessRequests: true, allowNewUserRegistration: false
  })
  return password
}

const call = (method, p, body, token) => new Promise((resolve, reject) => {
  const r = https.request({ host: '127.0.0.1', port: SSL, method, path: p, rejectUnauthorized: false, headers: { 'Content-Type': 'application/json', ...(token && { Authorization: 'Bearer ' + token }) } }, res => {
    let t = ''
    res.on('data', d => { t += d }).on('end', () => { try { resolve({ status: res.statusCode, body: JSON.parse(t) }) } catch (e) { resolve({ status: res.statusCode, body: t }) } })
  })
  r.on('error', reject)
  r.end(body && JSON.stringify(body))
})
async function until (what, fn, ms = 20000) {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(150)) {
    const v = await fn()
    if (v) return v
  }
  throw new Error('timeout: ' + what)
}

async function startServer () {
  const f = fs.openSync(path.join(out, 'server.log'), 'a')
  server = spawn(process.execPath, [fs.realpathSync(skBin), '-c', conf], { cwd: conf, env: { ...process.env, PORT: HTTP, SSLPORT: SSL }, stdio: ['ignore', f, f] })
  await until('server start', () => call('GET', '/signalk').then(r => r.status === 200, () => false), 40000)
  return new Promise((resolve, reject) => {   // the certificate it shows
    const s = tls.connect({ host: '127.0.0.1', port: SSL, rejectUnauthorized: false }, () => { resolve(s.getPeerCertificate().fingerprint256.replace(/:/g, '').toLowerCase()); s.end() })
    s.on('error', reject)
  })
}
const stop = async p => { if (p && p.exitCode === null && p.signalCode === null) { const gone = new Promise(resolve => p.once('exit', resolve)); p.kill(); await gone } }

function startPlayer (address) {
  player = spawn(path.resolve(bin), ['--backend', 'sdl', '--config', path.join(conf, 'player.conf'), '--server', address, '--id', 'tls', '--data-dir', path.join(out, 'data'), '--test-stdin', 'yes'],
    { env: { ...process.env, QT_QPA_PLATFORM: 'offscreen', SDL_VIDEODRIVER: 'dummy' }, stdio: ['pipe', 'pipe', 'pipe'] })
  const add = d => log.push(...d.toString().split('\n').filter(Boolean))
  player.stdout.on('data', add)
  player.stderr.on('data', add)
}
const send = (...lines) => player.stdin.write(lines.join('\n') + '\n')
async function quit () {
  const code = new Promise(resolve => player.once('exit', resolve))
  send('quit')
  if (await Promise.race([code, sleep(15000).then(() => 'hung')]) !== 0) throw new Error('the player did not quit')
}
let mark = 0   // look only at lines after the last step
const step = t => { mark = log.length; console.log('- ' + t) }
const seen = t => log.slice(mark).some(l => l.includes(t))
const saw = (t, ms) => until('"' + t + '" in the player log', () => seen(t), ms)
const nvs = () => fs.readFileSync(path.join(out, 'data', 'tls', 'nvs.json'), 'utf8')
const check = (ok, what) => { if (!ok) throw new Error('failed: ' + what) }

async function main () {
  fs.rmSync(conf, { recursive: true, force: true })
  fs.rmSync(path.join(out, 'data'), { recursive: true, force: true })
  const password = setup()
  fs.writeFileSync(path.join(conf, 'player.conf'), '')
  const fp1 = await startServer()
  const url = `wss://localhost:${SSL}`

  step('first use: certificate trusted, access requested and approved over TLS, layout')
  startPlayer(url)
  const login = await call('POST', '/signalk/v1/auth/login', { username: 'admin', password })
  const admin = login.body.token
  check(admin, 'admin login')
  const approve = async (expiration = '1y') => {
    const ask = await until('access request', async () => { const r = await call('GET', '/skServer/security/access/requests', null, admin); return Array.isArray(r.body) && r.body[0] })
    await call('PUT', `/skServer/security/access/requests/${ask.accessIdentifier}/approved`, { permissions: 'readwrite', expiration }, admin)
    await saw('access approved')
  }
  await approve()
  await saw('new layout: ')
  check(seen('server certificate trusted and saved: ' + fp1.slice(0, 16)), 'certificate saved')
  check(nvs().includes(fp1), 'certificate in NVS')
  send(`snap ${path.join(out, 'page.ppm')}`)
  await saw('page.ppm: ok')
  await quit()

  step('restart: the saved certificate and token')
  startPlayer(url)
  await saw('new layout: ')
  check(!seen('trusted and saved') && !seen('access requested'), 'nothing asked or saved again')

  step('another certificate: refused, then trusted in Settings by keyboard')
  await stop(server)
  for (const f of ['ssl-cert.pem', 'ssl-key.pem']) fs.unlinkSync(path.join(conf, f))
  const fp2 = await startServer()
  check(fp1 !== fp2, 'a new certificate')
  await saw("the server's certificate changed")
  mark = log.length
  await sleep(7000)   // two retries
  check(!seen('sk: connected') && nvs().includes(fp1) && !nvs().includes(fp2), 'still refused')
  // Esc, F2 (Settings), Down frames Server, Down again the button, Enter (hid_boot.h)
  send('key 27', 'wait 300', `snap ${path.join(out, 'changed.ppm')}`, 'key 258', 'wait 700', 'key 18', 'key 18', 'key 10', 'wait 300', `snap ${path.join(out, 'settings.ppm')}`)
  await until('settings.ppm', () => seen('settings.ppm: ok'))
  await saw('server certificate trusted and saved: ' + fp2.slice(0, 16))
  await saw('sk: connected')
  check(nvs().includes(fp2) && !nvs().includes(fp1), 'the new certificate replaced the old one')

  step('the token is revoked: dropped, asked for again and approved')
  const token = () => JSON.stringify(JSON.parse(nvs())).match(/"sk_token":\s*"([^"]+)"/)?.[1]
  const revoked = token()
  check(revoked, 'a stored token')
  const devices = (await call('GET', '/skServer/security/devices', null, admin)).body
  check(devices.length === 1, 'one device')
  await call('DELETE', '/skServer/security/devices/' + devices[0].clientId, null, admin)
  await stop(server)   // the token is checked when the display connects
  await startServer()
  await saw('the server refused the stored token')
  await saw('access requested as')
  await approve('8s')   // for the next step
  const until8 = Date.now() + 9000
  check(token() && token() !== revoked, 'a new token stored')
  check(log.slice(mark).filter(l => l.includes('refused the stored token')).length === 1, 'refused once')
  mark += log.slice(mark).findIndex(l => l.includes('access approved'))
  await saw('sk: connected')   // the same layout again is not logged: look at the announce
  await sleep(1000)
  check(!seen('PUT refused') && !seen('refused the stored token'), 'the new token can write')

  step('the token has expired: the same')
  const expired = token()
  await sleep(until8 - Date.now())
  await stop(server)
  await startServer()
  await saw('the server refused the stored token')
  await saw('access requested as')
  await approve()
  check(token() && token() !== expired, 'a new token stored')
  mark += log.slice(mark).findIndex(l => l.includes('access approved'))
  await saw('sk: connected')

  step('the server is away for a while: the token stays')
  await stop(server)
  await until('a failed connection', () => seen('websocket: connect to') || seen('Error connecting to host'))   // player, firmware
  await startServer()
  await saw('sk: connected')
  await sleep(1000)
  check(!seen('refused the stored token') && !seen('access requested'), 'nothing asked again')
  await quit()

  step('ws:// to the http port of a server with SSL on')
  startPlayer(`ws://localhost:${HTTP}`)
  await saw('SSL is on, use wss://')
  await quit()

  if (process.env.BY_ADDRESS === '1') return
  step('a proxy that must be told its name')
  const pem = f => fs.readFileSync(path.join(conf, f))
  const names = []
  const proxy = tls.createServer({ key: pem('ssl-key.pem'), cert: pem('ssl-cert.pem') }, s => {
    names.push(s.servername)
    s.on('error', () => {})
    if (!s.servername) return s.destroy()
    const t = tls.connect({ host: '127.0.0.1', port: SSL, rejectUnauthorized: false })
    t.on('error', () => s.destroy())
    s.on('close', () => t.destroy())
    s.pipe(t).pipe(s)
  })
  await new Promise(resolve => proxy.listen(PROXY, resolve))
  try {
    fs.rmSync(path.join(out, 'data'), { recursive: true })   // no token: the access request is an https request
    startPlayer(`wss://localhost:${PROXY}`)
    await approve()
    await saw('new layout: ')
    check(names.length > 2 && names.every(n => n && n === names[0]), 'its name in every connection: ' + names)
    await quit()
  } finally { proxy.close() }
}

main().then(() => { console.log('TLS test passed'); return 0 }, e => { console.error('FAIL: ' + e.message); console.error(log.slice(-40).join('\n')); return 1 })
  .then(async code => { await stop(player); await stop(server); fs.writeFileSync(path.join(out, 'player.log'), log.join('\n') + '\n'); process.exit(code) })
