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
import rw, cars, fit, preview, geom, gen
from img import Img

OUT = os.path.join(cars.MOD, 'pecas')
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
# generated per car (tools/kit/gen.py): category -> list of (frame name in the car's library, display name)
GEN_CATALOG = {
    'parachoque_d': [('g_lip', 'Labio'), ('g_splitter', 'Splitter'), ('g_lip_sport', 'Labio esportivo')],
    'parachoque_t': [('g_diffuser', 'Difusor'), ('g_diffuser_sport', 'Difusor esportivo')],
    'saias': [('g_saia_lisa', 'Lisa'), ('g_saia_degrau', 'Com degrau')],
}
# window tint: a dark copy of every glass piece, on the glass's own frame (doors, windscreen...)
TINT = [('g_vidro1', 'Leve', 105), ('g_vidro2', 'Escuro', 165), ('g_vidro3', 'Limusine', 225)]
# SA wheels (veh_mods.ide 1025, 1073-1098), same order as kSaWheels in src/bodykit.cpp.
# Same 1 m diameter as VC's wheels.DFF; VC tyres are wider, so the axle axis is scaled.
SA_WHEELS = ['wheel_sr6', 'wheel_sr3', 'wheel_sr2', 'wheel_lr4', 'wheel_lr1', 'wheel_lr3', 'wheel_sr1', 'wheel_sr5',
             'wheel_sr4', 'wheel_gn1', 'wheel_lr2', 'wheel_lr5', 'wheel_gn2', 'wheel_gn3', 'wheel_gn4', 'wheel_gn5',
             'wheel_or1']
WHEEL_WIDTH = 1.35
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
    for name in SA_WHEELS:
        src = rw.read_dff(sa.read(name + '.dff'))
        fi, gi = src.atomic_named(name) or src.atomics[0]
        g = src.geometries[gi].copy()
        g.prelit = None
        g.verts = g.verts.copy()
        g.verts[:, 0] *= WHEEL_WIDTH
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
    return clump, parts, used_tex


def generate(car):
    """All generated parts of one car: {category: [(name, geometry|None, frame, info)]}"""
    fr = gen.front_parts(car)
    rr = gen.rear_parts(car)
    got = dict(fr, **rr)
    for st in ('lisa', 'degrau'):
        got['saia_' + st] = gen.side_skirts(car, st)
    out = {}
    for cat, items in GEN_CATALOG.items():
        out[cat] = [(name,) + tuple(got[name[2:]]) for name, _ in items]
    return out


CAR_NODES = {'bump_front_dummy', 'bump_rear_dummy', 'wing_rf_dummy', 'wing_rr_dummy', 'door_rf_dummy', 'door_rr_dummy',
             'wing_lf_dummy', 'wing_lr_dummy', 'door_lf_dummy', 'door_lr_dummy', 'bonnet_dummy', 'boot_dummy',
             'windscreen_dummy'}


def glass_mount(car, fname):
    """The game merges *_hi_ok frames into their *_dummy node: mount glass copies on the
    node (door/wing/windscreen/boot) with the glass frame's matrix, else on the root."""
    cl = car.clump
    fi = cl.frame_index(fname)
    W = cl.world(fi)
    p = cl.frames[fi].parent
    if p >= 0 and cl.frames[p].name.lower() in CAR_NODES:
        return cl.frames[p].name.lower(), fit.to_frame_local(car, W, cl.frames[p].name)
    return 'chassis_dummy', W


def write_generated(car, parts):
    """One clump per car with the accepted generated parts, vertices in their frame's space
    (frame None = already local to its frame)."""
    clump = rw.Clump()
    clump.frames.append(rw.Frame('va_gerado'))
    for name, g, frame in parts:
        if frame not in ('chassis_dummy', None):
            F = car.clump.world(car.clump.frame_index(frame))
            inv = np.linalg.inv(F)
            g.verts = geom.transform(g.verts.astype(np.float64), inv).astype(np.float32)
            g.normals = (g.normals.astype(np.float64) @ inv[:3, :3]).astype(np.float32)
            g.normals /= np.linalg.norm(g.normals, axis=1, keepdims=True) + 1e-12
        fi = len(clump.frames)
        clump.frames.append(rw.Frame(name, parent=0))
        clump.atomics.append((fi, len(clump.geometries)))
        clump.geometries.append(g)
    os.makedirs(os.path.join(OUT, 'gerado'), exist_ok=True)
    open(os.path.join(OUT, 'gerado', car.model + '.vadff'), 'wb').write(rw.write_dff(clump))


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
    if not a.no_previews:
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
    sheets = {cat: ([], []) for cat in list(CATALOG) + list(GEN_CATALOG)}
    ident = ' '.join(f"{x:.5f}" for x in (1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0))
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
        # generated bumpers/diffusers/skirts, made for this car's own shape
        gparts = []
        for cat, items in generate(car).items():
            fitted = []
            for name, g, frame, info in items:
                ok = g is not None
                report.append(dict(carro=d['model'], categoria=cat, peca=name, ok=int(ok), motivo='' if ok else info,
                                   folga_mm=round(info['low'] * 1000) if ok else 0, afundado_mm=0, penetra_mm=0,
                                   frame=frame if ok else ''))
                if ok:
                    lines.append(f"peca {cat} {name} {frame} {ident}")
                    fitted.append((name, g))
                    n_ok += 1
            if not a.no_previews and fitted:
                layers = [base_layer]
                g = fitted[-1][1]
                layers.append((g.verts[g.tris[:, :3]].astype(float), np.tile(preview.GEN, (len(g.tris), 1))))
                view = {'parachoque_d': 'frente34', 'parachoque_t': 'tras34', 'saias': 'lado'}[cat]
                sheets[cat][0].append(preview.render(layers, view, cell=0.012, size=(380, 250)))
                sheets[cat][1].append(f"{d['model']}: {len(fitted)}/{len(items)} ({fitted[-1][0][2:]})")
            gparts += [(n, g, fr) for n, g, fr, _ in items if g is not None]
        # window tint
        glass = gen.window_glass(car)
        if sum(len(t) for _, _, t, _ in glass) >= 6:
            for li, (opt, label, alpha) in enumerate(TINT):
                for pi, (fname, v, t, nr) in enumerate(glass):
                    lib = f"v{li + 1}_{pi:02d}"
                    frame, L = glass_mount(car, fname)
                    nums = ' '.join(f"{x:.5f}" for x in np.concatenate([L[0, :3], L[1, :3], L[2, :3], L[3, :3]]))
                    lines.append(f"peca vidro {opt} {frame} {nums} {lib}")
                    gparts.append((lib, gen.tint_geometry(v, t, nr, alpha), None))
            n_ok += len(TINT)
        report.append(dict(carro=d['model'], categoria='vidro', peca='g_vidro', ok=int(bool(glass)), motivo='' if glass else 'sem vidro',
                           folga_mm=0, afundado_mm=0, penetra_mm=0, frame=''))
        if gparts:
            write_generated(car, gparts)
        print(f"{d['model']:10s} {n_ok:2d} pecas  ({time.time() - t0:.0f}s)")
    open(os.path.join(OUT, 'encaixe.dat'), 'w', encoding='ascii').write('\n'.join(lines) + '\n')
    if not a.no_previews and report:
        with open(os.path.join(PREV, 'relatorio.csv'), 'w', newline='', encoding='utf-8') as f:
            w = csv.DictWriter(f, fieldnames=list(report[0].keys()))
            w.writeheader()
            w.writerows(report)
    for cat, (ims, labs) in sheets.items():
        if ims and not a.no_previews:
            preview.sheet(ims, labs, cols=5, title=f'Vice Andreas - {cat}').save(os.path.join(PREV, f'{cat}.png'))
    ok = sum(r['ok'] for r in report)
    print(f"total: {ok}/{len(report)} combinacoes aprovadas")


if __name__ == '__main__':
    main()
