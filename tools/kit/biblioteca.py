"""Vice Andreas parts library: wheels, spoilers, bonnet and roof scoops, all
modelled here from code (no game file is read). Writes one RW clump with one
atomic per part (frame name = part name):

    python biblioteca.py [--previews]   -> modloader/ViceAndreas/pecas/pecas.vadff

Conventions shared with the game code (src/bodykit.cpp, src/kitgen.cpp):
  * car space x right, y forward, z up; materials are plain colours, no textures
  * colour 60,255,0 is painted with the car's primary colour in game
  * wheels: 1 m diameter, axle on x, the outer face at +x; tyre rubber is
    untextured and darker than 40,40,40 (the rim colour option leaves it alone)
  * body parts sit on "feet": every vertex within 12 mm of the lowest one must
    rest on the car (tools/kit/fit.py); the rest of the part stays above it.
    Spoilers: rearmost point at the smallest y. Scoops: the intake faces +y.
"""
import argparse, math, os
import numpy as np
import rw

PAINT = (60, 255, 0)
CARBON = (30, 30, 33)
DARK = (55, 55, 60)
METAL = (150, 152, 158)
CHROME = (215, 216, 222)
SILVER = (185, 188, 195)
GUNMETAL = (92, 95, 102)
GOLD = (196, 160, 72)
TYRE = (24, 24, 26)
TYRE_WALL = (30, 30, 32)
BRAKE = (36, 36, 38)
INTAKE = (14, 14, 16)

TAU = 2 * math.pi


class Mesh:
    """Triangles with their own normals. Smooth patches share vertices (averaged
    normals); flat faces get their own. geometry() doubles every face so the
    part looks right from both sides (the game culls back faces)."""

    def __init__(self):
        self.v, self.n, self.t, self.mats = [], [], [], []

    def mat(self, rgb):
        c = tuple(rgb)
        if c not in self.mats:
            self.mats.append(c)
        return self.mats.index(c)

    def _add(self, verts, tris, mi):
        verts = np.asarray(verts, np.float64)
        tris = np.asarray(tris, np.int64).reshape(-1, 3)
        fn = np.cross(verts[tris[:, 1]] - verts[tris[:, 0]], verts[tris[:, 2]] - verts[tris[:, 0]])
        vn = np.zeros_like(verts)
        for k in range(3):
            np.add.at(vn, tris[:, k], fn)
        ln = np.linalg.norm(vn, axis=1, keepdims=True)
        vn = np.where(ln > 1e-12, vn / np.maximum(ln, 1e-12), 0)
        base = len(self.v)
        self.v += list(verts)
        self.n += list(vn)
        self.t += [(a + base, b + base, c + base, mi) for a, b, c in tris]

    def poly(self, pts, color):
        """Flat convex polygon, counter-clockwise seen from the side its normal faces."""
        pts = np.asarray(pts, np.float64)
        tris = [(0, i, i + 1) for i in range(1, len(pts) - 1)]
        self._add(pts, tris, self.mat(color))

    def quad(self, a, b, c, d, color):
        self.poly([a, b, c, d], color)

    def grid(self, P, color, wrap=False):
        """Smooth surface through a grid of points P[i][j] (rows along i). wrap: j closes."""
        P = np.asarray(P, np.float64)
        n, m = P.shape[0], P.shape[1]
        idx = lambda i, j: i * m + (j % m)
        tris = []
        for i in range(n - 1):
            for j in range(m if wrap else m - 1):
                a, b, c, d = idx(i, j), idx(i + 1, j), idx(i + 1, j + 1), idx(i, j + 1)
                tris += [(a, b, c), (a, c, d)]
        self._add(P.reshape(-1, 3), tris, self.mat(color))

    def box(self, corners, color):
        """Hexahedron from 8 corners: bottom face 0-3, top face 4-7 (same order), flat faces."""
        c = np.asarray(corners, np.float64)
        faces = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
        for f in faces:
            self.poly(c[list(f)], color)

    def prism(self, outline, z0, z1, color, axis=2):
        """Extrude a convex outline (2D, counter-clockwise) along an axis between z0 and z1."""
        o = np.asarray(outline, np.float64)

        def pt(p, z):
            q = [0.0, 0.0, 0.0]
            others = [k for k in range(3) if k != axis]
            q[others[0]], q[others[1]], q[axis] = p[0], p[1], z
            return q
        bot = [pt(p, z0) for p in o]
        top = [pt(p, z1) for p in o]
        self.poly(bot[::-1], color)
        self.poly(top, color)
        for i in range(len(o)):
            j = (i + 1) % len(o)
            self.quad(bot[i], bot[j], top[j], top[i], color)

    def merge(self, other, M=None):
        """Append another mesh, optionally transformed by a 4x4 row-vector matrix."""
        v = np.asarray(other.v, np.float64)
        n = np.asarray(other.n, np.float64)
        if M is not None:
            v = v @ M[:3, :3] + M[3, :3]
            n = n @ M[:3, :3]
            n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
        base = len(self.v)
        self.v += list(v)
        self.n += list(n)
        for a, b, c, mi in other.t:
            self.t.append((a + base, b + base, c + base, self.mat(other.mats[mi])))

    def geometry(self):
        g = rw.Geometry()
        v = np.asarray(self.v, np.float32)
        n = np.asarray(self.n, np.float32)
        t = np.asarray(self.t, np.int32)
        nv = len(v)
        g.verts = np.concatenate([v, v])
        g.normals = np.concatenate([n, -n])
        g.tris = np.concatenate([t, np.stack([t[:, 0] + nv, t[:, 2] + nv, t[:, 1] + nv, t[:, 3]], 1)])
        g.uvs = np.zeros((len(g.verts), 2), np.float32)
        g.materials = [rw.Material(c + (255,)) for c in self.mats]
        return g


# ================================================================ wheels
SEG = 40                    # segments around the wheel
R_OUT, HALF_W = 0.5, 0.26   # tyre radius, half width (x)
R_RIM = 0.345               # where the tyre meets the rim


def lathe(m, profile, color, seg=SEG, phase=0.0):
    """Surface of revolution around x: profile = [(x, r), ...]."""
    ang = phase + np.arange(seg) * TAU / seg
    P = [[(x, r * math.cos(a), r * math.sin(a)) for a in ang] for x, r in profile]
    m.grid(P, color, wrap=True)


def arc_pts(x0, r0, x1, r1, k=4, bulge=0.0):
    """Points from (x0,r0) to (x1,r1), bowed outward (in r) by bulge."""
    out = []
    for i in range(k + 1):
        s = i / k
        out.append((x0 + (x1 - x0) * s, r0 + (r1 - r0) * s + bulge * math.sin(math.pi * s)))
    return out


def tyre(m, tread='road', wall=0.0):
    """Tyre around the rim. wall: extra sidewall height (balloon tyres)."""
    inner = [(-HALF_W + 0.025, R_RIM), (-HALF_W + 0.006, R_RIM + 0.03), (-HALF_W, 0.42), (-HALF_W + 0.008, 0.462),
             (-HALF_W + 0.03, 0.49)]
    outer = [(x * -1, r) for x, r in inner[::-1]]
    lathe(m, inner, TYRE_WALL)
    lathe(m, outer, TYRE_WALL)
    lathe(m, [(-HALF_W + 0.03, 0.49), (-HALF_W + 0.055, R_OUT)], TYRE)
    lathe(m, [(HALF_W - 0.055, R_OUT), (HALF_W - 0.03, 0.49)], TYRE)
    x0, x1 = -HALF_W + 0.055, HALF_W - 0.055
    if tread == 'road':      # three grooves
        xs = np.linspace(x0, x1, 4)
        for a, b in zip(xs[:-1], xs[1:]):
            lathe(m, [(a + 0.008, R_OUT - 0.009), (a + 0.01, R_OUT), (b - 0.01, R_OUT), (b - 0.008, R_OUT - 0.009)], TYRE)
        for xg in xs[1:-1]:
            lathe(m, [(xg - 0.008, R_OUT - 0.009), (xg + 0.008, R_OUT - 0.009)], TYRE)
        lathe(m, [(x0, R_OUT), (x0 + 0.008, R_OUT - 0.009)], TYRE)
        lathe(m, [(x1 - 0.008, R_OUT - 0.009), (x1, R_OUT)], TYRE)
    elif tread == 'slick':
        lathe(m, [(x0, R_OUT), (x1, R_OUT)], TYRE)
    elif tread == 'blocks':   # off-road: base drum + staggered blocks
        lathe(m, [(x0, R_OUT - 0.025), (x1, R_OUT - 0.025)], TYRE)
        nb = 22
        for k in range(nb):
            for row, (xa, xb) in enumerate(((x0, -0.01), (0.01, x1))):
                a0 = (k + 0.5 * row) * TAU / nb
                a1 = a0 + TAU / nb * 0.55
                _block(m, xa, xb, a0, a1, R_OUT - 0.026, R_OUT + 0.004)


def _block(m, xa, xb, a0, a1, r0, r1):
    def p(x, a, r):
        return (x, r * math.cos(a), r * math.sin(a))
    c = [p(xa, a0, r0), p(xb, a0, r0), p(xb, a1, r0), p(xa, a1, r0),
         p(xa, a0, r1), p(xb, a0, r1), p(xb, a1, r1), p(xa, a1, r1)]
    m.box(c, TYRE)


def barrel(m, x_face, color=METAL, r=R_RIM - 0.008):
    """Inside of the rim (seen through the spokes) and the brake disc behind."""
    lathe(m, [(x_face, r), (-HALF_W + 0.03, r)], color)
    lathe(m, [(-HALF_W + 0.03, r), (-HALF_W + 0.025, R_RIM)], color)
    # brake rotor + hat
    lathe(m, [(-0.04, 0.29), (-0.04, 0.12), (0.02, 0.11), (0.02, 0.06), (0.02, 0.0)], BRAKE)
    lathe(m, [(-0.09, 0.0), (-0.09, 0.29), (-0.04, 0.29)], BRAKE)


def lip(m, x_face, color=CHROME, width=0.025, r_in=None):
    """Outer rim flange, from the tyre bead down to the face."""
    r_in = R_RIM - 0.01 if r_in is None else r_in
    prof = [(HALF_W - 0.025, R_RIM), (HALF_W - 0.012, R_RIM + 0.018), (HALF_W - 0.02, R_RIM + 0.03),
            (HALF_W - 0.035, R_RIM + 0.012), (HALF_W - 0.035 - width, r_in)]
    if x_face < HALF_W - 0.04 - width:
        prof.append((x_face, r_in))
    lathe(m, prof, color)


def hub(m, x, color=CHROME, r=0.075, nuts=5, nut_r=0.055, cap=True, nut_color=None):
    lathe(m, [(x - 0.03, r + 0.005), (x, r), (x + 0.008, r * 0.75)], color)
    if cap:
        lathe(m, [(x + 0.008, r * 0.75), (x + 0.02, r * 0.45), (x + 0.024, 0.0)], color)
    for k in range(nuts):
        a = k * TAU / nuts + TAU / nuts / 2
        cy, cz = nut_r * math.cos(a), nut_r * math.sin(a)
        hexa = [(cy + 0.011 * math.cos(b), cz + 0.011 * math.sin(b)) for b in np.arange(6) * TAU / 6]
        m.prism(hexa, x, x + 0.018, nut_color or color, axis=0)


def spoke(m, ang, r0, r1, w0, w1, x0, x1, depth, color, bow=0.0, twist=0.0, ridge=0.0):
    """A spoke from radius r0 (hub) to r1 (rim) at angle ang. Widths w0/w1, face x at
    each end (dish), depth along -x. bow: sideways sweep at mid length (curved spokes).
    ridge: raised centre line of the front face."""
    k = 4
    rows = []
    for i in range(k + 1):
        s = i / k
        r = r0 + (r1 - r0) * s
        w = w0 + (w1 - w0) * s
        x = x0 + (x1 - x0) * s
        a = ang + bow * math.sin(math.pi * s) / max(r, 0.05) + twist * s
        ca, sa = math.cos(a), math.sin(a)
        # radial dir (ca, sa), tangential (-sa, ca) in (y, z)
        def p(t, dx):
            return (x + dx, r * ca - t * sa, r * sa + t * ca)
        rows.append([p(-w / 2, -depth), p(-w / 2, 0), p(0, ridge), p(w / 2, 0), p(w / 2, -depth)])
    m.grid(rows, color)                                     # sides + front
    back = [[r_[0], r_[4]] for r_ in rows]
    m.grid([[b[1], b[0]] for b in back], color)             # back face


def disc(m, x, r0, r1, color, seg=SEG, dish=0.0):
    """Flat ring facing +x between r0 and r1 (dish: x offset at r1)."""
    lathe(m, [(x, r0), (x + dish * 0.5, (r0 + r1) / 2), (x + dish, r1)], color, seg)


def wheel(design):
    m = Mesh()
    name, build = design
    build(m)
    return m


def w_cinco(m):            # 5 wide spokes, slight concave
    tyre(m); barrel(m, 0.14); lip(m, 0.2)
    for k in range(5):
        spoke(m, k * TAU / 5, 0.07, 0.33, 0.075, 0.06, 0.2, 0.17, 0.035, SILVER, ridge=0.006)
    hub(m, 0.2)


def w_raio_duplo(m):       # 5 split (V) spokes
    tyre(m); barrel(m, 0.14); lip(m, 0.2)
    for k in range(5):
        a = k * TAU / 5
        for s in (-1, 1):
            spoke(m, a, 0.08, 0.33, 0.04, 0.026, 0.2, 0.175, 0.03, SILVER, twist=s * 0.16)
    hub(m, 0.2)


def w_multi(m):            # 10 thin spokes
    tyre(m); barrel(m, 0.14); lip(m, 0.205, CHROME)
    for k in range(10):
        spoke(m, k * TAU / 10, 0.075, 0.335, 0.03, 0.022, 0.205, 0.19, 0.03, CHROME)
    hub(m, 0.205, nuts=5)


def w_malha(m):            # cross-spoke mesh with a polished outer lip
    tyre(m); barrel(m, 0.13); lip(m, 0.18, CHROME, width=0.05, r_in=0.3)
    disc(m, 0.18, 0.3, 0.335, CHROME)
    for k in range(8):
        spoke(m, k * TAU / 8, 0.07, 0.31, 0.03, 0.02, 0.19, 0.18, 0.025, SILVER)
    for k in range(16):    # lattice: pairs crossing between the main spokes
        a = k * TAU / 16
        spoke(m, a, 0.13, 0.305, 0.012, 0.012, 0.185, 0.178, 0.012, SILVER, twist=(0.35 if k % 2 else -0.35))
    lathe(m, [(0.19, 0.2), (0.19, 0.212)], SILVER)
    hub(m, 0.19, color=GOLD, nuts=8, nut_r=0.05)


def w_prato(m):            # deep dish: recessed face, wide chrome lip
    tyre(m); barrel(m, 0.04)
    lip(m, 0.05, CHROME, width=0.02, r_in=0.335)
    lathe(m, [(HALF_W - 0.055, 0.335), (0.06, 0.32), (0.05, 0.25)], CHROME)       # the dish
    for k in range(6):
        spoke(m, k * TAU / 6, 0.07, 0.255, 0.05, 0.045, 0.07, 0.05, 0.03, GUNMETAL)
    hub(m, 0.07, nuts=6, nut_color=CHROME)


def w_turbina(m):          # closed disc with curved turbine fins
    tyre(m); barrel(m, 0.14); lip(m, 0.19)
    disc(m, 0.17, 0.08, 0.335, GUNMETAL, dish=0.01)
    for k in range(14):
        spoke(m, k * TAU / 14, 0.1, 0.32, 0.012, 0.016, 0.205, 0.195, 0.03, SILVER, bow=0.05)
    hub(m, 0.19, nuts=4)


def w_aco(m):              # steel wheel with a domed hubcap
    tyre(m); barrel(m, 0.12, DARK); lip(m, 0.16, DARK)
    disc(m, 0.15, 0.24, 0.335, DARK, dish=0.03)
    for k in range(8):     # vent slots (dark) on the steel face
        a = k * TAU / 8
        spoke(m, a, 0.255, 0.3, 0.035, 0.04, 0.17, 0.175, 0.004, INTAKE)
    lathe(m, [(0.15, 0.245), (0.2, 0.235), (0.235, 0.17), (0.25, 0.08), (0.253, 0.0)], CHROME)     # hubcap


def w_estrela(m):          # star: 5 triangular spokes, wide at the hub
    tyre(m); barrel(m, 0.14); lip(m, 0.2)
    for k in range(5):
        spoke(m, k * TAU / 5, 0.06, 0.33, 0.13, 0.03, 0.215, 0.18, 0.04, SILVER, ridge=0.01)
    hub(m, 0.215, nuts=5)


def w_seis(m):             # 6 thin spokes, split at the rim
    tyre(m); barrel(m, 0.14); lip(m, 0.205)
    for k in range(6):
        a = k * TAU / 6
        spoke(m, a, 0.07, 0.22, 0.04, 0.03, 0.2, 0.19, 0.03, GUNMETAL)
        for s in (-1, 1):
            spoke(m, a + s * 0.04, 0.21, 0.335, 0.022, 0.018, 0.19, 0.185, 0.028, GUNMETAL, twist=s * 0.1)
    hub(m, 0.205, color=GUNMETAL, nut_color=CHROME)


def w_offroad(m):          # beadlock steel wheel, chunky blocks
    tyre(m, 'blocks'); barrel(m, 0.1, DARK)
    lip(m, 0.15, DARK, width=0.03)
    disc(m, 0.14, 0.08, 0.335, DARK, dish=0.02)
    lathe(m, [(0.2, 0.315), (0.215, 0.325), (0.2, 0.34)], GUNMETAL)               # beadlock ring
    for k in range(16):
        a = k * TAU / 16
        cy, cz = 0.327 * math.cos(a), 0.327 * math.sin(a)
        hexa = [(cy + 0.007 * math.cos(b), cz + 0.007 * math.sin(b)) for b in np.arange(6) * TAU / 6]
        m.prism(hexa, 0.2, 0.222, CHROME, axis=0)
    for k in range(8):
        spoke(m, k * TAU / 8 + TAU / 16, 0.16, 0.26, 0.05, 0.06, 0.15, 0.145, 0.004, INTAKE)
    hub(m, 0.15, color=GUNMETAL, nuts=6, nut_color=CHROME)


def w_classica(m):         # wire wheel with a knock-off spinner
    tyre(m, wall=0.0); barrel(m, 0.1, CHROME); lip(m, 0.17, CHROME)
    disc(m, 0.1, 0.3, 0.335, CHROME)
    for k in range(24):
        a = k * TAU / 24
        spoke(m, a, 0.08, 0.31, 0.008, 0.006, 0.19 if k % 2 else 0.13, 0.12, 0.008, CHROME, twist=(0.3 if k % 2 else -0.3))
    lathe(m, [(0.12, 0.09), (0.2, 0.08), (0.205, 0.05)], CHROME)
    for k in range(3):     # spinner ears
        a = k * TAU / 3
        spoke(m, a, 0.03, 0.13, 0.04, 0.02, 0.24, 0.215, 0.02, GOLD)
    lathe(m, [(0.205, 0.05), (0.235, 0.04), (0.245, 0.0)], GOLD)


def w_aero(m):             # nearly closed aero disc with three slots
    tyre(m, 'slick'); barrel(m, 0.12); lip(m, 0.19, SILVER)
    lathe(m, [(0.185, 0.335), (0.205, 0.29), (0.215, 0.2), (0.215, 0.1)], SILVER)
    for k in range(3):
        a = k * TAU / 3
        spoke(m, a, 0.13, 0.26, 0.05, 0.08, 0.217, 0.207, 0.004, INTAKE, bow=0.06)
    hub(m, 0.215, color=SILVER, nuts=5, nut_color=GUNMETAL)


# name in the library, display name (src/bodykit.cpp kWheelNames, same order)
WHEELS = [
    ('va_roda_cinco', 'Cinco raios', w_cinco),
    ('va_roda_vdupla', 'Raio duplo', w_raio_duplo),
    ('va_roda_multi', 'Multirraios', w_multi),
    ('va_roda_malha', 'Colmeia', w_malha),
    ('va_roda_prato', 'Prato fundo', w_prato),
    ('va_roda_turbina', 'Turbina', w_turbina),
    ('va_roda_aco', 'Aço com calota', w_aco),
    ('va_roda_estrela', 'Estrela', w_estrela),
    ('va_roda_seis', 'Seis raios', w_seis),
    ('va_roda_offroad', 'Off-road', w_offroad),
    ('va_roda_classica', 'Clássica cromada', w_classica),
    ('va_roda_aero', 'Aero', w_aero),
]


# ================================================================ spoilers
def airfoil(chord, thick, n=8, camber=0.25):
    """Closed wing section in (y, z): leading edge at y=0 (front), trailing edge at y=-chord."""
    top, bot = [], []
    for i in range(n + 1):
        s = i / n
        t = 5 * thick * (0.2969 * math.sqrt(s) - 0.126 * s - 0.3516 * s ** 2 + 0.2843 * s ** 3 - 0.1036 * s ** 4)
        c = camber * thick * 4 * s * (1 - s)
        top.append((-chord * s, c + t * 0.6))
        bot.append((-chord * s, c - t))
    return top + bot[::-1][1:-1]


def wing(m, half, chord, thick, y_le, z, aoa, color, x_steps=10, camber=0.25):
    """Wing along x from -half to +half; leading edge at y_le, height z, angle of attack
    aoa (radians, trailing edge up)."""
    sec = airfoil(chord, thick, camber=camber)
    ca, sa = math.cos(aoa), math.sin(aoa)
    pts2 = [(y_le + y * ca - zz * sa, z - y * sa + zz * ca) for y, zz in sec]
    xs = np.linspace(-half, half, x_steps)
    rows = [[(x, y, zz) for y, zz in pts2] for x in xs]
    m.grid(np.transpose(np.asarray(rows), (1, 0, 2)), color, wrap=False)
    # close the section loop (wrap over the section, rows along x)
    P = np.asarray(rows)                                    # x_steps x S x 3
    m.grid(np.stack([P[:, -1], P[:, 0]], 1).transpose(1, 0, 2), color)
    for x, flip in ((-half, True), (half, False)):
        cap = [(x, y, zz) for y, zz in pts2]
        m.poly(cap[::-1] if flip else cap, color)
    return pts2


def endplate(m, x, outline, thick, color):
    """Vertical plate at x: outline in (y, z), counter-clockwise seen from +x."""
    m.prism([(y, z) for y, z in outline], x - thick / 2, x + thick / 2, color, axis=0)


def pylon(m, x, y_front, y_back, z_top, color, foot_len=0.1, foot_w=0.04, thick=0.012, lean=0.0):
    """Blade-shaped support from a flat foot pad (z = 0) up to z_top; lean shifts the top in y."""
    yc = (y_front + y_back) / 2
    # pad: the feet (flat, 6 mm thick)
    m.box([(x - foot_w / 2, yc - foot_len / 2, 0), (x + foot_w / 2, yc - foot_len / 2, 0),
           (x + foot_w / 2, yc + foot_len / 2, 0), (x - foot_w / 2, yc + foot_len / 2, 0),
           (x - foot_w / 2, yc - foot_len / 2, 0.006), (x + foot_w / 2, yc - foot_len / 2, 0.006),
           (x + foot_w / 2, yc + foot_len / 2, 0.006), (x - foot_w / 2, yc + foot_len / 2, 0.006)], color)
    # blade
    t = thick / 2
    yb0, yf0 = yc - foot_len * 0.4, yc + foot_len * 0.4
    yb1, yf1 = y_back + lean, y_front + lean
    m.box([(x - t, yb0, 0.006), (x + t, yb0, 0.006), (x + t, yf0, 0.006), (x - t, yf0, 0.006),
           (x - t, yb1, z_top), (x + t, yb1, z_top), (x + t, yf1, z_top), (x - t, yf1, z_top)], color)


def wedge_lip(m, half, y_front, y_back, h_front, h_back, color, z0=0.0, round_ends=True):
    """Low spoiler body moulded onto the boot (draped): a wedge rising to the rear."""
    xs = np.linspace(-half, half, 12)
    sec = [(y_front, z0), (y_back, z0), (y_back, z0 + h_back), (y_back + 0.012, z0 + h_back + 0.004),
           (y_front, z0 + h_front)]
    rows = []
    for x in xs:
        e = 1.0
        if round_ends:
            e = min(1.0, (half - abs(x)) / 0.06 * 0.6 + 0.4)
        rows.append([(x, y, z0 + (z - z0) * e) for y, z in sec])
    P = np.asarray(rows)
    S = P.shape[1]
    for k in range(S):                                      # faces between consecutive section points
        k2 = (k + 1) % S
        m.grid(np.stack([P[:, k2], P[:, k]], 0), color)
    for x_i, flip in ((0, True), (-1, False)):
        cap = list(P[x_i])
        m.poly(cap[::-1] if flip else cap, color)


def s_labio(m):
    wedge_lip(m, 0.85, 0.04, -0.14, 0.004, 0.03, PAINT)


def s_cauda(m):
    wedge_lip(m, 0.82, 0.08, -0.2, 0.004, 0.075, PAINT)


def s_simples(m):
    wing(m, 0.86, 0.2, 0.024, 0.0, 0.13, math.radians(8), PAINT)
    for x in (-0.55, 0.55):
        pylon(m, x, -0.02, -0.15, 0.13, DARK)
    for x in (-0.865, 0.865):
        endplate(m, x, [(0.01, 0.105), (0.01, 0.16), (-0.21, 0.19), (-0.21, 0.13)], 0.008, PAINT)


def s_dupla(m):
    wing(m, 0.9, 0.2, 0.022, 0.03, 0.14, math.radians(6), CARBON)
    wing(m, 0.9, 0.11, 0.014, -0.15, 0.19, math.radians(22), CARBON)
    for x in (-0.58, 0.58):
        pylon(m, x, 0.0, -0.14, 0.14, DARK)
    for x in (-0.905, 0.905):
        endplate(m, x, [(0.05, 0.11), (0.05, 0.17), (-0.26, 0.25), (-0.27, 0.15), (-0.1, 0.11)], 0.008, CARBON)


def s_gt(m):
    wing(m, 0.95, 0.28, 0.03, 0.04, 0.25, math.radians(9), CARBON)
    # gurney flap on the trailing edge
    te_y, te_z = 0.04 - 0.28 * math.cos(math.radians(9)), 0.25 + 0.28 * math.sin(math.radians(9))
    m.box([(-0.95, te_y - 0.004, te_z - 0.002), (0.95, te_y - 0.004, te_z - 0.002), (0.95, te_y + 0.004, te_z - 0.002),
           (-0.95, te_y + 0.004, te_z - 0.002), (-0.95, te_y - 0.004, te_z + 0.02), (0.95, te_y - 0.004, te_z + 0.02),
           (0.95, te_y + 0.004, te_z + 0.02), (-0.95, te_y + 0.004, te_z + 0.02)], CARBON)
    for x in (-0.5, 0.5):
        pylon(m, x, 0.0, -0.13, 0.25, GUNMETAL, foot_len=0.12, thick=0.014)
    for x in (-0.958, 0.958):
        endplate(m, x, [(0.08, 0.2), (0.08, 0.27), (-0.27, 0.33), (-0.3, 0.33), (-0.3, 0.19)], 0.01, CARBON)


def s_drag(m):
    wing(m, 0.98, 0.15, 0.018, 0.0, 0.085, math.radians(12), PAINT, x_steps=12)
    for x in (-0.6, 0.6):
        pylon(m, x, -0.01, -0.12, 0.085, DARK, foot_len=0.09)
    for x in (-0.985, 0.985):
        endplate(m, x, [(0.0, 0.07), (0.0, 0.1), (-0.16, 0.13), (-0.16, 0.08)], 0.006, PAINT)


def s_alta(m):
    wing(m, 0.88, 0.22, 0.022, 0.02, 0.36, math.radians(8), PAINT)
    for x in (-0.5, 0.5):
        pylon(m, x, 0.02, -0.12, 0.36, GUNMETAL, foot_len=0.12, thick=0.016, lean=-0.03)
    for x in (-0.885, 0.885):
        endplate(m, x, [(0.03, 0.335), (0.03, 0.39), (-0.21, 0.42), (-0.21, 0.36)], 0.008, PAINT)


def s_rally(m):
    wing(m, 0.9, 0.25, 0.028, 0.03, 0.2, math.radians(10), PAINT)
    for x in (-0.52, 0.52):
        pylon(m, x, 0.03, -0.1, 0.2, DARK, lean=-0.06)
    for x in (-0.91, 0.91):
        endplate(m, x, [(0.06, 0.12), (0.06, 0.26), (-0.25, 0.3), (-0.25, 0.12)], 0.01, CARBON)


SPOILERS = [
    ('va_aero_labio', 'Lábio', 450, s_labio),
    ('va_aero_cauda', 'Cauda de pato', 600, s_cauda),
    ('va_aero_simples', 'Asa simples', 650, s_simples),
    ('va_aero_dupla', 'Asa dupla', 850, s_dupla),
    ('va_aero_gt', 'GT', 950, s_gt),
    ('va_aero_drag', 'Drag', 600, s_drag),
    ('va_aero_alta', 'Asa alta', 800, s_alta),
    ('va_aero_rally', 'Rally', 750, s_rally),
]


# ================================================================ scoops
def scoop_shell(m, half_w, length, height, color, y0=0.0, inner=INTAKE, nx=10, ny=8):
    """Scoop: footprint rectangle at z=0, body rising to the front (+y) where the opening is."""
    def h(x, y):            # height profile: 0 at the rear and sides, max at the front
        s = (y - (y0 - length / 2)) / length                     # 0 rear .. 1 front
        e = max(0.0, 1 - (abs(x) / half_w) ** 6)
        return height * math.sin(min(s, 1.0) * math.pi / 2) ** 0.8 * e
    xs = np.linspace(-half_w, half_w, nx)
    ys = np.linspace(y0 - length / 2, y0 + length / 2, ny)
    P = [[(x, y, h(x, y)) for x in xs] for y in ys]
    m.grid(P, color)
    # intake face at the front: from the top edge down to an inner lip
    front = [(x, ys[-1], h(x, ys[-1])) for x in xs]
    lipz = [(x, ys[-1] - 0.004, max(0.004, h(x, ys[-1]) * 0.18)) for x in xs]
    m.grid([lipz, front], inner)
    m.grid([[(x, ys[-1] - 0.004, z) for x, _, z in lipz], [(x, ys[-1] - 0.06, 0.003) for x in xs]], inner)


def b_simples(m):
    scoop_shell(m, 0.42, 0.3, 0.07, PAINT)


def b_duplo(m):
    for xc in (-0.23, 0.23):
        sub = Mesh()
        scoop_shell(sub, 0.19, 0.28, 0.065, PAINT)
        M = np.eye(4); M[3, 0] = xc
        m.merge(sub, M)


def b_naca(m):
    # low plate with a darker NACA-shaped duct on top (flush look)
    plate = [(-0.3, -0.15), (0.3, -0.15), (0.38, 0.15), (-0.38, 0.15)]
    m.prism(plate, 0.0, 0.006, PAINT)
    for xc in (-0.17, 0.17):
        duct = [(xc - 0.03, -0.12), (xc + 0.03, -0.12), (xc + 0.1, 0.13), (xc - 0.1, 0.13)]
        m.prism(duct, 0.006, 0.0075, INTAKE)


def b_bolha(m):            # power bulge: smooth dome, painted
    nx, ny = 14, 10
    xs = np.linspace(-0.44, 0.44, nx)
    ys = np.linspace(-0.16, 0.16, ny)
    P = [[(x, y, 0.05 * max(0.0, 1 - (abs(x) / 0.44) ** 4) * max(0.0, 1 - (abs(y) / 0.16) ** 4)) for x in xs] for y in ys]
    m.grid(P, PAINT)


BONNETS = [
    ('va_capo_simples', 'Entrada simples', 350, b_simples),
    ('va_capo_dupla', 'Entrada dupla', 450, b_duplo),
    ('va_capo_naca', 'Dutos NACA', 300, b_naca),
    ('va_capo_bolha', 'Bolha', 400, b_bolha),
]


def r_entrada(m):
    scoop_shell(m, 0.17, 0.42, 0.07, PAINT, y0=-0.08)


def r_baixa(m):
    plate = [(-0.17, -0.3), (0.17, -0.3), (0.2, 0.12), (-0.2, 0.12)]
    m.prism(plate, 0.0, 0.006, PAINT)
    m.prism([(-0.09, -0.26), (0.09, -0.26), (0.13, 0.09), (-0.13, 0.09)], 0.006, 0.0075, INTAKE)


ROOFS = [
    ('va_teto_entrada', 'Entrada de ar', 400, r_entrada),
    ('va_teto_naca', 'Duto NACA', 300, r_baixa),
]


# moulded onto the car's surface (tools/kit/fit.py place_draped); the rest sit on feet
DRAPED = {'va_aero_labio', 'va_aero_cauda', 'va_capo_simples', 'va_capo_dupla', 'va_capo_naca', 'va_capo_bolha',
          'va_teto_entrada', 'va_teto_naca'}


def build_all():
    """[(name, Mesh)] of every part, wheels last."""
    out = []
    for name, _, _, f in SPOILERS + BONNETS + ROOFS:
        m = Mesh(); f(m); out.append((name, m))
    for name, _, f in WHEELS:
        m = Mesh(); f(m); out.append((name, m))
    return out


def library_clump():
    clump = rw.Clump()
    clump.frames.append(rw.Frame('va_biblioteca'))
    for name, m in build_all():
        fi = len(clump.frames)
        clump.frames.append(rw.Frame(name, parent=0))
        clump.atomics.append((fi, len(clump.geometries)))
        clump.geometries.append(m.geometry())
    return clump


def previews(clump, path):
    import preview
    ims, labs = [], []
    for fi, gi in clump.atomics:
        g = clump.geometries[gi]
        cols = np.array([np.array(g.materials[i].color[:3], float) for i in g.tris[:, 3]])
        cols[(cols == (60, 255, 0)).all(1)] = (170, 40, 40)
        name = clump.frames[fi].name
        view = 'lado' if 'roda' in name else 'tras34'
        verts = g.verts.astype(float)
        if 'roda' in name:       # look at the outer face, a bit from the front
            yaw = math.radians(-60)
            R = np.array([[math.cos(yaw), math.sin(yaw), 0], [-math.sin(yaw), math.cos(yaw), 0], [0, 0, 1]])
            verts = verts @ R
        ims.append(preview.render([(verts[g.tris[:, :3]], cols)], view, cell=0.004 if 'roda' in name else 0.006,
                                  size=(300, 300) if 'roda' in name else (420, 220)))
        labs.append(f'{name} ({len(g.tris) // 2} tri)')
    preview.sheet(ims, labs, cols=4, title='Vice Andreas - biblioteca original').save(path)


def main():
    import cars
    ap = argparse.ArgumentParser()
    ap.add_argument('--previews', action='store_true')
    ap.add_argument('--out', default=os.path.join(cars.MOD, 'pecas', 'pecas.vadff'))
    a = ap.parse_args()
    clump = library_clump()
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    open(a.out, 'wb').write(rw.write_dff(clump))
    total = sum(len(g.tris) for g in clump.geometries)
    print(f'{a.out}: {len(clump.atomics)} pecas, {total} triangulos')
    if a.previews:
        prev = os.path.join(cars.GAME, 'ViceAndreas_src', 'kit_previas')
        os.makedirs(prev, exist_ok=True)
        previews(clump, os.path.join(prev, 'biblioteca.png'))


if __name__ == '__main__':
    main()
