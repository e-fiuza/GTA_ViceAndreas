// Climbing ledges and walls (out of the water and on land), San Andreas style.
//
// The ledge is found with line-of-sight tests: a horizontal ray for the wall face (and its
// normal), a vertical ray for the top, then head room and the path over the edge. The climb
// is the SA animation chain CLIMB_jump / Swim_jumpout -> CLIMB_idle -> CLIMB_Pull ->
// CLIMB_Stand -> CLIMB_Stand_finish. The animations were converted without root motion; the
// ped is moved along the extracted root curve instead, pinned to the ledge:
//   ped origin = anchor(stage) + R * root(stage, t)
//   anchor(next) = anchor(stage) + R * (root(stage, end) - root(next, 0))
// so the body is continuous across stages. While hanging the hands are about 1.07 m above
// and 0.26 m ahead of the anchor, which fixes the hang anchor from the ledge. Low ledges
// start the chain part-way, at the moment its height matches the ped. Collision is off
// while climbing so the ledge itself does not push the ped back.
#include "va.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {
int g_reason;   // why the last probe failed (harness statistics)
float g_lastH;
int g_room[5];
constexpr uintptr_t kProcessLineOfSight = 0x4D92D0;
constexpr uintptr_t kLineOfSightClear = 0x4DA560;
constexpr int kUsesCollision = 0x51;   // entity flags byte, bit0

struct Ledge {
    CVector wall;      // hit on the wall face
    CVector fwd;       // into the wall (horizontal, unit)
    float top;         // z of the top surface
    float height;      // top above the base (ground or water)
};

enum Stage { CS_APPROACH, CS_IDLE, CS_PULL, CS_STAND, CS_FINISH, CS_COUNT };
const int kStageAnim[CS_COUNT] = {VA_CL_JUMP, VA_CL_IDLE, VA_CL_PULL, VA_CL_STAND, VA_CL_FINISH};
constexpr float kIdleTime = 0.45f;     // hang before pulling up
constexpr float kBlendTime = 0.30f;    // start offset fades out over this

struct Climb {
    bool active;
    void* ped;
    bool fromWater;
    Stage stage;
    float t;            // time in the stage
    float dur[CS_COUNT];
    CVector anchor[CS_COUNT];
    CVector right, fwd;
    float heading;
    CVector start;      // approach: from here to the hang position
    CVector off;        // start offset (decays to 0)
    float offT;
    uint8_t savedCol;
    float health;
    float clock;
};
Climb c;
bool g_ok;
}

// With collision off the world pass does not move the ped by its velocity, so it is placed
// directly with the entity's own Teleport (sector lists updated, bIsStanding cleared).
static void Place(void* ped, const CVector& at) {
    uintptr_t fn = Mem<uintptr_t>(Mem<uintptr_t>((uintptr_t)ped) + 11 * 4);   // CEntity::Teleport
    CallT(fn, ped, at.x, at.y, at.z);
    Fld<CVector>(ped, O::MoveSpeed) = CVector{0, 0, 0};
}

static CVector Add(CVector a, CVector b) { return CVector{a.x + b.x, a.y + b.y, a.z + b.z}; }
static CVector Sub(CVector a, CVector b) { return CVector{a.x - b.x, a.y - b.y, a.z - b.z}; }
static CVector Mul(CVector a, float s) { return CVector{a.x * s, a.y * s, a.z * s}; }

static bool Ray(const CVector& a, const CVector& b, CVector* hit, CVector* normal) {
    uint8_t cp[0x40] = {0};
    void* ent = nullptr;
    bool r = CallC<bool>(kProcessLineOfSight, &a, &b, (void*)cp, &ent, true, false, false, true, false, false, false, false);
    if (r) {
        *hit = *reinterpret_cast<CVector*>(cp);
        *normal = *reinterpret_cast<CVector*>(cp + 0x10);
    }
    return r;
}

static bool Clear(const CVector& a, const CVector& b) {
    return CallC<bool>(kLineOfSightClear, &a, &b, true, true, false, true, false, false, false);
}

// R * v: ped space (x right, y forward, z up) -> world
static CVector ToWorld(CVector v) { return CVector{c.right.x * v.x + c.fwd.x * v.y, c.right.y * v.x + c.fwd.y * v.y, v.z}; }

static float StageDur(int s) { return s == CS_IDLE ? kIdleTime : c.dur[s]; }

static CVector StagePos(int s, float t) {
    if (s == CS_APPROACH) {
        CVector hang = Add(c.anchor[CS_IDLE], ToWorld(Anim_Root(VA_CL_IDLE, 0)));
        float d = c.dur[CS_APPROACH];
        float k = d > 0 ? t / d : 1;
        if (k > 1) k = 1;
        float kh = k * k * (3 - 2 * k);                      // smoothstep sideways
        float kz = 1 - (1 - k) * (1 - k);                    // ease-out upwards (a jump)
        return CVector{c.start.x + (hang.x - c.start.x) * kh, c.start.y + (hang.y - c.start.y) * kh,
                       c.start.z + (hang.z - c.start.z) * kz};
    }
    return Add(c.anchor[s], ToWorld(Anim_Root(kStageAnim[s], t)));
}

static bool ProbeAt(CVector p, float h, bool fromWater, float W, Ledge* out, bool log);
static bool Probe(void* ped, bool fromWater, float W, Ledge* out, bool log) {
    return ProbeAt(EntPos(ped), Fld<float>(ped, O::Heading), fromWater, W, out, log);
}
static bool ProbeAt(CVector p, float h, bool fromWater, float W, Ledge* out, bool log) {
    CVector f = {-sinf(h), cosf(h), 0};
    float base = fromWater ? W : p.z - 1.0f;
    float minH = fromWater ? 0.15f : 0.5f, maxH = fromWater ? 3.0f : 2.7f;
    float reach = fromWater ? 1.5f : 1.0f;
    float rays[3] = {fromWater ? W - 0.15f : base + 0.35f, fromWater ? W + 0.35f : base + 1.0f, base + 1.6f};
    CVector wall{}, n{};
    bool got = false;
    for (float zr : rays) {
        CVector a = {p.x, p.y, zr}, b = {p.x + f.x * reach, p.y + f.y * reach, zr};
        if (!Ray(a, b, &wall, &n)) continue;
        float nl = sqrtf(n.x * n.x + n.y * n.y);
        if (fabsf(n.z) < 0.45f && nl > 0.01f && (n.x * f.x + n.y * f.y) / nl < -0.5f) { got = true; break; }
    }
    if (!got) { g_reason = 1; if (log) Log("climb: sem parede a frente"); return false; }
    float nl = sqrtf(n.x * n.x + n.y * n.y);
    CVector wf = {-n.x / nl, -n.y / nl, 0};
    CVector t0 = {wall.x + wf.x * 0.30f, wall.y + wf.y * 0.30f, 0};
    CVector top{}, tn{};
    CVector a = {t0.x, t0.y, base + maxH + 0.6f}, b = {t0.x, t0.y, base + minH - 0.3f};
    if (!Ray(a, b, &top, &tn) || tn.z < 0.7f) { g_reason = 2; if (log) Log("climb: sem topo (parede alta demais ou inclinada)"); return false; }
    float hh = top.z - base;
    if (hh < minH || hh > maxH) { g_reason = 3; g_lastH = hh; if (log) Log("climb: altura %.2f fora de %.1f-%.1f", hh, minH, maxH); return false; }
    // room to stand on it: the top continues a bit further in
    CVector t1 = {wall.x + wf.x * 0.70f, wall.y + wf.y * 0.70f, 0};
    CVector top2{}, tn2{};
    CVector a2 = {t1.x, t1.y, top.z + 0.8f}, b2 = {t1.x, t1.y, top.z - 0.5f};
    if (!Ray(a2, b2, &top2, &tn2) || fabsf(top2.z - top.z) > 0.35f || tn2.z < 0.7f) {
        g_reason = 4;
        if (log) Log("climb: topo estreito ou irregular");
        return false;
    }
    // head room above the top and a free path over the edge
    int room = 0;
    if (!Clear(CVector{t0.x, t0.y, top.z + 0.15f}, CVector{t0.x, t0.y, top.z + 1.9f})) room = 1;
    else if (!Clear(CVector{t1.x, t1.y, top.z + 0.15f}, CVector{t1.x, t1.y, top.z + 1.9f})) room = 2;
    // the body rises along the hang line, 0.25 m in front of the face, then goes over the edge
    CVector hang = {wall.x - wf.x * 0.25f, wall.y - wf.y * 0.25f, 0};
    if (!room && !Clear(CVector{hang.x, hang.y, top.z + 0.45f}, CVector{t1.x, t1.y, top.z + 0.45f})) room = 3;
    else if (!room && !Clear(CVector{hang.x, hang.y, base + 0.3f}, CVector{hang.x, hang.y, top.z + 0.45f})) room = 4;
    if (room) {
        g_reason = 5;
        g_room[room]++;
        if (log) Log("climb: sem espaco para subir (teste %d)", room);
        return false;
    }
    out->wall = wall;
    out->fwd = wf;
    out->top = top.z;
    out->height = hh;
    if (log)
        Log("climb: borda a %.2f m, altura %.2f (topo %.2f), normal %.2f %.2f %.2f", hypotf(wall.x - p.x, wall.y - p.y),
            hh, top.z, n.x, n.y, n.z);
    return true;
}

static void Begin(void* ped, const Ledge& L, bool fromWater) {
    memset(&c, 0, sizeof c);
    c.ped = ped;
    c.fromWater = fromWater;
    c.fwd = L.fwd;
    c.right = CVector{L.fwd.y, -L.fwd.x, 0};
    c.heading = atan2f(-L.fwd.x, L.fwd.y);
    for (int s = 0; s < CS_COUNT; s++) c.dur[s] = Anim_Duration(kStageAnim[s]);
    if (fromWater) c.dur[CS_APPROACH] = Anim_Duration(VA_JUMPOUT) * 1.8f;
    // hang anchor from the ledge, then chain the rest
    CVector edge = {L.wall.x, L.wall.y, L.top};
    c.anchor[CS_IDLE] = CVector{edge.x - L.fwd.x * 0.22f, edge.y - L.fwd.y * 0.22f, L.top - 1.07f};
    for (int s = CS_PULL; s < CS_COUNT; s++) {
        int a0 = kStageAnim[s - 1], a1 = kStageAnim[s];
        float end = s - 1 == CS_IDLE ? kIdleTime : c.dur[s - 1];
        c.anchor[s] = Add(c.anchor[s - 1], ToWorld(Sub(Anim_Root(a0, end), Anim_Root(a1, 0))));
    }
    // where does the chain reach the ped's height?
    CVector p = EntPos(ped);
    Stage st = CS_APPROACH;
    float t0 = 0;
    if (StagePos(CS_PULL, 0).z <= p.z + 0.02f) {
        bool found = false;
        for (int s = CS_PULL; s < CS_COUNT && !found; s++)
            for (float t = 0; t <= c.dur[s]; t += 0.01f)
                if (StagePos(s, t).z >= p.z) { st = (Stage)s; t0 = t; found = true; break; }
        if (!found) { st = CS_FINISH; t0 = 0; }
    }
    c.stage = st;
    c.t = t0;
    c.start = p;
    if (st != CS_APPROACH) c.off = Sub(p, StagePos(st, t0));
    c.offT = kBlendTime;
    c.savedCol = Fld<uint8_t>(ped, kUsesCollision) & 1;
    Fld<uint8_t>(ped, kUsesCollision) &= ~1;
    c.health = Ped_Health(ped);
    c.active = true;
    Ped_SetHeading(ped, c.heading);
    int anim = st == CS_APPROACH ? (fromWater ? VA_JUMPOUT : VA_CL_JUMP) : kStageAnim[st];
    void* as = Anim_Play(ped, anim, 10.0f, st == CS_APPROACH && fromWater ? 1.0f / 1.8f : 1.0f, false);
    if (t0 > 0) Anim_SetTime(as, t0);
    Log("climb: %s, altura %.2f, comeca em %s t=%.2f (deslocamento %.2f m)", fromWater ? "saindo da agua" : "em terra",
        L.height, Anim_Name(anim), t0, sqrtf(c.off.x * c.off.x + c.off.y * c.off.y + c.off.z * c.off.z));
}

static void End(void* ped, bool ok) {
    if (!c.active) return;
    c.active = false;
    if (c.ped == ped) {
        Anim_StopAll(ped, ok ? 5.0f : 8.0f);
        if (c.savedCol && !Fld<uint8_t>(ped, O::InVehicle)) Fld<uint8_t>(ped, kUsesCollision) |= 1;
        Fld<CVector>(ped, O::MoveSpeed) = CVector{0, 0, 0};
        Climb_Finished(ped);
    }
    Log("climb: %s", ok ? "terminou" : "cancelado");
}

bool Climb_TryStart(void* ped, bool fromWater, float waterZ) {
    if (c.active && c.ped != ped) c.active = false;            // player ped was recreated mid-climb
    if (!g_ok || !g_cfg.climbEnabled || c.active || !Anim_Ready() || !Anim_RootsReady()) return false;
    Ledge L;
    if (!Probe(ped, fromWater, waterZ, &L, false)) return false;
    Begin(ped, L, fromWater);
    return true;
}

void Climb_Update(void* ped) {
    if (!c.active) return;
    if (ped != c.ped) { c.active = false; return; }
    float dt = TimeStep() / 50.0f;
    float hp = Ped_Health(ped);
    if (hp <= 0 || hp < c.health - 10.0f || Fld<uint8_t>(ped, O::InVehicle) || Fld<int>(ped, O::PedState) == 62 /*ARRESTED*/) {
        End(ped, false);
        return;
    }
    c.health = hp;
    c.t += dt;
    c.clock += dt;
    while (c.t >= StageDur(c.stage)) {
        if (c.stage == CS_FINISH) {
            CVector last = StagePos(CS_FINISH, c.dur[CS_FINISH]);
            Place(ped, last);
            End(ped, true);
            return;
        }
        c.t -= StageDur(c.stage);
        c.stage = (Stage)(c.stage + 1);
        Anim_Play(ped, kStageAnim[c.stage], 12.0f, 1.0f, c.stage == CS_IDLE);
    }
    CVector target = StagePos(c.stage, c.t);
    if (c.offT > 0) {
        float k = c.offT / kBlendTime;
        target = Add(target, Mul(c.off, k));
        c.offT -= dt;
    }
    CVector p = EntPos(ped);
    if (fabsf(target.x - p.x) + fabsf(target.y - p.y) + fabsf(target.z - p.z) > 4.0f) { End(ped, false); return; }
    Place(ped, target);
    Ped_SetHeading(ped, c.heading);
    Fld<uint8_t>(ped, kUsesCollision) &= ~1;
    if (!Anim_AnyOurs(ped)) Anim_Play(ped, kStageAnim[c.stage], 20.0f, 1.0f, false);
    Anim_FadeGame(ped, 8.0f);
}

void Climb_Cancel(void* ped) { End(ped, false); }

bool Climb_Active() { return c.active && c.ped == PlayerPed(); }

void Climb_Init() {
    g_ok = CheckFn(kProcessLineOfSight, "53 56 57 55 81 EC 60 02 00 00") && CheckFn(kLineOfSightClear, "53 56 57 55");
    if (!g_ok) Log("climb: codigo do jogo diferente do esperado - escalada desligada");
}

// ------------------------------------------------------------------ harness
namespace { struct Cand { CVector at; float h, height; }; Cand g_cand[24]; int g_nCand; }
void Climb_SetCandidates(const void* c, int n) { memcpy(g_cand, c, sizeof(Cand) * n); g_nCand = n; }
bool Climb_GetCandidate(int i, CVector* at, float* h) {
    if (i < 0 || i >= g_nCand) return false;
    *at = g_cand[i].at; *h = g_cand[i].h;
    return true;
}

void Climb_HarnessTest(const char* args) {
    char sub[16] = {0};
    sscanf(args, "%15s", sub);
    void* ped = PlayerPed();
    CVector p = EntPos(ped);
    float W = 0;
    bool water = Water_Level(p.x, p.y, p.z, &W, true) && W > p.z - 0.3f;
    if (!strcmp(sub, "probe") || !*sub) {
        Ledge L;
        Probe(ped, water, W, &L, true);
    } else if (!strcmp(sub, "go")) {
        Ledge L;
        if (Probe(ped, water, W, &L, true)) Begin(ped, L, water);
    } else if (!strcmp(sub, "scan")) {   // turn around and report every direction with a ledge
        float h0 = Fld<float>(ped, O::Heading);
        for (int i = 0; i < 16; i++) {
            float h = h0 + i * 6.2831853f / 16;
            Ped_SetHeading(ped, h);
            Ledge L;
            if (Probe(ped, water, W, &L, false))
                Log("climb: direcao %.2f rad: borda altura %.2f a %.2f m", h, L.height, hypotf(L.wall.x - p.x, L.wall.y - p.y));
        }
        Ped_SetHeading(ped, h0);
    } else if (!strcmp(sub, "find")) {   // look around for walls and list the climbable ones
        static struct { CVector at; float h, height; } cand[24];
        int n = 0, why[6] = {0}, walls = 0;
        float rad = 30;
        sscanf(args + strlen(sub), "%f", &rad);
        for (int i = 0; i < 48 && n < 24; i++) {
            float a = i * 6.2831853f / 48;
            CVector d = {-sinf(a), cosf(a), 0};
            CVector from = {p.x, p.y, p.z - 0.6f}, to = {p.x + d.x * rad, p.y + d.y * rad, p.z - 0.6f};
            CVector hit, nn;
            if (!Ray(from, to, &hit, &nn) || fabsf(nn.z) > 0.4f) continue;
            walls++;
            CVector st = {hit.x - d.x * 0.6f, hit.y - d.y * 0.6f, 0};
            bool f;
            float gz = Ground_Below(st.x, st.y, p.z + 1.0f, &f);
            float Wt = 0;
            bool wat = Water_Level(st.x, st.y, p.z, &Wt, true) && (!f || Wt > gz + 1.2f);
            if (!f && !wat) continue;
            st.z = gz + 1.0f;
            if (wat) st.z = Wt - 0.3f;
            Ledge L;
            if (!ProbeAt(st, a, wat, Wt, &L, false)) {
                why[g_reason]++;
                if (g_reason == 3) Log("climb: parede com altura %.2f em %.1f %.1f", g_lastH, st.x, st.y);
                continue;
            }
            cand[n].at = st; cand[n].h = a; cand[n].height = L.height;
            Log("climb: candidato %d: %s altura %.2f em %.1f %.1f %.1f direcao %.2f", n, wat ? "agua" : "terra", L.height,
                st.x, st.y, st.z, a);
            n++;
        }
        Log("climb: %d candidatos (%d paredes; falhas: sem parede %d, sem topo %d, altura %d, estreito %d, sem espaco %d "
            "[%d %d %d %d])", n, walls, why[1], why[2], why[3], why[4], why[5], g_room[1], g_room[2], g_room[3], g_room[4]);
        memset(g_room, 0, sizeof g_room);
        // remember for "climb goto i"
        Climb_SetCandidates(cand, n);
    } else if (!strcmp(sub, "goto")) {
        int i = 0;
        sscanf(args + strlen(sub), "%d", &i);
        CVector at;
        float h;
        if (!Climb_GetCandidate(i, &at, &h)) { Log("climb: sem candidato %d", i); return; }
        uintptr_t fn = Mem<uintptr_t>(Mem<uintptr_t>((uintptr_t)ped) + 11 * 4);
        CallT(fn, ped, at.x, at.y, at.z);
        Ped_SetHeading(ped, h);
        Log("climb: no candidato %d", i);
    } else if (!strcmp(sub, "state")) {
        Log("climb: ativo %d estagio %d t %.2f", c.active, c.stage, c.t);
    } else {
        Log("climb: comandos: probe | go | scan | state");
    }
}
