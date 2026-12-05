import sys, time, numpy as np
import cars, fit, preview, rw, geom
from img import Img
res = cars.FileResolver()
sa = Img(cars.SA + '/models/gta3.img')
defs = {d['model']: d for d in cars.eligible_cars()}
models = sys.argv[1].split(',')
partnames = sys.argv[2].split(',')
kind = sys.argv[3]
fn = {'spl': fit.fit_spoiler, 'bnt': fit.fit_bonnet, 'rf': fit.fit_roof}[kind]
parts = [fit.load_part(rw.read_dff(sa.read(p + '.dff')), p) for p in partnames]
ims, labs = [], []
for m in models:
    car, _ = cars.load_car(res, defs[m])
    top = fit.TopMap(car)
    for p in parts:
        r, frame = fn(car, top, p)
        print(m, p.name, 'OK' if r['ok'] else 'NAO', r.get('why', ''), {k: round(v * 1000) for k, v in r.items() if k in ('gap', 'sink', 'pen')})
        layers = [(car.tris, preview.mat_colors(car.mats))]
        if r['ok']:
            pt = geom.transform(p.verts, r['M'])[p.geo.tris[:, :3]]
            layers.append((pt, np.tile(preview.PART, (len(pt), 1))))
        for v in ('tras34', 'lado'):
            ims.append(preview.render(layers, v, cell=0.012, size=(380, 260))); labs.append(f"{m} {p.name} {'OK' if r['ok'] else 'NAO: ' + r['why']}")
preview.sheet(ims, labs, cols=4).save(sys.argv[4])
