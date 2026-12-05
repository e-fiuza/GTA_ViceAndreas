"""Flat-shaded orthographic previews of a car with fitted parts."""
import numpy as np
from PIL import Image, ImageDraw
import geom

PAINT = np.array([150, 160, 175])
PART = np.array([245, 140, 30])
GEN = np.array([60, 200, 240])
LIGHT = np.array([0.35, -0.45, 0.82])
LIGHT = LIGHT / np.linalg.norm(LIGHT)

VIEWS = {
    'lado': (np.radians(90), np.radians(0)),
    'tras34': (np.radians(-35), np.radians(24)),
    'frente34': (np.radians(150), np.radians(22)),
    'cima': (np.radians(0), np.radians(89)),
    'tras': (np.radians(0), np.radians(10)),
}


def mat_colors(mats):
    out = np.empty((len(mats), 3))
    for i, m in enumerate(mats):
        if m is None:
            out[i] = (120, 120, 120); continue
        r, g, b, a = m.color
        if (r, g, b) == (60, 255, 0):
            out[i] = PAINT
        elif (r, g, b) == (255, 0, 175):
            out[i] = PAINT * 0.8
        elif a < 255:
            out[i] = (45, 55, 70)
        elif m.texture:
            out[i] = np.array([r, g, b]) * 0.55 + 40
        else:
            out[i] = np.array([r, g, b]) * 0.8
    return out


def view_matrix(yaw, pitch):
    # camera looks along -depth; rotate world so the view direction becomes +z
    cy, sy = np.cos(yaw), np.sin(yaw)
    rz = np.array([[cy, -sy, 0], [sy, cy, 0], [0, 0, 1]])
    cp, sp = np.cos(pitch), np.sin(pitch)
    # after yaw, look from -y towards +y; map (x, z) to screen, depth = -y
    rx = np.array([[1, 0, 0], [0, cp, sp], [0, -sp, cp]])
    return rz @ rx


def render(layers, view='tras34', cell=0.008, size=None):
    """layers: list of (tris (T,3,3), colors (T,3)). Returns PIL image."""
    yaw, pitch = VIEWS[view]
    R = view_matrix(yaw, pitch)
    all_t, all_c = [], []
    for tris, cols in layers:
        v = tris.reshape(-1, 3) @ R
        all_t.append(v.reshape(-1, 3, 3))
        all_c.append(cols)
    t = np.concatenate(all_t)
    c = np.concatenate(all_c)
    # screen: u = x, v = z (up), depth = -y (towards camera is larger)
    uvd = np.stack([t[:, :, 0], t[:, :, 2], -t[:, :, 1]], -1)
    lo = uvd.reshape(-1, 3).min(0) - 0.05
    hi = uvd.reshape(-1, 3).max(0) + 0.05
    W = int((hi[0] - lo[0]) / cell) + 1
    H = int((hi[1] - lo[1]) / cell) + 1
    depth, tid = geom.raster(uvd, lo[0], lo[1], cell, W, H, 'max')
    n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
    n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
    Lv = LIGHT @ R
    lam = np.abs(n @ Lv)
    shade = 0.35 + 0.65 * lam
    img = np.full((H, W, 3), 235, np.float64)
    m = tid >= 0
    img[m] = c[tid[m]] * shade[tid[m], None]
    # outline: depth discontinuities
    dd = np.where(np.isfinite(depth), depth, -10)
    edge = (np.abs(np.diff(dd, axis=0, prepend=dd[:1])) > 0.06) | (np.abs(np.diff(dd, axis=1, prepend=dd[:, :1])) > 0.06)
    img[edge] *= 0.4
    im = Image.fromarray(np.clip(img[::-1], 0, 255).astype(np.uint8))
    if size:
        im.thumbnail(size)
    return im


def sheet(images, labels, cols=4, pad=6, title=None):
    w = max(i.width for i in images)
    h = max(i.height for i in images) + 16
    rows = (len(images) + cols - 1) // cols
    top = 24 if title else 0
    out = Image.new('RGB', (cols * (w + pad) + pad, rows * (h + pad) + pad + top), (255, 255, 255))
    dr = ImageDraw.Draw(out)
    if title:
        dr.text((pad, 4), title, fill=(0, 0, 0))
    for k, (im, lab) in enumerate(zip(images, labels)):
        x = pad + (k % cols) * (w + pad)
        y = top + pad + (k // cols) * (h + pad)
        out.paste(im, (x, y + 16))
        dr.text((x, y + 2), lab, fill=(0, 0, 0))
    return out
