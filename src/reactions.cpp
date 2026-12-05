// NPCs and gangs react (San Andreas style):
//  * aiming a gun at a rival gang member for a moment makes him - and a few
//    homies next to him - come after you;
//  * tough street guys and criminals who carry a gun may also take it personally;
//  * criminals, gang members and some street tough guys spawn armed.
// Mission peds (script peds) are never touched.
#include "va.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

static constexpr uintptr_t kPad0 = 0x7DBCB0;
static constexpr uintptr_t kGetTarget = 0x4AA4D0;       // CPad::GetTarget (aim button held)
static constexpr uintptr_t kSetObjectiveEnt = 0x521F10; // CPed::SetObjective(eObjective, void*)
static constexpr uintptr_t kStreamInfoRef = 0x40B6E3;   // -> CStreaming::ms_aInfoForModel
static constexpr uintptr_t kCamera = 0x7E4688;          // TheCamera
static constexpr int kPointGunAt = 0x508;               // CPed::m_pPointGunAt
static constexpr int kPedStats = 0x3D8;                 // CPedStats* (+0 = stat id)

enum { OBJ_KILL_CHAR_ON_FOOT = 8 };
enum { PT_CIVMALE = 4, PT_CIVFEMALE = 5, PT_GANG1 = 7, PT_GANG9 = 15,
       PT_PLAYERGANG = 13 /* GANG7: Vercetti */, PT_CRIMINAL = 18 };
enum { ST_STREET_GUY = 11, ST_TOUGH_GUY = 16, ST_TOUGH_GIRL = 22, ST_CRIMINAL = 27 };

static bool g_ok;

// ------------------------------------------------------------------ helpers
static bool IsGun(int w) { return w >= 17 && w <= 33; }
static int CurWeapon(void* p) { return Fld<int>(p, O::Weapons + Fld<uint8_t>(p, O::CurWeapon) * 0x18); }
static bool HasGun(void* p) {
    for (int s = 0; s < 10; s++) if (IsGun(Fld<int>(p, O::Weapons + s * 0x18))) return true;
    return false;
}
static int PedStatId(void* p) {
    void* st = Fld<void*>(p, kPedStats);
    return st ? Fld<int>(st, 0) : -1;
}
static bool IsGang(int t) { return t >= PT_GANG1 && t <= PT_GANG9; }
static bool Usable(void* p) {
    return p != PlayerPed() && Fld<uint8_t>(p, O::PedStatus) != 2 && !Fld<uint8_t>(p, O::InVehicle) &&
           Fld<float>(p, O::Health) > 0.0f && Fld<int>(p, O::PedState) < 41;
}
static bool ModelLoaded(int model) {
    uint8_t* info = Mem<uint8_t*>(kStreamInfoRef);
    return info && info[model * 0x14 + 8] == 1;
}
static int WeaponModel(int type) {
    void* info = CallC<void*>(A::GetWeaponInfo, type);
    return info ? Fld<int>(info, 0x54) : -1;
}

// ------------------------------------------------------------------ armed peds
static void* g_known[256];
static int g_nKnown;
static uint32_t g_nextArmScan;
static int g_armed[3];   // gang, criminal, civilian

static bool Known(void* p) {
    for (int i = 0; i < g_nKnown; i++) if (g_known[i] == p) return true;
    return false;
}

// Decide for a new ped. Returns false if it must be retried (model still loading).
static bool MaybeArm(void* p) {
    if (!Usable(p) || HasGun(p)) return true;
    int t = Fld<int>(p, O::PedType), st = PedStatId(p);
    int chance = 0, weapon = 17, cat = -1;
    bool hold = true;
    if (IsGang(t)) {
        chance = g_cfg.armGangChance; cat = 0;
        weapon = (rand() % 100 < 25) ? (rand() & 1 ? 22 : 23) : 17;   // tec9 / uzi / pistol
    } else if (t == PT_CRIMINAL || st == ST_CRIMINAL) {
        chance = g_cfg.armCriminalChance; cat = 1;
    } else if ((t == PT_CIVMALE || t == PT_CIVFEMALE) &&
               (st == ST_STREET_GUY || st == ST_TOUGH_GUY || st == ST_TOUGH_GIRL)) {
        chance = g_cfg.armCivilianChance; cat = 2; hold = false;       // gun stays hidden
    }
    if (chance <= 0 || rand() % 100 >= chance) return true;
    int model = WeaponModel(weapon);
    if (model <= 0) return true;
    if (!ModelLoaded(model)) { CallC(A::RequestModel, model, 0); return false; }
    CallT(A::GiveWeapon, p, weapon, (unsigned)(weapon == 17 ? 34 : 90), true);
    if (hold) CallT(A::SetCurrentWeaponType, p, weapon);
    g_armed[cat]++;
    return true;
}

static void ArmScan() {
    void* cur[256]; int n = 0;
    ForEachPed([&](void* p) { if (n < 256) cur[n++] = p; });
    int k = 0;                                   // forget peds that are gone
    for (int i = 0; i < g_nKnown; i++)
        for (int j = 0; j < n; j++) if (cur[j] == g_known[i]) { g_known[k++] = g_known[i]; break; }
    g_nKnown = k;
    for (int j = 0; j < n && g_nKnown < 256; j++) {
        if (Known(cur[j])) continue;
        if (MaybeArm(cur[j])) g_known[g_nKnown++] = cur[j];
    }
}

// ------------------------------------------------------------------ aim reaction
static void* g_aimed;
static uint32_t g_aimSince;
static void* g_angered[32];
static uint32_t g_angeredAt[32];

static bool RecentlyAngered(void* p) {
    for (int i = 0; i < 32; i++)
        if (g_angered[i] == p && TimeMs() - g_angeredAt[i] < 15000) return true;
    return false;
}
static void Anger(void* p, void* player) {
    if (RecentlyAngered(p)) return;
    CallT(kSetObjectiveEnt, p, (int)OBJ_KILL_CHAR_ON_FOOT, player);
    static int slot;
    g_angered[slot] = p; g_angeredAt[slot] = TimeMs(); slot = (slot + 1) & 31;
}

// Active camera (CCamera::m_asCams[m_nActiveCam]): source and look direction.
static void CamRay(CVector& src, CVector& dir) {
    uint8_t active = Fld<uint8_t>((void*)kCamera, 0x76);
    void* cam = (void*)(kCamera + 0x188 + (active > 2 ? 0 : active) * 0x1CC);
    dir = Fld<CVector>(cam, 0x168);
    src = Fld<CVector>(cam, 0x174);
}

// Which ped is the player aiming at? Lock-on target first, else the ped
// closest to the camera's line of sight (free aim, ClassicAxis).
static void* AimedPed(void* player) {
    void* t = Fld<void*>(player, kPointGunAt);
    if (t) {
        bool isPed = false;
        ForEachPed([&](void* p) { if (p == t) isPed = true; });
        if (isPed) return t;
    }
    CVector cp, cf;
    CamRay(cp, cf);
    void* best = nullptr; float bestT = 45.0f;
    ForEachPed([&](void* p) {
        if (p == player || Fld<float>(p, O::Health) <= 0.0f) return;
        CVector v = EntPos(p);
        float dx = v.x - cp.x, dy = v.y - cp.y, dz = v.z + 0.3f - cp.z;
        float tt = dx * cf.x + dy * cf.y + dz * cf.z;
        if (tt < 2.0f || tt > bestT) return;
        float px = dx - tt * cf.x, py = dy - tt * cf.y, pz = dz - tt * cf.z;
        if (px * px + py * py + pz * pz > 0.9f * 0.9f) return;
        best = p; bestT = tt;
    });
    return best;
}

// The aimed ped gets angry; returns how many peds joined.
static int TriggerReaction(void* target, void* player) {
    int t = Fld<int>(target, O::PedType);
    int n = 0;
    if (IsGang(t) && t != PT_PLAYERGANG) {
        // the target plus its closest homies (SA: a small group, not the whole block)
        Anger(target, player); n = 1;
        CVector c = EntPos(target);
        void* mates[8]; float dist[8]; int m = 0;
        ForEachPed([&](void* p) {
            if (p == target || !Usable(p) || Fld<int>(p, O::PedType) != t) return;
            CVector v = EntPos(p);
            float d = hypotf(v.x - c.x, v.y - c.y);
            if (d > 20.0f) return;
            int i;
            if (m < 8) i = m++;
            else if (d < dist[7]) i = 7;
            else return;
            for (; i > 0 && dist[i - 1] > d; i--) { mates[i] = mates[i - 1]; dist[i] = dist[i - 1]; }
            mates[i] = p; dist[i] = d;
        });
        for (int i = 0; i < m && i < g_cfg.reactHelpers; i++) { Anger(mates[i], player); n++; }
    } else if ((t == PT_CIVMALE || t == PT_CIVFEMALE) && HasGun(target)) {
        int st = PedStatId(target);
        if (st == ST_STREET_GUY || st == ST_TOUGH_GUY || st == ST_TOUGH_GIRL || st == ST_CRIMINAL) {
            Anger(target, player); n = 1;
        }
    } else if (t == PT_CRIMINAL && HasGun(target)) {
        Anger(target, player); n = 1;
    }
    if (n) Log("reacao: alvo %p tipo %d -> %d ped(s) atacando", target, t, n);
    return n;
}

// Aim button held (CPad::GetTarget, possibly answered by ClassicAxis/GInput),
// or the ped itself is in its aiming pose / locked on someone.
static bool PlayerAiming(void* player) {
    return CallT<bool>(kGetTarget, reinterpret_cast<void*>(kPad0)) ||
           (Fld<uint8_t>(player, O::PedFlags) & 0x80) != 0 || Fld<void*>(player, kPointGunAt) != nullptr;
}

static void AimFrame(void* player) {
    void* target = nullptr;
    if (!Fld<uint8_t>(player, O::InVehicle) && IsGun(CurWeapon(player)) && PlayerAiming(player))
        target = AimedPed(player);
    if (target != g_aimed) { g_aimed = target; g_aimSince = TimeMs(); return; }
    if (!target || !Usable(target) || RecentlyAngered(target)) return;
    static uint32_t lastReaction;
    if (TimeMs() - lastReaction < 6000) return;                  // one group at a time
    if (TimeMs() - g_aimSince >= (uint32_t)g_cfg.reactAimMs && TriggerReaction(target, player))
        lastReaction = TimeMs();
}

// ------------------------------------------------------------------ entry points
void Reactions_Init() {
    struct { uintptr_t a; const char* sig; } checks[] = {
        {kGetTarget, "53 89 CB 66 83 BB F0 00 00 00 00"},
        {kSetObjectiveEnt, "53 89 CB 8B 83 44 02 00 00 56"},
        {A::GiveWeapon, "53 56 57 55"},
        {A::SetCurrentWeaponType, "8B 44 24 04 53 50 89 CB"},
        {A::RequestModel, "8B 4C 24 04 53 56 57"},
    };
    g_ok = Mem<uintptr_t>(kStreamInfoRef) != 0;
    for (auto& c : checks)
        if (Mem<uint8_t>(c.a) == 0xE9) Log("reacoes: %06X ja tem hook de outro mod - usando ele", (unsigned)c.a);
        else if (!CheckBytes(c.a, c.sig)) { Log("reacoes: assinatura diferente em %06X", (unsigned)c.a); g_ok = false; }
    srand(GetTickCount());
    Log("reacoes: %s (gangue reage=%d +%d parceiros, armas gangue %d%% criminoso %d%% civil %d%%)",
        g_ok ? "ativo" : "desligado", g_cfg.reactAim, g_cfg.reactHelpers,
        g_cfg.armGangChance, g_cfg.armCriminalChance, g_cfg.armCivilianChance);
}

void Reactions_Frame() {
    if (!g_ok || GamePaused()) return;
    void* player = PlayerPed();
    if (!player) return;
    if (g_cfg.armPeds && TimeMs() >= g_nextArmScan) { ArmScan(); g_nextArmScan = TimeMs() + 500; }
    if (g_cfg.reactAim && !OnMission()) AimFrame(player);
    else g_aimed = nullptr;
}

// ------------------------------------------------------------------ harness
static void* NearestRivalGang(CVector pp, float minD, float maxD, float* outD) {
    void* best = nullptr; float bd = maxD;
    ForEachPed([&](void* p) {
        int t = Fld<int>(p, O::PedType);
        if (!Usable(p) || !IsGang(t) || t == PT_PLAYERGANG) return;
        CVector v = EntPos(p);
        float d = hypotf(v.x - pp.x, v.y - pp.y);
        if (d > minD && d < bd) { bd = d; best = p; }
    });
    if (outD) *outD = bd;
    return best;
}

// "react peds" lists nearby peds, "react arm" shows arming totals, "react aim"
// triggers the reaction on the nearest rival gang member, "react face" turns
// the player toward one, "react cam" shows the aim ray.
void Reactions_HarnessTest(const char* args) {
    void* player = PlayerPed();
    CVector pp = EntPos(player);
    if (!strncmp(args, "peds", 4)) {
        int byType[24] = {}, armedByType[24] = {};
        ForEachPed([&](void* p) {
            if (p == player) return;
            int t = Fld<int>(p, O::PedType);
            if (t >= 0 && t < 24) { byType[t]++; if (HasGun(p)) armedByType[t]++; }
            CVector v = EntPos(p);
            float d = hypotf(v.x - pp.x, v.y - pp.y);
            if (d < 30.0f)
                Log("  ped %p tipo %d stat %d modelo %d arma %d armado %d status %d obj %d estado %d d=%.0f", p, t,
                    PedStatId(p), Fld<int16_t>(p, O::ModelIndex), CurWeapon(p), HasGun(p) ? 1 : 0,
                    Fld<uint8_t>(p, O::PedStatus), Fld<int>(p, O::Objective), Fld<int>(p, O::PedState), d);
        });
        for (int t = 0; t < 24; t++)
            if (byType[t]) Log("  tipo %2d: %d peds, %d armados", t, byType[t], armedByType[t]);
    } else if (!strncmp(args, "arm", 3)) {
        Log("react arm: armados gangue %d criminoso %d civil %d, conhecidos %d", g_armed[0], g_armed[1],
            g_armed[2], g_nKnown);
    } else if (!strncmp(args, "aim", 3)) {
        float bd;
        void* best = NearestRivalGang(pp, 0.0f, 60.0f, &bd);
        if (!best) { Log("react aim: nenhum membro de gangue rival perto"); return; }
        int n = TriggerReaction(best, player);
        Log("react aim: alvo %p a %.0fm, %d atacando, objetivo agora %d", best, bd, n, Fld<int>(best, O::Objective));
    } else if (!strncmp(args, "face", 4)) {
        float bd;
        void* best = NearestRivalGang(pp, 4.0f, 40.0f, &bd);
        if (!best) { Log("react face: ninguem"); return; }
        CVector v = EntPos(best);
        float h = atan2f(-(v.x - pp.x), v.y - pp.y);
        Fld<float>(player, O::Heading) = h;
        Fld<float>(player, O::Heading + 4) = h;
        SetEntityHeading(player, h);
        Log("react face: virado para %p a %.0fm", best, bd);
    } else if (!strncmp(args, "line", 4)) {
        // move the player so the nearest rival gang member sits on the camera ray
        float bd;
        void* best = NearestRivalGang(pp, 0.0f, 60.0f, &bd);
        if (!best) { Log("react line: ninguem"); return; }
        CVector cp, cf;
        CamRay(cp, cf);
        float l = hypotf(cf.x, cf.y);
        CVector v = EntPos(best);
        float x = v.x - cf.x / l * 7.0f, y = v.y - cf.y / l * 7.0f;
        uintptr_t tp = Mem<uintptr_t>(Mem<uintptr_t>((uintptr_t)player) + 11 * 4);
        CallT(tp, player, x, y, v.z);
        Log("react line: jogador a 7m atras de %p", best);
    } else if (!strncmp(args, "cam", 3)) {
        CVector cp, cf;
        CamRay(cp, cf);
        CVector pf = Fld<CVector>(player, O::Fwd);
        Log("react cam: cam fwd %.2f %.2f %.2f / jogador fwd %.2f %.2f / mirado %p", cf.x, cf.y, cf.z, pf.x, pf.y,
            AimedPed(player));
    } else {
        Log("react: GetTarget=%d flagMira=%d travado=%p arma=%d mirado %p desde %u ms",
            CallT<bool>(kGetTarget, reinterpret_cast<void*>(kPad0)) ? 1 : 0, (Fld<uint8_t>(player, O::PedFlags) & 0x80) ? 1 : 0,
            Fld<void*>(player, kPointGunAt), CurWeapon(player), g_aimed, g_aimed ? TimeMs() - g_aimSince : 0);
    }
}
