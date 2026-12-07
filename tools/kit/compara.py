"""Checks the game's body kit generator (src/kitgen.cpp) against the Python reference.

    1. in game, with Harness=1:  kit all        (writes %TEMP%\\kitmem_<car>.bin and kitgen_<car>.txt)
    2. python compara.py [car ...]

For each car, the Python pipeline (kit.build) runs on the very model the game had in
memory (memdump.car_from_memory) and every piece must match the C++ one: same parts
accepted, same frame, matrices and boxes of generated meshes within TOL, same
triangle counts.
"""
import glob, os, sys
import numpy as np
import memdump, kit

T = os.environ['TEMP']
TOL = 0.003      # 3 mm


def read_cpp(path):
    out = {}
    for line in open(path, encoding='ascii', errors='replace'):
        w = line.split()
        if not w or w[0] != 'peca':
            continue
        cat, part, frame, lib = int(w[1]), int(w[2]), w[3], w[4]
        m = np.array([float(x) for x in w[5:17]])
        box = tris = None
        if 'caixa' in w:
            k = w.index('caixa')
            box = np.array([float(x) for x in w[k + 1:k + 7]])
            tris = int(w[w.index('tris') + 1])
        out[(cat, part, '' if lib == '-' else lib)] = dict(frame=frame, m=m, box=box, tris=tris)
    return out


def m12(L):
    return np.concatenate([L[0, :3], L[1, :3], L[2, :3], L[3, :3]])


def compare(name, parts):
    cpp = read_cpp(os.path.join(T, f'kitgen_{name}.txt'))
    car = memdump.car_from_memory(memdump.read(os.path.join(T, f'kitmem_{name}.bin')))
    pieces, _ = kit.build(car, parts)
    py = {(p['cat'], p['part'], p['lib']): p for p in pieces}
    bad, worst = [], 0.0
    for k in sorted(set(py) | set(cpp)):
        tag = f"{kit.CAT_NAMES[k[0]]}/{k[1]}{'/' + k[2] if k[2] else ''}"
        if k not in cpp:
            bad.append(f'{tag}: so no Python')
            continue
        if k not in py:
            bad.append(f'{tag}: so no C++')
            continue
        a, b = py[k], cpp[k]
        if a['frame'] != b['frame'].lower():
            bad.append(f"{tag}: frame {a['frame']} x {b['frame']}")
            continue
        d = np.abs(m12(a['L']) - b['m']).max()
        if 'verts' in a:
            if b['box'] is None:
                bad.append(f'{tag}: sem malha no C++')
                continue
            box = np.concatenate([a['verts'].min(0), a['verts'].max(0)])
            d = max(d, np.abs(box - b['box']).max())
            if a['ntris'] != b['tris']:
                bad.append(f"{tag}: triangulos {a['ntris']} x {b['tris']}")
        worst = max(worst, d)
        if d > TOL:
            bad.append(f'{tag}: diferenca {d * 1000:.1f} mm')
    return len(py), len(cpp), worst, bad


def main():
    names = sys.argv[1:] or sorted(os.path.basename(p)[7:-4] for p in glob.glob(os.path.join(T, 'kitgen_*.txt')))
    parts = kit.library_parts()
    ok = 0
    for n in names:
        if not os.path.exists(os.path.join(T, f'kitmem_{n}.bin')):
            print(f'{n:10s} sem kitmem_{n}.bin')
            continue
        npy, ncpp, worst, bad = compare(n, parts)
        print(f"{n:10s} pecas py {npy:3d} c++ {ncpp:3d}  maior diferenca {worst * 1000:5.2f} mm  {'OK' if not bad else 'FALHOU'}")
        for b in bad[:12]:
            print('    ' + b)
        ok += not bad
    print(f'{ok}/{len(names)} carros iguais')


if __name__ == '__main__':
    main()
