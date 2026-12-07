"""Vice Andreas body kit - reference pipeline (development only).

    python kit.py [--cars a,b,c] [--no-previews]

The game does all of this by itself, in src/kitgen.cpp, for whatever cars the
player has installed: nothing made here is shipped. This Python version is the
reference the C++ port is checked against (tools/kit/compara.py) and the place
to try changes with preview sheets before porting them.

For each eligible car it fits the library parts (tools/kit/biblioteca.py:
spoilers, bonnet scoops, roof scoops), generates the parts moulded on the car
(gen.py: lips, splitter, diffusers, skirts) and the window tint copies, then
writes kit_previas/relatorio.csv and one preview sheet per category.
"""
import argparse, os, csv, time
import numpy as np
import cars, fit, preview, geom, gen, biblioteca

PREV = os.path.join(cars.GAME, 'ViceAndreas_src', 'kit_previas')

# category index = KIT_CATS order in src/bodykit.cpp
LIB_CATS = [('aerofolio', biblioteca.SPOILERS, fit.fit_spoiler),
            ('capo', biblioteca.BONNETS, fit.fit_bonnet),
            ('teto', biblioteca.ROOFS, fit.fit_roof)]
GEN_CATS = [('parachoque_d', ['g_lip', 'g_splitter', 'g_lip_sport']),
            ('parachoque_t', ['g_diffuser', 'g_diffuser_sport']),
            ('saias', ['g_saia_lisa', 'g_saia_degrau'])]
TINT_ALPHA = [105, 165, 225]
CAT_NAMES = [c for c, _, _ in LIB_CATS] + [c for c, _ in GEN_CATS] + ['vidro']

CAR_NODES = {'bump_front_dummy', 'bump_rear_dummy', 'wing_rf_dummy', 'wing_rr_dummy', 'door_rf_dummy', 'door_rr_dummy',
             'wing_lf_dummy', 'wing_lr_dummy', 'door_lf_dummy', 'door_lr_dummy', 'bonnet_dummy', 'boot_dummy',
             'windscreen_dummy'}


def library_parts():
    """[(category index, part index, fit.Part)] of the library's body parts"""
    geo = dict((n, m.geometry()) for n, m in biblioteca.build_all())
    out = []
    for ci, (_, items, _) in enumerate(LIB_CATS):
        for pi, it in enumerate(items):
            out.append((ci, pi, fit.Part(it[0], geo[it[0]], it[0] in biblioteca.DRAPED)))
    return out


def frame_world(car, frame):
    if frame == 'chassis_dummy':
        return np.eye(4)
    return car.clump.world(car.clump.frame_index(frame))


def glass_mount(car, fname):
    """Glass copies hang on the glass's own frame when it is a car node (in game the
    *_hi_ok panels are merged into their *_dummy node), else on its parent node (moves
    with the door/boot), else on the root with the glass frame's world matrix."""
    cl = car.clump
    if fname.lower() in CAR_NODES:
        return fname.lower(), np.eye(4)
    fi = cl.frame_index(fname)
    W = cl.world(fi)
    p = cl.frames[fi].parent
    if p >= 0 and cl.frames[p].name.lower() in CAR_NODES:
        return cl.frames[p].name.lower(), fit.to_frame_local(car, W, cl.frames[p].name)
    return 'chassis_dummy', W


def build(car, parts):
    """Every piece the game would put on this car, as
    [dict(cat, part, frame, lib, L, verts, ntris)] (lib '' = rigid library part; verts local to
    the frame for generated pieces) plus a report [dict(cat, part, ok, why, ...)]."""
    pieces, report = [], []
    top = fit.TopMap(car)
    for ci, pi, p in parts:
        r, frame = LIB_CATS[ci][2](car, top, p)
        report.append(dict(cat=ci, part=pi, name=p.name, ok=bool(r['ok']), why=r.get('why', ''),
                           folga_mm=round(r.get('gap', 0) * 1000), afundado_mm=round(r.get('sink', 0) * 1000),
                           penetra_mm=round(r.get('pen', 0) * 1000), frame=frame if r['ok'] else ''))
        if not r['ok']:
            continue
        if p.drape:
            v = geom.transform(fit.placed_verts(p, r), np.linalg.inv(frame_world(car, frame)))
            pieces.append(dict(cat=ci, part=pi, frame=frame, lib=f'd{ci}_{pi}', L=np.eye(4), verts=v,
                               ntris=len(p.geo.tris), world=fit.placed_verts(p, r)[p.geo.tris[:, :3]]))
        else:
            pieces.append(dict(cat=ci, part=pi, frame=frame, lib='', L=fit.to_frame_local(car, r['M'], frame),
                               world=geom.transform(p.verts, r['M'])[p.geo.tris[:, :3]]))
    got = dict(gen.front_parts(car), **gen.rear_parts(car))
    for st in ('lisa', 'degrau'):
        got['saia_' + st] = gen.side_skirts(car, st)
    for k, (cat, names) in enumerate(GEN_CATS):
        ci = 3 + k
        for pi, name in enumerate(names):
            g, frame, info = got[name[2:]]
            report.append(dict(cat=ci, part=pi, name=name, ok=g is not None, why='' if g is not None else info,
                               folga_mm=round(info['low'] * 1000) if g is not None else 0, afundado_mm=0, penetra_mm=0,
                               frame=frame if g is not None else ''))
            if g is None:
                continue
            v = geom.transform(g.verts.astype(np.float64), np.linalg.inv(frame_world(car, frame)))
            pieces.append(dict(cat=ci, part=pi, frame=frame, lib=name, L=np.eye(4), verts=v, ntris=len(g.tris),
                               world=g.verts[g.tris[:, :3]].astype(float)))
    glass = gen.window_glass(car)
    tinted = sum(len(t) for _, _, t, _ in glass) >= 6
    report.append(dict(cat=6, part=0, name='g_vidro', ok=tinted, why='' if tinted else 'sem vidro',
                       folga_mm=0, afundado_mm=0, penetra_mm=0, frame=''))
    if tinted:
        for li, alpha in enumerate(TINT_ALPHA):
            for pi, (fname, v, t, nr) in enumerate(glass):
                frame, L = glass_mount(car, fname)
                g = gen.tint_geometry(v, t, nr, alpha)
                pieces.append(dict(cat=6, part=li, frame=frame, lib=f'v{li + 1}_{pi:02d}', L=L,
                                   verts=g.verts.astype(np.float64), ntris=len(g.tris)))
    return pieces, report


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cars')
    ap.add_argument('--no-previews', action='store_true')
    a = ap.parse_args()
    if not a.no_previews:
        os.makedirs(PREV, exist_ok=True)
    parts = library_parts()
    res = cars.FileResolver()
    eligible = cars.eligible_cars()
    if a.cars:
        want = a.cars.split(',')
        eligible = [d for d in eligible if d['model'] in want]
    report = []
    sheets = {c: ([], []) for c in CAT_NAMES[:6]}
    t0 = time.time()
    for d in eligible:
        try:
            car, _ = cars.load_car(res, d)
        except Exception as e:
            print(f"{d['model']}: erro ao ler ({e})")
            continue
        pieces, rep = build(car, parts)
        for r in rep:
            report.append(dict(carro=d['model'], categoria=CAT_NAMES[r['cat']], **{k: v for k, v in r.items() if k != 'cat'}))
        base = (car.tris, preview.mat_colors(car.mats))
        for ci, cat in enumerate(CAT_NAMES[:6]):
            mine = [p for p in pieces if p['cat'] == ci]
            if a.no_previews or not mine:
                continue
            w = mine[0]['world']
            layers = [base, (w, np.tile(preview.GEN if ci >= 3 else preview.PART, (len(w), 1)))]
            view = {0: 'tras34', 4: 'tras34', 5: 'lado'}.get(ci, 'frente34')
            sheets[cat][0].append(preview.render(layers, view, cell=0.012, size=(380, 250)))
            sheets[cat][1].append(f"{d['model']}: {len(set(p['part'] for p in mine))}")
        print(f"{d['model']:10s} {sum(r['ok'] for r in rep):2d} pecas  ({time.time() - t0:.0f}s)")
    if not a.no_previews and report:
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
