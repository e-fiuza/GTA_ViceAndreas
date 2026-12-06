"""Resolve the vehicle models the game actually loads and turn them into
world-space triangle soups tagged by component."""
import os, re, glob
import numpy as np
import rw
from img import Img
from geom import transform

# VA_JOGO / VA_SA come from the release launcher (gerar_extras.py); defaults = development layout.
GAME = os.environ.get('VA_JOGO') or os.path.normpath(os.path.join(os.path.dirname(__file__), '..', '..', '..'))
SA = os.environ.get('VA_SA') or os.path.normpath(os.path.join(GAME, '..', 'Grand Theft Auto San Andreas'))
MOD = os.environ.get('VA_MOD') or os.path.join(GAME, 'modloader', 'ViceAndreas')   # where the mod's files go

# Cars that never get body parts (emergency, service, big, RC, helis, special).
EXCLUDED = set('''firetruk trash linerun ambulan fbicar mrwhoop hunter police enforcer securica bus
rhino barracks coach rcbandit packer seaspar rcbaron rcraider sparrow baggage maverick vcnmav
fbiranch polmav rcgoblin flatbed mule benson boxville caddy vicechee taxi cabbie zebra kaufman
spand yankee'''.split())


def _modloader_priority():
    pri, ignored_files = {}, set()
    ini = os.path.join(GAME, 'modloader', 'modloader.ini')
    sect = None
    if not os.path.exists(ini):
        return pri, ignored_files
    for line in open(ini, encoding='latin1'):
        line = line.split(';')[0].strip()
        if line.startswith('['):
            sect = line
            continue
        if sect == '[Profiles.Default.Priority]' and '=' in line:
            k, v = line.split('=', 1)
            pri[k.strip().lower()] = int(v)
        if sect == '[Profiles.Default.IgnoreFiles]' and line:
            ignored_files.add(line.strip().lower())
    return pri, ignored_files


def vehicle_defs():
    """id -> dict(model, txd, type, cls, wheel, wscale) from the active default.ide."""
    ide = active_data_file('default.ide')
    out = {}
    sect = None
    for line in open(ide, encoding='latin1'):
        line = line.split('#')[0].strip()
        if not line:
            continue
        if line in ('cars', 'end', 'objs', 'peds', 'hier', 'weap', 'tobj', 'path', '2dfx'):
            sect = line
            continue
        if sect != 'cars':
            continue
        f = [x.strip() for x in line.split(',')]
        d = dict(id=int(f[0]), model=f[1].lower(), txd=f[2].lower(), type=f[3].lower(), handling=f[4].upper(), cls=f[7].lower())
        if d['type'] in ('car', 'bike') and len(f) >= 13:
            d['wheel'] = int(f[11]); d['wscale'] = float(f[12])
        out[d['id']] = d
    return out


def active_data_file(name):
    """The copy of data/<name> the game loads: the highest-priority Mod Loader mod's, else the game's own."""
    pri, ignored = _modloader_priority()
    best = None
    root = os.path.join(GAME, 'modloader')
    if os.path.isdir(root) and name.lower() not in ignored:
        for mod in os.listdir(root):
            p = os.path.join(root, mod)
            pr = pri.get(mod.lower(), 50)
            if not os.path.isdir(p) or mod.startswith('.') or pr <= 0:
                continue
            for f in glob.glob(os.path.join(p, '**', name), recursive=True):
                if best is None or pr > best[0]:
                    best = (pr, f)
    return best[1] if best else os.path.join(GAME, 'data', name)


class FileResolver:
    def __init__(self):
        pri, self.ignored = _modloader_priority()
        mods = []
        root = os.path.join(GAME, 'modloader')
        for name in os.listdir(root):
            p = os.path.join(root, name)
            if not os.path.isdir(p) or name.startswith('.'):
                continue
            pr = pri.get(name.lower(), 50)
            if pr > 0:
                mods.append((pr, name, p))
        mods.sort(key=lambda t: -t[0])
        self.index = {}
        for pr, name, p in mods:
            for f in glob.glob(os.path.join(p, '**', '*'), recursive=True):
                base = os.path.basename(f).lower()
                if base in self.ignored or not os.path.isfile(f):
                    continue
                self.index.setdefault(base, f)
        self.img = Img(os.path.join(GAME, 'models', 'gta3.img'))

    def read(self, filename):
        f = self.index.get(filename.lower())
        if f:
            return open(f, 'rb').read(), f
        if self.img.has(filename):
            return self.img.read(filename), 'gta3.img/' + filename
        p = os.path.join(GAME, 'models', 'generic', filename)
        if os.path.exists(p):
            return open(p, 'rb').read(), p
        raise FileNotFoundError(filename)


SKIP = re.compile(r'(_dam$|_vlo$|^wheel|^extra|_lo$)', re.I)


class Car:
    """World-space (car-space) triangles of the visible 'ok' state."""
    def __init__(self, model, data, wscale=0.7):
        self.model = model
        self.clump = rw.read_dff(data)
        self.wscale = wscale
        tris, comp, mats = [], [], []
        self.components = []
        for fi, gi in self.clump.atomics:
            name = self.clump.frames[fi].name
            if SKIP.search(name):
                continue
            g = self.clump.geometries[gi]
            if len(g.tris) == 0:
                continue
            m = self.clump.world(fi)
            v = transform(g.verts, m)
            t = v[g.tris[:, :3]]
            ci = len(self.components)
            self.components.append(name)
            tris.append(t)
            comp.append(np.full(len(t), ci))
            mats.append([g.materials[i] if i < len(g.materials) else None for i in g.tris[:, 3]])
        self.tris = np.concatenate(tris)
        self.comp = np.concatenate(comp)
        self.mats = sum(mats, [])
        self.lo = self.tris.reshape(-1, 3).min(0)
        self.hi = self.tris.reshape(-1, 3).max(0)

    def frame_pos(self, name):
        i = self.clump.frame_index(name)
        return None if i < 0 else self.clump.world(i)[3, :3]

    def comp_index(self, name):
        return self.components.index(name) if name in self.components else -1

    def signature(self):
        """Largest vertex count of any non-wheel geometry (checked again in game)."""
        nv = 0
        for fi, gi in self.clump.atomics:
            if self.clump.frames[fi].name.lower().startswith('wheel'):
                continue
            nv = max(nv, len(self.clump.geometries[gi].verts))
        return str(nv)


def handling_lower_limits():
    """handling id -> suspension lower limit (column ab) from the active handling.cfg."""
    path = active_data_file('handling.cfg')
    out = {}
    for line in open(path, encoding='latin1'):
        f = line.split(';')[0].split()
        if len(f) >= 30 and f[0][0].isalpha() and f[0] not in ('!', '$', '%'):
            try:
                out[f[0].upper()] = float(f[27])
            except ValueError:
                pass
    return out


_LOWER = None


def eligible_cars():
    defs = vehicle_defs()
    return [d for d in defs.values() if d['type'] == 'car' and d['model'] not in EXCLUDED]


def load_car(res, d):
    data, path = res.read(d['model'] + '.dff')
    global _LOWER
    if _LOWER is None:
        _LOWER = handling_lower_limits()
    car = Car(d['model'], data, d.get('wscale', 0.7))
    car.susp_lower = _LOWER.get(d.get('handling', ''), -0.15)
    return car, path
