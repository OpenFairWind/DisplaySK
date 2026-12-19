#!/usr/bin/env python3
"""Tile simulator page images into one figure for the documentation.

    python3 contact_sheet.py OUT.png HEIGHT DIR day|night

Takes DIR/page<N>_<id>.png (day) or DIR/page<N>_<id>_night.png (night) in page
order, scales each to HEIGHT pixels (aspect kept) and places them left to right
on a dark grey band with a 12 px gap, the way a row of panels looks side by side.
Needs Pillow. Used by figures.sh; the output is deterministic for given inputs.
"""
import glob
import os
import re
import sys

from PIL import Image

GAP = 12
BG = (64, 64, 64)


def pages(directory, palette):
    files = [f for f in glob.glob(os.path.join(directory, 'page*.png'))
             if f.endswith('_night.png') == (palette == 'night')]
    return sorted(files, key=lambda f: int(re.search(r'page(\d+)_', os.path.basename(f)).group(1)))


def main(argv):
    if len(argv) != 5 or argv[4] not in ('day', 'night'):
        sys.exit(__doc__)
    out, height, files = argv[1], int(argv[2]), pages(argv[3], argv[4])
    if not files:
        sys.exit(f'no {argv[4]} pages in {argv[3]}')
    tiles = []
    for f in files:
        im = Image.open(f).convert('RGB')
        w = round(im.width * height / im.height)
        tiles.append(im.resize((w, height), Image.LANCZOS))
    width = sum(t.width for t in tiles) + GAP * (len(tiles) - 1)
    sheet = Image.new('RGB', (width, height), BG)
    x = 0
    for t in tiles:
        sheet.paste(t, (x, 0))
        x += t.width + GAP
    sheet.save(out, optimize=True)
    print(f'{os.path.basename(out)}: {width}x{height}, {len(tiles)} pages')


if __name__ == '__main__':
    main(sys.argv)
