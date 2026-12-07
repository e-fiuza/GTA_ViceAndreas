"""Preview sheets for tools/anim/autor.py: each clip posed through the very quaternions
written to the file (ifp + preview.pose, the game's convention), at 8 moments, side view
(forward to the right) and front view, with the water line or the ledge drawn in."""
import os

import numpy as np
from PIL import Image, ImageDraw

import autor as A
import preview as PV

CELL, SCALE = 170, 60.0
LEFT_KEYS = ('_l',)


def lines_of(S):
    out = []
    for j in A.ORDER[1:] + ['toe_l', 'toe_r']:
        p = S.parent[j]
        if p:
            out.append((p, j))
    out += [('fing_l', 'tip_l'), ('fing_r', 'tip_r')]
    return out


def world_points(clip, t, origin):
    S = A.skel()
    an = clip._anim
    pts = PV.pose(CL[0], an, t, np.zeros(3))
    P = {}
    for k in list(A.TAG) + ['toe_l', 'toe_r']:
        tag = A.TAG[k] if k in A.TAG else A.TOE_TAG[k[-1]]
        P[k] = pts[S.idx[tag]] + origin
    mine = A.positions(clip.at(t), origin)
    P['tip_l'], P['tip_r'] = mine['tip_l'], mine['tip_r']
    return P


CL = [None]


def draw(d, ox, oy, P, view, env, centre):
    ax = 1 if view == 'side' else 0

    def p(v):
        return ox + CELL / 2 + (v[ax] - centre[ax]) * SCALE, oy + CELL * 0.55 - (v[2] - centre[2]) * SCALE

    if env:
        kind = env[0]
        if kind == 'agua':
            z = env[1]
            y = p((0, 0, z))[1]
            d.rectangle((ox + 2, y, ox + CELL - 2, oy + CELL - 2), fill=(205, 225, 245))
            d.line((ox + 2, y, ox + CELL - 2, y), fill=(60, 130, 200), width=2)
        elif kind == 'chao':
            y = p((0, 0, env[1]))[1]
            d.line((ox + 2, y, ox + CELL - 2, y), fill=(120, 120, 120), width=2)
        elif kind == 'borda' and view == 'side':
            edge, top, low = env[1], env[2], env[3]
            x0, y0 = p((0, edge, top))
            x1, y1 = p((0, edge, low))
            d.polygon([(x0, y0), (ox + CELL - 2, y0), (ox + CELL - 2, y1), (x1, y1)], fill=(215, 210, 200))
            d.line((x0, y0, ox + CELL - 2, y0), fill=(120, 100, 80), width=2)
            d.line((x0, y0, x1, y1), fill=(120, 100, 80), width=2)
            if len(env) > 4:
                y2 = p((0, 0, env[4]))[1]
                d.line((ox + 2, y2, x1, y2), fill=(60, 130, 200) if env[5] == 'agua' else (120, 120, 120), width=2)
        elif kind == 'obst' and view == 'side':
            y_a, y_b, h = env[1], env[2], env[3]
            xa, ya = p((0, y_a, h))
            xb, yb = p((0, y_b, -A.FEET_OFFSET))
            d.rectangle((xa, ya, xb, yb), fill=(215, 210, 200), outline=(120, 100, 80))
            g = p((0, 0, -A.FEET_OFFSET))[1]
            d.line((ox + 2, g, ox + CELL - 2, g), fill=(120, 120, 120), width=2)
    for a, b in lines_of(A.skel()):
        col = (235, 80, 150) if b.endswith('_l') else (40, 40, 70)
        if b in ('neck', 'head'):
            col = (40, 40, 70)
        d.line((*p(P[a]), *p(P[b])), fill=col, width=3)
    hx, hy = p(P['head'] + (P['head'] - P['neck']) * 0.6)
    d.ellipse((hx - 7, hy - 7, hx + 7, hy + 7), outline=(40, 40, 70), width=2)


def sheets(clips, path=None, cols=8):
    import rw, img
    if CL[0] is None:
        CL[0] = rw.read_dff(img.Img(os.path.join(A.GAME, 'models', 'gta3.img')).read('player.dff'))
    for c in clips:
        c._anim = c.to_anim()
    w, h = 170 + CELL * cols * 2, 34 + CELL * len(clips)
    im = Image.new('RGB', (w, h), (238, 240, 244))
    d = ImageDraw.Draw(im)
    d.text((8, 8), 'esquerda: lateral (frente para a direita) | direita: de frente  -  rosa = lado esquerdo', fill=(0, 0, 0))
    for r, c in enumerate(clips):
        oy = 34 + r * CELL
        d.text((8, oy + CELL / 2 - 10), f'{c.name}\n{c.dur:.2f} s{" loop" if c.loop else ""}', fill=(0, 0, 0))
        root = c.root_curve() if hasattr(c, 'root_curve') else []
        env = getattr(c, 'env', None)
        centre = np.array(getattr(c, 'centre', (0, 0.0, 0.0)), float)
        for k in range(cols):
            t = c.dur * k / (cols - 1) if not c.loop else c.dur * k / cols
            origin = A.root_at(root, t) if root else np.zeros(3)
            P = world_points(c, t, origin)
            for v, ox in (('side', 170 + k * CELL), ('front', 170 + (cols + k) * CELL)):
                d.rectangle((ox, oy, ox + CELL, oy + CELL), outline=(205, 205, 215))
                draw(d, ox, oy, P, v, env, centre)
                if v == 'side':
                    d.text((ox + 4, oy + 3), f'{t:.2f}', fill=(90, 90, 90))
    path = path or os.path.join(A.PREV, 'anim_va.png')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    im.save(path)
    print('ok', path)
    return path
