// Knife stealth kill (San Andreas): crouched, holding a blade, right behind
// a pedestrian who is not dealing with you -> one stab kills silently.
// The game still plays Tommy's own stab animation; we only make the hit lethal.
#include "va.h"
#include <math.h>
#include <string.h>

static constexpr uintptr_t kPad0 = 0x7DBCB0;            // CPad::GetPad(0)
static constexpr uintptr_t kWeaponJustDown = 0x4AA7B0;  // CPad::WeaponJustDown
static constexpr uintptr_t kInflictDamage = 0x525B20;   // CPed::InflictDamage
static constexpr uintptr_t kSetDuck = 0x512C10;         // CPed::SetDuck(uint, bool)
static constexpr int kThreatEntity = 0x190;

static void* g_target;
static uint32_t g_lastKill;
static bool g_ok;

static bool IsBlade(int w) { return w == 2 || w == 5 || w == 8 || w == 9 || w == 10; }
static bool IsDucking(void* p) { return (Fld<uint8_t>(p, 0x150) & 0x10) != 0; }
static int  CurWeaponType(void* p) {
    int slot = Fld<uint8_t>(p, O::CurWeapon);
    return Fld<int>(p, O::Weapons + slot * 0x18);       // CWeapon::m_eWeaponType
}

static bool Unaware(void* ped, void* player) {
    int st = Fld<int>(ped, O::PedState);
    if (st == 8 || st == 9 || st == 10 || st == 16 || st == 17 || st == 22 || st >= 41) return false;
    if (Fld<void*>(ped, kThreatEntity) == player) return false;
    return true;
}

// Pick the best victim in front of the player, or null.
static void* FindTarget(void* player, bool needPose) {
    if (Fld<uint8_t>(player, O::InVehicle)) return nullptr;
    if (needPose && (!IsDucking(player) || !IsBlade(CurWeaponType(player)))) return nullptr;
    CVector pp = EntPos(player);
    CVector pf = Fld<CVector>(player, O::Fwd);
    void* best = nullptr;
    float bestD = g_cfg.stealthRange;
    ForEachPed([&](void* ped) {
        if (ped == player || Fld<uint8_t>(ped, O::InVehicle)) return;
        if (Fld<float>(ped, O::Health) <= 0.0f) return;
        CVector v = EntPos(ped);
        float dx = v.x - pp.x, dy = v.y - pp.y, dz = v.z - pp.z;
        float d = sqrtf(dx * dx + dy * dy);
        if (d > bestD || d < 0.05f || fabsf(dz) > 1.2f) return;
        dx /= d; dy /= d;
        if (pf.x * dx + pf.y * dy < 0.55f) return;           // we look at it
        CVector vf = Fld<CVector>(ped, O::Fwd);
        if (vf.x * dx + vf.y * dy < 0.35f) return;           // it looks away from us
        if (!Unaware(ped, player)) return;
        best = ped; bestD = d;
    });
    return best;
}

static void Kill(void* victim, void* player) {
    CallT(kInflictDamage, victim, player, 5 /*knife*/, 1000.0f, 0 /*torso*/, (uint8_t)0);
    g_lastKill = TimeMs();
    Log("stealth: abate em %p (modelo %d)", victim, Fld<int16_t>(victim, O::ModelIndex));
}

void Stealth_Init() {
    g_ok = CheckBytes(kWeaponJustDown, "53 89 CB 66 83 BB F0 00 00 00 00") &&
           CheckBytes(kInflictDamage, "D9 05 70 41 69 00 53 56 57");
    Log("stealth: %s", g_ok ? "ativo" : "assinaturas diferentes - desligado");
}

void Stealth_Frame() {
    g_target = nullptr;
    if (!g_ok || GamePaused()) return;
    void* player = PlayerPed();
    g_target = FindTarget(player, true);
    if (!g_target) return;
    bool pressed = CallT<bool>(kWeaponJustDown, reinterpret_cast<void*>(kPad0));
    if (pressed && TimeMs() - g_lastKill > 800) Kill(g_target, player);
}

void Stealth_Draw() {
    if (!g_target) return;
    VaText(ScreenW() * 0.5f, ScreenH() * 0.80f, "~ Abate silencioso ~", CRGBA{230, 60, 60, 230}, 0.45f, 1);
}

// harness: "stealth setup" puts the player behind the nearest ped with a knife,
// crouched; "stealth kill" runs the kill logic without needing the fire button.
void Stealth_HarnessTest(const char* args) {
    void* player = PlayerPed();
    if (!strncmp(args, "setup", 5)) {
        CVector pp = EntPos(player);
        void* best = nullptr; float bd = 40.0f;
        ForEachPed([&](void* ped) {
            if (ped == player || Fld<uint8_t>(ped, O::InVehicle) || Fld<float>(ped, O::Health) <= 0) return;
            CVector v = EntPos(ped);
            float d = hypotf(v.x - pp.x, v.y - pp.y);
            if (d < bd) { bd = d; best = ped; }
        });
        if (!best) { Log("stealth setup: nenhum ped perto"); return; }
        CVector v = EntPos(best);
        CVector f = Fld<CVector>(best, O::Fwd);
        float x = v.x - f.x * 1.0f, y = v.y - f.y * 1.0f;
        uintptr_t tp = Mem<uintptr_t>(Mem<uintptr_t>((uintptr_t)player) + 11 * 4);
        CallT(tp, player, x, y, v.z);
        float h = atan2f(-f.x, f.y);
        Fld<float>(player, O::Heading) = h;
        Fld<float>(player, O::Heading + 4) = h;   // m_fHeadingGoal
        SetEntityHeading(player, h);
        CallT(kSetDuck, player, 60000u, true);
        Log("stealth setup: alvo %p a %.1fm, estado %d, jogador agachado=%d arma %d", best, bd,
            Fld<int>(best, O::PedState), IsDucking(player) ? 1 : 0, CurWeaponType(player));
    } else if (!strncmp(args, "kill", 4)) {
        void* t = FindTarget(player, false);
        Log("stealth kill: alvo %p (pose ok=%d)", t, FindTarget(player, true) ? 1 : 0);
        if (t) Kill(t, player);
    } else if (!strncmp(args, "near", 4)) {
        CVector pp = EntPos(player);
        CVector pf = Fld<CVector>(player, O::Fwd);
        ForEachPed([&](void* ped) {
            if (ped == player) return;
            CVector v = EntPos(ped);
            float dx = v.x - pp.x, dy = v.y - pp.y, d = hypotf(dx, dy);
            if (d > 4.0f) return;
            CVector vf = Fld<CVector>(ped, O::Fwd);
            Log("  ped %p d=%.2f dz=%.2f olhar=%.2f costas=%.2f estado=%d ameaca=%p vida=%.0f", ped, d,
                v.z - pp.z, (pf.x * dx + pf.y * dy) / d, (vf.x * dx + vf.y * dy) / d,
                Fld<int>(ped, O::PedState), Fld<void*>(ped, kThreatEntity), Fld<float>(ped, O::Health));
        });
    } else {
        void* t = FindTarget(player, true);
        Log("stealth: agachado=%d arma=%d alvo=%p", IsDucking(player) ? 1 : 0, CurWeaponType(player), t);
    }
}
