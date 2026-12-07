// Swimming: tread / breast stroke / crawl at the surface, dive and swim
// under water with a breath bar, climb out at ledges (climb.cpp).
//
// The player is driven from right after CPed::ProcessControl (CPlayerPed::ProcessControl,
// call 0x53739F). Gravity, friction and buoyancy have been applied by then and the move is
// only carried out later by the world collision pass, so the velocity we write is exactly
// what the player does this frame and the game's collision still keeps him out of walls.
// Our animations carry the BLOCK flag, which makes CPlayerPed skip its on-foot control.
// For the living player on foot the game's ProcessBuoyancy (call 0x505837: drowning
// damage, the "fell in the water" camera, the push to dry land) is not run at all.
#include "va.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

namespace {
// hooks
constexpr uintptr_t kSitePedControl = 0x53739F;   // CPlayerPed::ProcessControl -> CPed::ProcessControl
constexpr uintptr_t kSiteBuoyancy = 0x505837;     // CPed::ProcessControl -> CPed::ProcessBuoyancy
constexpr uintptr_t kSiteWeapon = 0x537D77;       // CPlayerPed::ProcessControl -> ProcessPlayerWeapon(pad)
constexpr uintptr_t kSiteInAir = 0x508A68;        // CPed::... -> CPed::CheckIfInTheAir
constexpr uintptr_t kSiteCamWater = 0x4720DC;     // CCamera -> IsTargetInWater (camera mode "fell in water")
// game functions
constexpr uintptr_t kGetWaterLevel = 0x5C2C80;    // cdecl (x, y, z, float*, bool dontCheckZ)
constexpr uintptr_t kFindGroundZ = 0x4D53A0;      // cdecl (x, y, z, bool*) -> float
constexpr uintptr_t kInflictDamage = 0x525B20;    // thiscall (CEntity*, weapon, float, piece, uint8)
constexpr uintptr_t kAddParticleObject = 0x4E8480;// cdecl (type, pos&, target&, size, life, rgba&, remove)
constexpr uintptr_t kAddParticle = 0x563CC0;      // cdecl (type, pos&, dir&, ent, size, rgba&, 0, 0, 0, 0)
constexpr uintptr_t kPlayOneShot = 0x5F9DA0;      // cDMAudio::PlayOneShot thiscall (entity, sound, volume)
constexpr uintptr_t kDMAudio = 0xA10B8A;
constexpr uintptr_t kRwRenderStateSet = 0x649BA0;
constexpr uintptr_t kPad0 = 0x7DBCB0;
constexpr uintptr_t kWalkUpDown = 0x4AAD40, kWalkLeftRight = 0x4AAE30, kGetSprint = 0x4AA390;
constexpr uintptr_t kJumpJustDown = 0x4AA400;
constexpr uintptr_t kCamera = 0x7E4688;           // TheCamera: its matrix is at +0 (no vtable): forward +0x10, pos +0x30
// ped fields
constexpr int kPhysFlags = 0x11A;                 // bit4 bIsInWater
constexpr int kPedFlags2 = 0x156;                 // bit0 bIsDrowning, bit1 bDrownsInWater
constexpr int kAudioEntity = 0x64;
constexpr int kVehClass = 0x29C;                  // 0 car, 1 boat, 3 heli, 4 plane, 5 bike
constexpr int kWeaponSlotSize = 0x18;
// ped states (VC ePedState)
constexpr int PS_IDLE = 1, PS_SEEK_CAR = 24, PS_JUMP = 41, PS_EVADE = 45, PS_DIVE_AWAY = 46,
              PS_OPEN_DOOR = 53, PS_DIE = 54, PS_DEAD = 55, PS_CARJACK = 56, PS_EXIT_CAR = 60, PS_ARRESTED = 62;
static bool EnteringCar(int ps) { return ps == PS_SEEK_CAR || ps == PS_OPEN_DOOR || (ps >= PS_CARJACK && ps < PS_EXIT_CAR); }
constexpr int WEAPON_DROWNING = 43;
constexpr uint16_t SOUND_SPLASH = 0xA3;
constexpr int PART_WATER_CIRCLE = 0x25, POBJ_PED_SPLASH = 7, POBJ_SPLASHES_AROUND = 8;

// tuning (metres, seconds)
constexpr float kEnterDepth = 1.40f, kLeaveDepth = 1.15f, kDiveDepth = 2.2f;
constexpr float kSpeedBreast = 2.0f, kSpeedCrawl = 3.0f, kSpeedUnder = 1.7f, kSpeedUnderFast = 2.6f;
// origin relative to the surface and the speed at which each stroke plays at rate 1: the
// geometry the animations were authored for (param lines of va_anims_root.txt)
static float OffTread() { return Anim_Param("nivel_boiar", -0.40f); }
static float OffBreast() { return Anim_Param("nivel_peito", -0.24f); }
static float OffCrawl() { return Anim_Param("nivel_crawl", -0.20f); }
static float RateBreast() { return Anim_Param("veloc_peito", 2.0f); }
static float RateCrawl() { return Anim_Param("veloc_crawl", 3.0f); }
static float RateUnder() { return Anim_Param("veloc_submerso", 1.7f); }
constexpr float kDrownHpPerSec = 14.0f;

enum St { ST_OUT, ST_SURFACE, ST_DIVE, ST_UNDER, ST_CLIMB };
const char* const kStName[] = {"fora", "superficie", "mergulho", "submerso", "escalando"};

struct State {
    void* ped;
    St st;
    int anim;                 // animation we keep playing (-1 none)
    CVector v;                // m/s
    float offZ;               // current surface offset
    float breath;             // seconds left
    float t;                  // time in the current state
    float ascendT;            // under water: jump pressed -> swim up for a while
    uint32_t sprintMs;        // last sprint press
    bool sprintWas;
    float rippleT;
    int savedWeapon;          // weapon type put away while swimming (0 none)
    // pending splash effects (like ProcessBuoyancy does them)
    uint32_t aroundAt, circlesAt;
    // sinking car
    bool sinkGuard;
    uint8_t savedDrownBit;
    uint32_t sinkExitMs;
    int padLogFrames;
    int keyLogFrames;
    uint32_t noEnterUntil;
    bool keySprint;
};
State g;
bool g_ok;
uintptr_t g_prevPedControl, g_prevBuoyancy, g_prevWeapon, g_prevInAir, g_prevCamWater;
}

// ------------------------------------------------------------------ small helpers
bool Water_Level(float x, float y, float z, float* level, bool anyDepth) {
    *level = 0.0f;
    return CallC<bool>(kGetWaterLevel, x, y, z, level, anyDepth);
}

float Ground_Below(float x, float y, float z, bool* found) {
    bool f = false;
    float gz = CallC<float>(kFindGroundZ, x, y, z, &f);
    if (found) *found = f;
    return gz;
}

void Ped_MoveTo(void* ped, const CVector& target) {
    float ts = TimeStep();
    if (ts < 0.001f) return;
    CVector& p = EntPos(ped);
    Fld<CVector>(ped, O::MoveSpeed) = CVector{(target.x - p.x) / ts, (target.y - p.y) / ts, (target.z - p.z) / ts};
}

void Ped_SetHeading(void* ped, float h) {
    if (!isfinite(h)) return;
    h = remainderf(h, 6.2831853f);
    Fld<float>(ped, O::Heading) = h;
    Fld<float>(ped, O::Heading + 4) = h;
    SetEntityHeading(ped, h);
}

float Ped_Health(void* ped) { return Fld<float>(ped, O::Health); }

// Bottom under the swimmer. Probed from 1 m above the water (a probe starting inside sloping sand
// finds nothing); a hit well above the swimmer is a pier deck or a ceiling: probe again below it.
static float SeaBed(float x, float y, float W, float pz, bool* found) {
    bool f;
    float gz = Ground_Below(x, y, W + 1.0f, &f);
    if (f && gz > pz + 0.6f) {
        bool f2;
        float g2 = Ground_Below(x, y, pz + 0.3f, &f2);
        if (f2) gz = g2;
    }
    *found = f;
    return gz;
}

static float WrapPi(float a) { return isfinite(a) ? remainderf(a, 6.2831853f) : 0.0f; }
static float Approach(float cur, float target, float step) {
    if (cur < target) return cur + step < target ? cur + step : target;
    return cur - step > target ? cur - step : target;
}
static float Clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float HeadingOf(float dx, float dy) { return atan2f(-dx, dy); }

static void* Pad() { return reinterpret_cast<void*>(kPad0); }
static float StickX() { return Clamp(CallT<int16_t>(kWalkLeftRight, Pad()) / 128.0f, -1, 1); }
static float StickY() { return Clamp(-CallT<int16_t>(kWalkUpDown, Pad()) / 128.0f, -1, 1); }   // forward = +
static bool GameFocused() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}
static bool Sprint() {
    if (CallT<bool>(kGetSprint, Pad())) return true;
    return g_cfg.swimFastKey > 0 && Mem<int16_t>(kPad0 + 0xF0) == 0 && GameFocused() &&
           (GetAsyncKeyState(g_cfg.swimFastKey) & 0x8000) != 0;
}
static bool JumpPressed() { return CallT<bool>(kJumpJustDown, Pad()); }
static CVector CamFwd() { return Mem<CVector>(kCamera + 0x10); }
static CVector CamPos() { return Mem<CVector>(kCamera + 0x30); }

static bool BitGet(void* ped, int off, int bit) { return (Fld<uint8_t>(ped, off) >> bit) & 1; }
static void BitSet(void* ped, int off, int bit, bool on) {
    uint8_t& b = Fld<uint8_t>(ped, off);
    b = on ? (b | (1 << bit)) : (b & ~(1 << bit));
}

static int CurWeaponType(void* ped) {
    int slot = Fld<uint8_t>(ped, O::CurWeapon);
    if (slot < 0 || slot > 9) return 0;
    return Fld<int>(ped, O::Weapons + slot * kWeaponSlotSize);
}

// ------------------------------------------------------------------ effects
static const CRGBA kSplashCol = {150, 160, 165, 255};

static void SplashSound(void* ped) {
    CallT(kPlayOneShot, reinterpret_cast<void*>(kDMAudio), Fld<int>(ped, kAudioEntity), (int)SOUND_SPLASH, 0.0f);
}

static void SplashBig(void* ped, float W) {
    CVector p = EntPos(ped);
    CVector at = {p.x, p.y, W};
    CVector up = {0.0f, 0.0f, 0.1f};
    CallC(kAddParticleObject, (int)POBJ_PED_SPLASH, &at, &up, 0.0f, 200u, &kSplashCol, 1);
    SplashSound(ped);
    g.aroundAt = TimeMs() + 80;
    g.circlesAt = TimeMs() + 100;
}

static void Circle(float x, float y, float W) {
    CVector at = {x, y, W};
    CVector zero = {0, 0, 0};
    CallC(kAddParticle, PART_WATER_CIRCLE, &at, &zero, (void*)nullptr, 0.0f, &kSplashCol, 0, 0, 0, 0);
}

static void PendingEffects(void* ped) {
    uint32_t now = TimeMs();
    if (!g.aroundAt && !g.circlesAt) return;
    CVector p = EntPos(ped);
    float W;
    if (!Water_Level(p.x, p.y, p.z, &W, true)) { g.aroundAt = g.circlesAt = 0; return; }
    if (g.aroundAt && now >= g.aroundAt) {
        g.aroundAt = 0;
        CVector at = {p.x, p.y, W + 0.25f}, zero = {0, 0, 0};
        CRGBA none = {0, 0, 0, 0};
        CallC(kAddParticleObject, (int)POBJ_SPLASHES_AROUND, &at, &zero, 4.5f, 1500u, &none, 1);
    }
    if (g.circlesAt && now >= g.circlesAt) {
        g.circlesAt = 0;
        for (int i = 0; i < 4; i++)
            Circle(p.x + (rand() % 150 - 75) / 100.0f, p.y + (rand() % 150 - 75) / 100.0f, W);
    }
}

// ------------------------------------------------------------------ state changes
static void PlayLoop(void* ped, int a, float speed, float delta = 5.0f) {
    void* as = Anim_Find(ped, a);
    if (a != g.anim || !as) as = Anim_Play(ped, a, delta, speed, true);
    g.anim = a;
    Anim_SetSpeed(as, speed);
}

static void Holster(void* ped) {
    int w = CurWeaponType(ped);
    if (w == 0) return;
    g.savedWeapon = w;
    CallT(A::SetCurrentWeaponType, ped, 0);
}

static void Unholster(void* ped) {
    if (g.savedWeapon && CurWeaponType(ped) == 0) CallT(A::SetCurrentWeaponType, ped, g.savedWeapon);
    g.savedWeapon = 0;
}

static void Enter(void* ped, float W) {
    CVector ms = Fld<CVector>(ped, O::MoveSpeed);
    g.st = ST_SURFACE;
    g.t = 0;
    g.anim = -1;
    g.v = CVector{ms.x * 50.0f * 0.5f, ms.y * 50.0f * 0.5f, ms.z * 50.0f};
    g.offZ = OffTread();
    g.ascendT = 0;
    int ps = Fld<int>(ped, O::PedState);
    if (ps >= PS_JUMP && ps <= PS_EVADE) Fld<int>(ped, O::PedState) = PS_IDLE;   // jump/fall/getup/stagger
    BitSet(ped, 0x14D, 3, false);                                               // bIsInTheAir
    Holster(ped);
    PlayLoop(ped, VA_TREAD, 1.0f, 8.0f);
    if (g.v.z < -2.5f) SplashBig(ped, W);
    Log("swim: entrou na agua (nivel %.2f, z %.2f, vz %.1f m/s)", W, EntPos(ped).z, g.v.z);
}

// The weapon comes back on the first on-foot frame out of the water (Update, ST_OUT), never while
// seated: SetCurrentWeapon attaches the gun model, which would show in hand on a boat.
static void Leave(void* ped, const char* why, bool stopAnims) {
    if (stopAnims) Anim_StopAll(ped, 6.0f);
    BitSet(ped, kPhysFlags, 4, false);
    Log("swim: saiu (%s) em %.1f %.1f %.1f", why, EntPos(ped).x, EntPos(ped).y, EntPos(ped).z);
    g.st = ST_OUT;
    g.anim = -1;
}

void Climb_Finished(void* ped) {
    (void)ped;
    if (g.st == ST_CLIMB) g.st = ST_OUT;
    g.anim = -1;
}

// Enter-vehicle key while swimming: the door walk/open anims can't play in the water, so (as is
// usual for boats) go straight into the seat of the nearest free vehicle in reach; none in reach = ignore.
static bool EntersFromWater(void* ped, int ps) {
    if (!EnteringCar(ps)) return false;
    CVector p = EntPos(ped);
    void* best = nullptr;
    float bd = 5.0f;
    ForEachVehicle([&](void* v) {
        if (Fld<void*>(v, O::Driver)) return;
        CVector q = EntPos(v);
        float d = hypotf(q.x - p.x, q.y - p.y);
        if (d < bd && fabsf(q.z - p.z) < 3.0f) bd = d, best = v;
    });
    if (!best) {
        Fld<int>(ped, O::PedState) = PS_IDLE;
        return false;
    }
    Leave(ped, "entrou no veiculo pela agua", true);
    CallT(0x521F10, ped, 18, best);                            // SetObjective(ENTER_CAR_AS_DRIVER, veh)
    CallT(0x4EF8B0, ped, best);                                // CPed::WarpPedIntoCar
    return true;
}

static void Kill(void* ped) {
    Log("swim: sem folego - afogou");
    Anim_StopAll(ped, 1000.0f);
    g.st = ST_OUT;
    g.anim = -1;
    BitSet(ped, kPhysFlags, 4, false);
    BitSet(ped, kPedFlags2, 1, true);        // bDrownsInWater: the game then accepts the drowning damage
    CallT<bool>(kInflictDamage, ped, (void*)nullptr, WEAPON_DROWNING, 1000.0f, 0, (uint8_t)0);
}

// ------------------------------------------------------------------ swimming
static CVector StickWorld(float* mag) {
    float sx = StickX(), sy = StickY();
    float m = sqrtf(sx * sx + sy * sy);
    if (m > 1) { sx /= m; sy /= m; m = 1; }
    *mag = m;
    CVector cf = CamFwd();
    float l = sqrtf(cf.x * cf.x + cf.y * cf.y);
    if (l < 0.01f) return CVector{0, 0, 0};
    float fx = cf.x / l, fy = cf.y / l;
    float rx = fy, ry = -fx;                                 // camera right on the ground plane
    return CVector{fx * sy + rx * sx, fy * sy + ry * sx, 0};
}

static void Steer(void* ped, const CVector& dir, float mag, float rate, float dt, float* speedScale) {
    float h = Fld<float>(ped, O::Heading);
    *speedScale = 0;
    if (mag > 0.15f) {
        float want = HeadingOf(dir.x, dir.y);
        float d = WrapPi(want - h);
        float step = rate * dt;
        h += Clamp(d, -step, step);
        float c = cosf(d);
        *speedScale = c > 0.25f ? c : 0.25f;
    }
    Ped_SetHeading(ped, h);
}

static void Surface(void* ped, float W, float depth, float ground, float dt) {
    if (depth < kLeaveDepth) {
        Log("swim: raso: profundidade %.2f chao %.2f", depth, ground);
        Leave(ped, "chegou no raso", true);
        g.noEnterUntil = TimeMs() + 1000;
        return;
    }
    float mag;
    CVector dir = StickWorld(&mag);
    bool sp = Sprint();
    if (sp && !g.sprintWas) g.sprintMs = TimeMs();
    g.sprintWas = sp;
    bool crawl = mag > 0.15f && (sp || TimeMs() - g.sprintMs < 600);

    if (JumpPressed()) {
        if (g_cfg.climbEnabled && Climb_TryStart(ped, true, W)) {
            g.st = ST_CLIMB;
            BitSet(ped, kPhysFlags, 4, false);
            return;
        }
        if (depth >= kDiveDepth) {
            g.st = ST_DIVE;
            g.t = 0;
            Anim_Play(ped, VA_DIVE, 6.0f, 1.0f, false);
            g.anim = VA_DIVE;
            Log("swim: mergulho");
            return;
        }
    }

    float scale;
    Steer(ped, dir, mag, crawl ? 2.6f : 3.2f, dt, &scale);
    float h = Fld<float>(ped, O::Heading);
    float speed = (crawl ? kSpeedCrawl : kSpeedBreast) * mag * scale;
    float fx = -sinf(h), fy = cosf(h);
    g.v.x = Approach(g.v.x, fx * speed, 3.0f * dt);
    g.v.y = Approach(g.v.y, fy * speed, 3.0f * dt);
    float hs = sqrtf(g.v.x * g.v.x + g.v.y * g.v.y);

    float off;
    if (mag > 0.15f && hs > 0.3f) {
        if (crawl) { PlayLoop(ped, VA_CRAWL, Clamp(hs / RateCrawl(), 0.6f, 1.3f)); off = OffCrawl(); }
        else { PlayLoop(ped, VA_BREAST, Clamp(hs / RateBreast(), 0.5f, 1.3f)); off = OffBreast(); }
    } else {
        PlayLoop(ped, VA_TREAD, 1.0f);
        off = OffTread();
    }
    g.offZ = Approach(g.offZ, off, 0.5f * dt);
    float tz = W + g.offZ;
    if (ground > -500 && tz < ground + 1.0f) tz = ground + 1.0f;   // shallow: keep the body off the bottom
    if (hs > 0.3f) {                                              // a step in the bottom just ahead: rise onto it
        CVector p0 = EntPos(ped);
        bool fa;
        float ga = SeaBed(p0.x + fx * 0.8f, p0.y + fy * 0.8f, W, p0.z, &fa);
        if (fa && ga + 1.0f > tz && ga + 1.0f < W + 0.6f) tz = ga + 1.0f;
    }
    float z = EntPos(ped).z;
    float vzWant = Clamp((tz - z) * 4.0f, -2.0f, 2.0f);
    float acc = (g.v.z < vzWant && z < tz) ? 22.0f : 8.0f;   // stop a plunge quickly
    g.v.z = Approach(g.v.z, vzWant, acc * dt);

    // ripples: one per stroke while moving, an occasional one while treading
    g.rippleT -= dt;
    if (g.rippleT <= 0) {
        float ahead = hs > 0.3f ? 0.7f : 0.0f;
        CVector p = EntPos(ped);
        Circle(p.x + fx * ahead, p.y + fy * ahead, W);
        g.rippleT = hs > 0.3f ? (crawl ? 0.5f : 1.2f) / Clamp(hs / (crawl ? RateCrawl() : RateBreast()), 0.5f, 1.3f) : 1.6f;
    }
    g.breath = Approach(g.breath, g_cfg.breathSeconds, 3.0f * dt);
}

static void Dive(void* ped, float W, float dt) {
    (void)W;
    g.t += dt;
    float h = Fld<float>(ped, O::Heading);
    float fx = -sinf(h), fy = cosf(h);
    g.v.x = Approach(g.v.x, fx * 1.2f, 4.0f * dt);
    g.v.y = Approach(g.v.y, fy * 1.2f, 4.0f * dt);
    g.v.z = g.t < 0.25f ? Approach(g.v.z, 0.4f, 6 * dt) : Approach(g.v.z, -2.2f, 8 * dt);
    void* as = Anim_Find(ped, VA_DIVE);
    if (g.t >= Anim_Duration(VA_DIVE) - 0.05f || !as) {
        g.st = ST_UNDER;
        g.t = 0;
        g.anim = -1;
        PlayLoop(ped, VA_UNDER, 1.0f, 6.0f);
    }
    if (g.t > 0.3f && g.t - dt <= 0.3f) {
        CVector p = EntPos(ped);
        Circle(p.x, p.y, W);
    }
    g.breath -= dt;
}

static void Under(void* ped, float W, float depth, float dt) {
    g.t += dt;
    float mag;
    CVector dir = StickWorld(&mag);
    bool fast = Sprint();
    if (JumpPressed()) g.ascendT = 0.8f;
    g.ascendT -= dt;

    float scale;
    Steer(ped, dir, mag, 2.4f, dt, &scale);
    float h = Fld<float>(ped, O::Heading);
    float fx = -sinf(h), fy = cosf(h);
    float speed = (fast ? kSpeedUnderFast : kSpeedUnder) * mag * scale;
    // forward follows the camera pitch (look down to go deeper)
    float pitch = 0;
    if (mag > 0.15f && StickY() > 0.4f * mag) pitch = Clamp(CamFwd().z, -0.8f, 0.8f);
    float horiz = sqrtf(1.0f - pitch * pitch);
    float vzWant = pitch * speed;
    if (g.ascendT > 0) vzWant = 1.6f;
    else if (mag <= 0.15f) vzWant = 0.7f;                        // idle: float up slowly
    g.v.x = Approach(g.v.x, fx * speed * horiz, 2.5f * dt);
    g.v.y = Approach(g.v.y, fy * speed * horiz, 2.5f * dt);
    g.v.z = Approach(g.v.z, vzWant, 3.0f * dt);
    float hs = sqrtf(g.v.x * g.v.x + g.v.y * g.v.y);
    float sp3 = sqrtf(hs * hs + g.v.z * g.v.z);
    if (mag > 0.15f || g.ascendT > 0) PlayLoop(ped, VA_UNDER, Clamp(sp3 / RateUnder(), 0.6f, 1.6f));
    else PlayLoop(ped, VA_GLIDE, 1.0f);

    float z = EntPos(ped).z;
    if (g.t > 0.4f && g.v.z >= 0 && z >= W - 0.55f) {             // reached the surface
        g.st = ST_SURFACE;
        g.t = 0;
        g.offZ = OffTread();
        CVector p = EntPos(ped);
        Circle(p.x, p.y, W);
        PlayLoop(ped, VA_TREAD, 1.0f, 6.0f);
        Log("swim: voltou a superficie (folego %.1f s)", g.breath);
        return;
    }
    if (depth < kLeaveDepth - 0.2f && z > W - 1.2f) { g.st = ST_SURFACE; g.t = 0; }
    g.breath -= dt;
}

static void Breath(void* ped, float dt) {
    if (g.breath > 0) return;
    g.breath = 0;
    float& hp = Fld<float>(ped, O::Health);
    hp -= kDrownHpPerSec * dt;
    if (hp <= 1.0f) Kill(ped);
}

// ------------------------------------------------------------------ sinking car
static void SinkingCar(void* ped) {
    void* veh = PlayerVehicle();
    bool sinking = false;
    if (veh && Fld<void*>(veh, O::Driver) == ped) {
        int cls = Fld<int>(veh, kVehClass);
        CVector vp = EntPos(veh);
        float W;
        if ((cls == 0 || cls == 5) && Water_Level(vp.x, vp.y, vp.z, &W, true) && W > vp.z + 0.35f) sinking = true;
    }
    if (sinking && !g.sinkGuard) {
        g.sinkGuard = true;
        g.savedDrownBit = BitGet(ped, kPedFlags2, 1);
        BitSet(ped, kPedFlags2, 1, false);                    // no drowning damage while getting out
        g.sinkExitMs = 0;
        Log("swim: carro afundando - saindo");
    }
    if (g.sinkGuard && sinking && TimeMs() - g.sinkExitMs > 700) {
        g.sinkExitMs = TimeMs();
        CallT(0x521F10, ped, 16, veh);                        // SetObjective(LEAVE_CAR, veh)
    }
    if (g.sinkGuard && !veh && (g.st != ST_OUT || TimeMs() - g.sinkExitMs > 5000)) {
        BitSet(ped, kPedFlags2, 1, g.savedDrownBit != 0);
        g.sinkGuard = false;
        Log("swim: fora do carro");
    }
    if (g.sinkGuard && veh && !sinking) {                     // car came back up / left the water
        BitSet(ped, kPedFlags2, 1, g.savedDrownBit != 0);
        g.sinkGuard = false;
    }
}

// ------------------------------------------------------------------ per frame
static void Update(void* ped) {
    if (ped != g.ped) {
        memset(&g, 0, sizeof g);
        g.ped = ped;
        g.anim = -1;
        g.breath = g_cfg.breathSeconds;
    }
    float ts = TimeStep();
    if (ts <= 0.0f || GamePaused() || !Anim_Ready()) return;
    float dt = ts / 50.0f;
    PendingEffects(ped);
    SinkingCar(ped);
    if (g.keyLogFrames > 0) {
        g.keyLogFrames--;
        bool sp = Sprint();
        if (sp != g.keySprint) Log("swim: tecla correr %d", sp ? 1 : 0);
        g.keySprint = sp;
    }
    if (Climb_Active()) { Climb_Update(ped); return; }

    bool inVeh = Fld<uint8_t>(ped, O::InVehicle) != 0;
    int ps = Fld<int>(ped, O::PedState);
    bool dead = Ped_Health(ped) <= 0.0f || ps == PS_DIE || ps == PS_DEAD || ps == PS_ARRESTED;
    if (inVeh || dead) {
        if (g.st != ST_OUT) Leave(ped, dead ? "morreu" : "veiculo", !dead);
        if (dead) g.savedWeapon = 0;                       // the respawn rules the weapons now
        g.breath = g_cfg.breathSeconds;
        return;
    }
    CVector p = EntPos(ped);
    float W;
    if (g.st == ST_OUT) {
        if (g.savedWeapon && !EnteringCar(ps)) Unholster(ped);
        g.breath = Approach(g.breath, g_cfg.breathSeconds, 3.0f * dt);
        if (Water_Level(p.x, p.y, p.z, &W, false) && W > p.z - 0.15f) {
            bool f;
            float gz = SeaBed(p.x, p.y, W, p.z, &f);
            float depth = f ? W - gz : 99.0f;
            bool cooled = TimeMs() >= g.noEnterUntil || depth >= kEnterDepth + 0.4f;
            if (depth >= kEnterDepth && cooled) {
                Enter(ped, W);
                Log("swim: profundidade %.2f (chao %s %.2f)", depth, f ? "" : "nao achado", gz);
            }
            return;
        }
        if (g_cfg.climbEnabled && ps == PS_IDLE && BitGet(ped, O::PedFlags, 0) && JumpPressed())
            if (Climb_TryStart(ped, false, 0.0f)) g.st = ST_CLIMB, Holster(ped);
        return;
    }
    if (g.st == ST_CLIMB) { g.st = ST_OUT; return; }          // climb ended without telling us

    if (!Water_Level(p.x, p.y, p.z, &W, true) || p.z > W + 1.5f) { Leave(ped, "fora da agua", true); return; }
    bool f;
    float gz = SeaBed(p.x, p.y, W, p.z, &f);
    float depth = f ? W - gz : 99.0f;
    BitSet(ped, kPhysFlags, 4, true);                          // bIsInWater: AI stops chasing on foot
    BitSet(ped, kPedFlags2, 0, false);                         // bIsDrowning
    BitSet(ped, 0x14D, 3, false);                              // bIsInTheAir
    if (ps >= PS_JUMP && ps <= PS_DIVE_AWAY) Fld<int>(ped, O::PedState) = PS_IDLE;   // jump/fall/getup/stagger/evade
    if (EntersFromWater(ped, ps)) return;

    switch (g.st) {
    case ST_SURFACE: Surface(ped, W, depth, f ? gz : -1000.0f, dt); break;
    case ST_DIVE: Dive(ped, W, dt); break;
    case ST_UNDER: Under(ped, W, depth, dt); break;
    default: break;
    }
    if (g.st == ST_OUT || g.st == ST_CLIMB) return;
    if (g.anim >= 0 && !Anim_Find(ped, g.anim)) {              // something blended our animation out
        int a = g.anim;
        g.anim = -1;
        if (a == VA_DIVE) Anim_Play(ped, a, 8.0f, 1.0f, false), g.anim = a;
        else PlayLoop(ped, a, 1.0f, 8.0f);
    }
    Anim_FadeGame(ped);
    Fld<CVector>(ped, O::MoveSpeed) = CVector{g.v.x / 50.0f, g.v.y / 50.0f, g.v.z / 50.0f};
    Breath(ped, dt);
    if (g.padLogFrames > 0 && --g.padLogFrames % 10 == 0) {
        CVector cf = CamFwd();
        Log("swim: pad lr %d ud %d sprint %d | cam fwd %.2f %.2f %.2f | %s z %.2f W %.2f prof %.1f v %.2f %.2f %.2f folego %.1f",
            CallT<int16_t>(kWalkLeftRight, Pad()), CallT<int16_t>(kWalkUpDown, Pad()), Sprint() ? 1 : 0, cf.x, cf.y,
            cf.z, kStName[g.st], p.z, W, depth, g.v.x, g.v.y, g.v.z, g.breath);
        float cw = 0;
        CVector cp = CamPos();
        Water_Level(cp.x, cp.y, cp.z, &cw, true);
        Log("swim: camera %.1f %.1f %.2f agua %.2f", cp.x, cp.y, cp.z, cw);
    }
}

// ------------------------------------------------------------------ hooks
static void THISCALL hk_PedControl(void* ped) {
    CallT(g_prevPedControl, ped);
    if (g_ok && ped == PlayerPed()) Update(ped);
}

static void THISCALL hk_Buoyancy(void* ped) {
    if (g_ok && Anim_Ready() && ped == PlayerPed() && !Fld<uint8_t>(ped, O::InVehicle) && Ped_Health(ped) > 0.0f) {
        int ps = Fld<int>(ped, O::PedState);
        if (ps != PS_DIE && ps != PS_DEAD && ps != PS_ARRESTED) return;   // the living player never drowns the VC way
    }
    CallT(g_prevBuoyancy, ped);
}

static void THISCALL hk_Weapon(void* ped, void* pad) {
    if (g_ok && ped == PlayerPed() && Swim_Active()) return;
    CallT(g_prevWeapon, ped, pad);
}

static bool THISCALL hk_InAir(void* ped) {
    if (g_ok && ped == PlayerPed() && Swim_Active()) return false;
    return CallT<bool>(g_prevInAir, ped);
}

static bool THISCALL hk_CamWater(void* cam, CVector* target) {
    if (g_ok && Swim_Active()) return false;
    return CallT<bool>(g_prevCamWater, cam, target);
}

bool Swim_Active() { return g_ok && g.ped && g.ped == PlayerPed() && (g.st != ST_OUT || Climb_Active()); }

void Swim_Init() {
    bool ok = CheckFn(kGetWaterLevel, "53 D9 EE D9 EE") && CheckFn(kFindGroundZ, "53 56 55 83 EC 78") &&
              CheckFn(kInflictDamage, "D9 05 70 41 69 00") && CheckFn(kAddParticleObject, "53 56 57 55 8B 2D") &&
              CheckFn(kAddParticle, "53 56 57 55 81 EC 98 00 00 00") && CheckFn(kPlayOneShot, "83 EC 08 8B 54 24 10") &&
              CheckFn(kWalkUpDown, "66 83 B9 F0 00 00 00 00") && CheckFn(kJumpJustDown, "66 83 B9 F0 00 00 00 00") &&
              CheckFn(kGetSprint, "89 CA 66 83 BA F0 00") && CheckFn(0x521F10, "53 89 CB 8B 83 44 02 00 00") &&
              CheckFn(kRwRenderStateSet, "A1 C0 70 78 00");
    if (!ok) { Log("swim: codigo do jogo diferente do esperado - natacao desligada"); return; }
    char ini[MAX_PATH];
    snprintf(ini, sizeof ini, "%s\\ViceAndreas.ini", g_modDir);
    int mask = GetPrivateProfileIntA("Debug", "NatacaoGanchos", 31, ini);   // bisecting only
    if (mask != 31) Log("swim: ganchos parciais %d", mask);
    ok = !(mask & 1) || RedirectCall(kSitePedControl, (void*)hk_PedControl, &g_prevPedControl, "PlayerPed->PedControl");
    ok = ok && (!(mask & 2) || RedirectCall(kSiteBuoyancy, (void*)hk_Buoyancy, &g_prevBuoyancy, "ProcessBuoyancy"));
    ok = ok && (!(mask & 4) || RedirectCall(kSiteWeapon, (void*)hk_Weapon, &g_prevWeapon, "ProcessPlayerWeapon"));
    ok = ok && (!(mask & 8) || RedirectCall(kSiteInAir, (void*)hk_InAir, &g_prevInAir, "CheckIfInTheAir"));
    ok = ok && (!(mask & 16) || RedirectCall(kSiteCamWater, (void*)hk_CamWater, &g_prevCamWater, "IsTargetInWater"));
    if (!ok) { Log("swim: ganchos falharam - natacao desligada"); return; }
    Climb_Init();
    g_ok = true;
    g.anim = -1;
    g.breath = g_cfg.breathSeconds;
    Log("swim: pronto (folego %.0f s, escalada %d)", g_cfg.breathSeconds, g_cfg.climbEnabled);
}

void Swim_Frame() {}

// ------------------------------------------------------------------ drawing
// Under-water tint: drawn before the HUD (called ahead of Render2dStuff).
void Swim_DrawUnderHud() {
    if (!g_ok || !g_cfg.underwaterTint || !Swim_Active() || g.st == ST_CLIMB) return;
    CVector c = CamPos();
    float W;
    if (!Water_Level(c.x, c.y, c.z, &W, true) || c.z > W - 0.05f) return;
    float d = W - c.z;
    int a = 95 + (int)Clamp(d * 9.0f, 0, 90);
    CallC(kRwRenderStateSet, 6, 0);    // z test off
    CallC(kRwRenderStateSet, 8, 0);    // z write off
    CallC(kRwRenderStateSet, 12, 1);   // vertex alpha
    CallC(kRwRenderStateSet, 10, 5);   // src alpha
    CallC(kRwRenderStateSet, 11, 6);   // inv src alpha
    DrawBox(0, 0, ScreenW(), ScreenH(), CRGBA{12, 62, 72, (uint8_t)a});
}

void Swim_Draw() {
    bool under = g.st == ST_UNDER || g.st == ST_DIVE;
    if (!g_ok || (!under && g.breath >= g_cfg.breathSeconds - 0.01f)) return;
    if (PlayerVehicle() || g.st == ST_CLIMB) return;
    float W = ScreenW(), H = ScreenH();
    float x0 = W * 0.80f, x1 = W * 0.96f, y = H * 0.30f, h = H * 0.018f;
    float frac = Clamp(g.breath / g_cfg.breathSeconds, 0, 1);
    VaText(x1, y - H * 0.04f, "FÔLEGO", CRGBA{170, 220, 255, 255}, 0.45f, 2);
    DrawBox(x0, y, x1, y + h, CRGBA{0, 0, 0, 180});
    CRGBA col = frac > 0.25f ? CRGBA{150, 205, 255, 230} : CRGBA{255, 110, 90, 230};
    DrawBox(x0 + 2, y + 2, x0 + 2 + (x1 - x0 - 4) * frac, y + h - 2, col);
}

// ------------------------------------------------------------------ harness
void Swim_HarnessTest(const char* args) {
    char sub[16] = {0};
    sscanf(args, "%15s", sub);
    const char* rest = args + strlen(sub);
    void* ped = PlayerPed();
    CVector p = EntPos(ped);
    if (!strcmp(sub, "state") || !*sub) {
        float W = 0;
        bool w = Water_Level(p.x, p.y, p.z, &W, true);
        bool f;
        float gz = Ground_Below(p.x, p.y, p.z + 0.5f, &f);
        Log("swim: estado %s pos %.2f %.2f %.2f agua %d(%.2f) chao %d(%.2f) folego %.1f anim %s pedstate %d vida %.0f "
            "flags 11A=%02X 14C=%02X 14D=%02X 156=%02X 51=%02X climb %d",
            kStName[g.st], p.x, p.y, p.z, w, W, f, gz, g.breath, g.anim >= 0 ? Anim_Name(g.anim) : "-",
            Fld<int>(ped, O::PedState), Ped_Health(ped), Fld<uint8_t>(ped, 0x11A), Fld<uint8_t>(ped, 0x14C),
            Fld<uint8_t>(ped, 0x14D), Fld<uint8_t>(ped, 0x156), Fld<uint8_t>(ped, 0x51), Climb_Active() ? 1 : 0);
    } else if (!strcmp(sub, "pad")) {
        g.padLogFrames = 50 * 4;
        if (g.st == ST_OUT) {
            CVector cf = CamFwd();
            Log("swim: pad lr %d ud %d sprint %d cam fwd %.2f %.2f %.2f campos %.1f %.1f %.1f heading %.2f",
                CallT<int16_t>(kWalkLeftRight, Pad()), CallT<int16_t>(kWalkUpDown, Pad()), Sprint() ? 1 : 0, cf.x, cf.y,
                cf.z, CamPos().x, CamPos().y, CamPos().z, Fld<float>(ped, O::Heading));
        }
    } else if (!strcmp(sub, "keys")) {
        g.keyLogFrames = 50 * 40;
        Log("swim: registrando a tecla de correr por 40 s");
    } else if (!strcmp(sub, "tp")) {
        float x = p.x, y = p.y;
        sscanf(rest, "%f %f", &x, &y);
        float W;
        if (!Water_Level(x, y, 0.0f, &W, true)) { Log("swim: sem agua em %.1f %.1f", x, y); return; }
        uintptr_t fn = Mem<uintptr_t>(Mem<uintptr_t>((uintptr_t)ped) + 11 * 4);   // CEntity::Teleport
        CallT(fn, ped, x, y, W + 0.2f);
        Log("swim: tp para a agua %.1f %.1f (nivel %.2f)", x, y, W);
    } else if (!strcmp(sub, "scan")) {
        float r = 60;
        sscanf(rest, "%f", &r);
        for (int i = 0; i < 16; i++) {
            float a = i * 6.2831853f / 16;
            for (float d = 10; d <= r; d += 10) {
                float x = p.x + cosf(a) * d, y = p.y + sinf(a) * d, W;
                if (!Water_Level(x, y, 0.0f, &W, true)) continue;
                bool f;
                float gz = Ground_Below(x, y, W + 30.0f, &f);
                if (!f || W - gz > 2.5f) { Log("swim: agua funda em %.1f %.1f (nivel %.2f, chao %s %.1f)", x, y, W, f ? "" : "nenhum", gz); break; }
            }
        }
    } else if (!strcmp(sub, "breath")) {
        float s = 0;
        sscanf(rest, "%f", &s);
        g.breath = s;
        Log("swim: folego = %.1f", s);
    } else if (!strcmp(sub, "dive")) {
        if (g.st == ST_SURFACE) { g.st = ST_DIVE; g.t = 0; Anim_Play(ped, VA_DIVE, 6.0f, 1.0f, false); g.anim = VA_DIVE; }
        Log("swim: dive -> %s", kStName[g.st]);
    } else if (!strcmp(sub, "sink")) {
        void* veh = PlayerVehicle();
        if (!veh) { Log("swim: sink precisa de um carro"); return; }
        float x = p.x, y = p.y;
        sscanf(rest, "%f %f", &x, &y);
        float W;
        if (!Water_Level(x, y, 0.0f, &W, true)) { Log("swim: sem agua em %.1f %.1f", x, y); return; }
        uintptr_t fn = Mem<uintptr_t>(Mem<uintptr_t>((uintptr_t)veh) + 11 * 4);
        CallT(fn, veh, x, y, W + 1.5f);
        Log("swim: carro solto na agua em %.1f %.1f", x, y);
    } else {
        Log("swim: comandos: state | pad | tp x y | scan [raio] | breath s | dive | sink x y");
    }
}
