"""Parts generated from each car's own body: front lips/splitter, rear
diffusers and side skirts. Geometry is built in car space following contours
measured on the car, so it follows that car's shape by construction.

Every generator returns (Geometry, frame, info) or (None, frame, reason).
"""
import re
import numpy as np
import geom
import rw

CELL = 0.01
CARBON = (28, 28, 30, 255)
PAINT = (60, 255, 0, 255)          # primary colour placeholder (painted in game)
MIN_CLEARANCE = 0.06               # lowest point of a part above the ground (m)


class Mesh:
    def __init__(self):
        self.v, self.t, self.m = [], [], []
        self.mats = []

    def mat(self, color):
        if color not in self.mats:
            self.mats.append(color)
        return self.mats.index(color)

    def quad(self, a, b, c, d, mi):
        """a-b-c-d counter-clockwise seen from outside."""
        k = len(self.v)
        self.v += [a, b, c, d]
        self.t += [(k, k + 1, k + 2, mi), (k, k + 2, k + 3, mi)]

    def tri(self, a, b, c, mi):
        k = len(self.v)
        self.v += [a, b, c]
        self.t.append((k, k + 1, k + 2, mi))

    def strip(self, rings, mi, closed_ends=True):
        """rings: list of cross-section polygons (each P x 3) along a path."""
        R = np.asarray(rings, np.float64)
        n, P = R.shape[0], R.shape[1]
        for i in range(n - 1):
            for j in range(P):
                j2 = (j + 1) % P
                self.quad(R[i, j], R[i + 1, j], R[i + 1, j2], R[i, j2], mi)
        if closed_ends:
            for ring, flip in ((R[0], True), (R[-1], False)):
                c = ring.mean(0)
                for j in range(P):
                    a, b = ring[j], ring[(j + 1) % P]
                    self.tri(c, b, a, mi) if flip else self.tri(c, a, b, mi)

    def geometry(self):
        g = rw.Geometry()
        v = np.asarray(self.v, np.float32)
        t = np.asarray(self.t, np.int32)
        # flat shading: every triangle has its own vertices already (quads share 4)
        n = normals(v, t)
        # double sided: back faces get their own vertices with flipped normals
        g.verts = np.concatenate([v, v])
        g.normals = np.concatenate([n, -n])
        g.tris = np.concatenate([t, np.stack([t[:, 0] + len(v), t[:, 2] + len(v), t[:, 1] + len(v), t[:, 3]], 1)])
        g.uvs = np.zeros((len(g.verts), 2), np.float32)
        g.materials = [rw.Material(tuple(c)[:3] + (255,)) for c in self.mats]
        return g


def normals(v, t):
    v = v.astype(np.float64)
    fn = np.cross(v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]])
    n = np.zeros_like(v)
    for k in range(3):
        np.add.at(n, t[:, k], fn)
    n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
    return n.astype(np.float32)


def smooth(a, k=5):
    if len(a) < k:
        return a
    pad = np.pad(a, (k // 2, k // 2), mode='edge')
    return np.convolve(pad, np.ones(k) / k, mode='valid')


def ground_z(car):
    zs = []
    for w in ('wheel_lf_dummy', 'wheel_rf_dummy', 'wheel_lb_dummy', 'wheel_rb_dummy'):
        p = car.frame_pos(w)
        if p is not None:
            zs.append(p[2])
    if not zs:
        return car.lo[2]
    # at rest the wheel hangs about half-way down its suspension travel
    return min(zs) + 0.5 * getattr(car, 'susp_lower', -0.15) - car.wscale / 2


def comp_tris(car, name):
    ci = car.comp_index(name)
    if ci < 0:
        return None
    return car.tris[car.comp == ci]


def bumper_profile(car, name, front=True):
    """Bottom edge of a bumper seen from the front/back: for each x column the
    lowest z of the bumper and the outermost y at that height."""
    t = comp_tris(car, name)
    if t is None or len(t) < 20:
        return None
    s = 1.0 if front else -1.0
    # front view raster: u = x, v = z, depth = s*y (keep outermost)
    uvd = np.stack([t[:, :, 0], t[:, :, 2], s * t[:, :, 1]], -1)
    lo = uvd.reshape(-1, 3).min(0) - 0.02
    hi = uvd.reshape(-1, 3).max(0) + 0.02
    W = int((hi[0] - lo[0]) / CELL) + 1
    H = int((hi[1] - lo[1]) / CELL) + 1
    d, tid = geom.raster(uvd, lo[0], lo[1], CELL, W, H, 'max')
    xs, zb, yb = [], [], []
    for j in range(W):
        rows = np.nonzero(np.isfinite(d[:, j]))[0]
        if len(rows) < 3:
            continue
        i0 = rows.min()
        # outermost depth within the bottom 3 cm of this column
        band = rows[rows <= i0 + 3]
        yb.append(s * d[band, j].max())
        zb.append(lo[1] + (i0 + 0.5) * CELL)
        xs.append(lo[0] + (j + 0.5) * CELL)
    if len(xs) < 20:
        return None
    xs, zb, yb = np.array(xs), np.array(zb), np.array(yb)
    # keep the main span: columns whose bottom is within 12 cm of the centre bottom
    zc = np.median(zb[np.abs(xs) < 0.3]) if (np.abs(xs) < 0.3).any() else np.median(zb)
    keep = np.abs(zb - zc) < 0.12
    xs, zb, yb = xs[keep], zb[keep], yb[keep]
    # trim the wrap-around ends (where the bumper turns back along the sides)
    ymax = np.percentile(s * yb, 90)
    keep = s * yb > ymax - 0.25
    xs, zb, yb = xs[keep], zb[keep], yb[keep]
    if len(xs) < 20 or xs.max() - xs.min() < 0.9:
        return None
    # smooth, symmetric curves: robust even polynomial fits (plates/hooks are outliers)
    def robust(vals, upper):
        keep = np.ones(len(xs), bool)
        for _ in range(4):
            c = np.polyfit(xs[keep] ** 2, vals[keep], 2)
            fit = np.polyval(c, xs ** 2)
            r = vals - fit
            # outliers that stick below/out of the general line are ignored
            keep = (r < 0.015) if upper else (r > -0.015)
            keep |= np.abs(r) < 0.01
        return np.polyval(c, xs ** 2)
    z_fit = robust(zb, upper=False)      # follow the upper envelope: plates/hooks hanging lower are ignored
    y_fit = robust(s * yb, upper=True) * s
    gap = zb - z_fit                     # >0: real bumper bottom is above our line (a slit would show)
    return dict(x=xs, z=z_fit, y=y_fit, s=s, gap=gap, zraw=zb)


def _contour_part(car, prof, kind, frame):
    """Build lip / splitter / diffuser plates along a bumper bottom profile."""
    s = prof['s']
    x, z, y = prof['x'], prof['z'], prof['y']
    gz = ground_z(car)
    m = Mesh()
    carbon = m.mat(CARBON)
    step = 3
    idx = list(range(0, len(x), step))
    if idx[-1] != len(x) - 1:
        idx.append(len(x) - 1)
    x, z, y = x[idx], z[idx], y[idx]
    # taper: last 8 cm at each end pull back towards the body
    span = x.max() - x.min()
    edge = np.minimum(x - x.min(), x.max() - x) / 0.08
    taper = np.clip(edge, 0.25, 1.0)
    room = (z - gz - MIN_CLEARANCE).min()          # space left under the bumper line
    if np.mean(prof['gap'][np.isin(prof['x'], x)] > 0.03) > 0.15:
        return None, frame, 'contorno do parachoque irregular'
    if kind in ('lip', 'lip_sport'):
        big = kind == 'lip_sport'
        ext = (0.07 if big else 0.045) * taper
        drop_max = 0.045 if big else 0.03
        drop = min(drop_max, room - 0.008)
        if drop < 0.012:
            return None, frame, f'sem altura livre ({room * 100:.0f}cm)'
        rings = []
        for i in range(len(x)):
            pts = [(-0.03, 0.006), (ext[i], -drop * taper[i] + 0.004), (ext[i], -drop * taper[i] - 0.008), (-0.03, -0.008)]
            rings.append([(x[i], y[i] + s * dy, z[i] + dz) for dy, dz in pts])
        m.strip(rings, carbon)
        low = (z - drop - 0.008).min()
        if big:   # end plates: small vertical fins closing the lip ends
            for i in (0, len(x) - 1):
                h = drop + 0.03
                ring0 = [(x[i], y[i] + s * a, z[i] + b) for a, b in ((-0.02, 0.02), (ext[i] + 0.01, 0.0), (ext[i] + 0.01, -h), (-0.02, -h * 0.6))]
                dx = 0.006 if i == 0 else -0.006
                ring1 = [(p[0] + dx, p[1], p[2]) for p in ring0]
                m.strip([ring0, ring1], carbon)
                low = min(low, (z[i] - h))
    elif kind == 'splitter':
        ext = 0.075 * taper
        if room < 0.02:
            return None, frame, f'sem altura livre ({room * 100:.0f}cm)'
        rings = []
        for i in range(len(x)):
            pts = [(-0.10, 0.0), (ext[i], 0.0), (ext[i], -0.012), (-0.10, -0.012)]
            rings.append([(x[i], y[i] + s * dy, z[i] - 0.004 + dz) for dy, dz in pts])
        m.strip(rings, carbon)
        low = (z - 0.016).min()
    elif kind in ('diffuser', 'diffuser_sport'):
        ext = 0.05 * taper
        if room < 0.03:
            return None, frame, f'sem altura livre ({room * 100:.0f}cm)'
        rings = []
        for i in range(len(x)):
            pts = [(-0.16, 0.0), (ext[i], 0.012), (ext[i], 0.0), (-0.16, -0.012)]
            rings.append([(x[i], y[i] + s * dy, z[i] - 0.003 + dz) for dy, dz in pts])
        m.strip(rings, carbon)
        low = (z - 0.015).min()
        nf = 4 if kind == 'diffuser' else 6
        fh = min(0.04 if kind == 'diffuser' else 0.06, room - 0.01)
        half = (x.max() - x.min()) / 2 - 0.15
        for k in range(nf):
            fx = -half + 2 * half * k / (nf - 1)
            if _near_exhaust(car, fx):
                continue
            i = int(np.argmin(np.abs(x - fx)))
            yy, zz = y[i], z[i] - 0.01
            prof2 = ((-0.15, 0.0), (ext[i], 0.0), (ext[i], -fh), (-0.05, -fh))
            ring0 = [(fx - 0.004, yy + s * a, zz + b) for a, b in prof2]
            ring1 = [(fx + 0.004, yy + s * a, zz + b) for a, b in prof2]
            m.strip([ring0, ring1], carbon)
            low = min(low, zz - fh)
    if low < gz + MIN_CLEARANCE:
        return None, frame, f'muito baixo ({(low - gz) * 100:.0f}cm do chao)'
    return m.geometry(), frame, dict(low=low - gz)


def _surface_y(tris, x, z, s):
    """Outermost y of the given triangles at (x, z) (front view)."""
    if tris is None:
        return None
    uvd = np.stack([tris[:, :, 0], tris[:, :, 2], s * tris[:, :, 1]], -1)
    d, _ = geom.raster(uvd, x - 0.01, z - 0.01, CELL, 2, 2, 'max')
    v = d[np.isfinite(d)]
    return s * v.max() if len(v) else None


def _near_exhaust(car, fx):
    p = car.frame_pos('exhaust')
    if p is None:
        return False
    return abs(abs(fx) - abs(p[0])) < 0.10 or abs(fx - p[0]) < 0.10


def front_parts(car):
    prof = bumper_profile(car, 'bump_front_hi_ok', True)
    if prof is None:
        return {k: (None, 'bump_front_dummy', 'sem parachoque dianteiro separado') for k in ('lip', 'splitter', 'lip_sport')}
    return {k: _contour_part(car, prof, k, 'bump_front_dummy') for k in ('lip', 'splitter', 'lip_sport')}


def rear_parts(car):
    prof = bumper_profile(car, 'bump_rear_hi_ok', False)
    if prof is None:
        return {k: (None, 'bump_rear_dummy', 'sem parachoque traseiro separado') for k in ('diffuser', 'diffuser_sport')}
    return {k: _contour_part(car, prof, k, 'bump_rear_dummy') for k in ('diffuser', 'diffuser_sport')}


def side_skirts(car, style):
    """Skirts along the sill between the wheel arches, both sides."""
    wf = car.frame_pos('wheel_rf_dummy')
    wb = car.frame_pos('wheel_rb_dummy')
    if wf is None or wb is None:
        return None, 'chassis_dummy', 'sem rodas'
    r = car.wscale / 2
    y0, y1 = wb[1] + r + 0.10, wf[1] - r - 0.10
    if y1 - y0 < 0.6:
        return None, 'chassis_dummy', 'entre-eixos curto'
    gz = ground_z(car)
    body = car.tris
    # right-side view: u = y, v = z, depth = x (outermost)
    uvd = np.stack([body[:, :, 1], body[:, :, 2], body[:, :, 0]], -1)
    zlo = gz
    zhi = gz + 0.8
    W = int((y1 - y0) / CELL) + 1
    H = int((zhi - zlo) / CELL) + 1
    d, _ = geom.raster(uvd, y0, zlo, CELL, W, H, 'max')
    ys, zb, xo = [], [], []
    for j in range(0, W, 3):
        col = d[:, j]
        fin = np.isfinite(col)
        if not fin.any():
            continue
        # only the body skin counts: cells close to the widest point of the side
        # (axles, frames and exhausts underneath are further inside)
        skin = fin & (np.where(fin, col, -9) > col[fin].max() - 0.10)
        rows = np.nonzero(skin)[0]
        i0 = rows.min()
        band = rows[rows <= i0 + 4]
        ys.append(y0 + (j + 0.5) * CELL)
        zb.append(zlo + (i0 + 0.5) * CELL)
        xo.append(col[band].max())
    if len(ys) < 10:
        return None, 'chassis_dummy', 'soleira nao encontrada'
    ys, zb, xo = np.array(ys), np.array(zb), np.array(xo)

    def robust(vals, keep_high):
        keep = np.ones(len(ys), bool)
        for _ in range(4):
            c = np.polyfit(ys[keep], vals[keep], 2)
            r = vals - np.polyval(c, ys)
            keep = (r > -0.015) if keep_high else (r < 0.015)
            keep |= np.abs(r) < 0.01
        return np.polyval(c, ys), np.mean(~keep)
    zb, out_z = robust(zb, True)      # follow the sill line, ignore things hanging below
    xo, out_x = robust(xo, False)     # ignore mirrors/flares sticking out
    if out_z > 0.35:
        return None, 'chassis_dummy', 'soleira irregular'
    if np.ptp(zb) > 0.10:
        return None, 'chassis_dummy', f'soleira irregular ({np.ptp(zb) * 100:.0f}cm)'
    room = (zb - gz - MIN_CLEARANCE).min()
    depth = min(0.045 if style == 'lisa' else 0.06, room)
    if depth < 0.02:
        return None, 'chassis_dummy', f'sem altura livre ({room * 100:.0f}cm)'
    out = 0.012 if style == 'lisa' else 0.028
    m = Mesh()
    paint = m.mat(PAINT)
    for side in (1, -1):
        rings = []
        for i in range(len(ys)):
            xx = side * xo[i]
            zz = zb[i]
            if style == 'lisa':
                sec = [(-0.03, 0.03), (out, 0.0), (out, -depth), (-0.03, -depth)]
            else:   # com degrau: a ledge sticking out at the bottom
                sec = [(-0.03, 0.03), (0.010, 0.0), (0.010, -depth * 0.5), (out, -depth * 0.6), (out, -depth), (-0.03, -depth)]
            ring = [(xx + side * dx, ys[i], zz + dz) for dx, dz in sec]
            if side < 0:
                ring = ring[::-1]
            rings.append(ring)
        m.strip(rings, paint)
    low = (zb - depth).min()
    if low < gz + MIN_CLEARANCE:
        return None, 'chassis_dummy', f'muito baixo ({(low - gz) * 100:.0f}cm do chao)'
    return m.geometry(), 'chassis_dummy', dict(low=low - gz)


GLASS_SKIP = re.compile(r'(_dam$|_vlo$|_lo$|^wheel|^extra|^meat)', re.I)


def is_glass(m):
    """Window glass: translucent material that is not a light lens."""
    a = m.color[3]
    if not (20 <= a <= 254):
        return False
    tex = (m.texture or '').lower()
    if 'light' in tex or 'lamp' in tex or 'lens' in tex:
        return False
    if any(k in tex for k in ('glass', 'wind', 'vidro', 'white', 'shadow')):
        return True
    if a <= 200:
        return True
    return not tex and a <= 245 and sum(m.color[:3]) / 3 < 170


def window_glass(car):
    """[(frame_name, verts(N,3) local to that frame, tris(M,3), normals)] of the car's glass.
    Pieces below the window line (lamp covers drawn with glass-like materials) are dropped."""
    cl = car.clump
    raw = []
    for fi, gi in cl.atomics:
        name = cl.frames[fi].name
        if GLASS_SKIP.search(name):
            continue
        g = cl.geometries[gi]
        mk = [k for k, m in enumerate(g.materials) if is_glass(m)]
        if not mk:
            continue
        sel = np.isin(g.tris[:, 3], mk)
        if sel.any():
            raw.append((fi, name, g, g.tris[sel, :3]))
    ws = [geom.transform(g.verts.astype(np.float64), cl.world(fi))[t].mean(1)[:, 2]
          for fi, name, g, t in raw if name.lower().startswith('windscreen')]
    zcut = (np.concatenate(ws).min() - 0.15) if ws else -1e9
    out = []
    for fi, name, g, t in raw:
        zc = geom.transform(g.verts.astype(np.float64), cl.world(fi))[t].mean(1)[:, 2]
        t = t[zc >= zcut]
        if not len(t):
            continue
        used, inv = np.unique(t, return_inverse=True)
        n = g.normals[used] if g.normals is not None else normals(g.verts, g.tris[:, :3])[used]
        out.append((name, g.verts[used].astype(np.float32), inv.reshape(-1, 3).astype(np.int32), n.astype(np.float32)))
    return out


def tint_geometry(verts, tris, norms, alpha):
    g = rw.Geometry()
    g.flags = rw.GEO_POSITIONS | rw.GEO_NORMALS | rw.GEO_LIGHT | rw.GEO_MODULATE
    g.verts = verts.copy()
    g.normals = norms.copy()
    g.uvs = np.zeros((len(verts), 2), np.float32)
    g.tris = np.concatenate([tris, np.zeros((len(tris), 1), np.int32)], 1)
    g.materials = [rw.Material((0, 0, 0, alpha))]
    return g
