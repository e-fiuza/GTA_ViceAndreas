"""Radar icon of the tuning shops (original drawing, VC radar style: bold shapes, dark outline).

Writes modloader/ViceAndreas/icone.vatxd (texture "va_oficina", 64x64 RGBA) and a preview
sheet kit_previas/icone_oficina.png with the icon at the sizes it shows in game.
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.join(os.path.dirname(__file__), 'kit'))
import rw  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.normpath(os.path.join(HERE, '..', '..'))
OUT = os.path.join(GAME, 'modloader', 'ViceAndreas', 'icone.vatxd')
PREVIEW = os.path.join(HERE, '..', 'kit_previas', 'icone_oficina.png')

S = 512                      # drawn big, then reduced (smooth edges)
PINK = (255, 46, 150, 255)
PINK_DARK = (170, 10, 95, 255)
CYAN = (40, 230, 255, 255)
WHITE = (255, 255, 255, 255)
INK = (20, 8, 30, 255)


def circle(d, cx, cy, r, fill):
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=fill)


def draw():
    im = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    c = S / 2
    # badge: dark outline, pink disc with a darker lower half for depth
    circle(d, c, c, 250, INK)
    circle(d, c, c, 226, PINK_DARK)
    d.pieslice((c - 226, c - 226, c + 226, c + 226), 180, 360, fill=PINK)
    circle(d, c, c, 226 - 26, PINK)
    # wheel: white tyre ring, cyan rim, five spokes, hub
    cx, cy = c - 18, c + 6
    circle(d, cx, cy, 150, INK)
    circle(d, cx, cy, 136, WHITE)
    circle(d, cx, cy, 104, INK)
    circle(d, cx, cy, 92, CYAN)
    circle(d, cx, cy, 66, INK)
    for k in range(5):
        a = math.radians(-90 + k * 72)
        x2, y2 = cx + math.cos(a) * 96, cy + math.sin(a) * 96
        d.line((cx, cy, x2, y2), fill=INK, width=46)
        d.line((cx, cy, x2, y2), fill=CYAN, width=26)
    circle(d, cx, cy, 34, INK)
    circle(d, cx, cy, 22, WHITE)
    # wrench crossing the lower right: dark outline first, then white
    a = math.radians(-45)
    ux, uy = math.cos(a), math.sin(a)
    p0 = (c + 70, c + 132)                     # handle end kept well inside the badge
    p1 = (p0[0] + ux * 130, p0[1] + uy * 130)
    for col, w, head in ((INK, 64, 74), (WHITE, 36, 54)):
        d.line((p0, p1), fill=col, width=w)
        hx, hy = p1
        circle(d, hx, hy, head, col)
        circle(d, p0[0], p0[1], w / 2, col)
    # open jaw of the wrench
    hx, hy = p1
    jaw = [(hx + ux * 20 - uy * 26, hy + uy * 20 + ux * 26), (hx + ux * 80 - uy * 26, hy + uy * 80 + ux * 26),
           (hx + ux * 80 + uy * 26, hy + uy * 80 - ux * 26), (hx + ux * 20 + uy * 26, hy + uy * 20 - ux * 26)]
    d.polygon(jaw, fill=(0, 0, 0, 0))
    m = Image.new('L', (S, S), 0)
    ImageDraw.Draw(m).polygon(jaw, fill=255)
    im.putalpha(Image.fromarray(np.minimum(np.array(im.getchannel('A')), 255 - np.array(m))))
    return im


def main():
    big = draw()
    icon = big.resize((64, 64), Image.LANCZOS)
    rgba = np.array(icon)
    open(OUT, 'wb').write(rw.write_txd({'va_oficina': (rgba, True)}))
    # preview: 64, 32, 20 px on a map-like background
    sheet = Image.new('RGBA', (64 + 32 + 20 + 40, 72), (60, 120, 70, 255))
    x = 10
    for sz in (64, 32, 20):
        sheet.alpha_composite(big.resize((sz, sz), Image.LANCZOS), (x, (72 - sz) // 2))
        x += sz + 10
    sheet.resize((sheet.width * 3, sheet.height * 3), Image.NEAREST).save(PREVIEW)
    print('ok', OUT, os.path.getsize(OUT), 'bytes')


if __name__ == '__main__':
    main()
