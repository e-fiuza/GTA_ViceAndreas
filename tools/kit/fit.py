"""Fit body-kit parts (spoilers, scoops) onto VC car bodies.

Conventions: car space x right, y forward, z up; matrices are 4x4 row-vector
(v_world = [v,1] @ M). Every placement is validated:
  * feet (lowest vertices of the part) must rest on the target panel:
    -SINK_MAX <= foot_z - surface_z <= FLOAT_MAX
  * every other sample of the part must be on/above the topmost body surface
    (nothing of the body above it, nothing of it inside the body).
"""
import numpy as np
import geom
import rw

CELL = 0.01
FLOAT_MAX = 0.008     # a foot may hover at most 8 mm
SINK_MAX = 0.020      # or be sunk at most 20 mm (invisible from outside)
PEN_TOL = 0.006       # non-foot samples may dip at most 6 mm into the top surface


class TopMap:
    def __init__(self, car):
        self.lo = car.lo[:2] - 0.05
        hi = car.hi[:2] + 0.05
        self.W = int((hi[0] - self.lo[0]) / CELL) + 1
        self.H = int((hi[1] - self.lo[1]) / CELL) + 1
        self.h, tid = geom.raster(car.tris, self.lo[0], self.lo[1], CELL, self.W, self.H, 'max')
        self.comp = np.where(tid >= 0, car.comp[np.maximum(tid, 0)], -1)

    def ij(self, x, y):
        i = np.clip(((np.asarray(y) - self.lo[1]) / CELL).astype(int), 0, self.H - 1)
        j = np.clip(((np.asarray(x) - self.lo[0]) / CELL).astype(int), 0, self.W - 1)
        return i, j

    def height(self, x, y):
        i, j = self.ij(x, y)
        return self.h[i, j]

    def component(self, x, y):
        i, j = self.ij(x, y)
        return self.comp[i, j]

    def xy(self, i, j):
        return self.lo[0] + (j + 0.5) * CELL, self.lo[1] + (i + 0.5) * CELL


class Part:
    def __init__(self, name, geo, drape=False):
        self.name = name
        self.geo = geo
        self.drape = drape      # moulded onto the panel under it (low parts), see place_draped
        v = geo.verts.astype(np.float64)
        self.verts = v
        self.lo = v.min(0)
        self.hi = v.max(0)
        t = v[geo.tris[:, :3]]
        self.samples = np.concatenate([v, t.mean(1), (t[:, 0] + t[:, 1]) / 2, (t[:, 1] + t[:, 2]) / 2, (t[:, 2] + t[:, 0]) / 2])
        self.width = self.hi[0] - self.lo[0]


def load_part(clump, name=None):
    fi, gi = clump.atomics[0] if name is None else clump.atomic_named(name)
    return Part(clump.frames[fi].name, clump.geometries[gi])


def matrix(scale, pitch, t):
    S = np.diag(scale)
    R = geom.rot_x(pitch)
    M = np.eye(4)
    M[:3, :3] = S @ R
    M[3, :3] = t
    return M


def place_on_surface(top, part, xc, yc, scale, region_ids, max_pitch=np.radians(20)):
    """Try to seat the part at (xc, yc) with the given scale. Returns dict."""
    v = part.verts * scale
    zmin = v[:, 2].min()
    feet = v[:, 2] <= zmin + 0.012
    fx = v[feet, 0] + xc
    fy = v[feet, 1] + yc
    hs = top.height(fx, fy)
    comps = top.component(fx, fy)
    if not np.isfinite(hs).all():
        return dict(ok=False, why='pe fora da carroceria')
    if region_ids is not None and not np.isin(comps, list(region_ids)).all():
        return dict(ok=False, why='pe fora do painel')
    # pitch from the surface under the feet (least squares z = a + b*y)
    if np.ptp(fy) > 0.03:
        b = np.polyfit(fy, hs, 1)[0]
    else:
        b = 0.0
    pitch = float(np.clip(np.arctan(b), -max_pitch, max_pitch))
    M = matrix(scale, pitch, (xc, yc, 0.0))
    w = v / scale  # undo, matrix() applies scale
    pw = geom.transform(part.verts, M)
    feet_w = pw[feet]
    hs_w = top.height(feet_w[:, 0], feet_w[:, 1])
    dz = np.median(hs_w - feet_w[:, 2])
    M[3, 2] += dz
    feet_w[:, 2] += dz
    res = feet_w[:, 2] - top.height(feet_w[:, 0], feet_w[:, 1])
    if res.max() > FLOAT_MAX or res.min() < -SINK_MAX:
        # second chance: lift so the deepest foot is at -SINK_MAX/2, check float
        return dict(ok=False, why=f'pes nao assentam (folga {res.max()*1000:.0f}mm, afundado {-res.min()*1000:.0f}mm)', gap=float(res.max()), sink=float(-res.min()))
    s = geom.transform(part.samples, M)
    hs_s = top.height(s[:, 0], s[:, 1])
    sv = part.samples[:, 2] * scale[2] > zmin + 0.012
    pen = (hs_s - s[:, 2])[sv]
    pen = pen[np.isfinite(pen)]
    worst = float(pen.max()) if len(pen) else -1.0
    if worst > PEN_TOL:
        return dict(ok=False, why=f'atravessa a lataria ({worst*1000:.0f}mm)', pen=worst)
    return dict(ok=True, M=M, gap=float(res.max()), sink=float(-res.min()), pen=worst, pitch=pitch)


DRAPE_LIFT = 0.003   # a draped part floats this much above the paint (no z-fighting)


def surface_height(top, x, y, region_ids):
    """Height of the top surface at (x, y): bilinear between cell centres when the four
    cells are on the panel, else the cell itself. Also returns whether it is on the panel."""
    x = np.asarray(x, np.float64)
    y = np.asarray(y, np.float64)
    fx = (x - top.lo[0]) / CELL - 0.5
    fy = (y - top.lo[1]) / CELL - 0.5
    j0 = np.floor(fx).astype(int)
    i0 = np.floor(fy).astype(int)
    tx, ty = fx - j0, fy - i0
    ii = np.clip(np.stack([i0, i0, i0 + 1, i0 + 1]), 0, top.H - 1)
    jj = np.clip(np.stack([j0, j0 + 1, j0, j0 + 1]), 0, top.W - 1)
    hs = top.h[ii, jj]
    ok4 = np.isfinite(hs).all(0)
    if region_ids is not None:
        ok4 &= np.isin(top.comp[ii, jj], list(region_ids)).all(0)
    w = np.stack([(1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty])
    bil = (np.where(np.isfinite(hs), hs, 0) * w).sum(0)
    i, j = top.ij(x, y)
    near = top.h[i, j]
    on = np.isfinite(near)
    if region_ids is not None:
        on &= np.isin(top.comp[i, j], list(region_ids))
    return np.where(ok4, bil, near), on


def place_draped(top, part, xc, yc, scale, region_ids):
    """Mould the part onto the surface: every vertex keeps its height above the part's base
    but follows the panel under it. All of it must be over the target panel."""
    v = part.verts * scale
    x = v[:, 0] + xc
    y = v[:, 1] + yc
    h, on = surface_height(top, x, y, region_ids)
    if not on.all():
        return dict(ok=False, why='pe fora do painel')
    if np.ptp(h) > 0.35:
        return dict(ok=False, why='painel irregular')
    M = matrix(scale, 0.0, (xc, yc, 0.0))
    w = np.stack([x, y, h + DRAPE_LIFT + (v[:, 2] - v[:, 2].min())], 1)
    return dict(ok=True, M=M, gap=0.0, sink=0.0, pen=-1.0, pitch=0.0, verts=w)


def place(top, part, xc, yc, scale, region_ids):
    return (place_draped if part.drape else place_on_surface)(top, part, xc, yc, scale, region_ids)


def placed_verts(part, r):
    """Car-space vertices of a placed part."""
    return r['verts'] if 'verts' in r else geom.transform(part.verts, r['M'])


def region_mask(top, ids):
    return np.isin(top.comp, list(ids))


def row_extent(mask, i):
    js = np.nonzero(mask[i])[0]
    if len(js) < 2:
        return None
    return js.min(), js.max()


def fit_spoiler(car, top, part):
    boot = car.comp_index('boot_hi_ok')
    ch = car.comp_index('chassis_hi')
    rear_wheel = car.frame_pos('wheel_rb_dummy')
    ys = top.lo[1] + (np.arange(top.H) + 0.5) * CELL
    behind = ys[:, None] < (rear_wheel[1] if rear_wheel is not None else 0)
    ids = {boot, ch} - {-1}
    mask = region_mask(top, ids) & behind
    rows = np.nonzero(mask.any(1))[0]
    if len(rows) == 0:
        return dict(ok=False, why='sem traseira'), 'chassis_dummy'
    back = part.verts[:, 1].min()    # most rearward point of the part
    y_edge = top.xy(rows.min(), 0)[1]
    valid, why = [], {}
    for k in range(0, 19):
        y_row = y_edge + k * CELL
        i = top.ij(0.0, y_row)[0]
        # deck width: cells of the row close to the centreline height
        hc = top.h[i, top.ij(0.0, y_row)[1]]
        if not np.isfinite(hc):
            continue
        row = mask[i] & (np.abs(top.h[i] - hc) < 0.07)
        ext = row_extent(row[None, :], 0)
        if ext is None:
            continue
        xa = top.xy(i, ext[0])[0]
        xb = top.xy(i, ext[1])[0]
        sx = 0.94 * (xb - xa) / part.width
        if sx < 0.7:
            why['traseira estreita'] = why.get('traseira estreita', 0) + 1
            continue
        sx = min(sx, 1.15)
        yc = y_row - back + 0.015
        r = place(top, part, (xa + xb) / 2, yc, np.array([sx, 1.0, 1.0]), ids)
        if r['ok']:
            r['yc'] = yc
            valid.append(r)
        else:
            key = r['why'].split(' (')[0]
            why[key] = why.get(key, 0) + 1
    if not valid:
        return dict(ok=False, why=max(why, key=why.get) if why else 'sem lugar'), 'chassis_dummy'
    best = min(valid, key=lambda r: r['gap'] + 0.3 * r['sink'] + 0.15 * (r['yc'] - valid[0]['yc']))
    M = best['M']
    # trunk spoilers only: the mount must be well below the roof line (vans/SUVs have no deck)
    roof = np.nanmax(np.where(np.isfinite(top.h), top.h, np.nan))
    pts = placed_verts(part, best)
    base = pts[:, 2].min()
    if base > roof - 0.30:
        return dict(ok=False, why='sem tampa traseira (van/utilitario)'), 'chassis_dummy'
    feet = np.ones(len(pts), bool) if part.drape else pts[:, 2] <= pts[:, 2].min() + 0.03
    on_boot = boot >= 0 and (top.component(pts[feet, 0], pts[feet, 1]) == boot).all()
    return best, ('boot_dummy' if on_boot else 'chassis_dummy')


def fit_bonnet(car, top, part):
    bon = car.comp_index('bonnet_hi_ok')
    if bon < 0:
        return dict(ok=False, why='sem capo'), 'bonnet_dummy'
    ids = {bon}
    mask = region_mask(top, ids)
    rows = np.nonzero(mask.any(1))[0]
    ylo = top.xy(rows.min(), 0)[1]
    yhi = top.xy(rows.max(), 0)[1]
    # the edge closer to the windscreen is the rear edge of a front bonnet
    ws = car.frame_pos('windscreen_dummy')
    rear_first = ws is None or ws[1] < (ylo + yhi) / 2
    length = yhi - ylo
    cols = np.nonzero(mask.any(0))[0]
    bw = top.xy(0, cols.max())[0] - top.xy(0, cols.min())[0]
    s = float(np.clip(0.55 * bw / part.width, 0.55, 1.0))
    order = np.linspace(0.30, 0.65, 15) if rear_first else np.linspace(0.70, 0.35, 15)
    last = dict(why='sem lugar')
    best = None
    for f in order:
        yc = ylo + f * length
        r = place(top, part, 0.0, yc, np.array([s, s, s]), ids)
        if r['ok'] and (best is None or r['gap'] < best['gap']):
            best = r
            if r['gap'] < 0.004:
                break
        last = r
    return (best or dict(ok=False, why=last['why'])), 'bonnet_dummy'


def fit_roof(car, top, part):
    ch = car.comp_index('chassis_hi')
    seat = car.frame_pos('ped_frontseat')
    ws = car.frame_pos('windscreen_dummy')
    hmax = np.nanmax(np.where(np.isfinite(top.h), top.h, np.nan))
    if seat is not None and hmax - seat[2] < 0.75:
        return dict(ok=False, why='sem teto (conversivel?)'), 'chassis_dummy'
    mask = (top.comp == ch) & (top.h > hmax - 0.08)
    xs = top.lo[0] + (np.arange(top.W) + 0.5) * CELL
    mask &= (np.abs(xs)[None, :] < 0.45)
    rows = np.nonzero(mask.any(1))[0]
    if len(rows) < 20:
        return dict(ok=False, why='teto pequeno demais'), 'chassis_dummy'
    yfront = top.xy(rows.max(), 0)[1]
    front = part.verts[:, 1].max()
    last = dict(why='sem lugar')
    for k in range(0, 40):
        yc = yfront - front - 0.06 - k * 0.01
        r = place(top, part, 0.0, yc, np.array([1.0, 1.0, 1.0]), {ch})
        if r['ok']:
            return r, 'chassis_dummy'
        last = r
    return dict(ok=False, why=last['why']), 'chassis_dummy'


def to_frame_local(car, M, frame):
    if frame == 'chassis_dummy':     # attached to the vehicle's root frame in game
        return M
    fi = car.clump.frame_index(frame)
    F = car.clump.world(fi)
    return M @ np.linalg.inv(F)
