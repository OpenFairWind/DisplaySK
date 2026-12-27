# TLS to the Signal K server (wss://, https://)

A display can use a Signal K server with SSL turned on: the firmware and every
player. Trust is **pin on first use** (decided 2026-12-23).

## Using it

* **By mDNS**: nothing to do. A server with SSL on announces `_signalk-wss._tcp`; the display looks for it
  and for `_signalk-ws._tcp` at the same time, and prefers TLS.
* **By hand**: Settings → **Server**, `wss://host:port` (signalk-server's SSL port is 3443 unless set; without a
  port `wss://` means 443). `host:port` alone still means `ws://`. `https://` is read as `wss://`.
* **Fixed**: menuconfig `MAST_SK_HOST`, `MAST_SK_PORT` and `MAST_SK_TLS`; players `--server wss://host:port`.

The first certificate the display connects with is remembered. Settings shows how its SHA-256 fingerprint
starts; compare it with the server's:

```sh
openssl x509 -noout -fingerprint -sha256 -in ~/.signalk/ssl-cert.pem
```

When the server shows **another certificate**, the display does not connect. The banner says
`SERVER CERTIFICATE CHANGED - tap here`, values go stale to `--`, and Settings shows both fingerprints:

* You changed the certificate, renewed it or reinstalled the server: **Trust new certificate**.
* You did not: something else answers at the server's address. Do not trust it. The display keeps trying, and
  connects again by itself when the right certificate is back.

Turning SSL **off** on the server: a display that found it by mDNS does not go back to plain `ws://` by itself.
Settings says "Only a server without TLS answers": **Server**, then **Automatic**.

## Behind a reverse proxy

nginx or Caddy can add TLS in front of a signalk-server without SSL. The certificate remembered is then the proxy's, so
give the proxy a **certificate file that stays the same**. Caddy's own ones (`tls internal`) last 12 hours, and those of
Let's Encrypt are renewed every few weeks: each new one stops every display until **Trust new certificate**.

```
# Caddyfile: the display's server is wss://boat.lan
boat.lan {
	tls /etc/caddy/boat-cert.pem /etc/caddy/boat-key.pem
	reverse_proxy localhost:3000
}
```

A server set by its IP address: write the address in place of the name, and `{ default_sni 192.168.1.10 }` at the top
of the file, because an address is not sent in the handshake. nginx needs its usual lines for WebSocket:

```
map $http_upgrade $connection_upgrade { default upgrade; '' close; }     # outside "server"

location / {
  proxy_pass http://localhost:3000;
  proxy_http_version 1.1;
  proxy_set_header Host $http_host;
  proxy_set_header Upgrade $http_upgrade;
  proxy_set_header Connection $connection_upgrade;
}
```

Up to v0.6.2 the display did not send the name (SNI), and Caddy refused the connection (`TLS handshake failed … fatal alert`).

## Why a pin

signalk-server makes its own certificate once, self-signed, for `CN=localhost`, valid 10 years. No authority can
vouch for it and its name never matches, so the usual checks always fail. Accepting any certificate would hand the
display's token to whoever answers. Remembering the first one needs nothing at installation and detects a change.

Alternatives not taken: asking the owner to confirm the first fingerprint on every display, and accepting
certificates from public authorities without a pin (needs a public domain name and the list of authorities in flash).

## How it works

* `sk_pin.c` (pure, host-tested): the SHA-256 pin, first use, change, trust. `sk_tls.c`: the mbedTLS verify callback,
  installed through the `crt_bundle_attach` hook of `esp_websocket_client` and `esp_http_client`.
  `sk_client.c` keeps the pin in NVS (`sk_pin`).
* The check runs **during the handshake**, for the WebSocket, the access request and the splash image. A refused server
  never receives the token.
* A certificate becomes the pin only when a connection completes, that is when the server has proved it owns the key.
* The server's name, when it is not an address, is sent in the handshake (SNI). The certificate's own name is not checked.
* There is one pin per display, not one per address: mDNS and DHCP change addresses. Setting another server, or
  **Automatic**, forgets it.
* **Trust new certificate** trusts the fingerprint that was on the screen, not one that arrived since.
* TLS 1.2. Authority, name and expiry are not checked: they cannot pass, and the display has no trusted clock.
* Players: mbedTLS 3.6 LTS, as in ESP-IDF 5.5, linked statically (`players/common/shim/shim_conn.c`).

## Cost

* Flash: about 4 KB (Waveshare app 0x2093e0 → 0x20a340 bytes). The TLS code was already in the image.
* Memory: about 32 KB at the peak of a handshake and 26 KB while connected, per connection, measured with the same
  buffer sizes on a 64-bit computer. On the Olimex + C6 a connection took about 35 KB of PSRAM, and the internal heap
  never went below 238 KB free.
* Time: on that board a reconnect takes about 0.2 s, handshake included.
* Stacks: 2 KB more for the Signal K task and 4 KB more for the splash download.

`players/common/test/tls.js` checks all of this end to end, a deleted device and an expired token included: on the players,
on phones in an emulator or a simulator, and on the firmware in QEMU ([reproducibility.md §3.8](reproducibility.md#38-the-firmware-in-qemu)).
Its last step is a proxy that refuses a connection without a name. `signalk-plugin/test-e2e/tls-proxy.js` is a small reverse proxy for tests.

Tested on one board, the Olimex + C6 over Wi-Fi. Details: CLAUDE.md section 2.

## Limits

* Someone already impersonating the server at the very first connection is trusted.
* A certificate that is renewed often (Let's Encrypt) needs **Trust new certificate** on each display at each renewal.
* With several TLS servers on the network, mDNS may answer with another one, which shows as a changed certificate:
  set the server by hand.
* The pin and the token are in NVS, which is not encrypted.
