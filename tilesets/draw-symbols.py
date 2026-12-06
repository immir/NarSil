#!/usr/bin/env python3
"""Draw the small, transparent UI and projectile glyphs for the 64px sets."""
from pathlib import Path
import sys
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent
NUMBERS = ('111101101101111', '010110010010111', '111001111100111',
           '111001111001111', '101101111001001', '111100111001111',
           '111100111101111', '111001010010010', '111101111101111',
           '111101111001111')


def make(style):
    folder = ROOT / style / 'sprites64'
    folder.mkdir(exist_ok=True)
    ink = '#f4dc97' if style == 'iron-and-ash' else '#d9f4e4'
    edge = '#211713' if style == 'iron-and-ash' else '#102838'

    def save(row, col, name, draw):
        im = Image.new('RGBA', (16, 16))
        draw(ImageDraw.Draw(im))
        im.resize((64, 64), Image.Resampling.NEAREST).save(folder / f'{row:02}-{col:02}-{name}.png')

    for n, bits in enumerate(NUMBERS):
        def digit(d, bits=bits):
            d.rounded_rectangle((3, 2, 12, 13), radius=2, fill=edge)
            for i, bit in enumerate(bits):
                if bit == '1':
                    x, y = 5 + i % 3 * 2, 3 + i // 3 * 2
                    d.rectangle((x, y, x + 1, y + 1), fill=ink)
        save(12, n, 'number', digit)

    def alert(d):
        d.ellipse((8, 0, 15, 7), fill=edge)
        d.rectangle((11, 1, 12, 4), fill='#ffd66b')
        d.point((11, 6), fill='#ffd66b')
    save(12, 11, 'alert', alert)

    def glow(d):
        d.polygon([(8, 1), (9, 6), (14, 8), (9, 9), (8, 14), (7, 9), (2, 8), (7, 6)], fill=(255, 233, 135, 150))
        d.rectangle((7, 7, 9, 9), fill=(255, 255, 221, 220))
    save(12, 14, 'glow', glow)

    def star(d, color):
        d.polygon([(8, 2), (9, 6), (13, 3), (10, 7), (14, 8), (10, 9), (13, 13), (9, 10), (8, 14), (7, 10), (3, 13), (6, 9), (2, 8), (6, 7), (3, 3), (7, 6)], fill=color)
        d.rectangle((7, 7, 9, 9), fill=ink)
    save(3, 31, 'projectile', lambda d: star(d, ink))
    for col, color in [(13, '#8cdff1'), (14, '#ff7040'), (15, '#9cd060'), (16, '#735d9d')]:
        save(11, col, 'magic', lambda d, color=color: star(d, color))

    def arrow(d, points):
        a, b = points
        d.line((a, b), fill=edge, width=3)
        d.line((a, b), fill=ink, width=1)
        d.rectangle((b[0]-1, b[1]-1, b[0]+1, b[1]+1), fill=ink)
    save(11, 18, 'arrow-static', lambda d: star(d, ink))
    for col, points in [(19, ((3, 8), (12, 8))), (20, ((8, 3), (8, 12))),
                        (21, ((3, 12), (12, 3))), (22, ((3, 3), (12, 12)))]:
        save(11, col, 'arrow', lambda d, points=points: arrow(d, points))
    def stone(d):
        d.polygon([(4, 3), (10, 2), (13, 6), (12, 12), (6, 13), (2, 9)], fill=edge)
        d.polygon([(5, 4), (10, 3), (12, 6), (11, 11), (6, 12), (3, 9)], fill='#8f8c7b')
        d.line([(5, 5), (8, 4), (10, 5)], fill=ink, width=1)
    for col in (23, 24, 25, 26, 30):
        save(11, col, 'stone', stone)


if __name__ == '__main__':
    for name in sys.argv[1:] or ('iron-and-ash', 'elven-manuscript'):
        make(name)
