"""Read a 'kit mem' dump (car model as the game holds it in memory) into an rw.Clump.

    python memdump.py <kitmem_x.bin>   -> compares it with the DFF the game loaded
"""
import struct, sys
import numpy as np
import rw


class Dump:
    pass


def read(path):
    b = open(path, 'rb').read()
    p = 0

    def take(n):
        nonlocal p
        r = b[p:p + n]
        p += n
        return r

    def i32():
        return struct.unpack('<i', take(4))[0]

    assert take(4) == b'VAM1'
    d = Dump()
    d.id = i32()
    d.name = take(24).split(b'\0')[0].decode('latin1')
    d.clump_off = i32()
    d.mi = take(0x400)
    d.handling = take(0x100) if i32() else None
    c = rw.Clump()
    for _ in range(i32()):
        parent = i32()
        name = take(24).split(b'\0')[0].decode('latin1')
        m = np.frombuffer(take(64), np.float32).reshape(4, 4).astype(np.float64)
        c.frames.append(rw.Frame(name, m[:3, :3], m[3, :3], parent))
    d.atomics = []
    for _ in range(i32()):
        a = Dump()
        a.frame = i32()
        a.raw = take(0x50)
        a.flags = a.raw[2]
        a.render_cb = struct.unpack_from('<I', a.raw, 0x48)[0]
        a.georaw = take(0x60)
        gflags, _, nt, nv, nmorph, ntex = struct.unpack_from('<IIiiii', a.georaw, 8)
        nm = struct.unpack_from('<i', a.georaw, 0x24)[0]
        g = rw.Geometry()
        g.flags = gflags
        if i32():
            g.verts = np.frombuffer(take(nv * 12), np.float32).reshape(nv, 3).copy()
        if i32():
            g.normals = np.frombuffer(take(nv * 12), np.float32).reshape(nv, 3).copy()
        a.raw_tris = None
        if i32():
            t = np.frombuffer(take(nt * 8), np.uint16).reshape(nt, 4).astype(np.int32)
            a.raw_tris = t      # RpTriangle: v0 v1 v2 mat
        ptrs = []
        for k in range(nm):
            col = tuple(take(4))
            tex = take(32).split(b'\0')[0].decode('latin1') or None
            ptrs.append(struct.unpack('<I', take(4))[0])
            g.materials.append(rw.Material(col, tex))
        a.mesh = None
        if i32():
            mflags, nmesh = i32(), i32()
            tris = []
            for k in range(nmesh):
                mat, ni = struct.unpack('<Ii', take(8))
                idx = np.frombuffer(take(ni * 2), np.uint16).astype(np.int64)
                mi = ptrs.index(mat) if mat in ptrs else 0
                if mflags & 1:
                    for i in range(ni - 2):
                        x, y, z = idx[i], idx[i + 1], idx[i + 2]
                        if x == y or y == z or x == z:
                            continue
                        tris.append((x, y, z, mi) if i % 2 == 0 else (y, x, z, mi))
                else:
                    for i in range(0, ni - 2, 3):
                        tris.append((idx[i], idx[i + 1], idx[i + 2], mi))
            a.mesh = np.array(tris, np.int32).reshape(-1, 4)
            a.mesh_flags = mflags
        g.tris = a.mesh if a.mesh is not None and len(a.mesh) else (a.raw_tris if a.raw_tris is not None else g.tris)
        a.geo = g
        c.atomics.append((a.frame, len(c.geometries)))
        c.geometries.append(g)
        d.atomics.append(a)
    d.clump = c
    return d


def main(path):
    import cars
    d = read(path)
    res = cars.FileResolver()
    data, src = res.read(d.name + '.dff')
    f = rw.read_dff(data)
    print(f'{d.name}: arquivo {src}')
    print(f'  frames: memoria {len(d.clump.frames)}  arquivo {len(f.frames)}')
    print(f'  atomics: memoria {len(d.atomics)}  arquivo {len(f.atomics)}')
    fnames = {fr.name.lower() for fr in f.frames}
    print('  frames so na memoria:', [fr.name for fr in d.clump.frames if fr.name.lower() not in fnames])
    mnames = {fr.name.lower() for fr in d.clump.frames}
    print('  frames so no arquivo:', [fr.name for fr in f.frames if fr.name.lower() not in mnames])
    for a in d.atomics:
        g = a.geo
        fr = d.clump.frames[a.frame]
        W = d.clump.world(a.frame)
        # matching file atomic by vertex count
        cand = [(fi, gi) for fi, gi in f.atomics if len(f.geometries[gi].verts) == len(g.verts)]
        same = ''
        for fi, gi in cand:
            fg = f.geometries[gi]
            if np.allclose(fg.verts, g.verts, atol=1e-5):
                Wf = f.world(fi)
                dw = np.abs(W - Wf).max()
                tri_eq = len(fg.tris) == len(g.tris) and (np.sort(fg.tris, 0) == np.sort(g.tris, 0)).all()
                same = f'= {f.frames[fi].name} (dW {dw:.4f}, tris {"iguais" if tri_eq else f"{len(fg.tris)} vs {len(g.tris)}"})'
                break
        print(f'  {fr.name:22s} fl {a.flags:02X} cb {a.render_cb:08X} v{len(g.verts):6d} t{len(g.tris):6d} raw{0 if a.raw_tris is None else len(a.raw_tris):6d} '
              f'mats {len(g.materials)} {same}')


if __name__ == '__main__':
    main(sys.argv[1])


# ---------------------------------------------------------------- car from memory
POS_OFF = {'headlights': 0x50, 'taillights': 0x5C, 'ped_frontseat': 0x68, 'ped_backseat': 0x74, 'exhaust': 0x80}
COLLAPSED = ('bump_front', 'bump_rear', 'wing_rf', 'wing_rr', 'door_rf', 'door_rr', 'wing_lf', 'wing_lr', 'door_lf',
             'door_lr', 'bonnet', 'boot', 'windscreen')


def car_from_memory(d, susp_lower=None):
    """cars.Car built from what the game holds in memory: hidden (damaged) atomics are left
    out and the panels merged into their *_dummy node get their *_hi_ok name back."""
    import cars
    from geom import transform
    car = cars.Car.__new__(cars.Car)
    car.model = d.name
    car.wscale = struct.unpack_from('<f', d.mi, 0x40)[0]
    car.susp_lower = susp_lower if susp_lower is not None else (
        struct.unpack_from('<f', d.handling, 0xBC)[0] if d.handling else -0.15)
    cl = rw.Clump()
    cl.frames = d.clump.frames
    cl.geometries = d.clump.geometries
    cl.atomics = [(fi, gi) for (fi, gi), a in zip(d.clump.atomics, d.atomics) if a.flags & 4]
    car.clump = cl
    car.positions = {k: np.array(struct.unpack_from('<3f', d.mi, o)) for k, o in POS_OFF.items()}
    tris, comp, mats = [], [], []
    car.components = []
    for fi, gi in cl.atomics:
        name = cl.frames[fi].name
        if name.lower().endswith('_dummy') and name.lower()[:-6] in COLLAPSED:
            name = name[:-6] + '_hi_ok'
        if cars.SKIP.search(name):
            continue
        g = cl.geometries[gi]
        if len(g.tris) == 0:
            continue
        v = transform(g.verts, cl.world(fi))
        t = v[g.tris[:, :3]]
        ci = len(car.components)
        car.components.append(name)
        tris.append(t)
        comp.append(np.full(len(t), ci))
        mats.append([g.materials[i] if i < len(g.materials) else None for i in g.tris[:, 3]])
    car.tris = np.concatenate(tris)
    car.comp = np.concatenate(comp)
    car.mats = sum(mats, [])
    car.lo = car.tris.reshape(-1, 3).min(0)
    car.hi = car.tris.reshape(-1, 3).max(0)
    base_pos = car.frame_pos

    def frame_pos(name):
        if name in car.positions:
            return car.positions[name]
        i = cl.frame_index(name)
        return None if i < 0 else cl.world(i)[3, :3]
    car.frame_pos = frame_pos
    return car
