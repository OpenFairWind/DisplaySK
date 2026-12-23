#!/usr/bin/env python3
"""Regenerate the app icons from the splash logo (needs Pillow):  python3 make_icons.py"""
import json, os
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
logo = Image.open(os.path.join(HERE, '../../../firmware/main/splash/displaysk.png')).convert('RGBA')
art = logo.crop((56, 40, 456, 332))          # the display with the bottle, without the name


def icon(size, share, back=(255, 255, 255, 255)):
    im = Image.new('RGBA', (size, size), back)
    w = round(size * share)
    a = art.resize((w, round(w * art.height / art.width)), Image.LANCZOS)
    im.alpha_composite(a, ((size - a.width) // 2, (size - a.height) // 2))
    return im


def save(im, path, **kw):
    path = os.path.join(HERE, path)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    im.save(path, **kw)


save(icon(1024, 0.76).convert('RGB'), '../ios/Assets.xcassets/AppIcon.appiconset/icon.png')
info = {'author': 'make_icons.py', 'version': 1}
for d, c in (('', {'info': info}),
             ('AppIcon.appiconset/', {'images': [{'filename': 'icon.png', 'idiom': 'universal', 'platform': 'ios', 'size': '1024x1024'}], 'info': info})):
    with open(os.path.join(HERE, '../ios/Assets.xcassets', d + 'Contents.json'), 'w') as f:
        json.dump(c, f, indent=2)
        f.write('\n')
for name, size in (('mdpi', 48), ('hdpi', 72), ('xhdpi', 96), ('xxhdpi', 144), ('xxxhdpi', 192)):
    save(icon(size, 0.76), f'../android/res/mipmap-{name}/ic_launcher.png')
    # adaptive icon: 108 dp, of which the launcher shows the middle 72 or less
    save(icon(size * 108 // 48, 0.52, (0, 0, 0, 0)), f'../android/res/mipmap-{name}/ic_launcher_foreground.png')
desk = Image.new('RGBA', (1024, 1024), (0, 0, 0, 0))   # macOS, Windows, Linux: a rounded tile
tile = icon(1024, 0.76)
mask = Image.new('L', (4096, 4096), 0)
ImageDraw.Draw(mask).rounded_rectangle((400, 400, 3695, 3695), 740, fill=255)
desk.paste(tile.resize((824, 824), Image.LANCZOS), (100, 100))
desk.putalpha(mask.resize((1024, 1024), Image.LANCZOS))
save(desk, 'displaysk.icns')
save(desk, 'displaysk.ico', sizes=[(s, s) for s in (16, 32, 48, 256)])
save(desk.resize((256, 256), Image.LANCZOS), 'displaysk-player.png')
