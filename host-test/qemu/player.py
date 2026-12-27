#!/usr/bin/env python3
"""The board's firmware in QEMU, with the command line of a player: the players' own tests
(players/common/test/smoke.sh, x362.sh, instruments.sh, tls.js) then test the firmware.

  player.py --server [wss://]HOST:PORT --id ID --data-dir DIR --test-stdin yes < script

The flash is DIR/flash.bin, made from build/ (run.sh build) with the server and the id saved as
from the Settings screen, and kept for the next start. DIR/<id>/nvs.json shows what the display
saved. localhost is this computer. Commands: players/common/src/test_hook.c, and "restart",
"unplug N", "stats". Leaves with 3 when the firmware crashed or restarted on its own.
QEMU=... names the emulator (default: what run.sh downloaded).
"""
import json, os, queue, re, shutil, socket, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
NVS_AT, NVS_SIZE = 0x9000, 0x6000                    # firmware/partitions.csv
W, H = 1280, 720
IDF = os.environ.get('IDF_PATH') or sys.exit('IDF_PATH is not set: source the ESP-IDF export.sh first')
USAGE = {10: 0x28, 27: 0x29, 8: 0x2a, 9: 0x2b, 19: 0x4f, 20: 0x50, 18: 0x51, 17: 0x52,      # HK_* of hid_boot.h
         2: 0x4a, 3: 0x4d, 127: 0x4c, 0x100: 0x4b, 0x101: 0x4e, 0x102: 0x3b, 32: 0x2c}


def options(argv):
    o = {'server': '', 'id': 'qemu', 'data-dir': None}
    for i in range(0, len(argv) - 1, 2):
        o[argv[i].lstrip('-')] = argv[i + 1]           # --backend, --config, --test-stdin: nothing to do
    if not o['data-dir']:
        sys.exit(__doc__)
    o['server'] = re.sub(r'(localhost|127\.0\.0\.1)(?=[:/]|$)', '10.0.2.2', o['server'])
    return o


def tool(*a):
    return subprocess.run([sys.executable, *a], check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True).stdout


class Nvs:
    """What the display has saved, read from its flash whenever that part of it changes."""
    def __init__(self, flash, out):
        self.flash, self.out, self.last = flash, out, None
        os.makedirs(os.path.dirname(out), exist_ok=True)

    def update(self):
        with open(self.flash, 'rb') as f:
            f.seek(NVS_AT)
            b = f.read(NVS_SIZE)
        if b == self.last:
            return
        with tempfile.TemporaryDirectory() as t:
            with open(t + '/nvs.bin', 'wb') as f:
                f.write(b)
            try:
                items = json.loads(tool(IDF + '/components/nvs_flash/nvs_partition_tool/nvs_tool.py', '-d', 'minimal', '-f', 'json', t + '/nvs.bin'))
            except (subprocess.CalledProcessError, ValueError):
                return                                 # caught in the middle of a write: next time
        self.last = b
        d = {e['key']: e['data'] for e in items if e['state'] == 'Written' and e['encoding'] == 'string'}
        with open(self.out + '.new', 'w') as f:
            json.dump(d, f, indent=1)
        os.replace(self.out + '.new', self.out)


def make_flash(path, o):
    build = HERE + '/build'
    tool('-m', 'esptool', '--chip', 'esp32p4', 'merge_bin', '--fill-flash-size', '16MB', '-o', path,
         *open(build + '/flash_args').read().replace('bootloader/', build + '/bootloader/').replace('partition_table/', build + '/partition_table/')
         .replace('mast_display_qemu.bin', build + '/mast_display_qemu.bin').split())
    with tempfile.TemporaryDirectory() as t:
        with open(t + '/nvs.csv', 'w') as f:
            f.write('key,type,encoding,value\nmast,namespace,,\ndisp_id,data,string,%s\n' % o['id'])
            if o['server']:
                f.write('sk_server,data,string,%s\n' % o['server'])
        tool(IDF + '/components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py', 'generate', t + '/nvs.csv', t + '/nvs.bin', hex(NVS_SIZE))
        with open(t + '/nvs.bin', 'rb') as n, open(path, 'r+b') as f:
            f.seek(NVS_AT)
            f.write(n.read())


class Board:
    def __init__(self, o):
        d = os.path.abspath(o['data-dir'])
        os.makedirs(d, exist_ok=True)
        flash, was = d + '/flash.bin', d + '/server'
        new = not os.path.exists(flash)
        if new:
            make_flash(flash, o)
        self.server = o['server'] if not new and open(was).read() != o['server'] else None   # another one: as typed on the screen
        with open(was, 'w') as f:
            f.write(o['server'])
        self.nvs = Nvs(flash, '%s/%s/nvs.json' % (d, o['id']))
        self.tmp = tempfile.mkdtemp(prefix='dsk')       # a short path: it is a socket's name
        q = os.environ.get('QEMU') or shutil.which('qemu-system-riscv32', path=HERE + '/.build/qemu/bin')
        if not q:
            sys.exit('no QEMU: run.sh downloads it, or QEMU=path')
        self.p = subprocess.Popen([q, '-M', 'esp32p4', '-drive', 'file=%s,if=mtd,format=raw' % flash, '-nic', 'user,model=open_eth',
                                   '-display', 'none', '-monitor', 'none', '-serial', 'stdio', '-qmp', 'unix:%s/q,server=on,wait=off' % self.tmp],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.lines, self.fb, self.boots, self.want_boots, self.crash = queue.Queue(), None, 0, 1, None
        self.ready = threading.Event()
        threading.Thread(target=self.read, daemon=True).start()
        self.qmp = None

    def read(self):
        for raw in self.p.stdout:
            l = re.sub(r'\x1b\[[0-9;]*m', '', raw.decode(errors='replace')).rstrip()
            m = re.search(r'qemu: panel \S+ at (0x[0-9a-f]+)', l)
            if m:
                self.fb = int(m[1], 16)
            if re.match(r'rst:0x', l):
                self.boots += 1
                if self.boots > self.want_boots:
                    self.crash = self.crash or 'the firmware restarted: ' + l
            if re.search(r"Guru Meditation|abort\(\) was called|assert failed|Stack canary|CORRUPT HEAP|heap check: CORRUPT|task_wdt: Task watchdog got", l):
                self.crash = self.crash or l
            self.nvs.update()
            print(l, flush=True)
            if 'touch: touch ready' in l:
                self.ready.set()
            if 'qemu: ok' in l or 'qemu: unknown command' in l:
                self.lines.put(l)
        self.lines.put(None)

    def cmd(self, text):
        self.p.stdin.write((text + '\n').encode())
        self.p.stdin.flush()
        try:
            if not self.lines.get(timeout=20) or self.crash:
                raise RuntimeError(self.crash or 'QEMU stopped')
        except queue.Empty:
            raise RuntimeError('no answer to "%s"' % text)

    def monitor(self, name, **a):
        if not self.qmp:
            s = socket.socket(socket.AF_UNIX)
            s.connect(self.tmp + '/q')
            self.qmp = s.makefile('rw')
            self.qmp.readline()
            self.monitor('qmp_capabilities')
        self.qmp.write(json.dumps({'execute': name, 'arguments': a}) + '\n')
        self.qmp.flush()
        while True:
            r = json.loads(self.qmp.readline())
            if 'error' in r:
                raise RuntimeError(r['error']['desc'])
            if 'return' in r:
                return r['return']

    def snap(self, path):
        f = self.tmp + '/fb'
        self.monitor('pmemsave', val=self.fb, size=W * H * 3, filename=f)
        b = bytearray(open(f, 'rb').read())
        b[0::3], b[2::3] = b[2::3], b[0::3]              # B, G, R -> R, G, B
        with open(path, 'wb') as o:
            o.write(b'P6 %d %d 255\n' % (W, H) + b)
        print('test: snapshot %s: ok' % path, flush=True)

    def stop(self):
        if self.p.poll() is None:
            self.p.terminate()
            self.p.wait()
        shutil.rmtree(self.tmp, ignore_errors=True)


def run(b):
    if not b.ready.wait(40) or b.crash:
        raise RuntimeError(b.crash or 'the firmware did not start')
    if b.server is not None:
        b.cmd('server ' + b.server)
    x = y = 0
    nap = lambda ms: time.sleep(ms / 1000)
    for l in sys.stdin:
        c, *a = l.split() or ['']
        n = [int(v) for v in a if re.fullmatch(r'-?\d+', v)]
        if c == 'tap':
            b.cmd('touch 1 %d %d' % (n[0], n[1])); nap(n[2] if len(n) > 2 else 120)
            b.cmd('touch 0 %d %d' % (n[0], n[1])); nap(150)
        elif c in ('press', 'move'):
            x, y = n
            b.cmd('touch 1 %d %d' % (x, y)); nap(40)
        elif c == 'release':
            b.cmd('touch 0 %d %d' % (x, y)); nap(300)
        elif c == 'key':
            b.cmd('key 0 %d' % USAGE[n[0]]); nap(100)
        elif c == 'text':
            for ch in l.rstrip('\n')[5:]:
                b.cmd('key %d %d' % usage(ch))
        elif c == 'wait':
            nap(n[0])
        elif c == 'snap':
            b.snap(a[0])
        elif c == 'restart':
            b.want_boots += 1; b.ready.clear()
            b.p.stdin.write(b'restart\n'); b.p.stdin.flush()
            if not b.ready.wait(40):
                raise RuntimeError('the firmware did not start again')
        elif c in ('unplug', 'mouse', 'stats'):
            b.cmd(l.strip())
        elif c == 'quit':
            b.cmd('stats')
            return
        elif c:
            print('test: unknown command: ' + l.strip(), flush=True)
        if b.crash:
            raise RuntimeError(b.crash)


def usage(ch):
    if 'a' <= ch.lower() <= 'z':
        return (2 if ch.isupper() else 0, 4 + ord(ch.lower()) - 97)
    if ch.isdigit():
        return (0, 0x27 if ch == '0' else 0x1d + int(ch))
    return {' ': (0, 0x2c), '-': (0, 0x2d), '_': (2, 0x2d), '.': (0, 0x37), '/': (0, 0x38), ':': (2, 0x33)}[ch]


if __name__ == '__main__':
    import signal
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))
    board = Board(options(sys.argv[1:]))
    try:
        run(board)
    except RuntimeError as e:
        time.sleep(1)                                    # the rest of the crash report
        print('FAIL: %s' % e, flush=True)
        sys.exit(3)
    finally:
        board.stop()
