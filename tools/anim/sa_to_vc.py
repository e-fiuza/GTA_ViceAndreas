"""Convert San Andreas swim/climb animations to Vice City ANPK for Tommy.

Reads the user's own San Andreas install (anim.img -> swim.ifp, ped.ifp) and writes
modloader/ViceAndreas/va_anims.vaifp (anim block "vaswim") and va_anims_root.txt
(root motion per animation; the animations themselves carry no root translation,
the mod moves the player along this curve).

Conversion, matching bones by skin tag:
  * VC stores the conjugate of SA's quaternion: vc = (-x, -y, -z, w)
  * VC thighs hang from Spine, SA thighs from Pelvis: thigh' = thigh * conj(spine)
  * bones VC lacks are dropped (brows, jaw, Finger01, belly, breasts, SA toes)

Run with:  python -B tools/anim/sa_to_vc.py      (also checks itself against VC's own anims)
"""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', 'kit')]
import ifp  # noqa: E402
import img  # noqa: E402

GAME = os.environ.get('VA_JOGO') or os.path.normpath(os.path.join(HERE, '..', '..', '..'))
SA = os.environ.get('VA_SA') or os.path.normpath(os.path.join(GAME, '..', 'Grand Theft Auto San Andreas'))
MOD = os.environ.get('VA_MOD') or os.path.join(GAME, 'modloader', 'ViceAndreas')
OUT = os.path.join(MOD, 'va_anims.vaifp')
ROOT_OUT = os.path.join(MOD, 'va_anims_root.txt')
BLOCK = 'vaswim'

SWIM = ['Swim_Tread', 'Swim_Breast', 'SWIM_crawl', 'Swim_Dive_Under', 'Swim_Under', 'Swim_Glide', 'Swim_jumpout']
CLIMB = ['CLIMB_jump', 'CLIMB_jump_B', 'CLIMB_idle', 'CLIMB_Pull', 'CLIMB_Stand', 'CLIMB_Stand_finish', 'CLIMB_jump2fall']
VC_BONES = {0: 'Root', 1: 'Pelvis', 2: 'Spine', 3: 'Spine1', 4: 'Neck', 5: 'Head',
            21: 'Bip01 R Clavicle', 22: 'R UpperArm', 23: 'R Forearm', 24: 'R Hand', 25: 'R Finger',
            31: 'Bip01 L Clavicle', 32: 'L UpperArm', 33: 'L Forearm', 34: 'L Hand', 35: 'L Finger',
            41: 'L Thigh', 42: 'L Calf', 43: 'L Foot', 51: 'R Thigh', 52: 'R Calf', 53: 'R Foot'}
THIGHS = (41, 51)
SPINE = 2


def conj_keys(seq):
    return [(t, ifp.qconj(q), tr) for t, q, tr in seq.keys]


def fix_thigh(thigh, spine):
    """thigh * conj(spine), sampled at the union of both key times (VC convention keys)."""
    times = sorted({round(k[0], 6) for k in thigh.keys} | {round(k[0], 6) for k in spine.keys})
    tq = ifp.Seq(thigh.name, thigh.bone, thigh.keys)
    sq = ifp.Seq(spine.name, spine.bone, spine.keys)
    out = []
    for t in times:
        qt, _ = ifp.sample(tq, t)
        qs, _ = ifp.sample(sq, t)
        q = ifp.qmul(qt, ifp.qconj(qs))
        out.append((t, q / np.linalg.norm(q), None))
    return out


def convert(a, thigh_fix=True):
    """SA Anim -> (VC Anim without root translation, root motion [(t, xyz)])."""
    conv = {}
    for s in a.seqs:
        if s.bone in VC_BONES and s.keys:
            conv[s.bone] = ifp.Seq(VC_BONES[s.bone], s.bone, conj_keys(s))
    if thigh_fix and SPINE in conv:
        for b in THIGHS:
            if b in conv:
                conv[b].keys = fix_thigh(conv[b], conv[SPINE])
    root = []
    if 0 in conv:
        r = conv[0]
        root = [(t, tr) for t, q, tr in r.keys if tr is not None]
        r.keys = [(t, q, None) for t, q, tr in r.keys]
    seqs = [conv[b] for b in sorted(conv, key=lambda b: list(VC_BONES).index(b))]
    return ifp.Anim(a.name, seqs), root


def compare(vc, sa_conv, bones=None):
    """max angle (deg) between two anims over the VC anim's keys."""
    worst = 0.0
    for s in vc.seqs:
        if bones and s.bone not in bones:
            continue
        o = sa_conv.seq(s.bone)
        if o is None:
            continue
        for t, q, _ in s.keys:
            worst = max(worst, ifp.qangle(q, ifp.sample(o, t)[0]))
    return worst


def self_check(sa_ped, vc_ped):
    vc = {a.name.lower(): a for a in vc_ped}
    sa = {a.name.lower(): a for a in sa_ped}
    non_thigh = [b for b in VC_BONES if b not in THIGHS]
    r1 = compare(vc['run_left'], convert(sa['run_left'], thigh_fix=False)[0])
    r2 = compare(vc['bomber'], convert(sa['bomber'])[0], THIGHS)
    r3 = compare(vc['bomber'], convert(sa['bomber'])[0], non_thigh)
    print(f'check run_left (direct) {r1:.2f} deg, bomber thighs (fixed) {r2:.2f} deg, bomber other bones {r3:.2f} deg')
    assert r1 < 1.0 and r2 < 1.5 and r3 < 1.0, 'conversion does not reproduce Vice City data'


def load():
    _, swim = ifp.read_anp3(img.Img(os.path.join(SA, 'anim', 'anim.img')).read('swim.ifp'))
    _, ped = ifp.read_anp3(open(os.path.join(SA, 'anim', 'ped.ifp'), 'rb').read())
    _, vcped = ifp.read_anpk(open(os.path.join(GAME, 'anim', 'ped.ifp'), 'rb').read())
    return swim, ped, vcped


def main():
    swim, ped, vcped = load()
    self_check(ped, vcped)
    pick = {a.name: a for a in swim if a.name in SWIM}
    pick.update({a.name: a for a in ped if a.name in CLIMB})
    missing = [n for n in SWIM + CLIMB if n not in pick]
    assert not missing, f'missing in San Andreas files: {missing}'
    out, roots = [], {}
    for name in SWIM + CLIMB:
        va, root = convert(pick[name])
        assert len(va.seqs) == len(VC_BONES), f'{name}: {len(va.seqs)} bones'
        out.append(va)
        roots[name] = (va.duration(), root)
    data = ifp.write_anpk(BLOCK, out)
    blk, back = ifp.read_anpk(data)                     # re-read what we wrote
    assert blk == BLOCK and [a.name for a in back] == [a.name for a in out]
    for a, b in zip(out, back):
        assert compare(a, b) < 0.01
    open(OUT, 'wb').write(data)
    with open(ROOT_OUT, 'w') as f:
        f.write('# Vice Andreas: root motion of va_anims.vaifp (metres; y = forward, z = up)\n')
        for name, (dur, root) in roots.items():
            f.write(f'anim {name} {dur:.4f} {len(root)}\n')
            for t, p in root:
                f.write(f'{t:.4f} {p[0]:.4f} {p[1]:.4f} {p[2]:.4f}\n')
    for name, (dur, root) in roots.items():
        last = root[-1][1] if root else (0, 0, 0)
        print(f'{name:20s} {dur:5.3f}s  root keys {len(root):3d}  end ({last[0]:.3f},{last[1]:.3f},{last[2]:.3f})')
    print('ok', OUT, len(data), 'bytes;', ROOT_OUT)


if __name__ == '__main__':
    main()
