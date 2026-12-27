#!/usr/bin/env python3
"""mDNS search of a macOS player, or of the iOS one in a simulator (players/qt/test/app-player.py with APP=...):
  mdns-apple.py <player> <out dir> <port on this computer of a server with the plugin>
The service is registered for this computer only (kDNSServiceInterfaceIndexLocalOnly): nothing is
announced on the network, where real displays would find it."""
import ctypes, os, struct, subprocess, sys

BIN, OUT, PORT = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), int(sys.argv[3])
LOCAL_ONLY = 0xFFFFFFFF
lib = ctypes.CDLL('/usr/lib/libSystem.B.dylib')
ref = ctypes.c_void_p()
port = struct.unpack('=H', struct.pack('>H', PORT))[0]
e = lib.DNSServiceRegister(ctypes.byref(ref), 0, ctypes.c_uint32(LOCAL_ONLY), b'DisplaySK test', b'_signalk-ws._tcp', None, None,
                           ctypes.c_uint16(port), ctypes.c_uint16(0), None, None, None)
if e:
    sys.exit('DNSServiceRegister: %d' % e)
os.makedirs(OUT, exist_ok=True)
log = subprocess.run([BIN, '--config', '/dev/null', '--id', 'bonjour', '--data-dir', OUT + '/data', '--test-stdin', 'yes'], input='wait 9000\nsnap %s/page.ppm\nquit\n' % OUT,
                     capture_output=True, text=True, timeout=60, env={**os.environ, 'QT_QPA_PLATFORM': 'offscreen'})
lib.DNSServiceRefDeallocate(ref)
log = log.stdout + log.stderr
open(OUT + '/player.log', 'w').write(log)
if ':%d' % PORT not in log.split('by mDNS: ')[-1][:80] or 'new layout: ' not in log:
    print(log)
    sys.exit('FAIL: the server was not found by mDNS')
print('mDNS test passed: ' + next(l for l in log.splitlines() if 'by mDNS: ' in l))
