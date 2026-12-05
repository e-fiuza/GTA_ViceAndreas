import sys, numpy as np
import cars, gen, preview
res = cars.FileResolver()
defs = {d['model']: d for d in cars.eligible_cars()}
ims, labs = [], []
for m in sys.argv[1].split(','):
    car, _ = cars.load_car(res, defs[m])
    fr = gen.front_parts(car); rr = gen.rear_parts(car)
    sk = {k: gen.side_skirts(car, k) for k in ('lisa', 'degrau')}
    for name, (g, frame, info) in list(fr.items()) + list(rr.items()) + [('saia_' + k, v) for k, v in sk.items()]:
        print(m, name, 'OK' if g is not None else 'NAO', info if g is None else {k: round(v * 100) for k, v in info.items()})
    layers = [(car.tris, preview.mat_colors(car.mats))]
    for g, col in ((fr['lip_sport'][0], preview.PART), (rr['diffuser_sport'][0], preview.PART), (sk['degrau'][0], preview.GEN)):
        if g is not None:
            layers.append((g.verts[g.tris[:, :3]].astype(float), np.tile(col, (len(g.tris), 1))))
    for v in ('frente34', 'tras34', 'lado'):
        ims.append(preview.render(layers, v, cell=0.008, size=(520, 330))); labs.append(f'{m} {v}')
preview.sheet(ims, labs, cols=3).save(sys.argv[2])
