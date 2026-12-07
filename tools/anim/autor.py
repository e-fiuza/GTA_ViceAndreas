"""Vice Andreas - our own swim / climb animations, authored from key poses.

    python -B tools/anim/autor.py [--previews]

Writes modloader/ViceAndreas/va_anims.vaifp (anim block "vaswim") and
va_anims_root.txt (root motion: the animations carry no root translation, the mod
moves the ped along these curves). Nothing is read from any other game's files:
every pose below is written here, in body terms, and posed on the skeleton of
Vice City's own player.dff (only its bone lengths and rest orientations are used).

How a pose is written (ped space: x right, y forward, z up; body standing upright):
  * torso joints (root, pelvis, spine, chest, neck, head, clavicles, fingers):
    (rx, ry, rz) degrees relative to the parent - rz twists about the bone's long
    axis, ry bends sideways (+ = top to the right), rx bends forward/back (- = forward).
    The root carries the whole body: root rx -90 = lying face down, head forward.
  * limbs (arm, fore, hand, thigh, calf, foot): the direction the bone points, in the
    frame of the chest (arms) or of the hips (legs), as (x, y, z[, twist]).
Poses are interpolated with Catmull-Rom splines (loops close on themselves),
sampled at 30 fps.

Climbing root curves are not written by hand: while the hands (or feet) hold the
ledge, the body is moved so that they stay exactly where they are (see `planted`).
"""
import argparse
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', 'kit')]
import ifp  # noqa: E402
import img  # noqa: E402
import rw  # noqa: E402

GAME = os.environ.get('VA_JOGO') or os.path.normpath(os.path.join(HERE, '..', '..', '..'))
MOD = os.environ.get('VA_MOD') or os.path.join(GAME, 'modloader', 'ViceAndreas')
OUT = os.path.join(MOD, 'va_anims.vaifp')
ROOT_OUT = os.path.join(MOD, 'va_anims_root.txt')
PREV = os.path.join(HERE, '..', '..', 'kit_previas')
BLOCK = 'vaswim'
FPS = 30
FEET_OFFSET = 1.04          # VC keeps a standing ped's origin this high above the ground

# ---------------------------------------------------------------- skeleton
C = np.array([[-1, 0, 0], [0, 0, 1], [0, 1, 0]], float)   # player.dff (x left, y up, z fwd) -> ped space, row vectors
TAG = dict(root=0, pelvis=1, spine=2, chest=3, neck=4, head=5,
           clav_r=21, arm_r=22, fore_r=23, hand_r=24, fing_r=25,
           clav_l=31, arm_l=32, fore_l=33, hand_l=34, fing_l=35,
           thigh_l=41, calf_l=42, foot_l=43, thigh_r=51, calf_r=52, foot_r=53)
NAME = {v: k for k, v in TAG.items()}
ORDER = ['root', 'pelvis', 'spine', 'chest', 'neck', 'head', 'clav_r', 'arm_r', 'fore_r', 'hand_r', 'fing_r',
         'clav_l', 'arm_l', 'fore_l', 'hand_l', 'fing_l', 'thigh_l', 'calf_l', 'foot_l', 'thigh_r', 'calf_r', 'foot_r']
CHILD = {'arm': 'fore', 'fore': 'hand', 'hand': 'fing', 'thigh': 'calf', 'calf': 'foot', 'foot': 'toe'}
AIM = {'arm', 'fore', 'hand', 'thigh', 'calf', 'foot'}
TOE_TAG = {'l': 2000, 'r': 2001}


def rx(a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return np.array([[1, 0, 0], [0, c, s], [0, -s, c]])        # row-vector form of the rotation about x


def ry(a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return np.array([[c, 0, -s], [0, 1, 0], [s, 0, c]])


def rz(a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]])


def euler(e):
    a, b, g = (tuple(e) + (0, 0, 0))[:3]
    return rz(g) @ ry(b) @ rx(a)


def axis_angle(axis, ang):
    """row-vector rotation by ang (radians) about unit axis"""
    x, y, z = axis
    c, s, t = math.cos(ang), math.sin(ang), 1 - math.cos(ang)
    m = np.array([[t * x * x + c, t * x * y - s * z, t * x * z + s * y],
                  [t * x * y + s * z, t * y * y + c, t * y * z - s * x],
                  [t * x * z - s * y, t * y * z + s * x, t * z * z + c]])
    return m.T


def from_to(a, b):
    a = a / np.linalg.norm(a)
    b = b / np.linalg.norm(b)
    v = np.cross(a, b)
    s, c = np.linalg.norm(v), float(np.dot(a, b))
    if s < 1e-9:
        if c > 0:
            return np.eye(3)
        p = np.cross(a, [1, 0, 0] if abs(a[0]) < 0.9 else [0, 1, 0])
        return axis_angle(p / np.linalg.norm(p), math.pi)
    return axis_angle(v / s, math.atan2(s, c))


def quat(m):
    """q with ifp's convention: the game's matrix of q (column form) equals m (our row form)"""
    t = m[0, 0] + m[1, 1] + m[2, 2]
    if t > 0:
        s = math.sqrt(t + 1) * 2
        q = [(m[2, 1] - m[1, 2]) / s, (m[0, 2] - m[2, 0]) / s, (m[1, 0] - m[0, 1]) / s, 0.25 * s]
    elif m[0, 0] > m[1, 1] and m[0, 0] > m[2, 2]:
        s = math.sqrt(1 + m[0, 0] - m[1, 1] - m[2, 2]) * 2
        q = [0.25 * s, (m[0, 1] + m[1, 0]) / s, (m[0, 2] + m[2, 0]) / s, (m[2, 1] - m[1, 2]) / s]
    elif m[1, 1] > m[2, 2]:
        s = math.sqrt(1 + m[1, 1] - m[0, 0] - m[2, 2]) * 2
        q = [(m[0, 1] + m[1, 0]) / s, 0.25 * s, (m[1, 2] + m[2, 1]) / s, (m[0, 2] - m[2, 0]) / s]
    else:
        s = math.sqrt(1 + m[2, 2] - m[0, 0] - m[1, 1]) * 2
        q = [(m[0, 2] + m[2, 0]) / s, (m[1, 2] + m[2, 1]) / s, 0.25 * s, (m[1, 0] - m[0, 1]) / s]
    q = np.array(q)
    return q / np.linalg.norm(q)


class Skeleton:
    def __init__(self):
        cl = rw.read_dff(img.Img(os.path.join(GAME, 'models', 'gta3.img')).read('player.dff'))
        self.frames = cl.frames
        n = len(cl.frames)
        W = [None] * n
        for i, f in enumerate(cl.frames):
            m = np.eye(4)
            m[:3, :3] = f.rot
            m[3, :3] = f.pos
            W[i] = m @ W[f.parent] if f.parent >= 0 else m
        self.idx = {f.tag: i for i, f in enumerate(cl.frames) if f.tag >= 0}
        self.rest = {}       # joint -> rest orientation in ped space (3x3, rows = local axes)
        self.pos = {}        # joint -> rest position in ped space (body upright, origin at the root)
        self.local = {}      # joint -> rest local (3x3, 3)
        self.frame_name = {}
        for tag, i in self.idx.items():
            f = cl.frames[i]
            key = NAME.get(tag, 'toe_' + ('l' if tag == 2000 else 'r') if tag in (2000, 2001) else None)
            if key is None:
                continue
            self.rest[key] = W[i][:3, :3] @ C
            self.pos[key] = W[i][3, :3] @ C
            self.local[key] = (f.rot.copy(), f.pos.copy())
            self.frame_name[key] = f.name
        self.parent = {}
        for key in self.rest:
            p = cl.frames[self.idx[TAG[key] if key in TAG else TOE_TAG[key[-1]]]].parent
            self.parent[key] = NAME.get(cl.frames[p].tag) if p >= 0 else None
        self.dir0 = {}       # aimed joints: rest direction to the child joint (ped space)
        for key in TAG:
            kind, side = key.split('_') if '_' in key else (key, '')
            if kind in CHILD:
                ch = 'toe_' + side if CHILD[kind] == 'toe' else CHILD[kind] + '_' + side
                d = self.pos[ch] - self.pos[key]
                self.dir0[key] = d / np.linalg.norm(d)
        self.seg = {k: np.linalg.norm(self.local[k][1]) for k in self.local}


SK = None


def skel():
    global SK
    if SK is None:
        SK = Skeleton()
    return SK


def solve(pose):
    """pose -> {joint: accumulated rotation G (ped space)}, {joint: local 3x3 for the game}"""
    S = skel()
    G, L = {}, {}
    for j in ORDER:
        kind, side = j.split('_') if '_' in j else (j, '')
        p = S.parent[j]
        Gp = G[p] if p else np.eye(3)
        v = pose.get(j)
        if kind in AIM and v is not None:
            ref = G['chest'] if kind in ('arm', 'fore', 'hand') else G['spine']
            t = np.asarray(v[:3], float)
            if not (len(v) > 4 and v[4]):                        # 5th item true: direction given in ped space
                t = t @ ref                                        # target direction, ped space
            t = t @ Gp.T                                           # into the parent's rest-aligned frame
            t /= np.linalg.norm(t)
            R = from_to(S.dir0[j], t)
            if len(v) > 3 and v[3]:
                R = R @ axis_angle(t, math.radians(v[3]))
        else:
            R = euler(v) if v is not None else np.eye(3)
        G[j] = R @ Gp
        W0j = S.rest[j]
        if p:
            L[j] = W0j @ R @ S.rest[p].T
        else:
            L[j] = W0j @ R
    return G, L


def positions(pose, origin=(0, 0, 0)):
    """world positions (ped space, origin = ped origin) of every joint plus toes and finger tips"""
    S = skel()
    G, _ = solve(pose)
    P = {'root': np.asarray(origin, float) + S.pos['root']}
    for j in ORDER[1:] + ['toe_l', 'toe_r']:
        p = S.parent[j]
        P[j] = P[p] + (S.pos[j] - S.pos[p]) @ G[p]          # rest offset, carried by the parent's rotation
    for side in 'lr':                                            # finger tip: 6 cm past the finger joint
        P['tip_' + side] = P['fing_' + side] + 0.06 * (S.pos['fing_' + side] - S.pos['hand_' + side]) / \
            np.linalg.norm(S.pos['fing_' + side] - S.pos['hand_' + side]) @ G['fing_' + side]
    return P


# ---------------------------------------------------------------- key poses and splines
def P(base, **over):
    d = dict(base)
    d.update(over)
    return d


def both(**kw):
    """arm_l=(...) style keys given once for the left side, mirrored to the right:
    aimed joints flip x (and twist), torso-type joints flip ry and rz."""
    out = {}
    for k, v in kw.items():
        kind = k
        out[kind + '_l'] = v
        if kind in AIM:
            r = (-v[0], v[1], v[2]) + ((-v[3],) if len(v) > 3 else ()) + tuple(v[4:])
        else:
            r = (v[0], -v[1] if len(v) > 1 else 0, -v[2] if len(v) > 2 else 0)
        out[kind + '_r'] = r
    return out


def vec(pose, keys):
    out = []
    for k in keys:
        v = pose.get(k)
        kind = k.split('_')[0]
        if kind in AIM:
            v = tuple(v) + (0,) * (5 - len(v))
            d = np.asarray(v[:3], float)
            out += list(d / np.linalg.norm(d)) + [v[3], 1.0 if v[4] else 0.0]
        else:
            out += list((tuple(v) if v is not None else ()) + (0, 0, 0))[:3]
    return np.array(out, float)


def unvec(x, keys):
    pose, i = {}, 0
    for k in keys:
        if k.split('_')[0] in AIM:
            pose[k] = tuple(x[i:i + 4]) + (x[i + 4] > 0.5,)
            i += 5
        else:
            pose[k] = tuple(x[i:i + 3])
            i += 3
    return pose


class Track:
    """Key poses of some joints over time, Catmull-Rom interpolated.
    loop: the last key time is the period (its pose = the first); `shift` moves the cycle
    in time (evaluated at t + shift) so limbs can run out of phase."""

    def __init__(self, keys, loop=False, shift=0.0):
        self.times = [t for t, _ in keys]
        self.loop = loop
        self.shift = shift
        self.dur = self.times[-1]
        poses = [p for _, p in keys]
        self.jkeys = [j for j in ORDER if any(j in p for p in poses)]
        for p in poses:
            missing = [j for j in self.jkeys if j not in p]
            assert not missing, f'joints missing in a key: {missing}'
        for j in self.jkeys:
            if j.split('_')[0] in AIM:
                flags = {bool(len(p[j]) > 4 and p[j][4]) for p in poses}
                assert len(flags) == 1, f'{j}: mixes body-frame and world directions'
        self.vals = [vec(p, self.jkeys) for p in poses]

    def at(self, t):
        T, V = self.times, self.vals
        n = len(T)
        if self.loop:
            t = (t + self.shift) % self.dur
        t = min(max(t, T[0]), T[-1])
        i = max(k for k in range(n - 1) if T[k] <= t) if t < T[-1] else n - 2
        t0, t1 = T[i], T[i + 1]
        f = (t - t0) / (t1 - t0) if t1 > t0 else 0.0

        def tangent(k):
            if self.loop:
                kp = k - 1 if k > 0 else n - 2
                kn = k + 1 if k < n - 1 else 1
                tp = T[kp] - (self.dur if k == 0 else 0)
                tn = T[kn] + (self.dur if k == n - 1 else 0)
            else:
                if k == 0 or k == n - 1:
                    return np.zeros_like(V[0])
                kp, kn, tp, tn = k - 1, k + 1, T[k - 1], T[k + 1]
            return (V[kn] - V[kp]) / (tn - tp)

        h = t1 - t0
        m0, m1 = tangent(i) * h, tangent(i + 1) * h
        f2, f3 = f * f, f * f * f
        x = (2 * f3 - 3 * f2 + 1) * V[i] + (f3 - 2 * f2 + f) * m0 + (-2 * f3 + 3 * f2) * V[i + 1] + (f3 - f2) * m1
        return unvec(x, self.jkeys)


CHILD_OF = {'arm': 'fore', 'fore': 'hand', 'hand': 'fing', 'thigh': 'calf', 'calf': 'foot', 'foot': 'toe'}


def is_world(v):
    return v is not None and len(v) > 4 and bool(v[4])


def unify(keys, base):
    """a limb given in ped space in some keys and in the body's frame in others: give it in
    ped space everywhere (the body-frame keys are converted through their own pose)"""
    keys = [(t, dict(p)) for t, p in keys]
    for j in ORDER:
        if j.split('_')[0] not in AIM:
            continue
        flags = {is_world(p.get(j)) for _, p in keys if p.get(j) is not None}
        if len(flags) < 2:
            continue
        kind, side = j.split('_')
        child = ('toe_' if CHILD_OF[kind] == 'toe' else CHILD_OF[kind] + '_') + side
        for t, p in keys:
            if not is_world(p.get(j)):
                pos = positions(dict(base, **p))
                d = pos[child] - pos[j]
                p[j] = tuple(d / np.linalg.norm(d)) + (0, True)
    return keys


class Clip:
    def __init__(self, name, keys=None, loop=False, dur=None, tracks=(), base=None, root=None, env=None, centre=(0, 0, 0),
                 fix=None):
        """keys: [(t, pose)] (one track); or tracks: [Track] layered in order over `base`.
        loop: cyclic animation. root: None, [(t, xyz)] or callable(clip) -> [(t, xyz)].
        env/centre: what the preview draws around it."""
        self.name = name
        self.loop = loop
        self.tracks = list(tracks)
        if keys:
            self.tracks.insert(0, Track(unify(keys, base or {}), loop))
        self.dur = dur if dur is not None else self.tracks[0].dur
        self.base = base or {}
        self.root = root
        self.env = env
        self.centre = centre
        self.fix = fix          # callable(t, pose) -> pose: limbs solved per frame (hands/feet held in place)
        self._root = None

    def at(self, t):
        pose = dict(self.base)
        for tr in self.tracks:
            pose.update(tr.at(t))
        if self.fix:
            pose = self.fix(t, pose)
        return pose

    def sample_times(self):
        n = max(2, int(round(self.dur * FPS)) + 1)
        return [self.dur * k / (n - 1) for k in range(n)]

    def root_curve(self):
        if self._root is None:
            r = self.root(self) if callable(self.root) else self.root
            self._root = [(t, np.asarray(p, float)) for t, p in (r or [])]
        return self._root

    def to_anim(self):
        S = skel()
        seqs = {j: [] for j in ORDER}
        prev = {}
        for t in self.sample_times():
            _, L = solve(self.at(t))
            for j in ORDER:
                q = quat(L[j])
                if j in prev and np.dot(q, prev[j]) < 0:
                    q = -q
                prev[j] = q
                seqs[j].append((t, q, None))
        return ifp.Anim(self.name, [ifp.Seq(S.frame_name[j], TAG[j], seqs[j]) for j in ORDER])


def root_at(curve, t):
    if not curve:
        return np.zeros(3)
    if t <= curve[0][0]:
        return curve[0][1]
    for (t0, p0), (t1, p1) in zip(curve, curve[1:]):
        if t <= t1:
            return p0 + (p1 - p0) * ((t - t0) / (t1 - t0) if t1 > t0 else 0)
    return curve[-1][1]


GRIP = ('hand_l', 'fing_l', 'hand_r', 'fing_r')       # the palms
SOLE_R = ('foot_r', 'toe_r')
SOLE_L = ('foot_l', 'toe_l')


def planted(clip, points, t_from=0.0, t_to=None, start=(0, 0, 0)):
    """root curve that keeps the mean of `points` still in the world, from root = start at t_from"""
    t_to = clip.dur if t_to is None else t_to
    out, ref = [], None
    for t in clip.sample_times():
        if t < t_from - 1e-9 or t > t_to + 1e-9:
            continue
        p = positions(clip.at(t))
        m = np.mean([p[k] for k in points], axis=0)
        if ref is None:
            ref = m + np.asarray(start, float)
        out.append((t, ref - m))
    return out


def grip_point(pose):
    p = positions(pose)
    return np.mean([p[k] for k in GRIP], axis=0)


def sole_height(pose, side='r'):
    p = positions(pose)
    return min(p['foot_' + side][2], p['toe_' + side][2])


# ================================================================ poses
W = True     # 5th item of a limb direction: given in ped space (world) instead of the body's frame


def arms(arm, fore, hand, **kw):
    return both(arm=arm, fore=fore, hand=hand, **kw)


def legs(thigh, calf, foot, **kw):
    return both(thigh=thigh, calf=calf, foot=foot, **kw)


ZERO_TORSO = dict(root=(0, 0, 0), pelvis=(0, 0, 0), spine=(0, 0, 0), chest=(0, 0, 0), neck=(0, 0, 0), head=(0, 0, 0),
                  **both(clav=(0, 0, 0), fing=(0, 0, 0)))
# standing, relaxed: arms hang slightly out, a little elbow bend
STAND = dict(ZERO_TORSO, **arms((-0.16, 0.02, -1), (-0.06, 0.18, -1), (-0.05, 0.12, -1)),
             **legs((-0.03, 0.0, -1), (0, -0.04, -1), (0, 1, -0.55)))

# ---------------------------------------------------------------- swimming (surface)
# Surface offsets: how far the ped origin sits below the water (src/swim.cpp kOff*).
OFF_TREAD, OFF_BREAST, OFF_CRAWL = 0.40, 0.24, 0.20

STREAM_ARMS = arms((-0.07, 0.05, 1), (-0.03, 0.04, 1), (-0.01, 0.02, 1))           # arms forward, hands together
LEGS_TOGETHER = legs((-0.03, -0.04, -1), (0, -0.05, -1), (0, -0.35, -1))           # legs long, toes pointed


def tread():
    """treading water: bicycle legs out of phase, hands sculling in figure eights,
    the head looking around a little; two different halves so the loop is not obvious"""
    body = Track([(0.0, dict(root=(-9, 0, 0), chest=(4, 0, 0), neck=(6, 0, 0), head=(4, 0, 0))),
                  (0.8, dict(root=(-11, 1.5, 0), chest=(5, 0, 4), neck=(7, 0, 8), head=(4, 0, 6))),
                  (1.6, dict(root=(-8, 0, 0), chest=(4, 0, 0), neck=(5, 0, 0), head=(3, 0, 0))),
                  (2.4, dict(root=(-10, -1.5, 0), chest=(4, 0, -5), neck=(8, 0, -10), head=(4, 0, -6))),
                  (3.2, dict(root=(-9, 0, 0), chest=(4, 0, 0), neck=(6, 0, 0), head=(4, 0, 0)))], loop=True)
    out_ = arms((-0.82, 0.35, -0.45), (-0.93, 0.33, -0.12), (-0.9, 0.42, -0.05), clav=(0, 4, 0))
    in_ = arms((-0.7, 0.55, -0.45), (-0.38, 0.92, -0.1), (-0.2, 0.97, -0.08), clav=(0, 2, 0))
    out2 = arms((-0.8, 0.3, -0.5), (-0.95, 0.28, -0.16), (-0.92, 0.38, -0.1), clav=(0, 5, 0))
    in2 = arms((-0.72, 0.5, -0.5), (-0.42, 0.9, -0.14), (-0.25, 0.96, -0.1), clav=(0, 1, 0))
    hands = Track([(0.0, out_), (0.8, in_), (1.6, out2), (2.4, in2), (3.2, out_)], loop=True)
    leg = [(0.0, dict(thigh_l=(-0.12, 0.72, -0.68), calf_l=(-0.06, -0.3, -0.95), foot_l=(-0.05, 0.5, -0.85))),
           (0.55, dict(thigh_l=(-0.16, 0.42, -0.9), calf_l=(-0.16, 0.22, -0.96), foot_l=(-0.2, 0.25, -0.95))),
           (1.1, dict(thigh_l=(-0.08, 0.1, -0.99), calf_l=(-0.04, -0.18, -0.98), foot_l=(0, 0.15, -0.99))),
           (1.6, dict(thigh_l=(-0.12, 0.72, -0.68), calf_l=(-0.06, -0.3, -0.95), foot_l=(-0.05, 0.5, -0.85)))]
    left = Track(leg, loop=True)
    right = Track([(t, {k[:-1] + 'r': (-v[0],) + tuple(v[1:]) for k, v in p.items()}) for t, p in leg], loop=True, shift=0.8)
    return Clip('va_boiar', loop=True, dur=3.2, tracks=[body, hands, left, right], base=ZERO_TORSO,
                env=('agua', OFF_TREAD))


def breast():
    """breaststroke: out-sweep, high-elbow in-sweep with the breath, hands shoot forward
    as the frog kick drives, then a long glide"""
    glide = dict(ZERO_TORSO, root=(-84, 0, 0), neck=(-14, 0, 0), **STREAM_ARMS, **LEGS_TOGETHER)
    k1 = P(glide, root=(-81, 0, 0), neck=(-8, 0, 0),
           **arms((-0.55, 0.12, 0.83), (-0.52, 0.25, 0.82), (-0.45, 0.32, 0.83)))
    k2 = P(glide, root=(-71, 0, 0), chest=(6, 0, 0), neck=(18, 0, 0), head=(8, 0, 0),
           **arms((-0.82, 0.42, 0.38), (-0.15, 0.95, 0.27), (0.12, 0.95, 0.2), clav=(0, 8, 0)),
           **legs((-0.1, 0.2, -0.97), (-0.15, -0.55, -0.8), (-0.3, -0.2, -0.93)))
    k3 = P(glide, root=(-67, 0, 0), chest=(8, 0, 0), neck=(26, 0, 0), head=(10, 0, 0),
           **arms((-0.52, 0.8, -0.12), (0.55, 0.52, 0.62), (0.35, 0.3, 0.88), clav=(0, 10, 0)),
           **legs((-0.28, 0.38, -0.88), (-0.42, -0.8, 0.42), (-0.88, -0.15, 0.45)))
    k4 = P(glide, root=(-76, 0, 0), chest=(2, 0, 0), neck=(2, 0, 0),
           **arms((-0.12, 0.25, 0.96), (-0.05, 0.2, 0.98), (0, 0.1, 1)),
           **legs((-0.42, 0.2, -0.88), (-0.55, 0.0, -0.84), (-0.82, -0.1, -0.55)))
    k5 = P(glide, root=(-84, 0, 0), neck=(-12, 0, 0))
    return Clip('va_peito', [(0.0, glide), (0.2, k1), (0.4, k2), (0.55, k3), (0.7, k4), (0.88, k5), (1.2, glide)],
                loop=True, env=('agua', OFF_BREAST))


def crawl():
    """front crawl: body rolls with each stroke, high-elbow recovery, breath to the right
    once per cycle, six-beat flutter kick"""
    roll = Track([(0.0, dict(root=(-88, 0, 34))), (0.25, dict(root=(-86, 0, 0))), (0.5, dict(root=(-88, 0, -34))),
                  (0.75, dict(root=(-86, 0, 0))), (1.0, dict(root=(-88, 0, 34)))], loop=True, shift=-0.22)
    head = Track([(0.0, dict(neck=(-14, 0, 0), head=(-4, 0, 0))), (0.12, dict(neck=(-10, 0, -30), head=(-2, 0, -20))),
                  (0.22, dict(neck=(-6, 0, -48), head=(0, 0, -30))), (0.32, dict(neck=(-8, 0, -44), head=(0, 0, -26))),
                  (0.45, dict(neck=(-14, 0, 0), head=(-4, 0, 0))), (1.0, dict(neck=(-14, 0, 0), head=(-4, 0, 0)))], loop=True)
    arm = [(0.00, dict(arm_l=(-0.12, 0.15, 0.98), fore_l=(-0.08, 0.22, 0.97), hand_l=(-0.05, 0.32, 0.95), clav_l=(0, 4, 0))),
           (0.15, dict(arm_l=(-0.15, 0.45, 0.88), fore_l=(-0.05, 0.85, 0.5), hand_l=(0, 0.92, 0.38), clav_l=(0, 0, 0))),
           (0.30, dict(arm_l=(-0.12, 0.98, 0.15), fore_l=(0.15, 0.75, -0.65), hand_l=(0.1, 0.5, -0.86), clav_l=(0, -2, 0))),
           (0.45, dict(arm_l=(-0.22, 0.4, -0.9), fore_l=(-0.2, 0.15, -0.97), hand_l=(-0.25, -0.1, -0.96), clav_l=(0, 0, 0))),
           (0.56, dict(arm_l=(-0.45, -0.28, -0.85), fore_l=(-0.32, 0.1, -0.94), hand_l=(-0.2, 0.25, -0.95), clav_l=(0, 8, 0))),
           (0.72, dict(arm_l=(-0.8, -0.55, 0.2), fore_l=(-0.25, 0.5, 0.83), hand_l=(-0.1, 0.6, 0.79), clav_l=(0, 14, 0))),
           (0.88, dict(arm_l=(-0.35, -0.12, 0.93), fore_l=(-0.1, 0.32, 0.94), hand_l=(-0.05, 0.42, 0.9), clav_l=(0, 8, 0))),
           (1.00, dict(arm_l=(-0.12, 0.15, 0.98), fore_l=(-0.08, 0.22, 0.97), hand_l=(-0.05, 0.32, 0.95), clav_l=(0, 4, 0)))]
    mirror = lambda keys: [(t, {k[:-1] + 'r': ((-v[0],) + tuple(v[1:]) if k.split('_')[0] in AIM else (v[0], -v[1], -v[2]))
                                for k, v in p.items()}) for t, p in keys]
    la, ra = Track(arm, loop=True), Track(mirror(arm), loop=True, shift=0.5)
    kick = [(0.0, dict(thigh_l=(-0.04, -0.06, -1), calf_l=(0, -0.2, -0.98), foot_l=(0, -0.45, -0.89))),
            (0.1667, dict(thigh_l=(-0.04, 0.24, -0.97), calf_l=(0, 0.08, -1), foot_l=(0, -0.35, -0.94))),
            (0.3333, dict(thigh_l=(-0.04, -0.06, -1), calf_l=(0, -0.2, -0.98), foot_l=(0, -0.45, -0.89)))]
    ll, rl = Track(kick, loop=True), Track(mirror(kick), loop=True, shift=0.1667)
    return Clip('va_crawl', loop=True, dur=1.0, tracks=[roll, head, la, ra, ll, rl],
                base=dict(ZERO_TORSO, chest=(0, 0, 0)), env=('agua', OFF_CRAWL))


# ---------------------------------------------------------------- swimming (under water)
def dive():
    """duck dive from the surface: pike at the hips, legs lift, slide down head first"""
    k0 = dict(ZERO_TORSO, root=(-80, 0, 0), neck=(-10, 0, 0), **STREAM_ARMS, **LEGS_TOGETHER)
    k1 = P(k0, root=(-128, 0, 0), neck=(-18, 0, 0),
           **arms((-0.1, 0.25, 0.96), (-0.05, 0.2, 0.98), (0, 0.15, 0.99)),
           **legs((-0.04, 0.78, -0.62), (0, 0.15, -0.99), (0, -0.2, -0.98)))
    k2 = P(k0, root=(-160, 0, 0), neck=(-14, 0, 0),
           **legs((-0.03, 0.3, -0.95), (0, -0.05, -1), (0, -0.4, -0.92)))
    k3 = P(k0, root=(-122, 0, 0), neck=(-12, 0, 0))
    return Clip('va_mergulho', [(0.0, k0), (0.28, k1), (0.6, k2), (1.0, k3)], env=('agua', 1.0))


def under():
    """under water: long pull to the thighs, glide, hands slide back up, frog kick"""
    k0 = dict(ZERO_TORSO, root=(-90, 0, 0), neck=(-12, 0, 0), **STREAM_ARMS, **LEGS_TOGETHER)
    k1 = P(k0, **arms((-0.72, 0.35, 0.6), (-0.32, 0.9, 0.3), (-0.1, 0.95, 0.28)))
    k2 = P(k0, **arms((-0.25, 0.3, -0.92), (-0.12, 0.08, -0.99), (-0.05, -0.15, -0.99)),
           **legs((-0.03, 0.22, -0.97), (0, 0.05, -1), (0, -0.3, -0.95)))
    k3 = P(k0, **arms((-0.13, 0.1, -0.99), (-0.08, 0.05, -1), (-0.04, 0.0, -1)))
    k4 = P(k0, neck=(-4, 0, 0), **arms((-0.38, 0.85, 0.36), (0.28, 0.42, 0.86), (0.2, 0.25, 0.95)),
           **legs((-0.25, 0.5, -0.83), (-0.42, -0.75, 0.5), (-0.85, -0.15, 0.5)))
    k5 = P(k0, **arms((-0.1, 0.2, 0.98), (-0.05, 0.15, 0.99), (0, 0.1, 1)),
           **legs((-0.42, 0.2, -0.88), (-0.55, 0.0, -0.84), (-0.82, -0.1, -0.55)))
    return Clip('va_submerso', [(0.0, k0), (0.25, k1), (0.5, k2), (0.8, k3), (1.05, k4), (1.22, k5), (1.4, k0)],
                loop=True, env=('agua', 1.5))


def glide():
    """hovering under water: body tilted, hands sculling in front, slow flutter"""
    body = Track([(0.0, dict(root=(-62, 0, 0), neck=(22, 0, 0), head=(6, 0, 0))),
                  (1.2, dict(root=(-58, 2, 0), neck=(20, 0, 5), head=(6, 0, 3))),
                  (2.4, dict(root=(-62, 0, 0), neck=(22, 0, 0), head=(6, 0, 0)))], loop=True)
    a = arms((-0.72, 0.62, -0.25), (-0.85, 0.5, 0.1), (-0.8, 0.55, 0.15))
    b = arms((-0.62, 0.72, -0.25), (-0.35, 0.92, 0.1), (-0.2, 0.96, 0.15))
    hands = Track([(0.0, a), (0.6, b), (1.2, a)], loop=True)
    kick = [(0.0, dict(thigh_l=(-0.05, 0.25, -0.97), calf_l=(0, -0.25, -0.97), foot_l=(0, -0.3, -0.95))),
            (0.6, dict(thigh_l=(-0.05, 0.02, -1), calf_l=(0, 0.05, -1), foot_l=(0, -0.2, -0.98))),
            (1.2, dict(thigh_l=(-0.05, 0.25, -0.97), calf_l=(0, -0.25, -0.97), foot_l=(0, -0.3, -0.95)))]
    mirror = [(t, {k[:-1] + 'r': (-v[0],) + tuple(v[1:]) for k, v in p.items()}) for t, p in kick]
    return Clip('va_deslize', loop=True, dur=2.4, tracks=[body, hands, Track(kick, loop=True), Track(mirror, loop=True, shift=0.6)],
                base=ZERO_TORSO, env=('agua', 1.5))


# ---------------------------------------------------------------- climbing
# Ledge frame of every climbing clip: the ped faces +y, the wall face is at y = EDGE, the top
# at z = TOP, both relative to the ped origin while hanging (src/climb.cpp reads them from the
# "pegada" line of va_anims_root.txt).
HAND_W = (0, 1, -0.12, 0, W)              # palms flat on the top, fingers pointing over it
FOOT_FLAT = (0, 0.87, -0.5, 0, W)         # foot as when standing
HANG = dict(ZERO_TORSO, root=(0, 0, 0), chest=(0, 0, 0), neck=(18, 0, 0), head=(8, 0, 0),
            **arms((-0.2, 0.62, 0.76), (-0.06, 0.62, 0.78), HAND_W, clav=(0, 16, 0)),
            **legs((-0.05, 0.15, -0.99), (-0.02, 0.12, -0.99), (0, 0.5, -0.87)))
SOLE_OFF = None


def ledge():
    g = grip_point(HANG)
    return g[1] - 0.04, g[2] - 0.025          # wall face 4 cm behind the palms, top under the palms


def contact(pose, side):
    """height of the sole of one foot over the ground it stands on (ped-origin relative)"""
    global SOLE_OFF
    if SOLE_OFF is None:
        SOLE_OFF = -FEET_OFFSET - positions(STAND)['toe_l'][2]
    return positions(pose)['toe_' + side][2] + SOLE_OFF


def ankle_height():
    """ankle over the ground when standing (the origin stands FEET_OFFSET over it)"""
    return positions(STAND)['foot_l'][2] + FEET_OFFSET


def two_bone(a, target, l1, l2, hint):
    """directions of the two bones of a limb rooted at `a` reaching `target`, bending towards hint"""
    d = np.asarray(target, float) - a
    D = min(np.linalg.norm(d), l1 + l2 - 1e-4)
    dh = d / np.linalg.norm(d)
    k = (l1 * l1 - l2 * l2 + D * D) / (2 * D)
    h = math.sqrt(max(l1 * l1 - k * k, 0))
    n = np.asarray(hint, float) - np.dot(hint, dh) * dh
    n /= np.linalg.norm(n)
    mid = a + dh * k + n * h
    u, v = mid - a, a + dh * D - mid
    return tuple(u / np.linalg.norm(u)) + (0, W), tuple(v / np.linalg.norm(v)) + (0, W)


def bone_len(j, k):
    S = skel()
    return np.linalg.norm(S.pos[k] - S.pos[j])


def leg_ik(pose, side, root, ankle, hint=(0, 1, 0.6)):
    """thigh and calf (ped space) putting the ankle at `ankle`, the ped origin being at `root`"""
    hip = np.asarray(root, float) + positions(pose)['thigh_' + side]
    return two_bone(hip, ankle, bone_len('thigh_' + side, 'calf_' + side), bone_len('calf_' + side, 'foot_' + side), hint)


def arm_ik(pose, side, root, wrist, hint=None):
    """upper arm and forearm (ped space) putting the wrist (hand joint) at `wrist`"""
    sh = np.asarray(root, float) + positions(pose)['arm_' + side]
    hint = hint or ((-1, -0.7, -0.5) if side == 'l' else (1, -0.7, -0.5))
    return two_bone(sh, wrist, bone_len('arm_' + side, 'fore_' + side), bone_len('fore_' + side, 'hand_' + side), hint)


def spline(keys, t):
    """Catmull-Rom through [(t, xyz)] (zero speed at both ends)"""
    T = [k[0] for k in keys]
    V = [np.asarray(k[1], float) for k in keys]
    n = len(T)
    t = min(max(t, T[0]), T[-1])
    i = max(k for k in range(n - 1) if T[k] <= t) if t < T[-1] else n - 2
    h = T[i + 1] - T[i]
    f = (t - T[i]) / h

    def tan(k):
        return np.zeros(3) if k in (0, n - 1) else (V[k + 1] - V[k - 1]) / (T[k + 1] - T[k - 1])
    m0, m1 = tan(i) * h, tan(i + 1) * h
    f2, f3 = f * f, f * f * f
    return (2 * f3 - 3 * f2 + 1) * V[i] + (f3 - 2 * f2 + f) * m0 + (-2 * f3 + 3 * f2) * V[i + 1] + (f3 - f2) * m1


def hold_hands(pose, root, wrists):
    pose = dict(pose)
    for side in 'lr':
        pose['arm_' + side], pose['fore_' + side] = arm_ik(pose, side, root, wrists[side])
        pose['hand_' + side] = HAND_W
    return pose


def climb_env(shift=(0, 0, 0), base=-2.2, kind='chao'):
    e, t = ledge()
    return ('borda', e - shift[1], t - shift[2], t - shift[2] - 2.6, base - shift[2], kind)


def hang_idle():
    l0 = legs((-0.05, 0.15, -0.99), (-0.02, 0.12, -0.99), (0, 0.5, -0.87))
    sway = Track([(0.0, dict(root=(0, 0, 0), neck=(18, 0, 0), head=(8, 0, 0), **l0)),
                  (0.8, dict(root=(1.5, 0.8, 0), neck=(16, 0, 8), head=(8, 0, 5),
                             thigh_l=(-0.05, 0.2, -0.98), calf_l=(-0.02, 0.06, -1), foot_l=(0, 0.45, -0.89),
                             thigh_r=(0.05, 0.1, -0.99), calf_r=(0.02, 0.16, -0.99), foot_r=(0, 0.52, -0.85))),
                  (1.6, dict(root=(0, 0, 0), neck=(18, 0, 0), head=(8, 0, 0), **l0))], loop=True)
    return Clip('va_esc_pendurado', loop=True, dur=1.6, tracks=[sway], base=HANG,
                root=lambda c: planted(c, GRIP), env=climb_env())


def hang_wrists():
    p = positions(HANG)
    return {'l': p['hand_l'], 'r': p['hand_r']}


def pull_torsos():
    """torso and legs of the pull (the arms are solved to keep the hands on the ledge)"""
    legs_hang = legs((-0.05, 0.08, -1, 0, W), (-0.02, -0.04, -1, 0, W), (0, 0.55, -0.84, 0, W))
    h0 = P(HANG, **legs((-0.05, 0.15, -0.99), (-0.02, 0.12, -0.99), (0, 0.5, -0.87)))
    p1 = P(HANG, chest=(-4, 0, 0), neck=(12, 0, 0), head=(4, 0, 0), clav=None, **both(clav=(0, 6, 0)), **legs_hang)
    p2 = P(HANG, root=(-30, 0, 0), chest=(-8, 0, 0), neck=(24, 0, 0), head=(6, 0, 0), **both(clav=(0, 6, 0)),
           thigh_l=(-0.05, -0.02, -1, 0, W), calf_l=(-0.02, -0.1, -1, 0, W), foot_l=(0, 0.5, -0.87, 0, W),
           thigh_r=(0.05, 0.08, -1, 0, W), calf_r=(0.02, -0.15, -1, 0, W), foot_r=(0, 0.5, -0.87, 0, W))
    p3 = P(HANG, root=(-56, 0, 0), chest=(-4, 0, 0), neck=(34, 0, 0), head=(10, 0, 0), **both(clav=(0, -2, 0)),
           thigh_l=(-0.05, -0.08, -1, 0, W), calf_l=(-0.02, -0.12, -1, 0, W), foot_l=(0, 0.5, -0.87, 0, W),
           thigh_r=(0.05, 0.3, -0.95, 0, W), calf_r=(0.02, -0.45, -0.9, 0, W), foot_r=(0, 0.4, -0.92, 0, W))
    p1.pop('clav', None)
    return h0, p1, p2, p3


def pull_end_root(p3):
    """ped origin at the end of the pull: shoulders right over the hands, arms almost straight"""
    wr = hang_wrists()
    pos = positions(p3)
    reach = 0.97 * (bone_len('arm_l', 'fore_l') + bone_len('fore_l', 'hand_l'))
    sh = (pos['arm_l'] + pos['arm_r']) / 2
    w = (wr['l'] + wr['r']) / 2
    return np.array([0, w[1] - sh[1] + 0.03, w[2] + math.sqrt(reach ** 2 - 0.03 ** 2) - sh[2]])


def pull():
    h0, p1, p2, p3 = pull_torsos()
    R = [(0.0, (0, 0, 0)), (0.28, (0, -0.03, 0.42)), (0.5, (0, 0.06, 0.86)), (0.75, pull_end_root(p3))]
    wr = hang_wrists()
    clip = Clip('va_esc_puxar', [(0.0, h0), (0.28, p1), (0.5, p2), (0.75, p3)],
                root=lambda c: [(t, spline(R, t)) for t in c.sample_times()], env=climb_env(),
                fix=lambda t, pose: hold_hands(pose, spline(R, t), wr))
    clip.rkeys = R
    return clip


def end_of(clip):
    return clip.root_curve()[-1][1]


def stand(pull_clip):
    """step up: right foot onto the top (hands still pushing), rise over it while the left
    knee comes up and the left foot steps over the edge beside it, then stand"""
    e, top = ledge()
    shift = end_of(pull_clip)
    top_s, edge_s = top - shift[2], e - shift[1]
    wr = {k: v - shift for k, v in hang_wrists().items()}
    p3 = pull_clip.at(pull_clip.dur)
    ank = top_s + ankle_height()
    foot_r = np.array([0.1, edge_s + 0.26, ank])          # right ankle once the foot is on the top
    foot_l = np.array([-0.1, edge_s + 0.34, ank])         # left ankle at the end
    # body path: lean in, rise over the right foot, stand
    stand_pos = STAND
    r3 = (foot_r + foot_l) / 2 - (positions(stand_pos)['foot_l'] + positions(stand_pos)['foot_r']) / 2
    # The chest leans out over the hands, so a knee lifted straight up would pass through it:
    # the right knee comes up outside the right arm and the foot lands on the top beside the
    # right hand. The body moves over that foot, the left foot comes in, then the right foot
    # steps in under the body while it rises.
    foot_w = np.array([0.42, edge_s + 0.12, ank])          # right ankle on the top, beside the right hand
    R = [(0.0, (0, 0, 0)), (0.15, (0.02, 0.03, 0.02)), (0.3, (0.07, 0.08, 0.06)),
         (0.56, (0.12, foot_r[1] - 0.12, top_s + 0.72)), (0.84, r3)]
    sa = P(p3, root=(-53, -9, 0), foot_r=(0, 0.5, -0.87, 0, W))   # torso tilted left: the right hip goes up
    # right ankle path (solved per frame): out to the side and up along the wall, over the edge
    # beside the hand, down onto the top; later the short step in, under the body
    a0 = positions(p3)['foot_r']
    lift = [(0.0, tuple(a0)), (0.1, (0.28, edge_s - 0.24, top_s - 0.14)), (0.2, (0.46, edge_s - 0.08, ank + 0.07)),
            (0.26, (0.44, edge_s + 0.06, ank + 0.05)), (0.3, tuple(foot_w))]
    step_in = [(0.6, tuple(foot_w)), (0.7, (0.27, edge_s + 0.2, ank + 0.08)), (0.8, tuple(foot_r))]
    out_knee = np.array([0.9, 0.2, 0.35])               # knee out to the side, a little up
    hip0 = positions(p3)['thigh_r']
    knee0 = positions(p3)['calf_r'] - hip0               # the hanging leg's own bend, so t = 0 matches the pull

    def hint_at(k0, k1, f):
        h = np.asarray(k0, float) * (1 - f) + np.asarray(k1, float) * f
        return tuple(h / np.linalg.norm(h))
    # the left leg hangs (in the world, not along the leaning body) with the knee a little bent
    # against the wall until its knee comes up to step over the edge
    hang_l = dict(thigh_l=(-0.05, 0.1, -0.99, 0, W), calf_l=(-0.02, -0.18, -0.98, 0, W), foot_l=(0, 0.6, -0.8, 0, W))
    sa.update(hang_l)
    s1 = P(p3, root=(-50, -5, 0), chest=(-4, 0, 0), neck=(30, 0, 0), foot_r=FOOT_FLAT, **hang_l)
    s1 = hold_hands(s1, spline(R, 0.3), wr)
    s1['thigh_r'], s1['calf_r'] = leg_ik(s1, 'r', spline(R, 0.3), foot_r)
    s2 = P(s1, root=(-22, 0, 0), chest=(-2, 0, 0), neck=(12, 0, 0), head=(2, 0, 0),
           **arms((-0.3, 0.25, -0.92), (-0.12, 0.3, -0.95), (-0.08, 0.35, -0.93), clav=(0, 0, 0)),
           thigh_l=(-0.06, 0.66, -0.75), calf_l=(-0.02, -0.55, -0.83), foot_l=(0, 0.6, -0.8))
    s3 = P(STAND, root=(0, 0, 0), **arms((-0.2, 0.12, -0.97), (-0.08, 0.3, -0.95), (-0.05, 0.25, -0.97)),
           foot_r=FOOT_FLAT, foot_l=FOOT_FLAT)
    # left leg: knee up behind the wall, the foot over the edge, then down beside the right one
    s15 = P(s1, root=(-36, 0, 0), chest=(-3, 0, 0), neck=(20, 0, 0))
    s15['foot_l'] = (0, 0.5, -0.87, 0, W)
    s15['thigh_l'], s15['calf_l'] = leg_ik(s15, 'l', spline(R, 0.43), (-0.1, edge_s - 0.06, ank + 0.12))
    s2['foot_l'] = FOOT_FLAT                       # down on the top beside the right foot, and stays there
    s2['thigh_l'], s2['calf_l'] = leg_ik(s2, 'l', spline(R, 0.56), foot_l)

    def fix(t, pose):
        r = spline(R, t)
        if t <= 0.3 + 1e-9:
            pose = hold_hands(pose, r, wr)
        if 0 < t < 0.3:                    # the right foot comes up from hanging onto the top
            pose = dict(pose)
            k = min(t / 0.2, 1.0)
            pose['thigh_r'], pose['calf_r'] = leg_ik(pose, 'r', r, spline(lift, t),
                                                     hint=hint_at(knee0, out_knee, k * k * (3 - 2 * k)))
        if t >= 0.3 - 1e-9:                # planted beside the hand, then the step in under the body
            pose = dict(pose)
            k = min(max((t - 0.3) / 0.3, 0.0), 1.0)
            hint = hint_at(out_knee, (0.1, 1, 0.6), k * k * (3 - 2 * k))
            pose['thigh_r'], pose['calf_r'] = leg_ik(pose, 'r', r, spline(step_in, t), hint=hint)
            pose['foot_r'] = FOOT_FLAT
            # the right hand pushes on the right thigh, just behind the knee, while he rises over it
            w = min(max((t - 0.3) / 0.1, 0.0), 1.0) * min(max((0.75 - t) / 0.13, 0.0), 1.0)
            if w > 0:
                w = w * w * (3 - 2 * w)
                Pf = positions(pose, r)
                on_knee = Pf['calf_r'] + 0.22 * (Pf['thigh_r'] - Pf['calf_r']) / np.linalg.norm(Pf['thigh_r'] - Pf['calf_r'])
                on_knee = on_knee + np.array([0, 0, 0.07])
                pose['arm_r'], pose['fore_r'] = arm_ik(pose, 'r', r, Pf['hand_r'] + (on_knee - Pf['hand_r']) * w)
        if t >= 0.56 - 1e-9:               # the left foot is down beside the right one
            pose = dict(pose)
            pose['thigh_l'], pose['calf_l'] = leg_ik(pose, 'l', r, foot_l)
            pose['foot_l'] = FOOT_FLAT
        return pose
    clip = Clip('va_esc_subir', [(0.0, p3), (0.15, sa), (0.3, s1), (0.43, s15), (0.56, s2), (0.84, s3)],
                root=lambda c: [(t, spline(R, t)) for t in c.sample_times()], env=climb_env(shift), fix=fix)
    clip.top, clip.edge = top_s, edge_s
    return clip


def finish(stand_clip):
    s3 = stand_clip.at(stand_clip.dur)
    return Clip('va_esc_fim', [(0.0, s3), (0.26, STAND)], root=lambda c: planted(c, SOLE_L + SOLE_R))


def jump():
    """from standing: dip, jump with the arms reaching up, end hanging"""
    crouch = P(STAND, root=(-16, 0, 0), chest=(-6, 0, 0), neck=(10, 0, 0),
               **arms((-0.22, -0.45, -0.86), (-0.1, -0.2, -0.97), (-0.05, -0.1, -0.99)),
               **legs((-0.05, 0.62, -0.78), (0, -0.5, -0.87), (0, 0.85, -0.52)))
    up = P(STAND, root=(4, 0, 0), chest=(4, 0, 0), neck=(16, 0, 0), head=(6, 0, 0),
           **arms((-0.22, 0.45, 0.86), (-0.08, 0.45, 0.89), (-0.02, 0.5, 0.86), clav=(0, 14, 0)),
           **legs((-0.04, -0.05, -1), (0, -0.05, -1), (0, 0.3, -0.95)))
    return Clip('va_esc_pulo', [(0.0, STAND), (0.14, crouch), (0.32, up), (0.5, HANG)])


def jump_out():
    """from treading water: a strong kick and both arms reach up to the ledge"""
    t0 = tread().at(0.0)
    reach = P(HANG, root=(0, 0, 0), neck=(22, 0, 0), head=(8, 0, 0),
              **arms((-0.25, 0.45, 0.86), (-0.08, 0.45, 0.89), (-0.02, 0.5, 0.86), clav=(0, 16, 0)),
              **legs((-0.08, 0.35, -0.93), (-0.03, -0.35, -0.94), (0, 0.4, -0.92)))
    return Clip('va_saida_agua', [(0.0, t0), (0.3, reach), (0.6, HANG)])


# ---------------------------------------------------------------- vault (obstacles 0.5 - 1.2 m)
# Authored over a 1.0 m high, 0.4 m deep obstacle whose near face is VAULT_FACE ahead of the
# start; src/climb.cpp shifts the rise for other heights (VAULT_* lines of va_anims_root.txt).
VAULT_H, VAULT_FACE, VAULT_DEPTH = 1.0, 0.75, 0.4
VAULT_R = [(0.0, (0, 0, 0)), (0.15, (0, 0.45, 0.33)), (0.21, (0.04, 0.66, 0.5)), (0.32, (0.12, 1.05, 0.5)), (0.5, (0.04, 1.58, -0.04)),
           (0.62, (0, 1.85, -0.13)), (0.8, (0, 2.25, 0))]


def vault():
    """speed vault: the left hand on the top, the body tilts and the legs swing over together
    on the right side, land on the right foot and run on"""
    top = VAULT_H - FEET_OFFSET
    hand_at = np.array([-0.18, VAULT_FACE + 0.14, top + 0.05])
    run = dict(STAND, root=(-12, 0, 0), chest=(-2, 0, 0), neck=(6, 0, 0),
               arm_l=(-0.2, 0.42, -0.88), fore_l=(-0.05, 0.75, -0.66), hand_l=(-0.02, 0.7, -0.7),
               arm_r=(0.25, 0.15, -0.95), fore_r=(0.15, 0.6, -0.78), hand_r=(0.12, 0.6, -0.78),
               thigh_r=(0.05, 0.5, -0.86), calf_r=(0, -0.3, -0.95), thigh_l=(-0.05, -0.35, -0.94),
               calf_l=(0, -0.62, -0.79))
    plant = P(run, root=(-26, -8, 0), chest=(-4, 0, 0), neck=(14, 0, 0),
              arm_r=(0.4, 0.55, 0.0), fore_r=(0.45, 0.7, 0.45), hand_r=(0.45, 0.7, 0.45),
              thigh_l=(-0.05, -0.32, -0.95), calf_l=(0, -0.3, -0.95),
              thigh_r=(0.1, 0.97, -0.2), calf_r=(0, -0.7, -0.71), foot_r=(0, 0.95, 0.3))
    over = P(run, root=(-12, -58, 0), chest=(0, 4, 0), neck=(10, 25, 0), head=(0, 10, 0),
             arm_r=(0.9, 0.25, 0.3), fore_r=(0.85, 0.45, 0.3), hand_r=(0.8, 0.5, 0.3),
             thigh_l=(0.25, 0.88, -0.4), calf_l=(0.1, 0.1, -0.99), foot_l=(0, 0.9, -0.4),
             thigh_r=(0.3, 0.85, -0.43), calf_r=(0.12, 0.2, -0.97), foot_r=(0, 0.9, -0.4))
    tuck = P(over, root=(-18, -35, 0), neck=(12, 15, 0),
             thigh_l=(0.25, 0.4, -0.88), calf_l=(0.05, -0.92, -0.38), foot_l=(0, 0.2, -0.98),
             thigh_r=(0.3, 0.93, -0.18), calf_r=(0.12, -0.7, -0.7), foot_r=(0, 0.9, 0.0))
    land = P(run, root=(-14, -6, 0), chest=(-2, 0, 0), neck=(8, 0, 0),
             arm_l=(-0.45, 0.1, -0.2), fore_l=(-0.6, 0.4, 0.2), hand_l=(-0.6, 0.4, 0.2),
             arm_r=(0.5, 0.3, -0.5), fore_r=(0.4, 0.6, -0.3), hand_r=(0.4, 0.6, -0.3),
             thigh_r=(0.06, 0.4, -0.92), calf_r=(0, 0.1, -1), thigh_l=(-0.05, 0.3, -0.95), calf_l=(0, -0.7, -0.71))
    absorb = P(run, root=(-16, 0, 0), arm_l=(-0.3, 0.2, -0.85), fore_l=(-0.2, 0.6, -0.6), hand_l=(-0.2, 0.6, -0.6),
               arm_r=(0.25, 0.3, -0.9), fore_r=(0.1, 0.6, -0.7), hand_r=(0.1, 0.6, -0.7),
               thigh_r=(0.05, 0.45, -0.89), calf_r=(0, -0.35, -0.94), thigh_l=(-0.05, -0.15, -0.99),
               calf_l=(0, -0.55, -0.84))
    end = P(run, arm_l=(0.2, -0.35, -0.92), fore_l=(-0.08, 0.1, -0.99), hand_l=(-0.05, 0.1, -0.99),
            arm_r=(0.2, 0.42, -0.88), fore_r=(0.05, 0.75, -0.66), hand_r=(0.02, 0.7, -0.7),
            thigh_l=(-0.05, 0.5, -0.86), calf_l=(0, -0.3, -0.95), thigh_r=(0.05, -0.35, -0.94),
            calf_r=(0, -0.62, -0.79))
    end['arm_l'] = (-0.2, -0.35, -0.92)
    land_at = positions(land, spline(VAULT_R, 0.5))['foot_r'].copy()      # where the right foot lands
    land_at[2] = -FEET_OFFSET + ankle_height()

    def toward(Pf, j, child, aim, k):
        """the joint's current direction (ped space) eased towards `aim` by k"""
        now = Pf[child] - Pf[j]
        now = now / np.linalg.norm(now)
        aim = np.asarray(aim, float) / np.linalg.norm(aim)
        d = now * (1 - k) + aim * k
        return tuple(d / np.linalg.norm(d)) + (0, W)

    def fix(t, pose):
        r = spline(VAULT_R, t)
        if 0.05 <= t <= 0.46:                     # the left hand pushes on the top
            k = min(1.0, (t - 0.05) / 0.1, (0.46 - t) / 0.11)
            k = k * k * (3 - 2 * k)               # smooth reach in and out
            pose = dict(pose)
            Pf = positions(pose, r)
            free = Pf['hand_l']
            bend = Pf['fore_l'] - (Pf['arm_l'] + free) / 2         # the free elbow's own bend
            bend = bend / (np.linalg.norm(bend) + 1e-9)
            hint = bend * (1 - k) + np.array([-1, -0.4, 0.2]) / 1.095 * k
            pose['arm_l'], pose['fore_l'] = arm_ik(pose, 'l', r, free + (hand_at - free) * k, hint=tuple(hint))
            pose['hand_l'] = toward(Pf, 'hand_l', 'fing_l', (0, 1, -0.1), k)
        if 0.4 <= t <= 0.74:                      # right foot planted on landing, eased in and out
            k = min(1.0, (t - 0.4) / 0.1, (0.74 - t) / 0.1)
            k = k * k * (3 - 2 * k)
            pose = dict(pose)
            Pf = positions(pose, r)
            bend = Pf['calf_r'] - (Pf['thigh_r'] + Pf['foot_r']) / 2
            bend = bend / (np.linalg.norm(bend) + 1e-9)
            hint = bend * (1 - k) + np.array([0, 1, 0.2]) / 1.02 * k
            pose['thigh_r'], pose['calf_r'] = leg_ik(pose, 'r', r, Pf['foot_r'] + (land_at - Pf['foot_r']) * k,
                                                     hint=tuple(hint))
            pose['foot_r'] = toward(Pf, 'foot_r', 'toe_r', FOOT_FLAT[:3], k)
        return pose
    clip = Clip('va_salto_obst', [(0.0, run), (0.15, plant), (0.21, tuck), (0.32, over), (0.5, land), (0.62, absorb), (0.8, end)],
                root=lambda c: [(t, spline(VAULT_R, t)) for t in c.sample_times()],
                env=('obst', VAULT_FACE, VAULT_FACE + VAULT_DEPTH, top), fix=fix, centre=(0, 1.1, -0.3))
    return clip


# ---------------------------------------------------------------- output
# Surface swimming speeds at which each stroke plays at rate 1 (m/s): the game scales the
# playback rate by the actual speed (src/swim.cpp), so the hands do not slide in the water.
CYCLE_SPEED = {'va_peito': 2.0, 'va_crawl': 3.0, 'va_submerso': 1.7}
# animations whose root motion the mod applies (src/climb.cpp)
WITH_ROOT = ('va_esc_pendurado', 'va_esc_puxar', 'va_esc_subir', 'va_esc_fim', 'va_salto_obst')


def build():
    """every clip, in the order of src/anim.cpp kNames"""
    pl = pull()
    st = stand(pl)
    return [tread(), breast(), crawl(), dive(), under(), glide(), jump_out(), jump(), vault(),
            hang_idle(), pl, st, finish(st)]


def write(clips):
    anims = [c.to_anim() for c in clips]
    data = ifp.write_anpk(BLOCK, anims)
    os.makedirs(MOD, exist_ok=True)
    with open(OUT, 'wb') as f:
        f.write(data)
    edge, top = ledge()
    lines = ['# Vice Andreas: root motion and layout of va_anims.vaifp (generated by tools/anim/autor.py)',
             '# anim <name> <duration> <keys>, then "t x y z" (metres; x right, y forward, z up)',
             '# param <name> <value>: geometry the animations were authored for',
             'param pegada_frente %.4f' % edge,           # hanging: wall face ahead of the ped origin
             'param pegada_alto %.4f' % top,              # hanging: top of the ledge above the ped origin
             'param salto_altura %.4f' % VAULT_H,         # vault: obstacle height, near face, depth
             'param salto_face %.4f' % VAULT_FACE,
             'param salto_prof %.4f' % VAULT_DEPTH,
             'param salto_t_cima %.4f' % 0.15,           # vault: body over the obstacle from .. to, then lands
             'param salto_t_desce %.4f' % 0.40,
             'param salto_t_pouso %.4f' % 0.50,
             'param nivel_boiar %.4f' % -OFF_TREAD,       # ped origin relative to the water surface
             'param nivel_peito %.4f' % -OFF_BREAST,
             'param nivel_crawl %.4f' % -OFF_CRAWL]
    lines += ['param veloc_%s %.4f' % (k[3:], v) for k, v in CYCLE_SPEED.items()]
    for c in clips:
        if c.name not in WITH_ROOT:
            lines.append('anim %s %.4f 0' % (c.name, c.dur))
            continue
        r = c.root_curve()
        r = [(t, p - r[0][1]) for t, p in r]
        while len(r) > 64:                                     # src/anim.cpp keeps at most 64 keys
            r = r[::2] + ([r[-1]] if len(r) % 2 == 0 else [])
        lines.append('anim %s %.4f %d' % (c.name, c.dur, len(r)))
        lines += ['%.4f %.4f %.4f %.4f' % (t, *p) for t, p in r]
    with open(ROOT_OUT, 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    print('ok %s (%d animacoes, %d bytes)' % (OUT, len(anims), len(data)))
    print('ok %s' % ROOT_OUT)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--previews', action='store_true', help='also draw preview sheets into kit_previas/')
    a = ap.parse_args()
    clips = build()
    write(clips)
    if a.previews:
        import autor_previa as V
        V.sheets(clips[:6], os.path.join(PREV, 'anim_nado.png'), cols=8)
        V.sheets(clips[6:], os.path.join(PREV, 'anim_escalada.png'), cols=8)


if __name__ == '__main__':
    main()
