"""Vice Andreas body-kit builder.

    python kit.py [--cars a,b,c] [--no-previews]

Reads the vehicle models the game actually loads plus SA's generic tuning
parts, fits every part on every eligible car, and writes to
modloader/ViceAndreas/pecas/:
    pecas_sa.vadff      converted SA parts (one atomic per part; RW clump)
    pecas.vatxd         textures used by the parts (renamed va_*; RW dictionary)
    encaixe.dat         per-car placements that passed the fit tests
(extensions are not .dff/.txd so Mod Loader does not treat them as game files)
and to ViceAndreas_src/kit_previas/: relatorio.csv + preview sheets.
"""
import argparse, os, csv, time
import numpy as np
import rw, cars, fit, preview, geom
from img import Img

OUT = os.path.join(cars.GAME, 'modloader', 'ViceAndreas', 'pecas')
PREV = os.path.join(cars.GAME, 'ViceAndreas_src', 'kit_previas')

# category -> list of (SA part name, display name)
CATALOG = {
    'aerofolio': [('spl_b_mar_m', 'Pro'), ('spl_b_bab_m', 'Win'), ('spl_b_bar_l', 'Drag'),
                  ('spl_b_bar_m', 'Alpha'), ('spl_b_bbb_m', 'Champ'), ('spl_b_bbr_l', 'Fury'),
                  ('spl_b_bbr_m', 'Race'), ('spl_b_mab_m', 'Worx')],
    'capo': [('bnt_b_sc_m', 'Entrada media'), ('bnt_b_sc_l', 'Entrada grande'),
             ('bnt_b_sc_p_m', 'Entrada dupla media'), ('bnt_b_sc_p_l', 'Entrada dupla grande')],
    'teto': [('rf_b_sc_r', 'Entrada de ar')],
}
FITTER = {'aerofolio': fit.fit_spoiler, 'capo': fit.fit_bonnet, 'teto': fit.fit_roof}
TEX_RENAME = {'vehiclegeneric256': 'va_generic256', 'vehiclegrunge256': 'va_grunge256',
              'vehiclelights128': 'va_lights128', 'vehicletyres128': 'va_tyres128'}


def convert_parts(sa):
    clump = rw.Clump()
    clump.frames.append(rw.Frame('va_pecas'))
    parts = {}
    used_tex = set()
    for cat, items in CATALOG.items():
        for name, _ in items:
            src = rw.read_dff(sa.read(name + '.dff'))
            fi, gi = src.atomic_named(name) or src.atomics[0]
            g = src.geometries[gi].copy()
            g.prelit = None
            for m in g.materials:
                if m.texture:
                    t = m.texture.lower()
                    m.texture = TEX_RENAME.get(t, t)
                    used_tex.add(t)
                m.mask = ''
            if g.normals is None:
                g.normals = vertex_normals(g)
            frame_idx = len(clump.frames)
            clump.frames.append(rw.Frame(name, parent=0))
            clump.atomics.append((frame_idx, len(clump.geometries)))
            clump.geometries.append(g)
            parts[name] = fit.Part(name, g)
    return clump, parts, used_tex


def vertex_normals(g):
    v = g.verts.astype(np.float64)
    t = g.tris[:, :3]
    fn = np.cross(v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]])
    n = np.zeros_like(v)
    for k in range(3):
        np.add.at(n, t[:, k], fn)
    n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
    return n.astype(np.float32)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cars')
    ap.add_argument('--no-previews', action='store_true')
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    os.makedirs(PREV, exist_ok=True)
    sa = Img(os.path.join(cars.SA, 'models', 'gta3.img'))
    clump, parts, used_tex = convert_parts(sa)
    open(os.path.join(OUT, 'pecas_sa.vadff'), 'wb').write(rw.write_dff(clump))
    satx = rw.read_txd(open(os.path.join(cars.SA, 'models', 'generic', 'vehicle.txd'), 'rb').read())
    open(os.path.join(OUT, 'pecas.vatxd'), 'wb').write(rw.write_txd({TEX_RENAME.get(t, t): satx[t] for t in sorted(used_tex)}))

    res = cars.FileResolver()
    eligible = cars.eligible_cars()
    if a.cars:
        want = a.cars.split(',')
        eligible = [d for d in eligible if d['model'] in want]
    lines = ['# Vice Andreas - encaixe das pecas (gerado por tools/kit/kit.py, nao editar)',
             '# carro <modelo> <assinatura>',
             '# peca <categoria> <nome> <frame> <12 numeros: right up at pos>']
    report = []
    sheets = {cat: ([], []) for cat in CATALOG}
    t0 = time.time()
    for d in eligible:
        try:
            car, path = cars.load_car(res, d)
        except Exception as e:
            print(f"{d['model']}: erro ao ler ({e})")
            continue
        top = fit.TopMap(car)
        lines.append(f"carro {d['model']} {car.signature()}")
        base_layer = (car.tris, preview.mat_colors(car.mats))
        n_ok = 0
        for cat, items in CATALOG.items():
            fitted = []
            for name, label in items:
                r, frame = FITTER[cat](car, top, parts[name])
                report.append(dict(carro=d['model'], categoria=cat, peca=name, ok=int(r['ok']), motivo=r.get('why', ''),
                                   folga_mm=round(r.get('gap', 0) * 1000), afundado_mm=round(r.get('sink', 0) * 1000),
                                   penetra_mm=round(r.get('pen', 0) * 1000), frame=frame if r['ok'] else ''))
                if r['ok']:
                    L = fit.to_frame_local(car, r['M'], frame)
                    nums = ' '.join(f"{x:.5f}" for x in np.concatenate([L[0, :3], L[1, :3], L[2, :3], L[3, :3]]))
                    lines.append(f"peca {cat} {name} {frame} {nums}")
                    fitted.append((name, r['M']))
                    n_ok += 1
            if not a.no_previews and fitted:
                layers = [base_layer]
                # show the first fitted part of the category on the car, the rest on the side sheet
                for name, M in fitted[:1]:
                    p = parts[name]
                    pt = geom.transform(p.verts, M)[p.geo.tris[:, :3]]
                    layers.append((pt, np.tile(preview.PART, (len(pt), 1))))
                view = 'tras34' if cat == 'aerofolio' else 'frente34'
                im = preview.render(layers, view, cell=0.012, size=(380, 250))
                sheets[cat][0].append(im)
                sheets[cat][1].append(f"{d['model']}: {len(fitted)}/{len(items)} ({fitted[0][0]})")
        print(f"{d['model']:10s} {n_ok:2d} pecas  ({time.time() - t0:.0f}s)")
    open(os.path.join(OUT, 'encaixe.dat'), 'w', encoding='ascii').write('\n'.join(lines) + '\n')
    with open(os.path.join(PREV, 'relatorio.csv'), 'w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, fieldnames=list(report[0].keys()))
        w.writeheader()
        w.writerows(report)
    for cat, (ims, labs) in sheets.items():
        if ims:
            preview.sheet(ims, labs, cols=5, title=f'Vice Andreas - {cat}').save(os.path.join(PREV, f'{cat}.png'))
    ok = sum(r['ok'] for r in report)
    print(f"total: {ok}/{len(report)} combinacoes aprovadas")


if __name__ == '__main__':
    main()
