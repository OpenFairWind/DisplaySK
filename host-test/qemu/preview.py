#!/usr/bin/env python3
"""docs/preview.mp4: 90 seconds of the firmware on the emulated ESP32-P4, every widget and feature.

  preview.sh OUT            starts the servers, records and cuts (see there)
  preview.py record a|b DIR HOST:PORT     drives the board, films its panel: DIR/a.mkv + a.json   (ESP-IDF's Python)
  preview.py cut DIR FILE.mp4             captions, finger marks, title and end                   (Python with Pillow)

Part a is the demo boat (demo/run.sh), part b the instruments (test-e2e/boat.js and the pretend autopilot).
The pictures are the panel's own memory, read 30 times a second; only the frame around them is added.
"""
import json, os, subprocess, sys, threading, time, urllib.request

W, H, FPS = 1280, 720, 30
VW, VH, PX, PY = 1600, 900, 160, 24                     # the film, and the panel's place in it


class Film:
    """Films the panel, and drives it by clips: each has a caption, a length and timed actions."""
    def __init__(self, part, out, server):
        import player
        self.name, self.server = out + '/' + part, server
        self.clips, self.touches = [], []
        self.b = player.Board({'server': server.replace('localhost', '10.0.2.2'), 'id': 'preview', 'data-dir': out + '/data-' + part})
        while not self.b.fb:
            time.sleep(0.005)
        self.ff = subprocess.Popen(['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'bgr24', '-s', '%dx%d' % (W, H), '-r', str(FPS),
                                    '-i', '-', '-c:v', 'libx264rgb', '-preset', 'ultrafast', '-qp', '0', self.name + '.mkv'], stdin=subprocess.PIPE)
        self.run, self.t0, self.late = True, time.time(), 0
        self.th = threading.Thread(target=self.film)
        self.th.start()

    def film(self):
        n, f = 0, self.b.tmp + '/fb'
        while self.run:
            wait = self.t0 + n / FPS - time.time()
            if wait > 0:
                time.sleep(wait)
            elif wait < -0.1:
                self.late += 1
            self.b.monitor('pmemsave', val=self.b.fb, size=W * H * 3, filename=f)
            with open(f, 'rb') as p:
                self.ff.stdin.write(p.read())
            n += 1

    def now(self):
        return time.time() - self.t0

    def clip(self, seconds, title, text, actions=(), portrait=False):
        start = self.now()
        self.clips.append({'start': start, 'seconds': seconds, 'title': title, 'text': text, 'portrait': portrait})
        for at, what, *a in actions:
            time.sleep(max(0, start + at - self.now()))
            getattr(self, what)(*a)
        left = start + seconds - self.now()
        if left < 0:
            sys.exit('%s: the actions took %.1f s too long' % (title, -left))
        time.sleep(left)

    def finger(self, down, x, y):
        self.touches.append([self.now(), down, x, y])
        self.b.cmd('touch %d %d %d' % (down, x, y))

    def tap(self, x, y, ms=140):
        self.finger(1, x, y)
        time.sleep(ms / 1000)
        self.finger(0, x, y)

    def drag(self, x0, y0, x1, y1, ms=600):
        n = max(2, ms // 33)
        for i in range(n + 1):
            k = i / n
            k = k * k * (3 - 2 * k)
            self.finger(1, round(x0 + (x1 - x0) * k), round(y0 + (y1 - y0) * k))
            time.sleep(ms / 1000 / n)
        self.finger(0, x1, y1)

    def swipe(self):
        self.drag(980, 380, 330, 372, 260)

    def key(self, *usages):                             # HID usages
        for u in usages:
            self.b.cmd('key 0 %d' % u)
            time.sleep(0.12)

    def put(self, path, value):
        api(self.server, 'PUT', '/signalk/v1/api/vessels/self/' + path, {'value': value})

    def end(self):
        self.run = False
        self.th.join()
        self.ff.stdin.close()
        self.ff.wait()
        self.b.stop()
        with open(self.name + '.json', 'w') as f:
            json.dump({'clips': self.clips, 'touches': self.touches}, f, indent=1)
        print('%s: %d clips, %.1f s, %d late pictures' % (self.name, len(self.clips), sum(c['seconds'] for c in self.clips), self.late))
        if self.b.crash:
            sys.exit(self.b.crash)


def api(server, method, path, body=None):
    r = urllib.request.Request('http://' + server + path, method=method, data=body is not None and json.dumps(body).encode() or None,
                               headers={'Content-Type': 'application/json'})
    with urllib.request.urlopen(r, timeout=10) as a:
        return json.loads(a.read() or b'null')


def part_a(out, server):
    f = Film('a', out, server)
    f.clip(3, 'DisplaySK', 'The real firmware on an emulated ESP32-P4 (QEMU). The boat and its data are simulated.', portrait=True)
    f.b.ready.wait(40)
    time.sleep(7)
    f.clip(8, 'Overview', 'Battery, tanks, values, switches, alert, clock, and drawings of your own boat',
           [(2.2, 'tap', 809, 535), (4.2, 'tap', 995, 535), (6.0, 'tap', 1181, 535)])
    f.clip(11, 'Lights', 'Tabs, switches and dimmers. The cabins light up on the drawing.',
           [(0.3, 'tap', 480, 33), (1.9, 'tap', 106, 485), (2.9, 'tap', 308, 485), (3.9, 'tap', 510, 485), (5.0, 'drag', 987, 470, 987, 170, 1300),
            (7.2, 'tap', 713, 480), (9.0, 'tap', 1159, 650)])
    f.clip(9, 'Power', 'Arrows show where the power flows. Selector, stepper and value cards.',
           [(0.3, 'tap', 800, 33), (2.4, 'tap', 266, 430), (3.1, 'tap', 266, 430), (4.6, 'tap', 640, 345), (7.2, 'tap', 640, 185)])
    f.clip(9, 'Hydraulics', 'Set a target, watch the pressure follow: steppers, bars, slider and a hold button',
           [(0.3, 'tap', 1120, 33), (1.9, 'tap', 620, 500), (2.8, 'tap', 785, 190), (3.3, 'tap', 785, 190), (3.8, 'tap', 785, 190), (4.3, 'tap', 785, 190),
            (5.0, 'drag', 1080, 665, 1215, 665, 800), (6.7, 'tap', 620, 640, 1200)])
    f.end()


def part_b(out, server):
    f = Film('b', out, server)
    f.b.ready.wait(40)
    time.sleep(62)                                      # the graphs fill up
    f.clip(5.5, 'Wind', 'Apparent and true wind in one instrument, a graph behind the speed, lowest and highest value')
    f.clip(4.5, 'Navigation', 'Swipe to change page. Compass, position, clock, and values with alarm colours.', [(0.3, 'swipe')])
    f.clip(4, 'Trim', 'Heel gauge and artificial horizon', [(0.3, 'swipe')])
    f.clip(4.5, 'Batteries and tanks', 'Batteries, upright bars, a dial, and a selector for the charger', [(0.3, 'swipe'), (2.4, 'tap', 1158, 625)])
    f.clip(4.5, 'Race start', 'Countdown timer, and alerts from the server', [(0.3, 'swipe'), (1.7, 'tap', 128, 631)])
    f.clip(7.5, 'Autopilot', 'A mode needs a second tap to confirm. STANDBY works at the first.',
           [(0.3, 'swipe'), (1.7, 'tap', 322, 637), (2.8, 'tap', 322, 637), (4.2, 'tap', 713, 422), (6.0, 'tap', 127, 637)])
    f.clip(4.5, 'Your own buttons', 'Text, dial, slider, LED and buttons that send any Signal K value',
           [(0.3, 'swipe'), (1.6, 'tap', 960, 270, 700), (2.7, 'drag', 760, 610, 1120, 610, 900)])
    f.put('displays/preview/page', 0)
    time.sleep(1.5)
    f.clip(3.5, 'Night colours', 'Switched for every display at once. Pages can be set from a phone, too.',
           [(0.3, 'put', 'displays/preview/night', True), (2.0, 'put', 'displays/preview/page', 1)])
    f.put('displays/preview/night', False)
    f.put('displays/preview/page', 0)
    time.sleep(1.5)
    f.clip(4.5, 'Settings on the screen', 'By touch or USB keyboard: server, display id, DHCP or a static address',
           [(0.3, 'tap', 640, 14), (1.5, 'key', 0x51, 0x4f, 0x52), (2.3, 'key', 0x28), (3.1, 'key', 0x4f, 0x28)])
    f.key(0x29)
    f.key(0x29)
    cfg = api(server, 'GET', '/plugins/displaysk-editor/api/state')['config']
    with open(os.path.dirname(os.path.abspath(__file__)) + '/../../signalk-plugin/examples/default.mdl') as m:
        cfg['layouts'].append({'id': 'portrait', 'name': 'Portrait', 'mdl': m.read()})
    for d in cfg['displays']:
        if d['id'] == 'preview':
            d['layout'] = 'portrait'
    api(server, 'PUT', '/plugins/displaysk-editor/api/config', cfg)
    time.sleep(6)
    f.put('displays/preview/page', 1)
    time.sleep(2)
    f.clip(4.5, 'Portrait, for the mast', 'Another layout, given to the display from the editor in the browser', portrait=True)
    f.end()


# ---------------------------------------------------------------- the cut --

def cut(d, out):
    from PIL import Image, ImageDraw, ImageFont
    big, title, text = (ImageFont.truetype(os.environ['FONT'], n) for n in (92, 38, 26))     # the display's own typeface
    back, dim, blue = (16, 21, 28), (168, 178, 190), (10, 132, 255)
    ff = subprocess.Popen(['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '%dx%d' % (VW, VH), '-r', str(FPS), '-i', '-',
                           '-c:v', 'libx264', '-preset', 'slow', '-crf', '23', '-pix_fmt', 'yuv420p', '-movflags', '+faststart',
                           '-metadata', 'title=DisplaySK', out], stdin=subprocess.PIPE)
    total, prev, FADE = 0, None, 8
    dot = Image.new('L', (168, 168), 0)                 # the finger, drawn large and made smooth
    ImageDraw.Draw(dot).ellipse((8, 8, 160, 160), fill=110, outline=235, width=9)
    dot = dot.resize((56, 56), Image.LANCZOS)
    white = Image.new('RGB', dot.size, (255, 255, 255))

    def emit(im, k):
        """One picture of the film; the first ones of a clip fade from the clip before."""
        nonlocal total, prev
        full = im
        if k < FADE and prev is not None:
            full = Image.blend(prev, im, (k + 1) / (FADE + 1))
        ff.stdin.write(full.tobytes())
        total += 1
        return im

    for part in 'ab':
        j = json.load(open('%s/%s.json' % (d, part)))
        for c in j['clips']:
            first, n = round(c['start'] * FPS), round(c['seconds'] * FPS)
            src = subprocess.Popen(['ffmpeg', '-v', 'error', '-i', '%s/%s.mkv' % (d, part), '-vf', 'trim=start_frame=%d:end_frame=%d' % (first, first + n),
                                    '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'], stdout=subprocess.PIPE)
            frame = Image.new('RGB', (VW, VH), back)
            g = ImageDraw.Draw(frame)
            box = (VW // 2 - 203, PY, VW // 2 + 202, PY + H) if c['portrait'] else (PX, PY, PX + W, PY + H)
            g.rounded_rectangle((box[0] - 12, box[1] - 12, box[2] + 11, box[3] + 11), 18, fill=(4, 6, 8), outline=(70, 80, 92), width=2)
            g.rectangle((PX - 12, 778, PX - 6, 866), fill=blue)
            g.text((PX + 14, 770), c['title'], font=title, fill=(255, 255, 255))
            g.text((PX + 14, 828), c['text'], font=text, fill=dim)
            for k in range(n):
                raw = src.stdout.read(W * H * 3)
                if len(raw) < W * H * 3:
                    sys.exit('%s: the recording is too short' % c['title'])
                p = Image.frombytes('RGB', (W, H), raw)
                t = (first + k) / FPS
                if c['portrait']:
                    p = p.transpose(Image.ROTATE_270).resize((405, H), Image.LANCZOS)
                else:
                    last = [e for e in j['touches'] if e[0] <= t]
                    if last and (last[-1][1] or t - last[-1][0] < 0.25):
                        seen = 1 if last[-1][1] else 1 - (t - last[-1][0]) / 0.25
                        p.paste(white, (last[-1][2] - 28, last[-1][3] - 28), dot.point(lambda v: int(v * seen)))
                im = frame.copy()
                im.paste(p, box[:2])
                last_im = emit(im, k)
            prev = last_im
            src.stdout.close()
            src.wait()

    end = Image.new('RGB', (VW, VH), back)
    g = ImageDraw.Draw(end)
    for y, s, font, col in ((270, 'DisplaySK', big, (255, 255, 255)), (410, 'Displays for Signal K', title, blue),
                            (500, 'ESP32-P4 boards, Raspberry Pi, macOS, Windows, Linux, Android, iPhone and iPad', text, dim),
                            (560, 'github.com/OpenFairWind/DisplaySK', text, (255, 255, 255))):
        g.text((VW / 2, y), s, font=font, fill=col, anchor='ma')
    for k in range(90 * FPS - total):
        emit(end, k)
    ff.stdin.close()
    if ff.wait():
        sys.exit('ffmpeg failed')
    print('%s: %.1f s, %.1f MB' % (out, total / FPS, os.path.getsize(out) / 1e6))


if __name__ == '__main__':
    if len(sys.argv) == 5 and sys.argv[1] == 'record':
        {'a': part_a, 'b': part_b}[sys.argv[2]](os.path.abspath(sys.argv[3]), sys.argv[4])
    elif len(sys.argv) == 4 and sys.argv[1] == 'cut':
        cut(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)
