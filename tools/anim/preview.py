"""Preview sheets read back from the written file: our animations posed on Tommy's real
skeleton (player.dff), exactly as the game will play them.

Writes kit_previas/arquivo_nado.png and kit_previas/arquivo_escalada.png: one row per
animation, 6 moments, side view (forward to the right) and front view, with the
root motion from va_anims_root.txt applied. Also renders VC's own walk_player as a
reference row so the posing code itself can be judged.
"""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', 'kit')]
import ifp  # noqa: E402
import img  # noqa: E402
import rw  # noqa: E402

GAME = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
SRC = os.path.join(GAME, 'modloader', 'ViceAndreas', 'va_anims.vaifp')
ROOT = os.path.join(GAME, 'modloader', 'ViceAndreas', 'va_anims_root.txt')
OUTDIR = os.path.join(HERE, '..', '..', 'kit_previas')
CELL, SCALE = 150, 52.0                       # pixels per cell, pixels per metre
LEFT = {31, 32, 33, 34, 35, 41, 42, 43, 2000}


def qmat(q):
    x, y, z, w = q / np.linalg.norm(q)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def read_roots(path):
    roots, cur = {}, None
    for line in open(path):
        p = line.split()
        if not p or p[0].startswith('#') or p[0] == 'param':
            continue
        if p[0] == 'anim':
            cur = roots.setdefault(p[1], [])
        else:
            cur.append((float(p[0]), np.array([float(v) for v in p[1:4]])))
    return roots


def root_at(curve, t):
    if not curve:
        return np.zeros(3)
    if t <= curve[0][0]:
        return curve[0][1]
    for (t0, p0), (t1, p1) in zip(curve, curve[1:]):
        if t <= t1:
            return p0 + (p1 - p0) * ((t - t0) / (t1 - t0) if t1 > t0 else 0)
    return curve[-1][1]


def pose(clump, anim, t, root_motion):
    """world positions {frame index: xyz} of the skeleton at time t."""
    world = {}
    for i, f in enumerate(clump.frames):
        m = np.eye(4)
        m[:3, :3] = f.rot
        m[3, :3] = f.pos
        s = anim.seq(f.tag) if f.tag >= 0 else None
        if s and s.keys:
            q, tr = ifp.sample(s, t)
            m[:3, :3] = qmat(q)
            if tr is not None:
                m[3, :3] = tr
        if f.tag == 0:
            m[3, :3] = root_motion
        world[i] = m @ world[f.parent] if f.parent >= 0 else m
    return {i: w[3, :3] for i, w in world.items()}


def draw_cell(d, ox, oy, clump, pts, view, ground):
    # view: 'side' -> (y, z), 'front' -> (x, z)
    ax = 1 if view == 'side' else 0

    def p(v):
        return ox + CELL / 2 + v[ax] * SCALE, oy + CELL * 0.62 - v[2] * SCALE

    if ground is not None:
        gy = oy + CELL * 0.62 - ground * SCALE
        d.line((ox + 4, gy, ox + CELL - 4, gy), fill=(70, 140, 200), width=2)
    for i, f in enumerate(clump.frames):
        if f.parent < 1 or f.tag < 0 and f.tag != -1:
            continue
        if f.parent not in pts or clump.frames[f.parent].tag < 0:
            continue
        col = (255, 90, 160) if f.tag in LEFT else (40, 40, 60)
        d.line((*p(pts[f.parent]), *p(pts[i])), fill=col, width=3)
    head = next(i for i, f in enumerate(clump.frames) if f.tag == 5)
    hx, hy = p(pts[head])
    d.ellipse((hx - 6, hy - 6, hx + 6, hy + 6), outline=(40, 40, 60), width=2)


def sheet(clump, anims, roots, title, path, ground=None):
    cols = 6
    w, h = CELL * cols * 2 + 160, CELL * len(anims) + 30
    im = Image.new('RGB', (w, h), (235, 238, 242))
    d = ImageDraw.Draw(im)
    d.text((8, 8), title + '  (esquerda: vista lateral, frente para a direita | direita: vista de frente; rosa = lado esquerdo)', fill=(0, 0, 0))
    for r, a in enumerate(anims):
        oy = 30 + r * CELL
        dur = a.duration()
        d.text((8, oy + CELL / 2 - 6), f'{a.name}\n{dur:.2f} s', fill=(0, 0, 0))
        for c in range(cols):
            t = dur * c / (cols - 1) if dur else 0
            curve = roots.get(a.name, [])
            rm = root_at(curve, t)
            if curve and abs(curve[-1][1][1]) > 0.5 and dur:    # travelling loop: show it in place
                rm = rm - np.array([0, curve[-1][1][1] * t / dur, 0])
            pts = pose(clump, a, t, rm)
            g = ground(a.name) if ground else None
            draw_cell(d, 150 + c * CELL, oy, clump, pts, 'side', g)
            draw_cell(d, 150 + (cols + c) * CELL, oy, clump, pts, 'front', g)
            d.rectangle((150 + c * CELL, oy, 150 + (c + 1) * CELL, oy + CELL), outline=(200, 200, 210))
            d.rectangle((150 + (cols + c) * CELL, oy, 150 + (cols + c + 1) * CELL, oy + CELL), outline=(200, 200, 210))
    im.save(path)
    print('ok', path)


def main():
    clump = rw.read_dff(img.Img(os.path.join(GAME, 'models', 'gta3.img')).read('player.dff'))
    _, ours = ifp.read_anpk(open(SRC, 'rb').read())
    _, vcped = ifp.read_anpk(open(os.path.join(GAME, 'anim', 'ped.ifp'), 'rb').read())
    roots = read_roots(ROOT)
    ref = next(a for a in vcped if a.name.lower() == 'walk_player')
    for s in ref.seqs:                                  # VC reference: root motion lives in the anim
        if s.bone == 0:
            roots[ref.name] = [(t, tr) for t, q, tr in s.keys if tr is not None]
    surface = ('va_boiar', 'va_peito', 'va_crawl', 'va_mergulho', 'va_submerso', 'va_deslize')
    swim = [a for a in ours if a.name in surface]
    climb = [a for a in ours if a.name not in surface]
    os.makedirs(OUTDIR, exist_ok=True)
    sheet(clump, [ref] + swim, roots, 'Natacao (1a linha: walk_player original do VC, referencia)',
          os.path.join(OUTDIR, 'arquivo_nado.png'), ground=lambda n: 0.0 if n in surface else -1.0)
    sheet(clump, climb, roots, 'Escalada', os.path.join(OUTDIR, 'arquivo_escalada.png'), ground=lambda n: -1.0)


if __name__ == '__main__':
    main()
