#!/usr/bin/env python3
"""The Android player opened with the device held sideways, on an emulator:
     sideways-android.py <apk> <emulator serial> [times]
Opens the app from the home screen, which a phone keeps upright, with the emulator's accelerometer on its
side: the screen turns while the player starts, and the splash screen must be in the middle of it. Then
turns the device upright and sideways again while the app runs. The app is installed again, with its data
removed. Needs Pillow. ADB= names another adb."""
import io, os, subprocess, sys, time
from PIL import Image

APK, SERIAL = sys.argv[1:3]
TIMES = int(sys.argv[3]) if len(sys.argv) > 3 else 5
ID = 'org.openfairwind.displaysk.player'
SIDEWAYS, UPRIGHT = '9.81:0:0', '0:9.81:0'


def adb(*args):
    return subprocess.run([os.environ.get('ADB', 'adb'), '-s', SERIAL, *args], capture_output=True).stdout


def hold(how):
    adb('emu', 'sensor', 'set', 'acceleration', how)


def centred():
    im = Image.open(io.BytesIO(adb('exec-out', 'screencap', '-p'))).convert('RGB')
    w, h = im.size
    xs = [x for x in range(0, w, 4) if im.getpixel((x, h // 2)) != (0, 0, 0)]      # the white panel on black
    ys = [y for y in range(0, h, 4) if im.getpixel((w // 2, y)) != (0, 0, 0)]
    ok = bool(xs and ys) and abs(xs[0] + xs[-1] - w) < 40 and abs(ys[0] + ys[-1] - h) < 40
    return ok, '%dx%d %s' % (w, h, 'centred' if ok else 'NOT CENTRED')


adb('uninstall', ID)
if b'Success' not in adb('install', APK):
    sys.exit('FAIL: install')
adb('shell', 'settings', 'put', 'secure', 'immersive_mode_confirmations', 'confirmed')
adb('shell', 'cmd', 'window', 'user-rotation', 'free')
bad = 0
for n in range(TIMES):
    adb('shell', 'am', 'force-stop', ID)
    adb('shell', 'input', 'keyevent', 'KEYCODE_HOME')
    hold(SIDEWAYS)
    time.sleep(2)
    adb('shell', 'am', 'start', '-n', '%s/%s.PlayerActivity' % (ID, ID))
    time.sleep(3.5)
    seen = [centred()]
    if n == TIMES - 1:                       # turned while it runs
        for how in (UPRIGHT, SIDEWAYS):
            hold(how)
            time.sleep(2.5)
            seen.append(centred())
    bad += not all(ok for ok, _ in seen)
    print('start %d: %s' % (n + 1, ', '.join(s for _, s in seen)), flush=True)
hold(UPRIGHT)
adb('shell', 'am', 'force-stop', ID)
sys.exit('FAIL: %d of %d' % (bad, TIMES) if bad else None)
