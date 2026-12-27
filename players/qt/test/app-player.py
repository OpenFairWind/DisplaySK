#!/usr/bin/env python3
"""The Android or iOS player with the command line of a desktop one: the players' own tests
(players/common/test/tls.js, x362.sh, instruments.sh) then run on an emulator or a simulator.

  APP=displaysk-player-arm64-v8a-debug.apk  app-player.py --server HOST:PORT --id ID --data-dir DIR --test-stdin yes < script
  APP=DisplaySK.app                         app-player.py ...        the booted simulator, or SIMULATOR=its UDID

Android: a debug APK; ADB= names another adb, ANDROID_SERIAL the device; localhost becomes 10.0.2.2, the
computer as an emulator sees it. The app is installed again, without its data, when DIR does not
exist yet; DIR/<id>/nvs.json and the snapshots are copied here. TURN=0-3 holds the device that way.
"""
import os, re, subprocess, sys, threading, time

ID = 'org.openfairwind.displaysk.player'
APP = os.environ.get('APP') or sys.exit(__doc__)
ANDROID = APP.endswith('.apk')
ADB = os.environ.get('ADB', 'adb')
SIM = os.environ.get('SIMULATOR', 'booted')
DEV = '/data/data/%s/files' % ID


def adb(*a, **k):
    return subprocess.run([ADB, *a], capture_output=True, stdin=subprocess.DEVNULL, **k).stdout   # stdin: the script, not for adb


def private(path):                       # a file of the app
    return adb('exec-out', 'run-as', ID, 'cat', path)


def options(argv):
    o = {argv[i].lstrip('-'): argv[i + 1] for i in range(0, len(argv) - 1, 2)}
    o['data-dir'] = os.path.abspath(o['data-dir'])
    return o


class Android:
    def __init__(self, o):
        self.o = o
        server = re.sub(r'(localhost|127\.0\.0\.1)(?=[:/]|$)', '10.0.2.2', o['server'])
        if not os.path.exists(o['data-dir']):
            adb('uninstall', ID)
            if subprocess.run([ADB, 'install', '-r', APP], stdout=sys.stderr).returncode:
                sys.exit(1)
            os.makedirs(o['data-dir'])
        adb('shell', 'am force-stop ' + ID)
        adb('shell', "run-as %s sh -c 'mkdir -p files/data; rm -f files/in; mkfifo files/in'" % ID)
        adb('shell', 'settings put secure immersive_mode_confirmations confirmed')
        if os.environ.get('TURN'):
            adb('shell', 'cmd window user-rotation lock ' + os.environ['TURN'])
        adb('logcat', '-c')
        self.log = subprocess.Popen([ADB, 'logcat', '-v', 'raw', '-s', 'displaysk:V', 'libc:F', 'DEBUG:F', 'AndroidRuntime:E'], stdout=subprocess.PIPE)
        self.input = subprocess.Popen([ADB, 'shell', "run-as %s sh -c 'cat > files/in'" % ID], stdin=subprocess.PIPE)
        args = '--server %s --id %s --data-dir %s/data --test-file %s/in' % (server, o['id'], DEV, DEV)
        adb('shell', "am start -W -n %s/%s.PlayerActivity -e applicationArguments '%s'" % (ID, ID, args))
        self.snaps = {}

    def line(self, l):                   # to the app
        m = re.match(r'snap (\S+)', l)
        if m:
            there = '%s/%s' % (DEV, os.path.basename(m[1]))
            self.snaps[there] = m[1]
            l = 'snap %s\n' % there
        self.input.stdin.write(l.encode())
        self.input.stdin.flush()

    def heard(self, l):                  # from the app: what it wrote is here before its log line is
        m = re.search(r'snapshot (\S+): ok', l)
        if m and m[1] in self.snaps:
            with open(self.snaps[m[1]], 'wb') as f:
                f.write(private(m[1]))
            l = l.replace(m[1], self.snaps[m[1]])
        if ' sk: ' in l or 'sk:' in l:
            b = private('files/data/%s/nvs.json' % self.o['id'])
            d = '%s/%s' % (self.o['data-dir'], self.o['id'])
            os.makedirs(d, exist_ok=True)
            if b.startswith(b'{'):
                with open(d + '/nvs.json', 'wb') as f:
                    f.write(b)
        return l

    def stop(self):
        adb('shell', 'am force-stop ' + ID)
        self.log.kill()
        self.input.kill()


class Ios:                               # the simulator reads and writes this computer's files
    def __init__(self, o):
        sim = lambda *a: subprocess.run(['xcrun', 'simctl', *a], capture_output=True)
        if not os.path.exists(o['data-dir']):
            sim('uninstall', SIM, ID)
            if sim('install', SIM, APP).returncode:
                sys.exit('cannot install ' + APP)
            os.makedirs(o['data-dir'])
        sim('terminate', SIM, ID)
        fifo = o['data-dir'] + '/in'
        if os.path.exists(fifo):
            os.unlink(fifo)
        os.mkfifo(fifo)
        self.log = subprocess.Popen(['xcrun', 'simctl', 'launch', '--console-pty', SIM, ID, *(['--server', o['server']] if 'server' in o else []), '--id', o['id'],
                                     '--data-dir', o['data-dir'], '--test-file', fifo], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.input = open(fifo, 'w')
        self.sim = sim

    def line(self, l):
        self.input.write(l)
        self.input.flush()

    def heard(self, l):
        return l

    def stop(self):
        self.sim('terminate', SIM, ID)
        self.log.kill()


def main():
    import signal
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))
    p = (Android if ANDROID else Ios)(options(sys.argv[1:]))
    done = threading.Event()
    result = [3]

    def read():
        for raw in p.log.stdout:
            l = p.heard(raw.decode(errors='replace').rstrip())
            print(l, flush=True)
            if 'qt: stopping' in l:
                result[0] = 0
                break
            if re.search(r'FATAL|Fatal signal|Abort message', l):
                time.sleep(1)
                break
        done.set()

    def write():
        try:
            for l in sys.stdin:
                p.line(l)
        except (BrokenPipeError, ValueError):
            pass
    threading.Thread(target=read, daemon=True).start()
    threading.Thread(target=write, daemon=True).start()
    try:
        done.wait()
    finally:
        p.stop()
    sys.stdout.flush()
    os._exit(result[0])


if __name__ == '__main__':
    main()
