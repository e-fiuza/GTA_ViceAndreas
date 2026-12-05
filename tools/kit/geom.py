"""Orthographic depth rasterizer (numpy) used for fit measurements and previews.

raster(tri_uvd, u0, v0, cell, W, H, keep='max'|'min') projects triangles given
in (u, v, depth) coordinates onto a W x H grid of square cells of size `cell`
starting at (u0, v0) and keeps the max or min depth per cell, plus the index of
the triangle that produced it (-1 = empty).
"""
import numpy as np


def raster(tri, u0, v0, cell, W, H, keep='max'):
    tri = np.asarray(tri, np.float64)
    T = len(tri)
    depth = np.full(W * H, -np.inf if keep == 'max' else np.inf)
    tid = np.full(W * H, -1, np.int64)
    if T == 0:
        return depth.reshape(H, W), tid.reshape(H, W)
    # pixel space (cell centres at integer + 0.5)
    pu = (tri[:, :, 0] - u0) / cell
    pv = (tri[:, :, 1] - v0) / cell
    d = tri[:, :, 2]
    x0 = np.floor(pu.min(1) - 0.5).astype(np.int64) + 1
    x1 = np.floor(pu.max(1) - 0.5).astype(np.int64)
    y0 = np.floor(pv.min(1) - 0.5).astype(np.int64) + 1
    y1 = np.floor(pv.max(1) - 0.5).astype(np.int64)
    x0 = np.maximum(x0, 0); y0 = np.maximum(y0, 0)
    x1 = np.minimum(x1, W - 1); y1 = np.minimum(y1, H - 1)
    bw = x1 - x0 + 1
    bh = y1 - y0 + 1
    ok = (bw > 0) & (bh > 0)
    ax, ay = pu[:, 0], pv[:, 0]
    bx, by = pu[:, 1], pv[:, 1]
    cx, cy = pu[:, 2], pv[:, 2]
    den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
    ok &= np.abs(den) > 1e-12
    idx_all = np.nonzero(ok)[0]
    # Thin/degenerate-in-grid triangles that cover no cell centre still matter
    # for silhouettes at coarse cells; they are simply skipped (cells are 1 cm).
    maxw = int(bw[idx_all].max()) if len(idx_all) else 0
    maxh = int(bh[idx_all].max()) if len(idx_all) else 0
    cmp = np.greater if keep == 'max' else np.less
    for oy in range(maxh):
        sel_y = idx_all[bh[idx_all] > oy]
        if len(sel_y) == 0:
            break
        for ox in range(maxw):
            sel = sel_y[bw[sel_y] > ox]
            if len(sel) == 0:
                break
            px = (x0[sel] + ox) + 0.5
            py = (y0[sel] + oy) + 0.5
            dn = den[sel]
            l1 = ((by[sel] - cy[sel]) * (px - cx[sel]) + (cx[sel] - bx[sel]) * (py - cy[sel])) / dn
            l2 = ((cy[sel] - ay[sel]) * (px - cx[sel]) + (ax[sel] - cx[sel]) * (py - cy[sel])) / dn
            l3 = 1 - l1 - l2
            inside = (l1 >= -1e-9) & (l2 >= -1e-9) & (l3 >= -1e-9)
            if not inside.any():
                continue
            s = sel[inside]
            z = l1[inside] * d[s, 0] + l2[inside] * d[s, 1] + l3[inside] * d[s, 2]
            flat = ((y0[s] + oy) * W + (x0[s] + ox)).astype(np.int64)
            # resolve duplicates: sort so the best depth wins per cell
            order = np.argsort(z if keep == 'min' else -z, kind='stable')
            flat, z, s = flat[order], z[order], s[order]
            uniq, first = np.unique(flat, return_index=True)
            zb, sb = z[first], s[first]
            better = cmp(zb, depth[uniq])
            depth[uniq[better]] = zb[better]
            tid[uniq[better]] = sb[better]
    return depth.reshape(H, W), tid.reshape(H, W)


def transform(verts, m4):
    """Row-vector transform: v' = [v,1] @ M."""
    v = np.asarray(verts, np.float64)
    return v @ m4[:3, :3] + m4[3, :3]


def rot_x(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[1, 0, 0], [0, c, s], [0, -s, c]])


def rot_z(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]])
