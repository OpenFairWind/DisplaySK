#!/usr/bin/env python3
"""mDNS search of a built Linux player, inside a container (its own network: nothing reaches the LAN):
  docker run --rm -v "$PWD:/src:ro" displaysk-build:arm64 python3 /src/players/common/test/mdns.py /src/players/linux/build-arm64/displaysk-player
A small responder announces Signal K servers; the player must use the TLS one when there
is one, a plain one when there is no other, and never a plain one once it trusts a certificate."""
import json, os, socket, struct, subprocess, sys, tempfile, threading, time

BIN = sys.argv[1]
IP = socket.gethostbyname(socket.gethostname())
if not os.path.exists('/.dockerenv'):
    sys.exit('run it in a container: real displays on the network would find these servers')

def name(n): return b''.join(bytes([len(p)]) + p.encode() for p in n.split('.')) + b'\0'
def rr(n, t, data): return name(n) + struct.pack('>HHIH', t, 1, 120, len(data)) + data

def responder(services, stop):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
    s.bind(('', 5353))
    s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, socket.inet_aton('224.0.0.251') + socket.inet_aton(IP))
    s.settimeout(0.2)
    while not stop.is_set():
        try: q, who = s.recvfrom(4096)
        except socket.timeout: continue
        if q[2] & 0x80: continue
        for svc, port in services.items():
            full = svc + '._tcp.local'
            if name(full) not in q: continue
            inst = 'boat.' + full
            a = rr(full, 12, name(inst)) + rr(inst, 33, struct.pack('>HHH', 0, 0, port) + name('boat.local')) + rr('boat.local', 1, socket.inet_aton(IP))
            s.sendto(struct.pack('>HHHHHH', 0, 0x8400, 0, 3, 0, 0) + a, who if who[1] != 5353 else ('224.0.0.251', 5353))
    s.close()

def run(services, want, pin=None):
    d = tempfile.mkdtemp()
    if pin:
        os.makedirs(d + '/t')
        json.dump({'mast': {'sk_pin': pin}}, open(d + '/t/nvs.json', 'w'))
    stop = threading.Event()
    th = threading.Thread(target=responder, args=(services, stop)); th.start()
    p = subprocess.Popen([BIN, '--backend', 'sdl', '--config', '/dev/null', '--id', 't', '--data-dir', d, '--test-stdin', 'yes'],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env={**os.environ, 'QT_QPA_PLATFORM': 'offscreen', 'SDL_VIDEODRIVER': 'dummy'})
    p.stdin.write('wait 5000\nquit\n'); p.stdin.flush()
    log = p.communicate(timeout=40)[0]
    stop.set(); th.join()
    ok = want in log and (not pin or 'Signal K at ws://' not in log)
    print('ok  ' if ok else 'FAIL', services, 'pinned' if pin else '', '->', want)
    if not ok: print(log); sys.exit(1)

run({'_signalk-ws': 3000}, f'by mDNS: {IP}:3000')
run({'_signalk-wss': 3443}, f'by mDNS: wss://{IP}:3443')
run({'_signalk-ws': 3000, '_signalk-wss': 3443}, f'by mDNS: wss://{IP}:3443')
run({'_signalk-ws': 3000}, 'only a server without TLS', pin='ab' * 32)
run({'_signalk-ws': 3000, '_signalk-wss': 3443}, f'by mDNS: wss://{IP}:3443', pin='ab' * 32)
print('mDNS test passed')
