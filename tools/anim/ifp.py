"""IFP animation files: read SA ANP3, read/write VC ANPK.

Keys are kept as the file stores them: quaternion (x, y, z, w) as a numpy array,
time in seconds, translation (x, y, z) or None. Bone is the skin bone tag (-1 if none).
"""
import struct

import numpy as np


class Seq:
    def __init__(self, name, bone, keys):
        self.name = name
        self.bone = bone
        self.keys = keys            # [(t, q[4], tr[3] or None)]

    @property
    def has_trans(self):
        return any(k[2] is not None for k in self.keys)

    def duration(self):
        return self.keys[-1][0] if self.keys else 0.0


class Anim:
    def __init__(self, name, seqs):
        self.name = name
        self.seqs = seqs

    def seq(self, bone):
        for s in self.seqs:
            if s.bone == bone:
                return s
        return None

    def duration(self):
        return max((s.duration() for s in self.seqs), default=0.0)


def _cstr(b):
    return b.split(b'\0')[0].decode('latin1')


# ------------------------------------------------------------------ SA (ANP3)
def read_anp3(b):
    assert b[:4] == b'ANP3', 'not ANP3'
    block = _cstr(b[8:32])
    n = struct.unpack_from('<I', b, 32)[0]
    o = 36
    anims = []
    for _ in range(n):
        name = _cstr(b[o:o + 24])
        nseq, _size, _flags = struct.unpack_from('<III', b, o + 24)
        o += 36
        seqs = []
        for _ in range(nseq):
            sname = _cstr(b[o:o + 24])
            ftype, nkeys, bone = struct.unpack_from('<IIi', b, o + 24)
            o += 36
            keys = []
            for _ in range(nkeys):
                if ftype in (3, 4):
                    qx, qy, qz, qw, t = struct.unpack_from('<5h', b, o)
                    q = np.array([qx, qy, qz, qw], np.float64) / 4096.0
                    tr = None
                    if ftype == 4:
                        tr = np.array(struct.unpack_from('<3h', b, o + 10), np.float64) / 1024.0
                    o += 10 if ftype == 3 else 16
                    keys.append((t / 60.0, q, tr))
                else:
                    raise ValueError(f'ANP3 frame type {ftype} not supported ({name}/{sname})')
            seqs.append(Seq(sname, bone, keys))
        anims.append(Anim(name, seqs))
    return block, anims


# ------------------------------------------------------------------ VC (ANPK)
def _chunk(b, o):
    return b[o:o + 4], struct.unpack_from('<I', b, o + 4)[0]


def _align(o):
    return (o + 3) & ~3


_KEY = {b'KR00': (20, False, False), b'KRT0': (32, True, False), b'KRTS': (44, True, True)}


def read_anpk(b):
    assert b[:4] == b'ANPK', 'not ANPK'
    end = 8 + struct.unpack_from('<I', b, 4)[0]
    t, s = _chunk(b, 8)
    assert t == b'INFO'
    n = struct.unpack_from('<i', b, 16)[0]
    block = _cstr(b[20:16 + s])
    o = _align(16 + s)
    anims = []
    while o < end and len(anims) < n:
        t, s = _chunk(b, o)
        assert t == b'NAME', t
        name = _cstr(b[o + 8:o + 8 + s])
        o = _align(o + 8 + s)
        t, s = _chunk(b, o)
        assert t == b'DGAN', t
        dend = o + 8 + s
        p = o + 8
        t, s = _chunk(b, p)
        nseq = struct.unpack_from('<i', b, p + 8)[0]
        p += 8 + s
        seqs = []
        for _ in range(nseq):
            t, s = _chunk(b, p)
            assert t == b'CPAN', t
            q = p + 8
            t2, s2 = _chunk(b, q)
            sname = _cstr(b[q + 8:q + 8 + 28])
            nkeys = struct.unpack_from('<i', b, q + 8 + 28)[0]
            bone = struct.unpack_from('<i', b, q + 8 + 40)[0] if s2 == 44 else -1
            r = q + 8 + s2
            keys = []
            if nkeys:
                kt, ks = _chunk(b, r)
                size, has_t, has_s = _KEY[kt]
                for k in range(nkeys):
                    v = struct.unpack_from('<%df' % (size // 4), b, r + 8 + k * size)
                    keys.append((v[-1], np.array(v[0:4], np.float64), np.array(v[4:7], np.float64) if has_t else None))
            seqs.append(Seq(sname, bone, keys))
            p += 8 + s
        anims.append(Anim(name, seqs))
        o = dend
    return block, anims


def _mk(tag, payload):
    return tag + struct.pack('<I', len(payload)) + payload


def _name_chunk(tag, s):
    raw = s.encode('latin1') + b'\0'
    pad = (-len(raw)) % 4
    return tag + struct.pack('<I', len(raw)) + raw + b'\0' * pad


def write_anpk(block, anims):
    out = [_mk(b'INFO', struct.pack('<i', len(anims)) + (block.encode('latin1') + b'\0').ljust(_align(len(block) + 1), b'\0'))]
    for a in anims:
        out.append(_name_chunk(b'NAME', a.name))
        body = [_mk(b'INFO', struct.pack('<ii', len(a.seqs), 0))]
        for s in a.seqs:
            n = len(s.keys)
            anim = s.name.encode('latin1')[:27].ljust(28, b'\0') + struct.pack('<iiii', n, 0, max(n - 1, 0), s.bone)
            if s.has_trans:
                kd = b''.join(struct.pack('<8f', *k[1], *(k[2] if k[2] is not None else (0, 0, 0)), k[0]) for k in s.keys)
                keys = _mk(b'KRT0', kd)
            else:
                kd = b''.join(struct.pack('<5f', *k[1], k[0]) for k in s.keys)
                keys = _mk(b'KR00', kd)
            body.append(_mk(b'CPAN', _mk(b'ANIM', anim) + keys))
        out.append(_mk(b'DGAN', b''.join(body)))
    data = b''.join(out)
    return b'ANPK' + struct.pack('<I', len(data)) + data


# ------------------------------------------------------------------ quaternion helpers (x, y, z, w)
def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return np.array([aw * bx + ax * bw + ay * bz - az * by,
                     aw * by - ax * bz + ay * bw + az * bx,
                     aw * bz + ax * by - ay * bx + az * bw,
                     aw * bw - ax * bx - ay * by - az * bz])


def qconj(q):
    return np.array([-q[0], -q[1], -q[2], q[3]])


def qslerp(a, b, f):
    d = float(np.dot(a, b))
    if d < 0:
        b, d = -b, -d
    if d > 0.9995:
        r = a + (b - a) * f
        return r / np.linalg.norm(r)
    th = np.arccos(min(d, 1.0))
    s = np.sin(th)
    return (np.sin((1 - f) * th) * a + np.sin(f * th) * b) / s


def qangle(a, b):
    d = abs(float(np.dot(a / np.linalg.norm(a), b / np.linalg.norm(b))))
    return np.degrees(2 * np.arccos(min(d, 1.0)))


def sample(seq, t):
    """(quat, trans) of a sequence at time t (clamped), interpolated like the game."""
    ks = seq.keys
    if t <= ks[0][0]:
        return ks[0][1], ks[0][2]
    for i in range(1, len(ks)):
        if t <= ks[i][0]:
            t0, q0, p0 = ks[i - 1]
            t1, q1, p1 = ks[i]
            f = (t - t0) / (t1 - t0) if t1 > t0 else 0.0
            p = None if p0 is None or p1 is None else p0 + (p1 - p0) * f
            return qslerp(q0, q1, f), p
    return ks[-1][1], ks[-1][2]
