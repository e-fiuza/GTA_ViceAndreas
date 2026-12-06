"""Minimal RenderWare DFF/TXD reader + VC (RW 3.4) writer.

Reads VC (3.4) and SA (3.6) PC clumps into plain Python/numpy structures and
writes clean, non-native VC clumps (frames, geometry, materials, BinMesh).
"""
import struct
import numpy as np

VC_VERSION = 0x0C02FFFF

ID_STRUCT, ID_STRING, ID_EXT = 1, 2, 3
ID_TEXTURE, ID_MATERIAL, ID_MATLIST = 6, 7, 8
ID_FRAMELIST, ID_GEOMETRY, ID_CLUMP, ID_ATOMIC = 0xE, 0xF, 0x10, 0x14
ID_TEXNATIVE, ID_TEXDICT, ID_GEOMLIST = 0x15, 0x16, 0x1A
ID_BINMESH, ID_FRAMENAME, ID_MATFX = 0x50E, 0x253F2FE, 0x120
ID_HANIM = 0x11E

GEO_TRISTRIP, GEO_POSITIONS, GEO_TEXTURED, GEO_PRELIT = 1, 2, 4, 8
GEO_NORMALS, GEO_LIGHT, GEO_MODULATE, GEO_TEXTURED2 = 0x10, 0x20, 0x40, 0x80


def lib_version(lib):
    if lib & 0xFFFF0000:
        return ((lib >> 14 & 0x3FF00) + 0x30000) | (lib >> 16 & 0x3F)
    return lib << 8


def chunks(b, o, end):
    while o + 12 <= end:
        t, s, v = struct.unpack_from('<III', b, o)
        yield t, o + 12, s, v
        o += 12 + s


def find(b, o, end, typ):
    for t, co, cs, v in chunks(b, o, end):
        if t == typ:
            return co, cs, v
    return None


class Material:
    def __init__(self, color=(255, 255, 255, 255), texture=None, mask='', matfx_env=False):
        self.color = tuple(color)
        self.texture = texture
        self.mask = mask
        self.matfx_env = matfx_env

    def __repr__(self):
        return f"Material({self.color}, {self.texture!r})"


class Geometry:
    def __init__(self):
        self.flags = GEO_POSITIONS | GEO_NORMALS | GEO_LIGHT | GEO_MODULATE | GEO_TEXTURED
        self.verts = np.zeros((0, 3), np.float32)
        self.normals = None
        self.uvs = None          # (N,2)
        self.prelit = None       # (N,4) uint8
        self.tris = np.zeros((0, 4), np.int32)   # a, b, c, material
        self.materials = []

    def copy(self):
        g = Geometry()
        g.flags = self.flags
        g.verts = self.verts.copy()
        g.normals = None if self.normals is None else self.normals.copy()
        g.uvs = None if self.uvs is None else self.uvs.copy()
        g.prelit = None if self.prelit is None else self.prelit.copy()
        g.tris = self.tris.copy()
        g.materials = [Material(m.color, m.texture, m.mask, m.matfx_env) for m in self.materials]
        return g


class Frame:
    def __init__(self, name='', rot=None, pos=(0, 0, 0), parent=-1):
        self.name = name
        self.rot = np.eye(3, dtype=np.float64) if rot is None else np.array(rot, np.float64)  # rows: right, up, at
        self.pos = np.array(pos, np.float64)
        self.parent = parent
        self.tag = -1          # skin bone tag (HAnim node id), -1 if none


class Clump:
    def __init__(self):
        self.frames = []
        self.geometries = []
        self.atomics = []    # (frameIndex, geometryIndex)

    def frame_index(self, name):
        for i, f in enumerate(self.frames):
            if f.name.lower() == name.lower():
                return i
        return -1

    def world(self, i):
        """4x4 world matrix of frame i (row vectors: v_world = v @ M)."""
        f = self.frames[i]
        m = np.eye(4)
        m[:3, :3] = f.rot
        m[3, :3] = f.pos
        if f.parent >= 0:
            m = m @ self.world(f.parent)
        return m

    def atomic_named(self, name):
        for fi, gi in self.atomics:
            if self.frames[fi].name.lower() == name.lower():
                return fi, gi
        return None


# ----------------------------------------------------------------- reading

def _read_string(b, o, s):
    return b[o:o + s].split(b'\0')[0].decode('latin1')


def _read_material(b, o, s, ver):
    st = find(b, o, o + s, ID_STRUCT)
    flags, r, g, bb, a, unused, textured = struct.unpack_from('<I4BII', b, st[0])
    m = Material((r, g, bb, a))
    tx = find(b, o, o + s, ID_TEXTURE)
    if textured and tx:
        names = [(co, cs) for t, co, cs, v in chunks(b, tx[0], tx[0] + tx[1]) if t == ID_STRING]
        if names:
            m.texture = _read_string(b, *names[0])
        if len(names) > 1:
            m.mask = _read_string(b, *names[1])
    ext = find(b, o, o + s, ID_EXT)
    if ext:
        fx = find(b, ext[0], ext[0] + ext[1], ID_MATFX)
        if fx:
            m.matfx_env = True
    return m


def _read_geometry(b, o, s):
    st, ss, sv = find(b, o, o + s, ID_STRUCT)
    ver = lib_version(sv)
    flags, ntri, nvert, nmorph = struct.unpack_from('<IiiI', b, st)
    p = st + 16
    if ver < 0x34001:
        p += 12
    g = Geometry()
    g.flags = flags & 0xFFFF
    nuv = (flags >> 16) & 0xFF
    if nuv == 0:
        nuv = 2 if flags & GEO_TEXTURED2 else (1 if flags & GEO_TEXTURED else 0)
    native = flags & 0x01000000
    if native:
        raise ValueError('native geometry not supported')
    if flags & GEO_PRELIT:
        g.prelit = np.frombuffer(b, np.uint8, nvert * 4, p).reshape(nvert, 4).copy()
        p += nvert * 4
    for k in range(nuv):
        uv = np.frombuffer(b, np.float32, nvert * 2, p).reshape(nvert, 2).copy()
        if k == 0:
            g.uvs = uv
        p += nvert * 8
    raw = np.frombuffer(b, np.uint16, ntri * 4, p).reshape(ntri, 4)
    # stored as v2, v1, mat, v3
    g.tris = np.stack([raw[:, 1], raw[:, 0], raw[:, 3], raw[:, 2]], 1).astype(np.int32)
    p += ntri * 8
    # morph target 0
    p += 16  # bounding sphere
    hasv, hasn = struct.unpack_from('<ii', b, p)
    p += 8
    if hasv:
        g.verts = np.frombuffer(b, np.float32, nvert * 3, p).reshape(nvert, 3).copy()
        p += nvert * 12
    if hasn:
        g.normals = np.frombuffer(b, np.float32, nvert * 3, p).reshape(nvert, 3).copy()
        p += nvert * 12
    ml = find(b, o, o + s, ID_MATLIST)
    if ml:
        mst = find(b, ml[0], ml[0] + ml[1], ID_STRUCT)
        nmat = struct.unpack_from('<i', b, mst[0])[0]
        idx = struct.unpack_from(f'<{nmat}i', b, mst[0] + 4)
        mats = [_read_material(b, co, cs, v) for t, co, cs, v in chunks(b, ml[0], ml[0] + ml[1]) if t == ID_MATERIAL]
        out, k = [], 0
        for i in idx:
            if i < 0:
                out.append(mats[k]); k += 1
            else:
                out.append(out[i])
        g.materials = out
    # The game draws from the BinMesh (material split) when there is one: some
    # exporters leave every triangle of the plain list on material 0.
    ext = find(b, o, o + s, ID_EXT)
    bm = ext and find(b, ext[0], ext[0] + ext[1], ID_BINMESH)
    if bm:
        try:
            t = _tris_from_binmesh(b, bm[0])
        except (OverflowError, struct.error):
            t = None
        if t is not None and len(t) and t[:, :3].max() < len(g.verts) and t[:, 3].max() < max(len(g.materials), 1):
            g.tris = t
    return g


def _tris_from_binmesh(b, p):
    strip, nmesh, total = struct.unpack_from('<III', b, p)
    p += 12
    tris = []
    for _ in range(nmesh):
        n, mat = struct.unpack_from('<II', b, p)
        p += 8
        idx = struct.unpack_from(f'<{n}I', b, p)
        p += 4 * n
        if strip & 1:
            for i in range(n - 2):
                a, c, d = idx[i], idx[i + 1], idx[i + 2]
                if a == c or c == d or a == d:
                    continue
                tris.append((a, c, d, mat) if i % 2 == 0 else (c, a, d, mat))
        else:
            for i in range(0, n - 2, 3):
                tris.append((idx[i], idx[i + 1], idx[i + 2], mat))
    return np.array(tris, np.int32).reshape(-1, 4)


def read_dff(b):
    t, s, v = struct.unpack_from('<III', b, 0)
    assert t == ID_CLUMP, 'not a clump'
    c = Clump()
    end = 12 + s
    fl = find(b, 12, end, ID_FRAMELIST)
    fst = find(b, fl[0], fl[0] + fl[1], ID_STRUCT)
    nfr = struct.unpack_from('<i', b, fst[0])[0]
    for i in range(nfr):
        vals = struct.unpack_from('<12fiI', b, fst[0] + 4 + i * 56)
        rot = np.array(vals[0:9]).reshape(3, 3)
        c.frames.append(Frame('', rot, vals[9:12], vals[12]))
    exts = [(co, cs) for tt, co, cs, vv in chunks(b, fl[0], fl[0] + fl[1]) if tt == ID_EXT]
    for i, (co, cs) in enumerate(exts[:nfr]):
        nm = find(b, co, co + cs, ID_FRAMENAME)
        if nm:
            c.frames[i].name = b[nm[0]:nm[0] + nm[1]].decode('latin1')
        ha = find(b, co, co + cs, ID_HANIM)            # skin bone tag of this frame
        c.frames[i].tag = struct.unpack_from('<i', b, ha[0] + 4)[0] if ha else -1
    gl = find(b, 12, end, ID_GEOMLIST)
    if gl:
        c.geometries = [_read_geometry(b, co, cs) for tt, co, cs, vv in chunks(b, gl[0], gl[0] + gl[1]) if tt == ID_GEOMETRY]
    for tt, co, cs, vv in chunks(b, 12, end):
        if tt == ID_ATOMIC:
            ast = find(b, co, co + cs, ID_STRUCT)
            fi, gi = struct.unpack_from('<ii', b, ast[0])
            c.atomics.append((fi, gi))
    return c


# ----------------------------------------------------------------- writing

def _chunk(t, payload, ver=VC_VERSION):
    return struct.pack('<III', t, len(payload), ver) + payload


def _string(s):
    raw = s.encode('latin1') + b'\0'
    raw += b'\0' * (-len(raw) % 4)
    return _chunk(ID_STRING, raw)


def _write_material(m):
    textured = 1 if m.texture else 0
    st = struct.pack('<I4BIIfff', 0, *m.color, 0, textured, 1.0, 1.0, 1.0)
    body = _chunk(ID_STRUCT, st)
    if textured:
        tx = _chunk(ID_STRUCT, struct.pack('<HH', 0x1106, 1))   # linear mip, wrap/wrap, mipmaps
        tx += _string(m.texture) + _string(m.mask or '') + _chunk(ID_EXT, b'')
        body += _chunk(ID_TEXTURE, tx)
    body += _chunk(ID_EXT, b'')
    return _chunk(ID_MATERIAL, body)


def _write_geometry(g):
    nv, nt = len(g.verts), len(g.tris)
    flags = GEO_POSITIONS | GEO_LIGHT | GEO_MODULATE
    if g.normals is not None:
        flags |= GEO_NORMALS
    if g.uvs is not None:
        flags |= GEO_TEXTURED
    if g.prelit is not None:
        flags |= GEO_PRELIT
    nuv = 1 if g.uvs is not None else 0
    out = struct.pack('<IiiI', flags | (nuv << 16), nt, nv, 1)
    out += struct.pack('<3f', 1.0, 1.0, 1.0)     # VC is RW 3.3: surface properties present
    if g.prelit is not None:
        out += np.ascontiguousarray(g.prelit, np.uint8).tobytes()
    if g.uvs is not None:
        out += np.ascontiguousarray(g.uvs, np.float32).tobytes()
    t = g.tris
    raw = np.stack([t[:, 1], t[:, 0], t[:, 3], t[:, 2]], 1).astype(np.uint16)
    out += raw.tobytes()
    v = np.asarray(g.verts, np.float32)
    centre = (v.min(0) + v.max(0)) / 2 if nv else np.zeros(3, np.float32)
    radius = float(np.linalg.norm(v - centre, axis=1).max()) if nv else 0.0
    out += struct.pack('<4f', *centre, radius)
    out += struct.pack('<ii', 1, 1 if g.normals is not None else 0)
    out += v.tobytes()
    if g.normals is not None:
        out += np.asarray(g.normals, np.float32).tobytes()
    body = _chunk(ID_STRUCT, out)
    nm = len(g.materials)
    ml = _chunk(ID_STRUCT, struct.pack(f'<i{nm}i', nm, *([-1] * nm)))
    for m in g.materials:
        ml += _write_material(m)
    body += _chunk(ID_MATLIST, ml)
    # BinMesh (triangle lists, one mesh per material)
    meshes = b''
    nmesh = 0
    for mi in range(nm):
        sel = t[t[:, 3] == mi][:, :3]
        if len(sel) == 0:
            continue
        idx = sel.reshape(-1).astype(np.uint32)
        meshes += struct.pack('<II', len(idx), mi) + idx.tobytes()
        nmesh += 1
    bm = struct.pack('<III', 0, nmesh, nt * 3) + meshes
    body += _chunk(ID_EXT, _chunk(ID_BINMESH, bm))
    return _chunk(ID_GEOMETRY, body)


def write_dff(c):
    nfr = len(c.frames)
    fs = struct.pack('<i', nfr)
    for f in c.frames:
        fs += struct.pack('<12fiI', *np.asarray(f.rot, np.float32).reshape(9), *np.asarray(f.pos, np.float32), f.parent, 0)
    fl = _chunk(ID_STRUCT, fs)
    for f in c.frames:
        fl += _chunk(ID_EXT, _chunk(ID_FRAMENAME, f.name.encode('latin1')) if f.name else b'')
    body = _chunk(ID_STRUCT, struct.pack('<iii', len(c.atomics), 0, 0))
    body += _chunk(ID_FRAMELIST, fl)
    gl = _chunk(ID_STRUCT, struct.pack('<i', len(c.geometries)))
    for g in c.geometries:
        gl += _write_geometry(g)
    body += _chunk(ID_GEOMLIST, gl)
    for fi, gi in c.atomics:
        body += _chunk(ID_ATOMIC, _chunk(ID_STRUCT, struct.pack('<iiii', fi, gi, 5, 0)) + _chunk(ID_EXT, b''))
    body += _chunk(ID_EXT, b'')
    return _chunk(ID_CLUMP, body)


# ----------------------------------------------------------------- textures

def _dxt_colors(c0, c1, alpha_mode):
    def rgb(c):
        return np.array([(c >> 11 & 31) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31, 255], np.int32)
    a, b = rgb(c0), rgb(c1)
    if c0 > c1 or not alpha_mode:
        return [a, b, (2 * a + b) // 3, (a + 2 * b) // 3]
    return [a, b, (a + b) // 2, np.array([0, 0, 0, 0])]


def decode_dxt(data, w, h, kind):
    out = np.zeros((max(h, 4), max(w, 4), 4), np.uint8)
    bs = 8 if kind == 1 else 16
    p = 0
    for by in range(0, max(h, 4), 4):
        for bx in range(0, max(w, 4), 4):
            alpha = None
            if kind == 3:
                av = int.from_bytes(data[p:p + 8], 'little')
                alpha = [((av >> (4 * i)) & 15) * 17 for i in range(16)]
                p += 8
            elif kind == 5:
                a0, a1 = data[p], data[p + 1]
                bits = int.from_bytes(data[p + 2:p + 8], 'little')
                if a0 > a1:
                    pal = [a0, a1] + [((6 - i) * a0 + (i + 1) * a1) // 7 for i in range(6)]
                else:
                    pal = [a0, a1] + [((4 - i) * a0 + (i + 1) * a1) // 5 for i in range(4)] + [0, 255]
                alpha = [pal[(bits >> (3 * i)) & 7] for i in range(16)]
                p += 8
            c0, c1, bits = struct.unpack_from('<HHI', data, p)
            p += 8
            cols = _dxt_colors(c0, c1, kind == 1)
            for i in range(16):
                px = cols[(bits >> (2 * i)) & 3].copy()
                if alpha is not None:
                    px[3] = alpha[i]
                out[by + i // 4, bx + i % 4] = px
    return out[:h, :w]


def read_txd(b):
    """Returns {name: (rgba ndarray, has_alpha)} for D3D8 / D3D9 PC dictionaries."""
    t, s, v = struct.unpack_from('<III', b, 0)
    assert t == ID_TEXDICT
    out = {}
    for tt, co, cs, vv in chunks(b, 12, 12 + s):
        if tt != ID_TEXNATIVE:
            continue
        st, ss, sv = find(b, co, co + cs, ID_STRUCT)
        plat, = struct.unpack_from('<I', b, st)
        name = _read_string(b, st + 8, 32)
        rfmt, d3dfmt, w, h, depth, nlev, rtype, last = struct.unpack_from('<II2H4B', b, st + 72)
        p = st + 88
        fmt = rfmt & 0x0F00
        pal = None
        if rfmt & 0x2000:
            pal = np.frombuffer(b, np.uint8, 256 * 4, p).reshape(256, 4)
            p += 1024
        elif rfmt & 0x4000:
            pal = np.frombuffer(b, np.uint8, 32 * 4, p).reshape(32, 4)
            p += 128
        size, = struct.unpack_from('<I', b, p)
        p += 4
        data = b[p:p + size]
        kind = 0
        if plat == 8:
            kind = last
            has_alpha = bool(d3dfmt)
        else:
            fourcc = struct.pack('<I', d3dfmt)
            kind = {b'DXT1': 1, b'DXT3': 3, b'DXT5': 5}.get(fourcc, 0)
            has_alpha = bool(last & 1)
        if kind:
            rgba = decode_dxt(data, w, h, kind)
        elif pal is not None:
            idx = np.frombuffer(data, np.uint8, w * h).reshape(h, w)
            rgba = pal[idx].copy()
        elif fmt in (0x0500, 0x0600):
            bgra = np.frombuffer(data, np.uint8, w * h * 4).reshape(h, w, 4)
            rgba = bgra[:, :, [2, 1, 0, 3]].copy()
            if fmt == 0x0600:
                rgba[:, :, 3] = 255
        elif fmt == 0x0200:   # 1555
            px = np.frombuffer(data, np.uint16, w * h).reshape(h, w).astype(np.int32)
            rgba = np.stack([(px >> 10 & 31) * 255 // 31, (px >> 5 & 31) * 255 // 31, (px & 31) * 255 // 31, (px >> 15) * 255], -1).astype(np.uint8)
        elif fmt == 0x0100:   # 565
            px = np.frombuffer(data, np.uint16, w * h).reshape(h, w).astype(np.int32)
            rgba = np.stack([(px >> 11 & 31) * 255 // 31, (px >> 5 & 63) * 255 // 63, (px & 31) * 255 // 31, np.full_like(px, 255)], -1).astype(np.uint8)
        elif fmt == 0x0300:   # 4444
            px = np.frombuffer(data, np.uint16, w * h).reshape(h, w).astype(np.int32)
            rgba = np.stack([(px >> 8 & 15) * 17, (px >> 4 & 15) * 17, (px & 15) * 17, (px >> 12) * 17], -1).astype(np.uint8)
        else:
            raise ValueError(f'unsupported raster format {rfmt:#x} in {name}')
        out[name.lower()] = (rgba, has_alpha)
    return out


def _mips(rgba):
    levels = [rgba]
    cur = rgba.astype(np.float32)
    while cur.shape[0] > 1 and cur.shape[1] > 1 and len(levels) < 8:
        h, w = cur.shape[0] // 2, cur.shape[1] // 2
        cur = cur[:h * 2, :w * 2].reshape(h, 2, w, 2, 4).mean((1, 3))
        levels.append(np.clip(cur + 0.5, 0, 255).astype(np.uint8))
    return levels


def write_txd(textures):
    """textures: {name: (rgba, has_alpha)} -> VC D3D8 dictionary (8888 + mipmaps)."""
    body = _chunk(ID_STRUCT, struct.pack('<HH', len(textures), 0))
    for name, (rgba, has_alpha) in textures.items():
        levels = _mips(rgba)
        h, w = rgba.shape[:2]
        st = struct.pack('<I', 8) + struct.pack('<BBH', 6, 0x11, 0)
        st += name.encode('latin1')[:31].ljust(32, b'\0') + b''.ljust(32, b'\0')
        st += struct.pack('<II2H4B', 0x0500 | 0x8000, 1 if has_alpha else 0, w, h, 32, len(levels), 4, 0)
        for lv in levels:
            bgra = lv[:, :, [2, 1, 0, 3]].tobytes()
            st += struct.pack('<I', len(bgra)) + bgra
        body += _chunk(ID_TEXNATIVE, _chunk(ID_STRUCT, st) + _chunk(ID_EXT, b''))
    body += _chunk(ID_EXT, b'')
    return _chunk(ID_TEXDICT, body)
