// reset.sh, with SECURITY=1 and/or TLS=1: writes the test server's settings and, for SECURITY=1,
// its users (admin, crew = read/write, guest = read only) and one device token per fake display.
// Random passwords each time, kept only in $CONF/e2e-auth.json for the tests. Test servers only.
//   node secure.js <signalk-server> <conf dir> <security 0|1> <tls 0|1>
const fs = require('fs')
const path = require('path')
const crypto = require('crypto')
const [sk, conf, security, tls] = process.argv.slice(2)
const write = (name, o) => fs.writeFileSync(path.join(conf, name), JSON.stringify(o, null, 2), { mode: 0o600 })

const settings = { mdns: false, ssl: tls === '1', pipedProviders: [], interfaces: {} }   // mDNS off: real displays must not find it
if (security === '1') {
  settings.security = { strategy: './tokensecurity' }
  const req = require('module').createRequire(fs.realpathSync(sk))   // the server's own bcryptjs and jsonwebtoken
  const bcrypt = req('bcryptjs')
  const secretKey = crypto.randomBytes(64).toString('hex')
  const auth = { users: {}, devices: {} }
  const users = Object.entries({ admin: 'admin', crew: 'readwrite', guest: 'readonly' }).map(([username, type]) => {
    auth.users[username] = crypto.randomBytes(12).toString('hex')
    return { username, type, password: bcrypt.hashSync(auth.users[username], 10) }
  })
  const devices = ['mast', 'cockpit', 'helm', 'reader'].map(id => {
    const clientId = 'e2e-' + id
    auth.devices[id] = req('jsonwebtoken').sign({ device: clientId }, secretKey)
    return { clientId, permissions: id === 'reader' ? 'readonly' : 'readwrite', config: {}, description: 'e2e ' + id }
  })
  write('security.json', { users, devices, secretKey, allow_readonly: process.env.READONLY === '1', expiration: '1d', acls: [], immutableConfig: false, allowDeviceAccessRequests: true, allowNewUserRegistration: false })
  write('e2e-auth.json', auth)
}
write('settings.json', settings)
