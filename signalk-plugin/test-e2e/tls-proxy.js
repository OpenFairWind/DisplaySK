// A reverse proxy that adds TLS in front of a plain test server, as nginx or Caddy do on a boat:
//   node tls-proxy.js <port> <server port> <folder with ssl-key.pem and ssl-cert.pem>
// (a CONF that reset.sh started with TLS=1 has them). HTTP and WebSocket. Then, against a server that
// reset.sh started on <server port>:  TLS=1 SK_PORT=<port> CONF=... python3 e2e.py
const fs = require('fs')
const http = require('http')
const https = require('https')
const net = require('net')
const [port, to, dir] = process.argv.slice(2)
if (!dir) { console.error('usage: node tls-proxy.js <port> <server port> <folder of the certificate>'); process.exit(2) }
const pem = f => fs.readFileSync(`${dir}/${f}.pem`)
const head = req => ({ ...req.headers, 'x-forwarded-proto': 'https', 'x-forwarded-for': req.socket.remoteAddress, 'x-forwarded-host': req.headers.host })
const srv = https.createServer({ key: pem('ssl-key'), cert: pem('ssl-cert') }, (req, res) => {
  const r = http.request({ host: 'localhost', port: to, method: req.method, path: req.url, headers: head(req) }, a => { res.writeHead(a.statusCode, a.headers); a.pipe(res) })
  r.on('error', () => { res.writeHead(502); res.end() })
  req.pipe(r)
})
srv.on('upgrade', (req, s, first) => {
  const t = net.connect(to, 'localhost', () => {
    t.write(`${req.method} ${req.url} HTTP/1.1\r\n` + Object.entries(head(req)).map(([k, v]) => `${k}: ${v}\r\n`).join('') + '\r\n')
    t.write(first)
    s.pipe(t).pipe(s)
  })
  t.on('error', () => s.destroy())
  s.on('error', () => t.destroy())
})
srv.listen(port, () => console.log(`https://localhost:${port} -> http://localhost:${to}`))
