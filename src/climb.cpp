// Climbing ledges and walls (out of the water and on land), and vaulting low obstacles.
//
// The ledge is found with line-of-sight tests: a horizontal ray for the wall face (and its
// normal), a vertical ray for the top, then head room and the path over the edge. The climb
// is the animation chain va_esc_pulo / va_saida_agua -> va_esc_pendurado -> va_esc_puxar ->
// va_esc_subir -> va_esc_fim (tools/anim/autor.py). The animations carry no root motion; the
// ped is moved along their root curves instead, pinned to the ledge:
//   ped origin = anchor(stage) + R * root(stage, t)
//   anchor(next) = anchor(stage) + R * (root(stage, end) - root(next, 0))
// so the body is continuous across stages. While hanging the palms rest on the top, which
// is "pegada_alto" above and "pegada_frente" ahead of the anchor (param lines of
// va_anims_root.txt): that fixes the hang anchor from the ledge. Low ledges start the chain
// part-way, at the moment its height matches the ped. Collision is off while climbing so
// the ledge itself does not push the ped back.
//
// Running at an obstacle 0.5-1.2 m high with ground and room behind it, jump vaults it
// (va_salto_obst): one hand on the top, the legs swing over, land and run on. Its root curve
// was authored over a 1.0 m high, 0.4 m deep obstacle; it is stretched to the real height,
// depth, distance and landing ground.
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

struct Vault {
    bool active;
    void* ped;
    float t, rate, dur;
    CVector start, right, fwd;
    float heading;
    float dY0, dY1, dH, dZ;     // stretch: distance to the face, depth, height, landing ground
    float tUp, tDown, tLand;
    float speed;                // m/s to carry on with
    uint8_t savedCol;
    float health;
};
Vault v;
constexpr float kFeet = 1.04f;  // a standing ped's origin above the ground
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
    if (fromWater) c.dur[CS_APPROACH] = Anim_Duration(VA_JUMPOUT);
    // hang anchor from the ledge, then chain the rest
    CVector edge = {L.wall.x, L.wall.y, L.top};
    float ahead = Anim_Param("pegada_frente", 0.26f), up = Anim_Param("pegada_alto", 0.98f);
    c.anchor[CS_IDLE] = CVector{edge.x - L.fwd.x * ahead, edge.y - L.fwd.y * ahead, L.top - up};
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
    void* as = Anim_Play(ped, anim, 10.0f, 1.0f, false);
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

// ------------------------------------------------------------------ vault
struct VaultSpot { CVector wall, fwd; float dist, top, depth, base, land; };

int g_vwhy[8];   // vfind: why obstacles were rejected

static float Smooth(float k) { k = k < 0 ? 0 : k > 1 ? 1 : k; return k * k * (3 - 2 * k); }

// a low obstacle ahead with its far side within reach, ground behind it and room to pass over
static bool VaultProbe(CVector p, float h, VaultSpot* out, bool log) {
    CVector f = {-sinf(h), cosf(h), 0};
    float base = p.z - kFeet;
    CVector wall{}, n{};
    bool got = false;
    const float rays[2] = {base + 0.3f, base + 0.6f};
    for (float zr : rays) {
        CVector a = {p.x, p.y, zr}, b = {p.x + f.x * 1.4f, p.y + f.y * 1.4f, zr};
        if (!Ray(a, b, &wall, &n)) continue;
        float nl = sqrtf(n.x * n.x + n.y * n.y);
        if (fabsf(n.z) < 0.45f && nl > 0.01f && (n.x * f.x + n.y * f.y) / nl < -0.6f) { got = true; break; }
    }
    if (!got) { g_vwhy[0]++; if (log) Log("salto: sem obstaculo a frente"); return false; }
    float nl = sqrtf(n.x * n.x + n.y * n.y);
    CVector wf = {-n.x / nl, -n.y / nl, 0};
    float dist = (wall.x - p.x) * wf.x + (wall.y - p.y) * wf.y;
    if (dist < 0.3f || dist > 1.3f) { g_vwhy[1]++; if (log) Log("salto: obstaculo a %.2f m (0.3-1.3)", dist); return false; }
    CVector hit{}, hn{};
    auto down = [&](float d, float from, float to) -> float {   // ground/top height d metres past the face (-999 none)
        CVector a = {wall.x + wf.x * d, wall.y + wf.y * d, from}, b = {a.x, a.y, to};
        return Ray(a, b, &hit, &hn) && hn.z > 0.7f ? hit.z : -999.0f;
    };
    float top = down(0.08f, base + 1.6f, base + 0.3f);
    if (top < -900 || top - base < 0.5f || top - base > 1.2f) {
        g_vwhy[2]++;
        if (log) Log("salto: altura %.2f fora de 0.5-1.2", top < -900 ? -1.0f : top - base);
        return false;
    }
    float depth = 0;
    for (float d = 0.18f; d <= 1.0f; d += 0.1f) {
        float z = down(d, top + 0.5f, top - 0.3f);
        if (z < -900 || z < top - 0.25f) { depth = d - 0.05f; break; }
        if (fabsf(z - top) > 0.2f) { g_vwhy[3]++; if (log) Log("salto: topo irregular"); return false; }
    }
    if (depth <= 0) { g_vwhy[4]++; if (log) Log("salto: obstaculo fundo demais (> 1 m) - escalar"); return false; }
    float landD = depth + 0.45f;
    float land = down(landD, top + 0.5f, base - 1.5f);
    if (land < -900 || land < base - 1.0f || land > base + 0.3f) { g_vwhy[5]++; if (log) Log("salto: sem chao do outro lado"); return false; }
    // room over the top and to land and run on
    CVector a0 = {wall.x - wf.x * 0.3f, wall.y - wf.y * 0.3f, 0}, a1 = {wall.x + wf.x * (landD + 0.7f), wall.y + wf.y * (landD + 0.7f), 0};
    CVector l = {wall.x + wf.x * landD, wall.y + wf.y * landD, 0};
    if (!Clear(CVector{a0.x, a0.y, top + 0.35f}, CVector{a1.x, a1.y, top + 0.35f}) ||
        !Clear(CVector{a0.x, a0.y, top + 1.3f}, CVector{a1.x, a1.y, top + 1.3f}) ||
        !Clear(CVector{l.x, l.y, top + 0.35f}, CVector{l.x, l.y, land + 0.3f}) ||
        !Clear(CVector{l.x, l.y, land + 0.6f}, CVector{a1.x, a1.y, land + 0.6f})) {
        g_vwhy[6]++;
        if (log) Log("salto: sem espaco para passar");
        return false;
    }
    out->wall = wall; out->fwd = wf; out->dist = dist; out->top = top; out->depth = depth; out->base = base; out->land = land;
    if (log) Log("salto: obstaculo a %.2f m, altura %.2f, fundo %.2f, chao do outro lado %+.2f", dist, top - base, depth, land - base);
    return true;
}

static CVector VaultPos(float t) {
    CVector r = Anim_Root(VA_VAULT, t);
    float up = t < v.tUp ? Smooth(t / v.tUp) : 1.0f - Smooth((t - v.tDown) / (v.tLand - v.tDown));
    r.y += v.dY0 * Smooth(t / v.tUp) + v.dY1 * Smooth((t - v.tUp) / (v.tLand - v.tUp));
    r.z += v.dH * up + v.dZ * Smooth((t - v.tDown) / (v.tLand - v.tDown));
    return CVector{v.start.x + v.right.x * r.x + v.fwd.x * r.y, v.start.y + v.right.y * r.x + v.fwd.y * r.y, v.start.z + r.z};
}

static void VaultBegin(void* ped, const VaultSpot& S, float speed) {
    memset(&v, 0, sizeof v);
    v.ped = ped;
    v.fwd = S.fwd;
    v.right = CVector{S.fwd.y, -S.fwd.x, 0};
    v.heading = atan2f(-S.fwd.x, S.fwd.y);
    v.start = EntPos(ped);
    v.dur = Anim_Duration(VA_VAULT);
    v.tUp = Anim_Param("salto_t_cima", 0.15f);
    v.tDown = Anim_Param("salto_t_desce", 0.40f);
    v.tLand = Anim_Param("salto_t_pouso", 0.50f);
    v.dY0 = S.dist - Anim_Param("salto_face", 0.75f);
    v.dY1 = S.depth - Anim_Param("salto_prof", 0.40f);
    v.dH = (S.top - S.base) - Anim_Param("salto_altura", 1.0f);
    v.dZ = S.land - S.base;
    v.speed = speed;
    v.rate = speed / 2.8f < 1.0f ? 1.0f : speed / 2.8f > 1.5f ? 1.5f : speed / 2.8f;   // the clip covers 2.25 m in 0.8 s
    v.savedCol = Fld<uint8_t>(ped, kUsesCollision) & 1;
    Fld<uint8_t>(ped, kUsesCollision) &= ~1;
    v.health = Ped_Health(ped);
    int ps = Fld<int>(ped, O::PedState);
    if (ps >= 41 && ps <= 45) Fld<int>(ped, O::PedState) = 1;            // the game's own jump: back to idle
    v.active = true;
    Ped_SetHeading(ped, v.heading);
    Anim_Play(ped, VA_VAULT, 12.0f, v.rate, false);
    Log("salto: comeca (velocidade %.1f m/s, ritmo %.2f)", speed, v.rate);
}

static void VaultEnd(void* ped, bool ok) {
    if (!v.active) return;
    v.active = false;
    if (v.ped == ped) {
        Anim_StopAll(ped, ok ? 6.0f : 8.0f);
        if (v.savedCol && !Fld<uint8_t>(ped, O::InVehicle)) Fld<uint8_t>(ped, kUsesCollision) |= 1;
        float s = ok ? v.speed / 50.0f : 0.0f;                               // carry on running
        Fld<CVector>(ped, O::MoveSpeed) = CVector{v.fwd.x * s, v.fwd.y * s, 0};
        Climb_Finished(ped);
    }
    Log("salto: %s", ok ? "terminou" : "cancelado");
}

static void VaultUpdate(void* ped) {
    if (ped != v.ped) { v.active = false; return; }
    float hp = Ped_Health(ped);
    if (hp <= 0 || hp < v.health - 10.0f || Fld<uint8_t>(ped, O::InVehicle) || Fld<int>(ped, O::PedState) == 62) {
        VaultEnd(ped, false);
        return;
    }
    v.health = hp;
    v.t += TimeStep() / 50.0f * v.rate;
    if (v.t >= v.dur) {
        Place(ped, VaultPos(v.dur));
        VaultEnd(ped, true);
        return;
    }
    CVector target = VaultPos(v.t), p = EntPos(ped);
    if (fabsf(target.x - p.x) + fabsf(target.y - p.y) + fabsf(target.z - p.z) > 4.0f) { VaultEnd(ped, false); return; }
    Place(ped, target);
    Ped_SetHeading(ped, v.heading);
    Fld<uint8_t>(ped, kUsesCollision) &= ~1;
    if (!Anim_AnyOurs(ped)) { void* as = Anim_Play(ped, VA_VAULT, 20.0f, v.rate, false); Anim_SetTime(as, v.t); }
    Anim_FadeGame(ped, 8.0f);
}

bool Climb_TryStart(void* ped, bool fromWater, float waterZ) {
    if (c.active && c.ped != ped) c.active = false;            // player ped was recreated mid-climb
    if (v.active && v.ped != ped) v.active = false;
    if (!g_ok || !g_cfg.climbEnabled || c.active || v.active || !Anim_Ready() || !Anim_RootsReady()) return false;
    if (!fromWater) {                                          // running at a low obstacle: vault it
        CVector ms = Fld<CVector>(ped, O::MoveSpeed);
        float speed = sqrtf(ms.x * ms.x + ms.y * ms.y) * 50.0f;
        VaultSpot S;
        if (speed > 1.5f && VaultProbe(EntPos(ped), Fld<float>(ped, O::Heading), &S, false)) {
            VaultBegin(ped, S, speed);
            return true;
        }
    }
    Ledge L;
    if (!Probe(ped, fromWater, waterZ, &L, false)) return false;
    Begin(ped, L, fromWater);
    return true;
}

void Climb_Update(void* ped) {
    if (v.active) { VaultUpdate(ped); return; }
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

void Climb_Cancel(void* ped) { End(ped, false); VaultEnd(ped, false); }

bool Climb_Active() { return (c.active && c.ped == PlayerPed()) || (v.active && v.ped == PlayerPed()); }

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
    } else if ((!strcmp(sub, "go") || !strcmp(sub, "vault")) && (c.active || v.active)) {
        Log("climb: ja em movimento (escalada %d, salto %d)", c.active, v.active);   // one at a time, like the game path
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
    } else if (!strcmp(sub, "vfind")) {                       // vfind [radius] [area]: obstacles to vault ("goto i" then)
        static struct { CVector at; float h, height; } cand[24];
        int n = 0;
        float rad = 30, area = 0;
        sscanf(args + strlen(sub), "%f %f", &rad, &area);
        for (float gx = -area; gx <= area && n < 24; gx += 5.0f)
            for (float gy = -area; gy <= area && n < 24; gy += 5.0f) {
                CVector o = p;
                if (area > 0) {                                     // a grid of centres on the ground around the player
                    bool f;
                    float gz = Ground_Below(p.x + gx, p.y + gy, p.z + 15.0f, &f);
                    if (!f) continue;
                    o = CVector{p.x + gx, p.y + gy, gz + kFeet};
                }
                int dirs = area > 0 ? 16 : 72;
                for (int i = 0; i < dirs && n < 24; i++) {
                    float a = i * 6.2831853f / dirs;
                    CVector d = {-sinf(a), cosf(a), 0};
                    CVector hit, nn;
                    for (float zr = -0.75f; zr <= -0.35f; zr += 0.4f) {
                        CVector from = {o.x, o.y, o.z + zr}, to = {o.x + d.x * rad, o.y + d.y * rad, o.z + zr};
                        if (!Ray(from, to, &hit, &nn) || fabsf(nn.z) > 0.4f) continue;
                        CVector st = {hit.x - d.x * 0.8f, hit.y - d.y * 0.8f, 0};
                        bool f;
                        float gz = Ground_Below(st.x, st.y, o.z + 1.0f, &f);
                        if (!f) continue;
                        st.z = gz + kFeet;
                        VaultSpot S;
                        if (!VaultProbe(st, a, &S, false)) continue;
                        cand[n].at = st; cand[n].h = a; cand[n].height = S.top - S.base;
                        Log("climb: salto %d: altura %.2f fundo %.2f em %.1f %.1f %.1f direcao %.2f", n, S.top - S.base, S.depth,
                            st.x, st.y, st.z, a);
                        n++;
                        if (area > 0) i = dirs;                     // one per grid point
                        break;
                    }
                }
            }
        Log("climb: %d obstaculos para saltar (falhas: sem obstaculo %d, distancia %d, altura %d, topo irregular %d, fundo %d, sem chao %d, sem espaco %d)",
            n, g_vwhy[0], g_vwhy[1], g_vwhy[2], g_vwhy[3], g_vwhy[4], g_vwhy[5], g_vwhy[6]);
        memset(g_vwhy, 0, sizeof g_vwhy);
        Climb_SetCandidates(cand, n);
    } else if (!strcmp(sub, "vault")) {                       // vault the obstacle ahead as if running at 4 m/s
        VaultSpot S;
        if (VaultProbe(p, Fld<float>(ped, O::Heading), &S, true)) VaultBegin(ped, S, 4.0f);
    } else if (!strcmp(sub, "state")) {
        Log("climb: ativo %d estagio %d t %.2f; salto %d t %.2f", c.active, c.stage, c.t, v.active, v.t);
    } else {
        Log("climb: comandos: probe | go | scan | find | goto | vault | state");
    }
}
