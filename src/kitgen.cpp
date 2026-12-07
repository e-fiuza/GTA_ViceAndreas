// Body kit generation inside the game, for each car model the player has.
//
// Nothing of the car is shipped or copied to disk: when a car first needs its
// parts (tuning shop menu, tuned car loaded from a save), this reads the car's
// own model from memory (CVehicleModelInfo clump), measures it and builds:
//   * placements for the library parts (spoilers, scoops: tools/kit/fit.py)
//   * parts moulded on this car (lips, splitter, diffusers, skirts: gen.py;
//     low library parts draped over the panel: fit.py place_draped)
//   * window tint: dark copies of the car's own glass triangles
// The generated meshes go into one RW clump per model, written to a memory
// buffer as a small DFF and read back through the game's own clump reader.
// This is a direct port of tools/kit (Python, kept as the reference): same
// numbers, same tests; tools/kit/compara.py checks both agree on every car.
// Anything unexpected (null pointer, absurd counts, no memory) = no parts for
// that model, never a crash.
#include "va.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <initializer_list>

namespace {
constexpr uintptr_t kModelInfos = 0x92D4C8;
constexpr uintptr_t kFrameNodeName = 0x580600, kFrameForAllChildren = 0x645060, kFrameForAllObjects = 0x6453B0;
constexpr uintptr_t kStreamOpen = 0x6459C0, kStreamClose = 0x6458F0, kStreamFindChunk = 0x64FAC0;
constexpr uintptr_t kClumpStreamRead = 0x641A10;
constexpr int rwSTREAMMEMORY = 3, rwSTREAMREAD = 1, rwID_CLUMP = 0x10;
// CVehicleModelInfo (checked against the DFFs: tools/kit/memdump.py)
constexpr int kMiClump = 0x28, kMiWheelScale = 0x40, kMiHandlingId = 0x46, kMiPos = 0x50;
constexpr int kHandlingSize = 0xDC, kHandlingLower = 0xBC;
// tools/kit constants
constexpr double CELL = 0.01, MIN_CLEARANCE = 0.06;
constexpr double FLOAT_MAX = 0.008, SINK_MAX = 0.020, PEN_TOL = 0.006, DRAPE_LIFT = 0.003;
constexpr double PI = 3.14159265358979323846;
}

static bool g_oom;

// ---------------------------------------------------------------- small containers (POD, explicit free)
template <class T> struct Vec {
    T* p; int n, cap;
    bool reserve(int c) {
        if (c <= cap) return true;
        T* q = static_cast<T*>(realloc(p, sizeof(T) * (size_t)c));
        if (!q) { g_oom = true; return false; }
        p = q; cap = c;
        return true;
    }
    void push(const T& v) { if (n == cap && !reserve(cap ? cap * 2 : 64)) return; p[n++] = v; }
    bool resize(int k) { if (!reserve(k)) return false; n = k; return true; }
    // after a failed allocation n/cap no longer match what callers expect; an index outside the
    // block lands on a scratch slot instead of foreign memory and g_oom discards the whole result
    T& operator[](int i) { if ((unsigned)i < (unsigned)cap) return p[i]; static T dummy; dummy = T{}; g_oom = true; return dummy; }
    const T& operator[](int i) const { if ((unsigned)i < (unsigned)cap) return p[i]; static T dummy; dummy = T{}; g_oom = true; return dummy; }
    void release() { free(p); p = nullptr; n = cap = 0; }
};

struct V3 { double x, y, z; };
static V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
static V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static double Len(V3 a) { return sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }

struct M4 { double m[4][4]; };     // row vectors: v' = [v,1] * M  (rows right, up, at, pos)
static M4 Ident() { M4 r{}; for (int i = 0; i < 4; i++) r.m[i][i] = 1; return r; }
static M4 Mul(const M4& a, const M4& b) {
    M4 r{};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            double s = 0;
            for (int k = 0; k < 4; k++) s += a.m[i][k] * b.m[k][j];
            r.m[i][j] = s;
        }
    return r;
}
static V3 Xf(V3 v, const M4& M) {
    return {v.x * M.m[0][0] + v.y * M.m[1][0] + v.z * M.m[2][0] + M.m[3][0],
            v.x * M.m[0][1] + v.y * M.m[1][1] + v.z * M.m[2][1] + M.m[3][1],
            v.x * M.m[0][2] + v.y * M.m[1][2] + v.z * M.m[2][2] + M.m[3][2]};
}
static V3 XfDir(V3 v, const M4& M) {
    return {v.x * M.m[0][0] + v.y * M.m[1][0] + v.z * M.m[2][0], v.x * M.m[0][1] + v.y * M.m[1][1] + v.z * M.m[2][1],
            v.x * M.m[0][2] + v.y * M.m[1][2] + v.z * M.m[2][2]};
}
static M4 InvAffine(const M4& a) {
    const double(*m)[4] = a.m;
    double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                 m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    M4 r = Ident();
    if (fabs(det) < 1e-12) return r;
    double id = 1.0 / det;
    r.m[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * id;
    r.m[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * id;
    r.m[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * id;
    r.m[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * id;
    r.m[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * id;
    r.m[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * id;
    r.m[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * id;
    r.m[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * id;
    r.m[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * id;
    for (int j = 0; j < 3; j++) r.m[3][j] = -(m[3][0] * r.m[0][j] + m[3][1] * r.m[1][j] + m[3][2] * r.m[2][j]);
    return r;
}
static M4 FromRw(const float* f) {      // RwMatrix: right, flags, up, pad, at, pad, pos, pad
    M4 r = Ident();
    for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) r.m[i][j] = f[i * 4 + j];
    return r;
}

// ---------------------------------------------------------------- numeric helpers (numpy equivalents)
static int CmpD(const void* a, const void* b) {
    double x = *static_cast<const double*>(a), y = *static_cast<const double*>(b);
    return x < y ? -1 : x > y ? 1 : 0;
}
static double Median(Vec<double>& a) {          // sorts a
    if (!a.n) return 0;
    qsort(a.p, a.n, sizeof(double), CmpD);
    return a.n % 2 ? a[a.n / 2] : (a[a.n / 2 - 1] + a[a.n / 2]) / 2;
}
static double Percentile(Vec<double>& a, double q) {   // linear, sorts a
    if (!a.n) return 0;
    qsort(a.p, a.n, sizeof(double), CmpD);
    double pos = (a.n - 1) * q / 100.0;
    int lo = (int)floor(pos);
    if (lo >= a.n - 1) return a[a.n - 1];
    return a[lo] + (a[lo + 1] - a[lo]) * (pos - lo);
}
// least squares polynomial (deg 1 or 2), coefficients highest power first (numpy.polyfit)
static bool PolyFit(const double* x, const double* y, const bool* keep, int n, int deg, double* c) {
    double A[3][4] = {};
    int k = deg + 1, used = 0;
    for (int i = 0; i < n; i++) {
        if (keep && !keep[i]) continue;
        double p[3] = {1, x[i], x[i] * x[i]};
        used++;
        for (int r = 0; r < k; r++) {
            for (int s = 0; s < k; s++) A[r][s] += p[deg - r] * p[deg - s];
            A[r][k] += p[deg - r] * y[i];
        }
    }
    if (used < k) return false;
    for (int col = 0; col < k; col++) {             // gaussian elimination, partial pivoting
        int piv = col;
        for (int r = col + 1; r < k; r++) if (fabs(A[r][col]) > fabs(A[piv][col])) piv = r;
        if (fabs(A[piv][col]) < 1e-300) return false;
        for (int s = 0; s <= k; s++) { double t = A[col][s]; A[col][s] = A[piv][s]; A[piv][s] = t; }
        for (int r = 0; r < k; r++) {
            if (r == col) continue;
            double f = A[r][col] / A[col][col];
            for (int s = col; s <= k; s++) A[r][s] -= f * A[col][s];
        }
    }
    for (int r = 0; r < k; r++) c[r] = A[r][k] / A[r][r];
    return true;
}
static double PolyVal(const double* c, int deg, double x) {
    double r = 0;
    for (int i = 0; i <= deg; i++) r = r * x + c[i];
    return r;
}

// ---------------------------------------------------------------- rasterizer (geom.raster)
// tri: T triangles x 9 doubles (u, v, depth per corner). Keeps the max or min depth per
// cell and the index of the triangle that produced it (-1 = empty).
static void Raster(const double* tri, int T, double u0, double v0, double cell, int W, int H, bool keepMax,
                   double* depth, int* tid) {
    for (int k = 0; k < W * H; k++) { depth[k] = keepMax ? -INFINITY : INFINITY; tid[k] = -1; }
    for (int t = 0; t < T; t++) {
        const double* q = tri + (size_t)t * 9;
        double ax = (q[0] - u0) / cell, ay = (q[1] - v0) / cell;
        double bx = (q[3] - u0) / cell, by = (q[4] - v0) / cell;
        double cx = (q[6] - u0) / cell, cy = (q[7] - v0) / cell;
        double mnx = fmin(ax, fmin(bx, cx)), mxx = fmax(ax, fmax(bx, cx));
        double mny = fmin(ay, fmin(by, cy)), mxy = fmax(ay, fmax(by, cy));
        if (!(mxx > -1 && mnx < W + 1 && mxy > -1 && mny < H + 1)) continue;   // also drops NaN
        int x0 = (int)floor(mnx - 0.5) + 1, x1 = (int)floor(mxx - 0.5);
        int y0 = (int)floor(mny - 0.5) + 1, y1 = (int)floor(mxy - 0.5);
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > W - 1) x1 = W - 1;
        if (y1 > H - 1) y1 = H - 1;
        if (x1 < x0 || y1 < y0) continue;
        double den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
        if (!(fabs(den) > 1e-12)) continue;
        for (int y = y0; y <= y1; y++) {
            double py = y + 0.5;
            for (int x = x0; x <= x1; x++) {
                double px = x + 0.5;
                double l1 = ((by - cy) * (px - cx) + (cx - bx) * (py - cy)) / den;
                double l2 = ((cy - ay) * (px - cx) + (ax - cx) * (py - cy)) / den;
                double l3 = 1 - l1 - l2;
                if (l1 < -1e-9 || l2 < -1e-9 || l3 < -1e-9) continue;
                double z = l1 * q[2] + l2 * q[5] + l3 * q[8];
                int k = y * W + x;
                if (keepMax ? z > depth[k] : z < depth[k]) { depth[k] = z; tid[k] = t; }
            }
        }
    }
}

// ---------------------------------------------------------------- the car, read from memory (cars.Car)
static void* ModelInfo(int id) { return (id >= 0 && id < 6500) ? Mem<void*>(kModelInfos + id * 4) : nullptr; }

static bool StartsI(const char* s, const char* p) { return _strnicmp(s, p, strlen(p)) == 0; }
static bool EndsI(const char* s, const char* p) {
    size_t a = strlen(s), b = strlen(p);
    return a >= b && !_stricmp(s + a - b, p);
}

enum { POS_HEADLIGHTS, POS_TAILLIGHTS, POS_FRONTSEAT, POS_BACKSEAT, POS_EXHAUST, POS_N };
static const char* const kPosName[POS_N] = {"headlights", "taillights", "ped_frontseat", "ped_backseat", "exhaust"};

struct Atom { void* a; void* geo; int frame; };
struct Car {
    int model;
    char name[24];
    double wscale, susp;
    int nf;
    void* fr[256];
    int par[256];
    char fn[256][24];
    M4 W[256];
    V3 pos[POS_N];
    int nc;
    char comp[64][28];
    int na;
    Atom at[160];          // visible atomics
    Vec<double> t;         // car-space triangles, 9 doubles each
    Vec<int> tc;           // component of each triangle
    V3 lo, hi;
};

struct FrameWalk { Car* car; int cur; };
static void* CDECL_ WalkFrameCB(void* frame, void* data) {
    auto* w = static_cast<FrameWalk*>(data);
    Car& c = *w->car;
    if (c.nf >= 256) return frame;
    int me = c.nf++;
    c.fr[me] = frame;
    c.par[me] = w->cur;
    const char* s = CallC<const char*>(kFrameNodeName, frame);
    if (s) strncpy(c.fn[me], s, 23);
    c.fn[me][23] = 0;
    int save = w->cur;
    w->cur = me;
    CallC(kFrameForAllChildren, frame, (void*)WalkFrameCB, data);
    w->cur = save;
    return frame;
}
struct AtomWalk { Car* car; int frame; };
static void* CDECL_ WalkAtomCB(void* obj, void* data) {
    auto* w = static_cast<AtomWalk*>(data);
    Car& c = *w->car;
    if (*static_cast<uint8_t*>(obj) == 1 && (Fld<uint8_t>(obj, 2) & 4) && c.na < 160) {
        void* g = Fld<void*>(obj, 0x18);
        if (g) c.at[c.na++] = Atom{obj, g, w->frame};
    }
    return obj;
}

static int FrameIndex(const Car& c, const char* name) {
    for (int i = 0; i < c.nf; i++) if (!_stricmp(c.fn[i], name)) return i;
    return -1;
}
static bool FramePos(const Car& c, const char* name, V3* out) {
    for (int k = 0; k < POS_N; k++)
        if (!_stricmp(name, kPosName[k])) { *out = c.pos[k]; return true; }
    int i = FrameIndex(c, name);
    if (i < 0) return false;
    *out = V3{c.W[i].m[3][0], c.W[i].m[3][1], c.W[i].m[3][2]};
    return true;
}
static int CompIndex(const Car& c, const char* name) {
    for (int i = 0; i < c.nc; i++) if (!_stricmp(c.comp[i], name)) return i;
    return -1;
}

// geometry access with sanity checks
struct GeoView {
    int nv, nt, nm;
    const float* v;
    const float* n;       // may be null
    void** mats;
    Vec<int> tris;        // a b c mat (as drawn: the mesh header)
};
static bool ReadGeo(void* g, GeoView& gv) {
    gv.nv = Fld<int>(g, 0x14);
    gv.nm = Fld<int>(g, 0x24);
    gv.mats = Fld<void**>(g, 0x20);
    void* mt = Fld<void*>(g, 0x5C);
    if (gv.nv <= 0 || gv.nv > 65536 || gv.nm < 0 || gv.nm > 256 || !mt || (gv.nm && !gv.mats)) return false;
    gv.v = Fld<const float*>(mt, 0x14);
    gv.n = Fld<const float*>(mt, 0x18);
    if (!gv.v) return false;
    gv.tris.n = 0;
    uint8_t* mh = Fld<uint8_t*>(g, 0x54);
    if (mh) {
        uint32_t flags = *reinterpret_cast<uint32_t*>(mh);
        int nmesh = *reinterpret_cast<uint16_t*>(mh + 4);
        uint32_t first = *reinterpret_cast<uint32_t*>(mh + 12);
        if (nmesh > 256 || first > 4096) return false;
        uint8_t* mesh = mh + 16 + first;
        for (int k = 0; k < nmesh; k++) {
            const uint16_t* idx = *reinterpret_cast<uint16_t**>(mesh + k * 12);
            int ni = *reinterpret_cast<int*>(mesh + k * 12 + 4);
            void* mat = *reinterpret_cast<void**>(mesh + k * 12 + 8);
            if (ni < 0 || ni > 600000 || (ni && !idx)) return false;
            int mi = 0;
            for (int i = 0; i < gv.nm; i++) if (gv.mats[i] == mat) { mi = i; break; }
            auto add = [&](int a, int b, int c) {
                if (a >= gv.nv || b >= gv.nv || c >= gv.nv) return;
                gv.tris.push(a); gv.tris.push(b); gv.tris.push(c); gv.tris.push(mi);
            };
            if (flags & 1) {
                for (int i = 0; i + 2 < ni; i++) {
                    int a = idx[i], b = idx[i + 1], c = idx[i + 2];
                    if (a == b || b == c || a == c) continue;
                    if (i % 2 == 0) add(a, b, c); else add(b, a, c);
                }
            } else {
                for (int i = 0; i + 2 < ni; i += 3) add(idx[i], idx[i + 1], idx[i + 2]);
            }
        }
    } else {                                           // no mesh header: the plain triangle list
        gv.nt = Fld<int>(g, 0x10);
        const uint16_t* t = Fld<const uint16_t*>(g, 0x2C);
        if (gv.nt < 0 || gv.nt > 300000 || (gv.nt && !t)) return false;
        for (int i = 0; i < gv.nt; i++) {
            const uint16_t* q = t + i * 4;
            if (q[0] >= gv.nv || q[1] >= gv.nv || q[2] >= gv.nv) continue;
            gv.tris.push(q[0]); gv.tris.push(q[1]); gv.tris.push(q[2]); gv.tris.push(q[3] < gv.nm ? q[3] : 0);
        }
    }
    gv.nt = gv.tris.n / 4;
    return !g_oom;
}

static const char* const kCollapsed[] = {"bump_front", "bump_rear", "wing_rf", "wing_rr", "door_rf", "door_rr", "wing_lf",
                                         "wing_lr", "door_lf", "door_lr", "bonnet", "boot", "windscreen"};

static void FreeCar(Car* c) {
    if (!c) return;
    c->t.release();
    c->tc.release();
    free(c);
}

static void* HandlingFor(int model, void* veh) {
    if (veh && Fld<int16_t>(veh, O::ModelIndex) == model) return Fld<void*>(veh, O::Handling);
    void* mi = ModelInfo(model);
    if (!mi) return nullptr;
    int hid = Fld<int16_t>(mi, kMiHandlingId);
    void* found = nullptr;
    ForEachVehicle([&](void* v) {
        if (found) return;
        int m = Fld<int16_t>(v, O::ModelIndex);
        uint8_t* h = Fld<uint8_t*>(v, O::Handling);
        if (m == model && h) { found = h; return; }
        void* mi2 = ModelInfo(m);
        if (!h || !mi2 || IsBadReadPtr(h, 4)) return;
        int hid2 = Fld<int16_t>(mi2, kMiHandlingId);
        if (*reinterpret_cast<int*>(h) != hid2) return;
        uint8_t* cand = h + (hid - hid2) * kHandlingSize;     // the game's table (tuned cars have copies: checked)
        if (!IsBadReadPtr(cand, kHandlingSize) && *reinterpret_cast<int*>(cand) == hid) found = cand;
    });
    return found;
}

static Car* ReadCar(int model, void* veh) {
    void* mi = ModelInfo(model);
    if (!mi) return nullptr;
    void* clump = Fld<void*>(mi, kMiClump);
    if (!clump || *static_cast<uint8_t*>(clump) != 2) return nullptr;
    void* root = Fld<void*>(clump, 4);
    if (!root) return nullptr;
    Car* c = static_cast<Car*>(calloc(1, sizeof(Car)));
    if (!c) return nullptr;
    c->model = model;
    strncpy(c->name, reinterpret_cast<const char*>(mi) + 4, 23);
    c->wscale = Fld<float>(mi, kMiWheelScale);
    for (int k = 0; k < POS_N; k++) {
        const float* p = reinterpret_cast<const float*>(reinterpret_cast<uint8_t*>(mi) + kMiPos + k * 12);
        c->pos[k] = V3{p[0], p[1], p[2]};
    }
    void* hd = HandlingFor(model, veh);
    c->susp = hd ? Fld<float>(hd, kHandlingLower) : -0.15;
    FrameWalk fw{c, -1};
    WalkFrameCB(root, &fw);
    for (int i = 0; i < c->nf; i++) {
        M4 L = FromRw(reinterpret_cast<const float*>(reinterpret_cast<uint8_t*>(c->fr[i]) + 0x10));
        c->W[i] = c->par[i] >= 0 ? Mul(L, c->W[c->par[i]]) : L;
        AtomWalk aw{c, i};
        CallC(kFrameForAllObjects, c->fr[i], (void*)WalkAtomCB, &aw);
    }
    c->lo = V3{1e9, 1e9, 1e9};
    c->hi = V3{-1e9, -1e9, -1e9};
    GeoView gv{};
    for (int k = 0; k < c->na; k++) {
        char name[28];
        snprintf(name, sizeof name, "%s", c->fn[c->at[k].frame]);
        if (EndsI(name, "_dummy")) {
            size_t L = strlen(name) - 6;
            for (const char* cp : kCollapsed)
                if (strlen(cp) == L && !_strnicmp(name, cp, L)) { snprintf(name + L, sizeof name - L, "_hi_ok"); break; }
        }
        if (EndsI(name, "_dam") || EndsI(name, "_vlo") || StartsI(name, "wheel") || StartsI(name, "extra") || EndsI(name, "_lo"))
            continue;
        if (!ReadGeo(c->at[k].geo, gv)) { gv.tris.release(); FreeCar(c); return nullptr; }
        if (gv.nt == 0 || c->nc >= 64) continue;
        int ci = c->nc++;
        snprintf(c->comp[ci], sizeof c->comp[ci], "%s", name);
        const M4& W = c->W[c->at[k].frame];
        for (int i = 0; i < gv.nt; i++) {
            for (int j = 0; j < 3; j++) {
                const float* p = gv.v + gv.tris[i * 4 + j] * 3;
                V3 w = Xf(V3{p[0], p[1], p[2]}, W);
                c->t.push(w.x); c->t.push(w.y); c->t.push(w.z);
                c->lo = V3{fmin(c->lo.x, w.x), fmin(c->lo.y, w.y), fmin(c->lo.z, w.z)};
                c->hi = V3{fmax(c->hi.x, w.x), fmax(c->hi.y, w.y), fmax(c->hi.z, w.z)};
            }
            c->tc.push(ci);
        }
    }
    gv.tris.release();
    if (g_oom || c->tc.n == 0) { FreeCar(c); return nullptr; }
    return c;
}

// ---------------------------------------------------------------- top view (fit.TopMap)
struct Top {
    double lo0, lo1;
    int W, H;
    double* h;
    int* cp;
};
static bool MakeTop(const Car& c, Top& t) {
    t.lo0 = c.lo.x - 0.05;
    t.lo1 = c.lo.y - 0.05;
    t.W = (int)((c.hi.x + 0.05 - t.lo0) / CELL) + 1;
    t.H = (int)((c.hi.y + 0.05 - t.lo1) / CELL) + 1;
    if (t.W <= 0 || t.H <= 0 || (double)t.W * t.H > 4e6) return false;
    t.h = static_cast<double*>(malloc(sizeof(double) * t.W * t.H));
    t.cp = static_cast<int*>(malloc(sizeof(int) * t.W * t.H));
    if (!t.h || !t.cp || g_oom || c.t.n < c.tc.n * 9) { free(t.h); free(t.cp); return false; }
    Raster(c.t.p, c.tc.n, t.lo0, t.lo1, CELL, t.W, t.H, true, t.h, t.cp);
    for (int k = 0; k < t.W * t.H; k++) t.cp[k] = t.cp[k] >= 0 ? c.tc[t.cp[k]] : -1;
    return true;
}
static void FreeTop(Top& t) { free(t.h); free(t.cp); t.h = nullptr; t.cp = nullptr; }
static int ClampI(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int TopI(const Top& t, double y) { return ClampI((int)((y - t.lo1) / CELL), 0, t.H - 1); }
static int TopJ(const Top& t, double x) { return ClampI((int)((x - t.lo0) / CELL), 0, t.W - 1); }
static double TopH(const Top& t, double x, double y) { return t.h[TopI(t, y) * t.W + TopJ(t, x)]; }
static int TopC(const Top& t, double x, double y) { return t.cp[TopI(t, y) * t.W + TopJ(t, x)]; }
static double TopX(const Top& t, int j) { return t.lo0 + (j + 0.5) * CELL; }
static double TopY(const Top& t, int i) { return t.lo1 + (i + 0.5) * CELL; }

struct Ids { int v[2]; int n; };
static bool InIds(const Ids* ids, int c) {
    if (!ids) return true;
    for (int i = 0; i < ids->n; i++) if (ids->v[i] == c) return true;
    return false;
}

// ---------------------------------------------------------------- library part (fit.Part)
struct Part {
    Vec<double> v;         // xyz
    Vec<int> t;            // a b c mat
    Vec<double> s;         // samples xyz: vertices, centroids, edge midpoints
    V3 lo, hi;
    double width;
    bool drape;
    void* geo;
};
static void FreePart(Part& p) { p.v.release(); p.t.release(); p.s.release(); }
static bool LoadPart(void* atomic, bool drape, Part& p) {
    p = Part{};
    p.drape = drape;
    p.geo = atomic ? Fld<void*>(atomic, 0x18) : nullptr;
    if (!p.geo) return false;
    GeoView gv{};
    if (!ReadGeo(p.geo, gv) || gv.nt == 0) { gv.tris.release(); return false; }
    p.lo = V3{1e9, 1e9, 1e9};
    p.hi = V3{-1e9, -1e9, -1e9};
    for (int i = 0; i < gv.nv; i++) {
        V3 q{gv.v[i * 3], gv.v[i * 3 + 1], gv.v[i * 3 + 2]};
        p.v.push(q.x); p.v.push(q.y); p.v.push(q.z);
        p.s.push(q.x); p.s.push(q.y); p.s.push(q.z);
        p.lo = V3{fmin(p.lo.x, q.x), fmin(p.lo.y, q.y), fmin(p.lo.z, q.z)};
        p.hi = V3{fmax(p.hi.x, q.x), fmax(p.hi.y, q.y), fmax(p.hi.z, q.z)};
    }
    for (int i = 0; i < gv.tris.n; i++) p.t.push(gv.tris[i]);
    gv.tris.release();
    auto P = [&](int k) { return V3{p.v[k * 3], p.v[k * 3 + 1], p.v[k * 3 + 2]}; };
    int nt = p.t.n / 4;
    for (int pass = 0; pass < 4; pass++)
        for (int i = 0; i < nt; i++) {
            V3 a = P(p.t[i * 4]), b = P(p.t[i * 4 + 1]), c = P(p.t[i * 4 + 2]);
            V3 q = pass == 0 ? (a + b + c) * (1.0 / 3) : pass == 1 ? (a + b) * 0.5 : pass == 2 ? (b + c) * 0.5 : (c + a) * 0.5;
            p.s.push(q.x); p.s.push(q.y); p.s.push(q.z);
        }
    p.width = p.hi.x - p.lo.x;
    return !g_oom;
}

struct Placed {
    bool ok;
    const char* why;
    M4 M;
    double gap, sink, pen, yc;
    double xc, sc[3];      // to rebuild a draped placement
};
static M4 PartMatrix(const double sc[3], double pitch, double xc, double yc) {
    M4 M = Ident();
    double c = cos(pitch), s = sin(pitch);
    M.m[0][0] = sc[0];
    M.m[1][1] = sc[1] * c; M.m[1][2] = sc[1] * s;
    M.m[2][1] = -sc[2] * s; M.m[2][2] = sc[2] * c;
    M.m[3][0] = xc; M.m[3][1] = yc;
    return M;
}

// fit.place_on_surface
static Placed PlaceRigid(const Top& top, const Part& p, double xc, double yc, const double sc[3], const Ids* ids) {
    Placed r{};
    r.xc = xc; r.yc = yc;
    memcpy(r.sc, sc, sizeof r.sc);
    int nv = p.v.n / 3;
    double zmin = 1e9;
    for (int i = 0; i < nv; i++) zmin = fmin(zmin, p.v[i * 3 + 2] * sc[2]);
    Vec<double> fy{}, hs{};
    Vec<int> feet{};
    for (int i = 0; i < nv; i++) {
        if (p.v[i * 3 + 2] * sc[2] > zmin + 0.012) continue;
        feet.push(i);
        double x = p.v[i * 3] * sc[0] + xc, y = p.v[i * 3 + 1] * sc[1] + yc;
        fy.push(y);
        hs.push(TopH(top, x, y));
    }
    auto done = [&](const char* why) { r.why = why; fy.release(); hs.release(); feet.release(); return r; };
    for (int i = 0; i < hs.n; i++) if (!isfinite(hs[i])) return done("pe fora da carroceria");
    for (int k = 0; k < feet.n; k++) {
        int i = feet[k];
        if (!InIds(ids, TopC(top, p.v[i * 3] * sc[0] + xc, p.v[i * 3 + 1] * sc[1] + yc))) return done("pe fora do painel");
    }
    double b = 0, ymin = 1e9, ymax = -1e9;
    for (int i = 0; i < fy.n; i++) { ymin = fmin(ymin, fy[i]); ymax = fmax(ymax, fy[i]); }
    if (ymax - ymin > 0.03) {
        double c2[2];
        if (PolyFit(fy.p, hs.p, nullptr, fy.n, 1, c2)) b = c2[0];
    }
    double pitch = atan(b), mp = 20 * PI / 180;
    pitch = pitch < -mp ? -mp : pitch > mp ? mp : pitch;
    M4 M = PartMatrix(sc, pitch, xc, yc);
    Vec<double> dzs{};
    for (int k = 0; k < feet.n; k++) {
        int i = feet[k];
        V3 w = Xf(V3{p.v[i * 3], p.v[i * 3 + 1], p.v[i * 3 + 2]}, M);
        dzs.push(TopH(top, w.x, w.y) - w.z);
    }
    double dz = Median(dzs);
    dzs.release();
    if (!isfinite(dz)) return done("pes nao assentam");
    M.m[3][2] += dz;
    double rmax = -1e9, rmin = 1e9;
    for (int k = 0; k < feet.n; k++) {
        int i = feet[k];
        V3 w = Xf(V3{p.v[i * 3], p.v[i * 3 + 1], p.v[i * 3 + 2]}, M);
        double res = w.z - TopH(top, w.x, w.y);
        if (!isfinite(res)) res = INFINITY;
        rmax = fmax(rmax, res);
        rmin = fmin(rmin, res);
    }
    r.gap = rmax;
    r.sink = -rmin;
    if (rmax > FLOAT_MAX || rmin < -SINK_MAX) return done("pes nao assentam");
    double worst = -1;
    bool any = false;
    int ns = p.s.n / 3;
    for (int i = 0; i < ns; i++) {
        if (!(p.s[i * 3 + 2] * sc[2] > zmin + 0.012)) continue;
        V3 w = Xf(V3{p.s[i * 3], p.s[i * 3 + 1], p.s[i * 3 + 2]}, M);
        double pen = TopH(top, w.x, w.y) - w.z;
        if (!isfinite(pen)) continue;
        worst = any ? fmax(worst, pen) : pen;
        any = true;
    }
    if (!any) worst = -1;
    r.pen = worst;
    if (worst > PEN_TOL) return done("atravessa a lataria");
    r.ok = true;
    r.M = M;
    return done(nullptr);
}

// fit.surface_height (one point)
static double SurfaceH(const Top& t, double x, double y, const Ids* ids, bool* on) {
    double fx = (x - t.lo0) / CELL - 0.5, fy = (y - t.lo1) / CELL - 0.5;
    int j0 = (int)floor(fx), i0 = (int)floor(fy);
    double tx = fx - j0, ty = fy - i0;
    int ii[4] = {i0, i0, i0 + 1, i0 + 1}, jj[4] = {j0, j0 + 1, j0, j0 + 1};
    double w[4] = {(1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty};
    bool ok4 = true;
    double bil = 0;
    for (int k = 0; k < 4; k++) {
        int i = ClampI(ii[k], 0, t.H - 1), j = ClampI(jj[k], 0, t.W - 1);
        double h = t.h[i * t.W + j];
        if (!isfinite(h) || !InIds(ids, t.cp[i * t.W + j])) ok4 = false;
        if (isfinite(h)) bil += h * w[k];
    }
    double nearH = TopH(t, x, y);
    *on = isfinite(nearH) && InIds(ids, TopC(t, x, y));
    return ok4 ? bil : nearH;
}

// fit.place_draped: the part's car-space vertices (out may be null: test only)
static Placed PlaceDraped(const Top& top, const Part& p, double xc, double yc, const double sc[3], const Ids* ids,
                          Vec<double>* out) {
    Placed r{};
    r.xc = xc; r.yc = yc;
    memcpy(r.sc, sc, sizeof r.sc);
    int nv = p.v.n / 3;
    double zmin = 1e9, hmin = 1e9, hmax = -1e9;
    for (int i = 0; i < nv; i++) zmin = fmin(zmin, p.v[i * 3 + 2] * sc[2]);
    if (out) out->n = 0;
    for (int i = 0; i < nv; i++) {
        double x = p.v[i * 3] * sc[0] + xc, y = p.v[i * 3 + 1] * sc[1] + yc;
        bool on;
        double h = SurfaceH(top, x, y, ids, &on);
        if (!on) { r.why = "pe fora do painel"; return r; }
        hmin = fmin(hmin, h);
        hmax = fmax(hmax, h);
        if (out) { out->push(x); out->push(y); out->push(h + DRAPE_LIFT + (p.v[i * 3 + 2] * sc[2] - zmin)); }
    }
    if (hmax - hmin > 0.35) { r.why = "painel irregular"; return r; }
    r.ok = true;
    r.M = PartMatrix(sc, 0, xc, yc);
    r.pen = -1;
    return r;
}
static Placed Place(const Top& top, const Part& p, double xc, double yc, const double sc[3], const Ids* ids) {
    return p.drape ? PlaceDraped(top, p, xc, yc, sc, ids, nullptr) : PlaceRigid(top, p, xc, yc, sc, ids);
}
static void PlacedVerts(const Top& top, const Part& p, const Placed& r, const Ids* ids, Vec<double>& out) {
    out.n = 0;
    if (p.drape) { PlaceDraped(top, p, r.xc, r.yc, r.sc, ids, &out); return; }
    for (int i = 0; i < p.v.n / 3; i++) {
        V3 w = Xf(V3{p.v[i * 3], p.v[i * 3 + 1], p.v[i * 3 + 2]}, r.M);
        out.push(w.x); out.push(w.y); out.push(w.z);
    }
}

static double TopMax(const Top& t) {
    double m = -INFINITY;
    for (int k = 0; k < t.W * t.H; k++) if (isfinite(t.h[k])) m = fmax(m, t.h[k]);
    return m;
}

// fit.fit_spoiler: returns placement, frame ("boot_dummy" / "chassis_dummy")
static Placed FitSpoiler(const Car& car, const Top& top, const Part& part, const char** frame, Ids* idsOut) {
    *frame = "chassis_dummy";
    Placed fail{};
    int boot = CompIndex(car, "boot_hi_ok"), ch = CompIndex(car, "chassis_hi");
    V3 rw;
    double ylim = FramePos(car, "wheel_rb_dummy", &rw) ? rw.y : 0.0;
    Ids ids{};
    if (boot >= 0) ids.v[ids.n++] = boot;
    if (ch >= 0 && ch != boot) ids.v[ids.n++] = ch;
    *idsOut = ids;
    auto mask = [&](int i, int j) { return TopY(top, i) < ylim && ids.n && InIds(&ids, top.cp[i * top.W + j]); };
    int rowMin = -1;
    for (int i = 0; i < top.H && rowMin < 0; i++)
        for (int j = 0; j < top.W; j++) if (mask(i, j)) { rowMin = i; break; }
    if (rowMin < 0) { fail.why = "sem traseira"; return fail; }
    double back = part.lo.y;
    double yEdge = TopY(top, rowMin);
    Placed valid[19];
    int nValid = 0;
    const char* lastWhy = "sem lugar";
    for (int k = 0; k < 19; k++) {
        double yRow = yEdge + k * CELL;
        int i = TopI(top, yRow);
        double hc = top.h[i * top.W + TopJ(top, 0.0)];
        if (!isfinite(hc)) continue;
        int ja = -1, jb = -1, cnt = 0;
        for (int j = 0; j < top.W; j++)
            if (mask(i, j) && fabs(top.h[i * top.W + j] - hc) < 0.07) { if (ja < 0) ja = j; jb = j; cnt++; }
        if (cnt < 2) continue;
        double xa = TopX(top, ja), xb = TopX(top, jb);
        double sx = 0.94 * (xb - xa) / part.width;
        if (sx < 0.7) { lastWhy = "traseira estreita"; continue; }
        sx = fmin(sx, 1.15);
        double yc = yRow - back + 0.015;
        double sc[3] = {sx, 1.0, 1.0};
        Placed r = Place(top, part, (xa + xb) / 2, yc, sc, &ids);
        if (r.ok) { r.yc = yc; valid[nValid++] = r; }
        else lastWhy = r.why;
    }
    if (!nValid) { fail.why = lastWhy; return fail; }
    int best = 0;
    double bestKey = 1e18;
    for (int k = 0; k < nValid; k++) {
        double key = valid[k].gap + 0.3 * valid[k].sink + 0.15 * (valid[k].yc - valid[0].yc);
        if (key < bestKey) { bestKey = key; best = k; }
    }
    Placed r = valid[best];
    double roof = TopMax(top);
    Vec<double> pts{};
    PlacedVerts(top, part, r, &ids, pts);
    int n = pts.n / 3;
    double base = 1e9;
    for (int i = 0; i < n; i++) base = fmin(base, pts[i * 3 + 2]);
    if (base > roof - 0.30) { pts.release(); fail.why = "sem tampa traseira (van/utilitario)"; return fail; }
    bool onBoot = boot >= 0;
    for (int i = 0; i < n && onBoot; i++) {
        if (!part.drape && pts[i * 3 + 2] > base + 0.03) continue;
        if (TopC(top, pts[i * 3], pts[i * 3 + 1]) != boot) onBoot = false;
    }
    pts.release();
    *frame = onBoot ? "boot_dummy" : "chassis_dummy";
    return r;
}

static Placed FitBonnet(const Car& car, const Top& top, const Part& part, Ids* idsOut) {
    Placed fail{};
    int bon = CompIndex(car, "bonnet_hi_ok");
    if (bon < 0) { fail.why = "sem capo"; return fail; }
    Ids ids{{bon, 0}, 1};
    *idsOut = ids;
    int rmin = -1, rmax = -1, cmin = -1, cmax = -1;
    for (int i = 0; i < top.H; i++)
        for (int j = 0; j < top.W; j++)
            if (top.cp[i * top.W + j] == bon) {
                if (rmin < 0) rmin = i;
                rmax = i;
                if (cmin < 0 || j < cmin) cmin = j;
                if (j > cmax) cmax = j;
            }
    if (rmin < 0) { fail.why = "sem capo"; return fail; }
    double ylo = TopY(top, rmin), yhi = TopY(top, rmax);
    V3 ws;
    bool rearFirst = !FramePos(car, "windscreen_dummy", &ws) || ws.y < (ylo + yhi) / 2;
    double length = yhi - ylo;
    double bw = TopX(top, cmax) - TopX(top, cmin);
    double s = 0.55 * bw / part.width;
    s = s < 0.55 ? 0.55 : s > 1.0 ? 1.0 : s;
    double sc[3] = {s, s, s};
    Placed best{};
    bool have = false;
    const char* lastWhy = "sem lugar";
    for (int k = 0; k < 15; k++) {
        double f = rearFirst ? 0.30 + (0.65 - 0.30) * k / 14 : 0.70 + (0.35 - 0.70) * k / 14;
        double yc = ylo + f * length;
        Placed r = Place(top, part, 0.0, yc, sc, &ids);
        if (r.ok && (!have || r.gap < best.gap)) {
            best = r;
            have = true;
            if (r.gap < 0.004) break;
        }
        lastWhy = r.ok ? nullptr : r.why;
    }
    if (!have) { fail.why = lastWhy ? lastWhy : "sem lugar"; return fail; }
    return best;
}

static Placed FitRoof(const Car& car, const Top& top, const Part& part, Ids* idsOut) {
    Placed fail{};
    int ch = CompIndex(car, "chassis_hi");
    Ids ids{{ch, 0}, 1};
    *idsOut = ids;
    double hmax = TopMax(top);
    V3 seat;
    if (FramePos(car, "ped_frontseat", &seat) && hmax - seat.z < 0.75) { fail.why = "sem teto (conversivel?)"; return fail; }
    int rows = 0, rmax = -1;
    for (int i = 0; i < top.H; i++) {
        bool any = false;
        for (int j = 0; j < top.W && !any; j++)
            any = top.cp[i * top.W + j] == ch && top.h[i * top.W + j] > hmax - 0.08 && fabs(TopX(top, j)) < 0.45;
        if (any) { rows++; rmax = i; }
    }
    if (rows < 20) { fail.why = "teto pequeno demais"; return fail; }
    double yfront = TopY(top, rmax);
    double front = part.hi.y;
    double sc[3] = {1, 1, 1};
    const char* lastWhy = "sem lugar";
    for (int k = 0; k < 40; k++) {
        double yc = yfront - front - 0.06 - k * 0.01;
        Placed r = Place(top, part, 0.0, yc, sc, &ids);
        if (r.ok) return r;
        lastWhy = r.why;
    }
    fail.why = lastWhy;
    return fail;
}

// ---------------------------------------------------------------- meshes (gen.Mesh)
struct Mesh {
    Vec<double> v;         // xyz, one set per face (flat)
    Vec<int> t;            // a b c mat
    uint32_t mats[8];      // RGBA
    int nm;
    int mat(uint32_t rgba) {
        for (int i = 0; i < nm; i++) if (mats[i] == rgba) return i;
        if (nm < 8) mats[nm++] = rgba;
        return nm - 1;
    }
    int vert(V3 p) { v.push(p.x); v.push(p.y); v.push(p.z); return v.n / 3 - 1; }
    void tri(V3 a, V3 b, V3 c, int mi) {
        int k = vert(a); vert(b); vert(c);
        t.push(k); t.push(k + 1); t.push(k + 2); t.push(mi);
    }
    void quad(V3 a, V3 b, V3 c, V3 d, int mi) {
        int k = vert(a); vert(b); vert(c); vert(d);
        t.push(k); t.push(k + 1); t.push(k + 2); t.push(mi);
        t.push(k); t.push(k + 2); t.push(k + 3); t.push(mi);
    }
    // rings: n rings of P points each (row-major)
    void strip(const V3* R, int n, int P, int mi, bool closedEnds = true) {
        for (int i = 0; i + 1 < n; i++)
            for (int j = 0; j < P; j++) {
                int j2 = (j + 1) % P;
                quad(R[i * P + j], R[(i + 1) * P + j], R[(i + 1) * P + j2], R[i * P + j2], mi);
            }
        if (!closedEnds) return;
        for (int e = 0; e < 2; e++) {
            const V3* ring = R + (e ? (n - 1) * P : 0);
            V3 c{0, 0, 0};
            for (int j = 0; j < P; j++) c = c + ring[j];
            c = c * (1.0 / P);
            for (int j = 0; j < P; j++) {
                V3 a = ring[j], b = ring[(j + 1) % P];
                if (e == 0) tri(c, b, a, mi); else tri(c, a, b, mi);
            }
        }
    }
    void release() { v.release(); t.release(); }
};
static uint32_t Rgba(int r, int g, int b, int a = 255) { return (uint32_t)r | g << 8 | b << 16 | (uint32_t)a << 24; }
static const uint32_t CARBON = Rgba(28, 28, 30), PAINT = Rgba(60, 255, 0);

// ---------------------------------------------------------------- generated parts (gen.py)
static double GroundZ(const Car& c) {
    static const char* const w[4] = {"wheel_lf_dummy", "wheel_rf_dummy", "wheel_lb_dummy", "wheel_rb_dummy"};
    double zmin = 1e9;
    bool any = false;
    for (const char* n : w) {
        V3 p;
        if (FramePos(c, n, &p)) { zmin = fmin(zmin, p.z); any = true; }
    }
    if (!any) return c.lo.z;
    return zmin + 0.5 * c.susp - c.wscale / 2;
}

struct Profile { Vec<double> x, z, y, gap; double s; };
static void FreeProfile(Profile& p) { p.x.release(); p.z.release(); p.y.release(); p.gap.release(); }

// gen.bumper_profile
static bool BumperProfile(const Car& car, const char* name, bool front, Profile& out) {
    out = Profile{};
    int ci = CompIndex(car, name);
    if (ci < 0) return false;
    double s = front ? 1.0 : -1.0;
    Vec<double> uvd{};
    double lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9};
    for (int k = 0; k < car.tc.n; k++) {
        if (car.tc[k] != ci) continue;
        for (int j = 0; j < 3; j++) {
            const double* q = car.t.p + (size_t)k * 9 + j * 3;
            double u[3] = {q[0], q[2], s * q[1]};
            for (int a = 0; a < 3; a++) { uvd.push(u[a]); lo[a] = fmin(lo[a], u[a]); hi[a] = fmax(hi[a], u[a]); }
        }
    }
    int T = uvd.n / 9;
    if (T < 20 || g_oom) { uvd.release(); return false; }
    for (int a = 0; a < 3; a++) { lo[a] -= 0.02; hi[a] += 0.02; }
    int W = (int)((hi[0] - lo[0]) / CELL) + 1, H = (int)((hi[1] - lo[1]) / CELL) + 1;
    if ((double)W * H > 4e6) { uvd.release(); return false; }
    double* d = static_cast<double*>(malloc(sizeof(double) * W * H));
    int* tid = static_cast<int*>(malloc(sizeof(int) * W * H));
    if (!d || !tid) { free(d); free(tid); uvd.release(); return false; }
    Raster(uvd.p, T, lo[0], lo[1], CELL, W, H, true, d, tid);
    uvd.release();
    Vec<double> xs{}, zb{}, yb{};
    for (int j = 0; j < W; j++) {
        int i0 = -1, cnt = 0;
        for (int i = 0; i < H; i++) if (isfinite(d[i * W + j])) { if (i0 < 0) i0 = i; cnt++; }
        if (cnt < 3) continue;
        double m = -INFINITY;
        for (int i = i0; i <= i0 + 3 && i < H; i++) if (isfinite(d[i * W + j])) m = fmax(m, d[i * W + j]);
        yb.push(s * m);
        zb.push(lo[1] + (i0 + 0.5) * CELL);
        xs.push(lo[0] + (j + 0.5) * CELL);
    }
    free(d); free(tid);
    auto fail = [&]() { xs.release(); zb.release(); yb.release(); return false; };
    if (xs.n < 20) return fail();
    Vec<double> tmp{};
    for (int i = 0; i < xs.n; i++) if (fabs(xs[i]) < 0.3) tmp.push(zb[i]);
    if (!tmp.n) for (int i = 0; i < xs.n; i++) tmp.push(zb[i]);
    double zc = Median(tmp);
    tmp.n = 0;
    int n = 0;
    for (int i = 0; i < xs.n; i++)
        if (fabs(zb[i] - zc) < 0.12) { xs[n] = xs[i]; zb[n] = zb[i]; yb[n] = yb[i]; n++; }
    xs.n = zb.n = yb.n = n;
    for (int i = 0; i < n; i++) tmp.push(s * yb[i]);
    double ymax = Percentile(tmp, 90);
    tmp.release();
    n = 0;
    for (int i = 0; i < xs.n; i++)
        if (s * yb[i] > ymax - 0.25) { xs[n] = xs[i]; zb[n] = zb[i]; yb[n] = yb[i]; n++; }
    xs.n = zb.n = yb.n = n;
    double xmin = 1e9, xmax = -1e9;
    for (int i = 0; i < n; i++) { xmin = fmin(xmin, xs[i]); xmax = fmax(xmax, xs[i]); }
    if (n < 20 || xmax - xmin < 0.9) return fail();
    // robust even polynomial fits (plates and hooks are outliers)
    Vec<double> X2{};
    for (int i = 0; i < n; i++) X2.push(xs[i] * xs[i]);
    bool* keep = static_cast<bool*>(malloc(n));
    auto robust = [&](const double* vals, bool upper, double* outv) {
        double c[3] = {0, 0, 0};
        for (int i = 0; i < n; i++) keep[i] = true;
        for (int it = 0; it < 4; it++) {
            PolyFit(X2.p, vals, keep, n, 2, c);
            for (int i = 0; i < n; i++) {
                double r = vals[i] - PolyVal(c, 2, X2[i]);
                keep[i] = (upper ? r < 0.015 : r > -0.015) || fabs(r) < 0.01;
            }
        }
        for (int i = 0; i < n; i++) outv[i] = PolyVal(c, 2, X2[i]);
    };
    Vec<double> sy{};
    for (int i = 0; i < n; i++) sy.push(s * yb[i]);
    out.x.resize(n); out.z.resize(n); out.y.resize(n); out.gap.resize(n);
    if (!keep || g_oom) { free(keep); X2.release(); sy.release(); FreeProfile(out); return fail(); }
    robust(zb.p, false, out.z.p);
    robust(sy.p, true, out.y.p);
    for (int i = 0; i < n; i++) { out.x[i] = xs[i]; out.y[i] *= s; out.gap[i] = zb[i] - out.z[i]; }
    out.s = s;
    free(keep); X2.release(); sy.release();
    xs.release(); zb.release(); yb.release();
    return true;
}

static bool NearExhaust(const Car& c, double fx) {
    V3 p = c.pos[POS_EXHAUST];
    return fabs(fabs(fx) - fabs(p.x)) < 0.10 || fabs(fx - p.x) < 0.10;
}

// gen._contour_part: kind 0 lip, 1 lip_sport, 2 splitter, 3 diffuser, 4 diffuser_sport
static const char* ContourPart(const Car& car, const Profile& prof, int kind, Mesh& m, double* lowOut) {
    static char why[64];
    double s = prof.s;
    Vec<int> idx{};
    for (int i = 0; i < prof.x.n; i += 3) idx.push(i);
    if (idx[idx.n - 1] != prof.x.n - 1) idx.push(prof.x.n - 1);
    int n = idx.n;
    double gz = GroundZ(car);
    int carbon = m.mat(CARBON);
    double xmin = 1e9, xmax = -1e9, room = 1e9;
    for (int k = 0; k < n; k++) {
        double x = prof.x[idx[k]];
        xmin = fmin(xmin, x); xmax = fmax(xmax, x);
        room = fmin(room, prof.z[idx[k]] - gz - MIN_CLEARANCE);
    }
    int bad = 0;
    for (int k = 0; k < n; k++) if (prof.gap[idx[k]] > 0.03) bad++;
    if ((double)bad / n > 0.15) { idx.release(); return "contorno do parachoque irregular"; }
    Vec<double> taper{};
    for (int k = 0; k < n; k++) {
        double x = prof.x[idx[k]];
        double e = fmin(x - xmin, xmax - x) / 0.08;
        taper.push(e < 0.25 ? 0.25 : e > 1.0 ? 1.0 : e);
    }
    auto X = [&](int k) { return prof.x[idx[k]]; };
    auto Y = [&](int k) { return prof.y[idx[k]]; };
    auto Z = [&](int k) { return prof.z[idx[k]]; };
    V3* rings = static_cast<V3*>(malloc(sizeof(V3) * n * 4));
    double low = 1e9;
    const char* res = nullptr;
    if (!rings) { idx.release(); taper.release(); return "sem memoria"; }
    if (kind == 0 || kind == 1) {
        bool big = kind == 1;
        double dropMax = big ? 0.045 : 0.03;
        double drop = fmin(dropMax, room - 0.008);
        if (drop < 0.012) { snprintf(why, sizeof why, "sem altura livre (%.0fcm)", room * 100); res = why; }
        else {
            for (int k = 0; k < n; k++) {
                double ext = (big ? 0.07 : 0.045) * taper[k];
                double pts[4][2] = {{-0.03, 0.006}, {ext, -drop * taper[k] + 0.004}, {ext, -drop * taper[k] - 0.008}, {-0.03, -0.008}};
                for (int q = 0; q < 4; q++) rings[k * 4 + q] = V3{X(k), Y(k) + s * pts[q][0], Z(k) + pts[q][1]};
                low = fmin(low, Z(k) - drop - 0.008);
            }
            m.strip(rings, n, 4, carbon);
            if (big) {
                for (int e = 0; e < 2; e++) {
                    int k = e ? n - 1 : 0;
                    double ext = 0.07 * taper[k];
                    double h = drop + 0.03;
                    double pr[4][2] = {{-0.02, 0.02}, {ext + 0.01, 0.0}, {ext + 0.01, -h}, {-0.02, -h * 0.6}};
                    V3 r2[8];
                    double dx = e == 0 ? 0.006 : -0.006;
                    for (int q = 0; q < 4; q++) {
                        r2[q] = V3{X(k), Y(k) + s * pr[q][0], Z(k) + pr[q][1]};
                        r2[4 + q] = V3{X(k) + dx, r2[q].y, r2[q].z};
                    }
                    m.strip(r2, 2, 4, carbon);
                    low = fmin(low, Z(k) - h);
                }
            }
        }
    } else if (kind == 2) {
        if (room < 0.02) { snprintf(why, sizeof why, "sem altura livre (%.0fcm)", room * 100); res = why; }
        else {
            for (int k = 0; k < n; k++) {
                double ext = 0.075 * taper[k];
                double pts[4][2] = {{-0.10, 0.0}, {ext, 0.0}, {ext, -0.012}, {-0.10, -0.012}};
                for (int q = 0; q < 4; q++) rings[k * 4 + q] = V3{X(k), Y(k) + s * pts[q][0], Z(k) - 0.004 + pts[q][1]};
                low = fmin(low, Z(k) - 0.016);
            }
            m.strip(rings, n, 4, carbon);
        }
    } else {
        if (room < 0.03) { snprintf(why, sizeof why, "sem altura livre (%.0fcm)", room * 100); res = why; }
        else {
            for (int k = 0; k < n; k++) {
                double ext = 0.05 * taper[k];
                double pts[4][2] = {{-0.16, 0.0}, {ext, 0.012}, {ext, 0.0}, {-0.16, -0.012}};
                for (int q = 0; q < 4; q++) rings[k * 4 + q] = V3{X(k), Y(k) + s * pts[q][0], Z(k) - 0.003 + pts[q][1]};
                low = fmin(low, Z(k) - 0.015);
            }
            m.strip(rings, n, 4, carbon);
            int nf = kind == 3 ? 4 : 6;
            double fh = fmin(kind == 3 ? 0.04 : 0.06, room - 0.01);
            double half = (xmax - xmin) / 2 - 0.15;
            for (int f = 0; f < nf; f++) {
                double fx = -half + 2 * half * f / (nf - 1);
                if (NearExhaust(car, fx)) continue;
                int bi = 0;
                for (int k = 1; k < n; k++) if (fabs(X(k) - fx) < fabs(X(bi) - fx)) bi = k;
                double yy = Y(bi), zz = Z(bi) - 0.01, ext = 0.05 * taper[bi];
                double pr[4][2] = {{-0.15, 0.0}, {ext, 0.0}, {ext, -fh}, {-0.05, -fh}};
                V3 r2[8];
                for (int q = 0; q < 4; q++) {
                    r2[q] = V3{fx - 0.004, yy + s * pr[q][0], zz + pr[q][1]};
                    r2[4 + q] = V3{fx + 0.004, yy + s * pr[q][0], zz + pr[q][1]};
                }
                m.strip(r2, 2, 4, carbon);
                low = fmin(low, zz - fh);
            }
        }
    }
    free(rings);
    idx.release();
    taper.release();
    if (res) return res;
    if (low < gz + MIN_CLEARANCE) { snprintf(why, sizeof why, "muito baixo (%.0fcm do chao)", (low - gz) * 100); return why; }
    *lowOut = low - gz;
    return nullptr;
}

// gen.side_skirts: style 0 lisa, 1 degrau
static const char* SideSkirts(const Car& car, int style, Mesh& m, double* lowOut) {
    static char why[64];
    V3 wf, wb;
    if (!FramePos(car, "wheel_rf_dummy", &wf) || !FramePos(car, "wheel_rb_dummy", &wb)) return "sem rodas";
    double r = car.wscale / 2;
    double y0 = wb.y + r + 0.10, y1 = wf.y - r - 0.10;
    if (y1 - y0 < 0.6) return "entre-eixos curto";
    double gz = GroundZ(car);
    double zlo = gz, zhi = gz + 0.8;
    int W = (int)((y1 - y0) / CELL) + 1, H = (int)((zhi - zlo) / CELL) + 1;
    if ((double)W * H > 4e6) return "grade grande demais";
    int T = car.tc.n;
    if (g_oom || car.t.n < T * 9) return "sem memoria";
    double* uvd = static_cast<double*>(malloc(sizeof(double) * 9 * (size_t)T));
    double* d = static_cast<double*>(malloc(sizeof(double) * W * H));
    int* tid = static_cast<int*>(malloc(sizeof(int) * W * H));
    if (!uvd || !d || !tid) { free(uvd); free(d); free(tid); return "sem memoria"; }
    for (int k = 0; k < T * 3; k++) {
        const double* q = car.t.p + (size_t)k * 3;
        uvd[k * 3] = q[1]; uvd[k * 3 + 1] = q[2]; uvd[k * 3 + 2] = q[0];
    }
    Raster(uvd, T, y0, zlo, CELL, W, H, true, d, tid);
    free(uvd); free(tid);
    Vec<double> ys{}, zb{}, xo{};
    for (int j = 0; j < W; j += 3) {
        double cmax = -INFINITY;
        for (int i = 0; i < H; i++) if (isfinite(d[i * W + j])) cmax = fmax(cmax, d[i * W + j]);
        if (!isfinite(cmax)) continue;
        int i0 = -1;
        for (int i = 0; i < H; i++) if (isfinite(d[i * W + j]) && d[i * W + j] > cmax - 0.10) { i0 = i; break; }
        double m2 = -INFINITY;
        for (int i = i0; i <= i0 + 4 && i < H; i++)
            if (isfinite(d[i * W + j]) && d[i * W + j] > cmax - 0.10) m2 = fmax(m2, d[i * W + j]);
        ys.push(y0 + (j + 0.5) * CELL);
        zb.push(zlo + (i0 + 0.5) * CELL);
        xo.push(m2);
    }
    free(d);
    int n = ys.n;
    auto done = [&](const char* w) { ys.release(); zb.release(); xo.release(); return w; };
    if (g_oom || zb.n != n || xo.n != n) return done("sem memoria");
    if (n < 10) return done("soleira nao encontrada");
    bool* keep = static_cast<bool*>(malloc(n));
    if (!keep) return done("sem memoria");
    auto robust = [&](double* vals, bool keepHigh) {
        double c[3] = {0, 0, 0};
        for (int i = 0; i < n; i++) keep[i] = true;
        for (int it = 0; it < 4; it++) {
            PolyFit(ys.p, vals, keep, n, 2, c);
            for (int i = 0; i < n; i++) {
                double rr = vals[i] - PolyVal(c, 2, ys[i]);
                keep[i] = (keepHigh ? rr > -0.015 : rr < 0.015) || fabs(rr) < 0.01;
            }
        }
        int out = 0;
        for (int i = 0; i < n; i++) out += !keep[i];
        for (int i = 0; i < n; i++) vals[i] = PolyVal(c, 2, ys[i]);
        return (double)out / n;
    };
    double outZ = robust(zb.p, true);
    robust(xo.p, false);
    free(keep);
    if (outZ > 0.35) return done("soleira irregular");
    double zmn = 1e9, zmx = -1e9;
    for (int i = 0; i < n; i++) { zmn = fmin(zmn, zb[i]); zmx = fmax(zmx, zb[i]); }
    if (zmx - zmn > 0.10) { snprintf(why, sizeof why, "soleira irregular (%.0fcm)", (zmx - zmn) * 100); return done(why); }
    double room = 1e9;
    for (int i = 0; i < n; i++) room = fmin(room, zb[i] - gz - MIN_CLEARANCE);
    double depth = fmin(style == 0 ? 0.045 : 0.06, room);
    if (depth < 0.02) { snprintf(why, sizeof why, "sem altura livre (%.0fcm)", room * 100); return done(why); }
    double out = style == 0 ? 0.012 : 0.028;
    int paint = m.mat(PAINT);
    int P = style == 0 ? 4 : 6;
    double sec0[4][2] = {{-0.03, 0.03}, {out, 0.0}, {out, -depth}, {-0.03, -depth}};
    double sec1[6][2] = {{-0.03, 0.03}, {0.010, 0.0}, {0.010, -depth * 0.5}, {out, -depth * 0.6}, {out, -depth}, {-0.03, -depth}};
    V3* rings = static_cast<V3*>(malloc(sizeof(V3) * n * P));
    if (!rings) return done("sem memoria");
    for (int side = 1; side >= -1; side -= 2) {
        for (int i = 0; i < n; i++) {
            double xx = side * xo[i], zz = zb[i];
            for (int q = 0; q < P; q++) {
                const double* sq = style == 0 ? sec0[q] : sec1[q];
                rings[i * P + (side < 0 ? P - 1 - q : q)] = V3{xx + side * sq[0], ys[i], zz + sq[1]};
            }
        }
        m.strip(rings, n, P, paint);
    }
    free(rings);
    double low = 1e9;
    for (int i = 0; i < n; i++) low = fmin(low, zb[i] - depth);
    if (low < gz + MIN_CLEARANCE) { snprintf(why, sizeof why, "muito baixo (%.0fcm do chao)", (low - gz) * 100); return done(why); }
    *lowOut = low - gz;
    return done(nullptr);
}

// ---------------------------------------------------------------- window glass (gen.window_glass / is_glass)
static bool IsGlass(void* mat) {
    CRGBA c = Fld<CRGBA>(mat, 4);
    if (!(c.a >= 20 && c.a <= 254)) return false;
    char tex[33] = "";
    void* tx = Fld<void*>(mat, 0);
    if (tx) { memcpy(tex, reinterpret_cast<const char*>(tx) + 0x10, 32); tex[32] = 0; }
    for (char* p = tex; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
    if (strstr(tex, "light") || strstr(tex, "lamp") || strstr(tex, "lens")) return false;
    for (const char* k : {"glass", "wind", "vidro", "white", "shadow"}) if (strstr(tex, k)) return true;
    if (c.a <= 200) return true;
    return !tex[0] && c.a <= 245 && (c.r + c.g + c.b) / 3.0 < 170;
}

// ---------------------------------------------------------------- DFF writer (rw.write_dff, same bytes)
struct Buf {
    Vec<uint8_t> b;
    void put(const void* p, int n) { for (int i = 0; i < n; i++) b.push(static_cast<const uint8_t*>(p)[i]); }
    void u32(uint32_t v) { put(&v, 4); }
    void f32(float v) { put(&v, 4); }
    int open(uint32_t type) { u32(type); u32(0); u32(0x0C02FFFF); return b.n; }
    void close(int at) { if (!b.p || at < 8 || at > b.n) { g_oom = true; return; } uint32_t sz = (uint32_t)(b.n - at); memcpy(b.p + at - 8, &sz, 4); }
};
struct Piece {             // one generated mesh: frame name, vertices local to the frame it is attached to
    char name[24];
    Vec<float> v, n;
    Vec<int> t;            // a b c mat
    uint32_t mats[8];
    int nm;
};
static void FreePiece(Piece& p) { p.v.release(); p.n.release(); p.t.release(); }

static void WriteGeometry(Buf& o, const Piece& p) {
    int nv = p.v.n / 3, nt = p.t.n / 4;
    int g = o.open(0xF);
    int st = o.open(1);
    o.u32(0x2 | 0x10 | 0x20 | 0x40 | 0x4 | (1 << 16));   // positions normals light modulate textured, 1 uv set
    o.u32(nt); o.u32(nv); o.u32(1);
    o.f32(1); o.f32(1); o.f32(1);
    for (int i = 0; i < nv * 2; i++) o.f32(0);         // uvs
    for (int i = 0; i < nt; i++) {
        uint16_t q[4] = {(uint16_t)p.t[i * 4 + 1], (uint16_t)p.t[i * 4], (uint16_t)p.t[i * 4 + 3], (uint16_t)p.t[i * 4 + 2]};
        o.put(q, 8);
    }
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (int i = 0; i < nv; i++) for (int a = 0; a < 3; a++) { lo[a] = fminf(lo[a], p.v[i * 3 + a]); hi[a] = fmaxf(hi[a], p.v[i * 3 + a]); }
    float c[3] = {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2}, rad = 0;
    for (int i = 0; i < nv; i++) {
        float dx = p.v[i * 3] - c[0], dy = p.v[i * 3 + 1] - c[1], dz = p.v[i * 3 + 2] - c[2];
        rad = fmaxf(rad, sqrtf(dx * dx + dy * dy + dz * dz));
    }
    o.f32(c[0]); o.f32(c[1]); o.f32(c[2]); o.f32(rad);
    o.u32(1); o.u32(1);
    o.put(p.v.p, nv * 12);
    o.put(p.n.p, nv * 12);
    o.close(st);
    int ml = o.open(8);
    int mst = o.open(1);
    o.u32(p.nm);
    for (int i = 0; i < p.nm; i++) o.u32(0xFFFFFFFF);
    o.close(mst);
    for (int i = 0; i < p.nm; i++) {
        int mc = o.open(7);
        int ms = o.open(1);
        o.u32(0); o.u32(p.mats[i]); o.u32(0); o.u32(0); o.f32(1); o.f32(1); o.f32(1);
        o.close(ms);
        o.close(o.open(3));
        o.close(mc);
    }
    o.close(ml);
    int ext = o.open(3);
    int bm = o.open(0x50E);
    int nmesh = 0;
    for (int mi = 0; mi < p.nm; mi++) for (int i = 0; i < nt; i++) if (p.t[i * 4 + 3] == mi) { nmesh++; break; }
    o.u32(0); o.u32(nmesh); o.u32(nt * 3);
    for (int mi = 0; mi < p.nm; mi++) {
        int cnt = 0;
        for (int i = 0; i < nt; i++) cnt += p.t[i * 4 + 3] == mi;
        if (!cnt) continue;
        o.u32(cnt * 3); o.u32(mi);
        for (int i = 0; i < nt; i++)
            if (p.t[i * 4 + 3] == mi) { o.u32(p.t[i * 4]); o.u32(p.t[i * 4 + 1]); o.u32(p.t[i * 4 + 2]); }
    }
    o.close(bm);
    o.close(ext);
    o.close(g);
}

static void WriteClump(Buf& o, Piece* pc, int np) {
    int cl = o.open(0x10);
    int st = o.open(1);
    o.u32(np); o.u32(0); o.u32(0);
    o.close(st);
    int fl = o.open(0xE);
    int fs = o.open(1);
    o.u32(np + 1);
    for (int i = 0; i <= np; i++) {
        float m[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
        o.put(m, 48);
        o.u32(i == 0 ? 0xFFFFFFFF : 0);
        o.u32(0);
    }
    o.close(fs);
    for (int i = 0; i <= np; i++) {
        const char* nm = i == 0 ? "va_gerado" : pc[i - 1].name;
        int e = o.open(3);
        int fnc = o.open(0x253F2FE);
        o.put(nm, (int)strlen(nm));
        o.close(fnc);
        o.close(e);
    }
    o.close(fl);
    int gl = o.open(0x1A);
    int gs = o.open(1);
    o.u32(np);
    o.close(gs);
    for (int i = 0; i < np; i++) WriteGeometry(o, pc[i]);
    o.close(gl);
    for (int i = 0; i < np; i++) {
        int a = o.open(0x14);
        int as = o.open(1);
        o.u32(i + 1); o.u32(i); o.u32(5); o.u32(0);
        o.close(as);
        o.close(o.open(3));
        o.close(a);
    }
    o.close(o.open(3));
    o.close(cl);
}

static void* ReadClumpFromMemory(Buf& o) {
    struct { uint8_t* start; uint32_t length; } mem{o.b.p, (uint32_t)o.b.n};
    void* s = CallC<void*>(kStreamOpen, rwSTREAMMEMORY, rwSTREAMREAD, &mem);
    if (!s) return nullptr;
    void* clump = nullptr;
    if (CallC<int>(kStreamFindChunk, s, rwID_CLUMP, nullptr, nullptr)) clump = CallC<void*>(kClumpStreamRead, s);
    CallC(kStreamClose, s, nullptr);
    return clump;
}

// mesh (car space) -> piece in the space of a frame of the car, normals per vertex.
// doubleIt: add the back faces (gen.Mesh); else the mesh is double-sided already (library parts)
static bool MeshToPiece(const Mesh& m, const M4& toLocal, const char* name, Piece& p, bool doubleIt = true) {
    p = Piece{};
    snprintf(p.name, sizeof p.name, "%s", name);
    int nv = m.v.n / 3, nt = m.t.n / 4;
    if (nv * (doubleIt ? 2 : 1) > 65535 || nt == 0) return false;
    Vec<double> acc{};
    if (!acc.resize(nv * 3)) return false;
    for (int i = 0; i < nv * 3; i++) acc[i] = 0;
    Vec<double> lv{};
    for (int i = 0; i < nv; i++) {
        V3 w = Xf(V3{m.v[i * 3], m.v[i * 3 + 1], m.v[i * 3 + 2]}, toLocal);
        lv.push(w.x); lv.push(w.y); lv.push(w.z);
    }
    for (int i = 0; i < nt; i++) {
        int a = m.t[i * 4], b = m.t[i * 4 + 1], c = m.t[i * 4 + 2];
        V3 A{lv[a * 3], lv[a * 3 + 1], lv[a * 3 + 2]}, B{lv[b * 3], lv[b * 3 + 1], lv[b * 3 + 2]}, C{lv[c * 3], lv[c * 3 + 1], lv[c * 3 + 2]};
        V3 f = Cross(B - A, C - A);
        for (int k : {a, b, c}) { acc[k * 3] += f.x; acc[k * 3 + 1] += f.y; acc[k * 3 + 2] += f.z; }
    }
    for (int side = 0; side < (doubleIt ? 2 : 1); side++)
        for (int i = 0; i < nv; i++) {
            V3 nn{acc[i * 3], acc[i * 3 + 1], acc[i * 3 + 2]};
            double l = Len(nn) + 1e-12;
            double sg = side ? -1.0 : 1.0;
            for (int a = 0; a < 3; a++) p.v.push((float)lv[i * 3 + a]);
            p.n.push((float)(sg * nn.x / l)); p.n.push((float)(sg * nn.y / l)); p.n.push((float)(sg * nn.z / l));
        }
    for (int i = 0; i < nt; i++) { p.t.push(m.t[i * 4]); p.t.push(m.t[i * 4 + 1]); p.t.push(m.t[i * 4 + 2]); p.t.push(m.t[i * 4 + 3]); }
    if (doubleIt)
        for (int i = 0; i < nt; i++) { p.t.push(m.t[i * 4] + nv); p.t.push(m.t[i * 4 + 2] + nv); p.t.push(m.t[i * 4 + 1] + nv); p.t.push(m.t[i * 4 + 3]); }
    memcpy(p.mats, m.mats, sizeof p.mats);
    p.nm = m.nm;
    acc.release();
    lv.release();
    return !g_oom;
}

// ---------------------------------------------------------------- build everything for one model
static const char* const kExcluded[] = {
    "firetruk", "trash", "linerun", "ambulan", "fbicar", "mrwhoop", "hunter", "police", "enforcer", "securica", "bus",
    "rhino", "barracks", "coach", "rcbandit", "packer", "seaspar", "rcbaron", "rcraider", "sparrow", "baggage",
    "maverick", "vcnmav", "fbiranch", "polmav", "rcgoblin", "flatbed", "mule", "benson", "boxville", "caddy",
    "vicechee", "taxi", "cabbie", "zebra", "kaufman", "spand", "yankee"};

static bool IsNode(const char* frame) {
    static const char* const kNodes[] = {"bump_front_dummy", "bump_rear_dummy", "wing_rf_dummy", "wing_rr_dummy",
        "door_rf_dummy", "door_rr_dummy", "wing_lf_dummy", "wing_lr_dummy", "door_lf_dummy", "door_lr_dummy",
        "bonnet_dummy", "boot_dummy", "windscreen_dummy"};
    for (const char* n : kNodes) if (!_stricmp(frame, n)) return true;
    return false;
}

struct Builder {
    Car* car;
    Vec<KitPiece> fits;
    Piece pieces[96];
    int np;
    char log[512];
    int logN;
    void note(const char* fmt, const char* a, const char* b) {
        if (logN < (int)sizeof log - 64) logN += snprintf(log + logN, sizeof log - logN, fmt, a, b);
    }
    // a car-space mesh mounted on a frame of the car
    bool addMesh(int cat, int part, const Mesh& m, const char* frame, const char* lib, bool doubleIt = true) {
        if (np >= 96) return false;
        M4 toLocal = Ident();
        if (_stricmp(frame, "chassis_dummy")) {
            int fi = FrameIndex(*car, frame);
            if (fi < 0) return false;
            toLocal = InvAffine(car->W[fi]);
        }
        if (!MeshToPiece(m, toLocal, lib, pieces[np], doubleIt)) { FreePiece(pieces[np]); return false; }
        np++;
        KitPiece k{};
        k.cat = (uint8_t)cat; k.part = (uint8_t)part;
        snprintf(k.frame, sizeof k.frame, "%s", frame);
        snprintf(k.lib, sizeof k.lib, "%s", lib);
        k.m[0] = k.m[4] = k.m[8] = 1;
        fits.push(k);
        return true;
    }
};

static void FitLibraryParts(Builder& B, const Top& top) {
    for (int cat = 0; cat < 3; cat++)
        for (int part = 0; part < Kit_NumParts(cat); part++) {
            Part p;
            if (!LoadPart(Kit_LibAtomic(cat, part), Kit_PartDraped(cat, part), p)) { FreePart(p); continue; }
            const char* frame = cat == 1 ? "bonnet_dummy" : "chassis_dummy";
            Ids ids{};
            Placed r = cat == 0 ? FitSpoiler(*B.car, top, p, &frame, &ids) : cat == 1 ? FitBonnet(*B.car, top, p, &ids)
                                                                                    : FitRoof(*B.car, top, p, &ids);
            if (!r.ok) { FreePart(p); continue; }
            if (p.drape) {
                Vec<double> w{};
                PlacedVerts(top, p, r, &ids, w);
                Mesh m{};
                m.v = w;                                    // takes ownership
                for (int i = 0; i < p.t.n; i++) m.t.push(p.t[i]);
                // material colours of the library part (draped parts are never drawn themselves,
                // so their 60,255,0 "car colour" materials still hold that marker)
                int nm = Fld<int>(p.geo, 0x24);
                void** mats = Fld<void**>(p.geo, 0x20);
                for (int i = 0; i < nm && i < 8; i++) m.mats[m.nm++] = Fld<uint32_t>(mats[i], 4);
                char lib[24];
                snprintf(lib, sizeof lib, "d%d_%d", cat, part);
                B.addMesh(cat, part, m, frame, lib, false);     // the library geometry is double-sided already
                m.release();
            } else {
                M4 L = r.M;
                if (_stricmp(frame, "chassis_dummy")) {
                    int fi = FrameIndex(*B.car, frame);
                    if (fi < 0) { FreePart(p); continue; }
                    L = Mul(r.M, InvAffine(B.car->W[fi]));
                }
                KitPiece k{};
                k.cat = (uint8_t)cat; k.part = (uint8_t)part;
                snprintf(k.frame, sizeof k.frame, "%s", frame);
                for (int a = 0; a < 4; a++) for (int c = 0; c < 3; c++) k.m[a * 3 + c] = (float)L.m[a][c];
                B.fits.push(k);
            }
            FreePart(p);
        }
}

static void GeneratedParts(Builder& B) {
    static const char* const kFront[3] = {"g_lip", "g_splitter", "g_lip_sport"};
    static const char* const kRear[2] = {"g_diffuser", "g_diffuser_sport"};
    static const char* const kSkirt[2] = {"g_saia_lisa", "g_saia_degrau"};
    Profile prof;
    if (BumperProfile(*B.car, "bump_front_hi_ok", true, prof)) {
        static const int kind[3] = {0, 2, 1};
        for (int i = 0; i < 3; i++) {
            Mesh m{};
            double low;
            const char* why = ContourPart(*B.car, prof, kind[i], m, &low);
            if (!why) B.addMesh(3, i, m, "bump_front_dummy", kFront[i]);
            m.release();
        }
    }
    FreeProfile(prof);
    if (BumperProfile(*B.car, "bump_rear_hi_ok", false, prof)) {
        for (int i = 0; i < 2; i++) {
            Mesh m{};
            double low;
            const char* why = ContourPart(*B.car, prof, 3 + i, m, &low);
            if (!why) B.addMesh(4, i, m, "bump_rear_dummy", kRear[i]);
            m.release();
        }
    }
    FreeProfile(prof);
    for (int i = 0; i < 2; i++) {
        Mesh m{};
        double low;
        const char* why = SideSkirts(*B.car, i, m, &low);
        if (!why) B.addMesh(5, i, m, "chassis_dummy", kSkirt[i]);
        m.release();
    }
}

static void TintParts(Builder& B) {
    Car& c = *B.car;
    struct Raw { int atom; Vec<int> tris; };
    Raw raw[32];
    int nr = 0;
    double zcut = -1e9, wsMin = 1e9;
    bool anyWs = false;
    GeoView gv{};
    for (int k = 0; k < c.na && nr < 32; k++) {
        const char* name = c.fn[c.at[k].frame];
        if (EndsI(name, "_dam") || EndsI(name, "_vlo") || EndsI(name, "_lo") || StartsI(name, "wheel") ||
            StartsI(name, "extra") || StartsI(name, "meat"))
            continue;
        if (!ReadGeo(c.at[k].geo, gv)) continue;
        Raw r{k, {}};
        for (int i = 0; i < gv.nt; i++) {
            int mi = gv.tris[i * 4 + 3];
            if (mi < gv.nm && IsGlass(gv.mats[mi])) for (int a = 0; a < 3; a++) r.tris.push(gv.tris[i * 4 + a]);
        }
        if (!r.tris.n) { r.tris.release(); continue; }
        if (StartsI(name, "windscreen")) {
            const M4& W = c.W[c.at[k].frame];
            for (int i = 0; i < r.tris.n / 3; i++) {
                V3 s{0, 0, 0};
                for (int a = 0; a < 3; a++) {
                    const float* p = gv.v + r.tris[i * 3 + a] * 3;
                    s = s + Xf(V3{p[0], p[1], p[2]}, W);
                }
                wsMin = fmin(wsMin, s.z / 3);
                anyWs = true;
            }
        }
        raw[nr++] = r;
    }
    if (anyWs) zcut = wsMin - 0.15;
    int total = 0;
    struct Out { int atom; Vec<int> tris; };
    for (int k = 0; k < nr; k++) {
        Raw& r = raw[k];
        Atom& a = c.at[r.atom];
        ReadGeo(a.geo, gv);
        const M4& W = c.W[a.frame];
        int n = 0;
        for (int i = 0; i < r.tris.n / 3; i++) {
            V3 s{0, 0, 0};
            for (int q = 0; q < 3; q++) {
                const float* p = gv.v + r.tris[i * 3 + q] * 3;
                s = s + Xf(V3{p[0], p[1], p[2]}, W);
            }
            if (s.z / 3 >= zcut) { for (int q = 0; q < 3; q++) r.tris[n * 3 + q] = r.tris[i * 3 + q]; n++; }
        }
        r.tris.n = n * 3;
        total += n;
    }
    if (total < 6) { for (int k = 0; k < nr; k++) raw[k].tris.release(); gv.tris.release(); return; }
    static const int kAlpha[3] = {105, 165, 225};
    int piece = 0;       // pieces numbered in order, without the ones left empty by the cut (gen.window_glass)
    for (int k = 0; k < nr; k++) {
        Raw& r = raw[k];
        if (!r.tris.n) continue;
        int pi = piece++;
        Atom& a = c.at[r.atom];
        ReadGeo(a.geo, gv);
        // used vertices, in index order (numpy.unique)
        int* remap = static_cast<int*>(malloc(sizeof(int) * gv.nv));
        if (!remap) continue;
        for (int i = 0; i < gv.nv; i++) remap[i] = -1;
        for (int i = 0; i < r.tris.n; i++) remap[r.tris[i]] = 0;
        int nu = 0;
        for (int i = 0; i < gv.nv; i++) if (remap[i] >= 0) remap[i] = nu++;
        // vertex normals: the geometry's own, else computed from all its triangles
        Vec<double> cn{};
        if (!gv.n) {
            if (!cn.resize(gv.nv * 3)) { free(remap); continue; }
            for (int i = 0; i < gv.nv * 3; i++) cn[i] = 0;
            for (int i = 0; i < gv.nt; i++) {
                int ia = gv.tris[i * 4], ib = gv.tris[i * 4 + 1], ic = gv.tris[i * 4 + 2];
                V3 A{gv.v[ia * 3], gv.v[ia * 3 + 1], gv.v[ia * 3 + 2]}, Bv{gv.v[ib * 3], gv.v[ib * 3 + 1], gv.v[ib * 3 + 2]},
                    C{gv.v[ic * 3], gv.v[ic * 3 + 1], gv.v[ic * 3 + 2]};
                V3 f = Cross(Bv - A, C - A);
                for (int q : {ia, ib, ic}) { cn[q * 3] += f.x; cn[q * 3 + 1] += f.y; cn[q * 3 + 2] += f.z; }
            }
        }
        // mount: the glass's own frame if it is a car node (doors move), else its parent node, else the root
        const char* fname = c.fn[a.frame];
        char frame[24];
        M4 L = Ident();
        int par = c.par[a.frame];
        if (IsNode(fname)) snprintf(frame, sizeof frame, "%s", fname);
        else if (par >= 0 && IsNode(c.fn[par])) {
            snprintf(frame, sizeof frame, "%s", c.fn[par]);
            L = Mul(c.W[a.frame], InvAffine(c.W[par]));
        } else {
            snprintf(frame, sizeof frame, "chassis_dummy");
            L = c.W[a.frame];
        }
        for (int li = 0; li < 3 && B.np < 96; li++) {
            Piece& p = B.pieces[B.np];
            p = Piece{};
            snprintf(p.name, sizeof p.name, "v%d_%02d", li + 1, pi);
            for (int i = 0; i < gv.nv; i++) {
                if (remap[i] < 0) continue;
                for (int q = 0; q < 3; q++) p.v.push(gv.v[i * 3 + q]);
                if (gv.n) for (int q = 0; q < 3; q++) p.n.push(gv.n[i * 3 + q]);
                else {
                    V3 nn{cn[i * 3], cn[i * 3 + 1], cn[i * 3 + 2]};
                    double l = Len(nn) + 1e-12;
                    p.n.push((float)(nn.x / l)); p.n.push((float)(nn.y / l)); p.n.push((float)(nn.z / l));
                }
            }
            for (int i = 0; i < r.tris.n / 3; i++) {
                for (int q = 0; q < 3; q++) p.t.push(remap[r.tris[i * 3 + q]]);
                p.t.push(0);
            }
            p.mats[0] = Rgba(0, 0, 0, kAlpha[li]);
            p.nm = 1;
            if (g_oom || p.v.n / 3 > 65535) { FreePiece(p); continue; }
            B.np++;
            KitPiece kp{};
            kp.cat = 6; kp.part = (uint8_t)li;
            snprintf(kp.frame, sizeof kp.frame, "%s", frame);
            snprintf(kp.lib, sizeof kp.lib, "%s", p.name);
            for (int q = 0; q < 4; q++) for (int s = 0; s < 3; s++) kp.m[q * 3 + s] = (float)L.m[q][s];
            B.fits.push(kp);
        }
        cn.release();
        free(remap);
    }
    for (int k = 0; k < nr; k++) raw[k].tris.release();
    gv.tris.release();
}

bool KitGen_Build(int model, void* veh, KitModel* out) {
    *out = KitModel{};
    void* mi = ModelInfo(model);
    if (!mi) return false;
    const char* name = reinterpret_cast<const char*>(mi) + 4;
    for (const char* e : kExcluded)
        if (!_stricmp(name, e)) { Log("pecas: %s nao recebe pecas (veiculo especial)", name); return false; }
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    g_oom = false;
    Builder B{};
    B.car = ReadCar(model, veh);
    if (!B.car) { Log("pecas: nao consegui ler o modelo %d (%s) na memoria", model, name); return false; }
    Top top{};
    if (MakeTop(*B.car, top)) {
        FitLibraryParts(B, top);
        FreeTop(top);
    }
    GeneratedParts(B);
    TintParts(B);
    if (B.np) {
        Buf o{};
        WriteClump(o, B.pieces, B.np);
        if (!g_oom) out->clump = ReadClumpFromMemory(o);
        o.b.release();
        if (!out->clump) {          // the generated meshes failed: keep only the library placements
            int n = 0;
            for (int i = 0; i < B.fits.n; i++) if (!B.fits[i].lib[0]) B.fits[n++] = B.fits[i];
            B.fits.n = n;
        }
    }
    for (int i = 0; i < B.np; i++) FreePiece(B.pieces[i]);
    QueryPerformanceCounter(&t1);
    double ms = 1000.0 * (t1.QuadPart - t0.QuadPart) / f.QuadPart;
    int perCat[KIT_CATS] = {};
    for (int i = 0; i < B.fits.n; i++) perCat[B.fits[i].cat]++;
    Log("pecas: %s gerado em %.0f ms (%d triangulos lidos; encaixes: aero %d capo %d teto %d frente %d tras %d saia %d vidro %d)%s",
        name, ms, B.car->tc.n, perCat[0], perCat[1], perCat[2], perCat[3], perCat[4], perCat[5], perCat[6],
        g_oom ? " SEM MEMORIA" : "");
    FreeCar(B.car);
    if (g_oom) { B.fits.release(); return false; }
    out->p = B.fits.p;
    out->n = B.fits.n;
    return true;
}

// ---------------------------------------------------------------- development (harness)
static void W(FILE* f, const void* p, size_t n) { fwrite(p, 1, n, f); }
static void WI(FILE* f, int v) { W(f, &v, 4); }
static bool Readable(const void* p, size_t n) { return p && !IsBadReadPtr(p, n); }

static FILE* TempFile(const char* name, const char* mode, char* path) {
    char tmp[MAX_PATH];
    GetTempPathA(sizeof tmp, tmp);
    snprintf(path, MAX_PATH, "%s%s", tmp, name);
    return fopen(path, mode);
}

struct All { void* a[160]; int fi[160]; int n; };
struct AllWalk { All* all; int frame; };
static void* CDECL_ AllAtomCB(void* obj, void* data) {
    auto* w = static_cast<AllWalk*>(data);
    if (*static_cast<uint8_t*>(obj) == 1 && w->all->n < 160) { w->all->a[w->all->n] = obj; w->all->fi[w->all->n++] = w->frame; }
    return obj;
}
struct Box { char name[24]; float lo[3], hi[3]; int nt; };
struct Boxes { Box b[128]; int n; };
static void* CDECL_ BoxCB(void* atomic, void* data) {
    auto* B = static_cast<Boxes*>(data);
    if (B->n >= 128) return atomic;
    Box& b = B->b[B->n++];
    void* fr = Fld<void*>(atomic, 4);
    const char* s = fr ? CallC<const char*>(kFrameNodeName, fr) : nullptr;
    snprintf(b.name, sizeof b.name, "%s", s ? s : "?");
    void* g = Fld<void*>(atomic, 0x18);
    int nv = Fld<int>(g, 0x14);
    const float* v = Fld<const float*>(Fld<void*>(g, 0x5C), 0x14);
    for (int a = 0; a < 3; a++) { b.lo[a] = 1e30f; b.hi[a] = -1e30f; }
    for (int i = 0; i < nv; i++) for (int a = 0; a < 3; a++) { b.lo[a] = fminf(b.lo[a], v[i * 3 + a]); b.hi[a] = fmaxf(b.hi[a], v[i * 3 + a]); }
    b.nt = Fld<int>(g, 0x10);
    return atomic;
}

// kit mem <model>: what the game holds in memory (tools/kit/memdump.py reads it)
static void DumpModel(int id) {
    CallC(A::RequestModel, id, 0);
    CallC(A::LoadAllRequested, false);
    void* mi = ModelInfo(id);
    if (!mi) { Log("kit mem: modelo %d sem model info", id); return; }
    const char* name = reinterpret_cast<const char*>(mi) + 4;
    void* clump = Fld<void*>(mi, kMiClump);
    if (!Readable(clump, 8) || *static_cast<uint8_t*>(clump) != 2) { Log("kit mem: %s sem clump", name); return; }
    Car* c = static_cast<Car*>(calloc(1, sizeof(Car)));
    if (!c) return;
    FrameWalk fw{c, -1};
    WalkFrameCB(Fld<void*>(clump, 4), &fw);
    // every atomic, hidden ones too
    All* all = static_cast<All*>(calloc(1, sizeof(All)));
    if (!all) { free(c); return; }
    for (int i = 0; i < c->nf; i++) {
        AllWalk aw{all, i};
        CallC(kFrameForAllObjects, c->fr[i], (void*)AllAtomCB, &aw);
    }
    char fname[64], path[MAX_PATH];
    snprintf(fname, sizeof fname, "kitmem_%s.bin", name);
    FILE* f = TempFile(fname, "wb", path);
    if (!f) { Log("kit mem: nao criou %s", path); free(c); free(all); return; }
    W(f, "VAM1", 4);
    WI(f, id);
    char nm[24] = {0};
    strncpy(nm, name, 23);
    W(f, nm, 24);
    WI(f, kMiClump);
    W(f, mi, 0x400);
    void* hd = HandlingFor(id, nullptr);
    WI(f, hd ? 1 : 0);
    if (hd) W(f, hd, 0x100);
    WI(f, c->nf);
    for (int i = 0; i < c->nf; i++) {
        WI(f, c->par[i]);
        W(f, c->fn[i], 24);
        W(f, reinterpret_cast<uint8_t*>(c->fr[i]) + 0x10, 64);
    }
    WI(f, all->n);
    for (int i = 0; i < all->n; i++) {
        void* a = all->a[i];
        void* g = Fld<void*>(a, 0x18);
        WI(f, all->fi[i]);
        W(f, a, 0x50);
        W(f, g, 0x60);
        int nt = Fld<int>(g, 0x10), nv = Fld<int>(g, 0x14), nmat = Fld<int>(g, 0x24);
        void* mt = Fld<void*>(g, 0x5C);
        float* verts = mt ? Fld<float*>(mt, 0x14) : nullptr;
        float* norms = mt ? Fld<float*>(mt, 0x18) : nullptr;
        void* tris = Fld<void*>(g, 0x2C);
        bool vOk = Readable(verts, nv * 12), nOk = Readable(norms, nv * 12), tOk = Readable(tris, nt * 8);
        WI(f, vOk); if (vOk) W(f, verts, nv * 12);
        WI(f, nOk); if (nOk) W(f, norms, nv * 12);
        WI(f, tOk); if (tOk) W(f, tris, nt * 8);
        void** mats = Fld<void**>(g, 0x20);
        for (int k = 0; k < nmat; k++) {
            void* m = mats[k];
            W(f, reinterpret_cast<uint8_t*>(m) + 4, 4);
            char tn[32] = {0};
            void* tx = Fld<void*>(m, 0);
            if (Readable(tx, 0x30)) strncpy(tn, reinterpret_cast<char*>(tx) + 0x10, 31);
            W(f, tn, 32);
            WI(f, (int)(uintptr_t)m);
        }
        uint8_t* mh = Fld<uint8_t*>(g, 0x54);
        bool mOk = Readable(mh, 16);
        WI(f, mOk);
        if (mOk) {
            uint32_t flags = *reinterpret_cast<uint32_t*>(mh);
            int nmesh = *reinterpret_cast<uint16_t*>(mh + 4);
            uint32_t first = *reinterpret_cast<uint32_t*>(mh + 12);
            WI(f, (int)flags); WI(f, nmesh);
            uint8_t* mesh = mh + 16 + first;
            for (int k = 0; k < nmesh; k++) {
                uint16_t* idx = *reinterpret_cast<uint16_t**>(mesh + k * 12);
                int ni = *reinterpret_cast<int*>(mesh + k * 12 + 4);
                void* mat = *reinterpret_cast<void**>(mesh + k * 12 + 8);
                bool iOk = ni >= 0 && ni < 600000 && Readable(idx, ni * 2);
                WI(f, (int)(uintptr_t)mat); WI(f, iOk ? ni : 0);
                if (iOk) W(f, idx, ni * 2);
            }
        }
    }
    fclose(f);
    Log("kit mem: %s frames %d atomics %d handling %p -> %s", name, c->nf, all->n, hd, path);
    free(c);
    free(all);
}

// kit dump <model>: our generated result (tools/kit/compara.py compares it with Python)
static void DumpGen(int id) {
    CallC(A::RequestModel, id, 0);
    CallC(A::LoadAllRequested, false);
    void* mi = ModelInfo(id);
    if (!mi) return;
    KitModel km;
    if (!KitGen_Build(id, nullptr, &km)) { Log("kit dump: %d sem resultado", id); return; }
    char fname[64], path[MAX_PATH];
    snprintf(fname, sizeof fname, "kitgen_%s.txt", reinterpret_cast<const char*>(mi) + 4);
    FILE* f = TempFile(fname, "w", path);
    if (!f) { free(km.p); return; }
    // every generated atomic: bounding box and triangle count, in the space of its frame
    Boxes* bx = static_cast<Boxes*>(calloc(1, sizeof(Boxes)));
    if (!bx) { fclose(f); free(km.p); return; }
    if (km.clump) CallC(0x640D00, km.clump, (void*)BoxCB, bx);
    for (int i = 0; i < km.n; i++) {
        const KitPiece& k = km.p[i];
        fprintf(f, "peca %d %d %s %s", k.cat, k.part, k.frame, k.lib[0] ? k.lib : "-");
        for (int a = 0; a < 12; a++) fprintf(f, " %.5f", k.m[a]);
        for (int b = 0; b < bx->n; b++)
            if (k.lib[0] && !strcmp(bx->b[b].name, k.lib))
                fprintf(f, " caixa %.5f %.5f %.5f %.5f %.5f %.5f tris %d", bx->b[b].lo[0], bx->b[b].lo[1], bx->b[b].lo[2],
                        bx->b[b].hi[0], bx->b[b].hi[1], bx->b[b].hi[2], bx->b[b].nt);
        fprintf(f, "\n");
    }
    fclose(f);
    free(bx);
    free(km.p);
    Log("kit dump: %d pecas -> %s", km.n, path);
}

void Kit_HarnessTest(const char* args) {
    char sub[16] = {0}, arg[128] = {0};
    sscanf(args, "%15s %127s", sub, arg);
    if (!strcmp(sub, "mem")) DumpModel(atoi(arg));
    else if (!strcmp(sub, "dump")) DumpGen(atoi(arg));
    else if (!strcmp(sub, "all")) {          // kit all: mem + dump for every car model
        for (int id = 130; id < 237; id++) {
            void* mi = ModelInfo(id);
            if (!mi || Fld<int>(mi, 0x3C) != 0) continue;                 // m_vehicleType 0 = car
            DumpModel(id);
            DumpGen(id);
        }
    } else Log("kit: subcomando desconhecido %s", sub);
}
