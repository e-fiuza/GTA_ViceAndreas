// Per-car looks that are not parts: neon underglow, ride height, coloured tyre smoke.
//
// Neon      the game's own "car light on the ground" (CShadows::StoreCarLightShadow,
//           the call headlights use) with the round explosion-glow texture.
// Height    each wheel's suspension is a line from the body down to the ground; the
//           game turns the hit point on that line into a spring ratio s using two
//           per-car lengths (spring = +0x510, line = +0x520). At rest s settles at
//           the value where the spring holds the car up (it depends on the handling,
//           not on these lengths). Shortening the spring and re-solving the line
//           length lowers the body by d while the wheel still touches the road.
//           Only this car changes (the collision line itself is shared per model).
// Smoke     extra smoke particles of the chosen colour at the driven wheels while the
//           car burns out or drifts.
#include "va.h"
#include <math.h>
#include <string.h>

namespace {
constexpr uintptr_t kStoreCarLight = 0x56DCD0;     // CShadows::StoreCarLightShadow
constexpr uintptr_t kTexShadExp = 0x978DB4;        // RwTexture* "shad_exp" (round glow)
constexpr uintptr_t kAddParticle = 0x563CC0;       // CParticle::AddParticle (with colour)
constexpr int kVehClass = 0x29C, kWheelsOnGround = 0x5C4, kGasPedal = 0x1F0;
constexpr int kSmokeParticle = 31;
}

static const char* const kNeonNames[LOOK_COLOURS] = {"Desligado", "Azul", "Vermelho", "Verde", "Rosa",
                                                     "Roxo", "Amarelo", "Branco", "Ciano"};
static const CRGBA kNeonRGB[LOOK_COLOURS] = {{0, 0, 0, 0},       {30, 90, 255, 255},  {255, 20, 20, 255},
                                             {20, 255, 60, 255}, {255, 40, 170, 255}, {150, 40, 255, 255},
                                             {255, 210, 20, 255}, {230, 230, 255, 255}, {20, 230, 255, 255}};
// the game's suspension answers a line shift d with a drop of about 1.5 d (measured: 0.08 -> 12 cm)
static const char* const kHeightNames[LOOK_HEIGHTS] = {"Original", "Leve (-4 cm)", "Médio (-7 cm)", "Rebaixado (-12 cm)"};
static const float kHeightDrop[LOOK_HEIGHTS] = {0.0f, 0.03f, 0.05f, 0.08f};

const char* Look_ColourName(int i) { return kNeonNames[i]; }
CRGBA Look_Colour(int i) { return kNeonRGB[i]; }
const char* Look_HeightName(int i) { return kHeightNames[i]; }

// ---------------------------------------------------------------- neon
void Look_Neon(void* veh, int colour) {
    if (colour <= 0 || colour >= LOOK_COLOURS || !veh || Fld<int>(veh, kVehClass) != 0) return;
    uint8_t* h = Fld<uint8_t*>(veh, O::Handling);
    CVector dim = h ? Fld<CVector>(h, 0x10) : CVector{1.8f, 4.5f, 1.4f};   // width, length, height
    CVector p = EntPos(veh), f = Fld<CVector>(veh, O::Fwd), r = Fld<CVector>(veh, O::Right);
    float hl = dim.y * 0.5f + 0.6f, hw = dim.x * 0.5f + 0.7f;
    CRGBA c = kNeonRGB[colour];
    // two glows (front and rear halves) so long cars get an even strip of light
    for (int k = -1; k <= 1; k += 2) {
        CVector q = {p.x + f.x * hl * 0.35f * k, p.y + f.y * hl * 0.35f * k, p.z};
        CallC(kStoreCarLight, veh, (int)(reinterpret_cast<uintptr_t>(veh) + 0x40 + k), Mem<void*>(kTexShadExp),
              &q, f.x * hl * 0.75f, f.y * hl * 0.75f, r.x * hw, r.y * hw, (int)(c.r * 0.55f), (int)(c.g * 0.55f),
              (int)(c.b * 0.55f), 7.0f);
    }
}

// ---------------------------------------------------------------- ride height
// The suspension lines live in the model's collision (shared by every car of that
// model). While the physics of a lowered car runs (ProcessControl, and
// ProcessEntityCollision where the lines hit the road) its model's lines are moved
// up by d and put back right after: that car rests d lower and its wheels, placed
// from the same lines, stay on the road. Other cars of the model never see it.
namespace {
constexpr int kVtProcessControl = 8, kVtProcessEntityCollision = 17;
struct Low { void* veh; float d; uint32_t t; };
Low g_low[64];
uintptr_t g_vtable, g_origControl, g_origEntColl;
bool g_hooked, g_hookFailed;
}

static float DropOf(void* veh) {
    uint32_t now = TimeMs();
    for (auto& l : g_low) if (l.veh == veh) return (now - l.t < 600) ? l.d : 0.0f;
    return 0.0f;
}

static void* g_shifting;   // car whose lines are moved right now (the hooks can nest)
struct LineShift {
    uint8_t* lines = nullptr; int n = 0; float d = 0;
    LineShift(void* veh) {
        if (g_shifting) return;
        d = DropOf(veh);
        if (d <= 0) return;
        int id = Fld<int16_t>(veh, O::ModelIndex);
        void* mi = Mem<void*>(0x92D4C8 + id * 4);
        void* col = mi ? Fld<void*>(mi, 0x1C) : nullptr;
        if (!col) return;
        n = Fld<int8_t>(col, 0x2E);                      // CColModel::numLines
        lines = Fld<uint8_t*>(col, 0x38);
        if (!lines || n < 4) { lines = nullptr; return; }
        g_shifting = veh;
        for (int i = 0; i < 4; i++) { Fld<float>(lines, i * 0x20 + 8) += d; Fld<float>(lines, i * 0x20 + 0x18) += d; }
    }
    ~LineShift() {
        if (!lines) return;
        for (int i = 0; i < 4; i++) { Fld<float>(lines, i * 0x20 + 8) -= d; Fld<float>(lines, i * 0x20 + 0x18) -= d; }
        g_shifting = nullptr;
    }
};

static void __fastcall hk_ProcessControl(void* self, void*) {
    LineShift sh(self);
    CallT(g_origControl, self);
}
static int __fastcall hk_ProcessEntityCollision(void* self, void*, void* other, void* points) {
    LineShift sh(self);
    return CallT<int>(g_origEntColl, self, other, points);
}

static bool HookAutomobile(void* veh) {
    if (g_hooked) return Mem<uintptr_t>(reinterpret_cast<uintptr_t>(veh)) == g_vtable;
    if (g_hookFailed) return false;
    uintptr_t vt = Mem<uintptr_t>(reinterpret_cast<uintptr_t>(veh));
    if (vt < 0x690000 || vt > 0x6A0000) { g_hookFailed = true; Log("altura: vtable inesperada %08X - desligado", vt); return false; }
    uintptr_t* e = reinterpret_cast<uintptr_t*>(vt);
    DWORD old;
    if (!VirtualProtect(e, 18 * 4, PAGE_READWRITE, &old)) { g_hookFailed = true; return false; }
    g_origControl = e[kVtProcessControl];
    g_origEntColl = e[kVtProcessEntityCollision];
    e[kVtProcessControl] = reinterpret_cast<uintptr_t>(&hk_ProcessControl);
    e[kVtProcessEntityCollision] = reinterpret_cast<uintptr_t>(&hk_ProcessEntityCollision);
    VirtualProtect(e, 18 * 4, old, &old);
    g_vtable = vt;
    g_hooked = true;
    Log("altura: vtable do CAutomobile %08X (ProcessControl %08X, ProcessEntityCollision %08X)", vt, g_origControl,
        g_origEntColl);
    return true;
}

void Look_Height(void* veh, int level) {
    if (!veh || Fld<int>(veh, kVehClass) != 0 || level <= 0 || level >= LOOK_HEIGHTS) return;
    if (Fld<uint8_t>(veh, 0x1FB) & 0x80) return;     // hydraulics active: the car uses a private colmodel copy
    if (!HookAutomobile(veh)) return;
    Low* slot = nullptr;
    uint32_t now = TimeMs();
    for (auto& l : g_low) if (l.veh == veh) { slot = &l; break; }
    if (!slot) for (auto& l : g_low) if (!l.veh || now - l.t > 2000) { slot = &l; break; }
    if (!slot) return;
    if (slot->veh != veh || slot->d != kHeightDrop[level]) {
        // wake the car up so it settles at the new height right away
        CVector& ms = Fld<CVector>(veh, O::MoveSpeed);
        ms.z -= 0.002f;
    }
    *slot = Low{veh, kHeightDrop[level], now};
}

// ---------------------------------------------------------------- tyre smoke
void Look_Smoke(void* veh, int colour) {
    if (colour <= 0 || colour >= LOOK_COLOURS || !veh || Fld<int>(veh, kVehClass) != 0) return;
    if (Fld<uint8_t>(veh, kWheelsOnGround) < 2) return;
    static uint32_t last;
    if (TimeMs() - last < 40) return;
    CVector ms = Fld<CVector>(veh, O::MoveSpeed), f = Fld<CVector>(veh, O::Fwd), r = Fld<CVector>(veh, O::Right);
    float fwd = ms.x * f.x + ms.y * f.y, side = ms.x * r.x + ms.y * r.y;
    float speed = sqrtf(ms.x * ms.x + ms.y * ms.y);
    float gas = Fld<float>(veh, kGasPedal);
    bool burnout = gas > 0.8f && fabsf(fwd) < 0.12f;                 // flooring it from (almost) standstill
    bool drift = speed > 0.15f && fabsf(side) > 0.10f && fabsf(side) > speed * 0.35f;
    if (!burnout && !drift) return;
    last = TimeMs();
    uint8_t* h = Fld<uint8_t*>(veh, O::Handling);
    CVector dim = h ? Fld<CVector>(h, 0x10) : CVector{1.8f, 4.5f, 1.4f};
    CVector p = EntPos(veh);
    CRGBA c = kNeonRGB[colour];
    uint8_t col[4] = {c.r, c.g, c.b, 255};
    for (int sgn = -1; sgn <= 1; sgn += 2) {
        CVector w = {p.x - f.x * dim.y * 0.32f + r.x * dim.x * 0.45f * sgn,
                     p.y - f.y * dim.y * 0.32f + r.y * dim.x * 0.45f * sgn, p.z - dim.z * 0.35f};
        CVector vel = {ms.x * 0.3f, ms.y * 0.3f, 0.015f};
        CallC(kAddParticle, kSmokeParticle, (const CVector*)&w, (const CVector*)&vel, (void*)nullptr, 0.0f,
              (const void*)col, 0, 0, 0, 0);
    }
}

// ---------------------------------------------------------------- rim colour
// Wheel geometry is shared by every car using it, so the rim colour is set right
// before one car's wheel is drawn and put back right after (our render callback
// wraps the game's one on that car's wheel atomics). Tyre materials (texture
// name with tire/tyre/pneu/rubber) and brake parts keep their colours.
namespace {
constexpr uintptr_t kFrameForAllChildren = 0x645060, kFrameForAllObjects = 0x6453B0;
constexpr uintptr_t kSetRenderCB = 0x581940;
constexpr int kCarNodes = 0x394;
struct Wrap { void* atomic; void* veh; void* orig; };
Wrap g_wraps[256];
int g_nWraps;
struct RimCar { void* veh; uint8_t colour; };
RimCar g_rims[64];
}
static const char* const kRimNames[LOOK_RIMS] = {"Original", "Preto", "Branco", "Grafite", "Dourado",
                                                 "Bronze", "Vermelho", "Azul", "Cromo escuro"};
static const CRGBA kRimRGB[LOOK_RIMS] = {{0, 0, 0, 0},       {28, 28, 30, 255},   {245, 245, 245, 255},
                                         {80, 82, 88, 255},  {225, 180, 60, 255}, {170, 110, 55, 255},
                                         {200, 20, 20, 255}, {30, 70, 200, 255},  {120, 125, 135, 255}};
const char* Look_RimName(int i) { return kRimNames[i]; }
CRGBA Look_RimColour(int i) { return kRimRGB[i]; }

static bool IsTyre(void* mat) {
    // untextured near-black is rubber on some custom wheels (stinger tread 30,30,30 on the outer
    // ring); untextured greys above that are painted rims (idaho 70,70,70), so keep the cut low
    void* tex = Fld<void*>(mat, 0);
    CRGBA c = Fld<CRGBA>(mat, 4);
    if (!tex) return c.r <= 40 && c.g <= 40 && c.b <= 40;
    char n[33];
    memcpy(n, reinterpret_cast<const char*>(tex) + 0x10, 32);
    n[32] = 0;
    for (char* p = n; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
    return strstr(n, "tire") || strstr(n, "tyre") || strstr(n, "pneu") || strstr(n, "rubber") ||
           strstr(n, "brake") || strstr(n, "disc") || strstr(n, "disk") || strstr(n, "calip");
}

static void* CDECL_ RimRenderCB(void* atomic) {
    Wrap* w = nullptr;
    for (int i = 0; i < g_nWraps; i++) if (g_wraps[i].atomic == atomic) { w = &g_wraps[i]; break; }
    if (!w) return CallC<void*>(0x6405A0, atomic);
    int colour = 0;
    for (auto& r : g_rims) if (r.veh == w->veh) { colour = r.colour; break; }
    if (colour <= 0 || colour >= LOOK_RIMS) return CallC<void*>(reinterpret_cast<uintptr_t>(w->orig), atomic);
    void* g = Fld<void*>(atomic, 0x18);
    void** mats = Fld<void**>(g, 0x20);
    int nm = Fld<int>(g, 0x24);
    CRGBA saved[16];
    if (nm > 16) nm = 16;
    for (int i = 0; i < nm; i++) {
        saved[i] = Fld<CRGBA>(mats[i], 4);
        if (!IsTyre(mats[i])) { CRGBA c = kRimRGB[colour]; c.a = saved[i].a; Fld<CRGBA>(mats[i], 4) = c; }
    }
    void* r = CallC<void*>(reinterpret_cast<uintptr_t>(w->orig), atomic);
    for (int i = 0; i < nm; i++) Fld<CRGBA>(mats[i], 4) = saved[i];
    return r;
}

struct WrapCtx { void* veh; };
static void* CDECL_ WrapAtomicCB(void* obj, void* data) {
    if (*static_cast<uint8_t*>(obj) != 1) return obj;
    void* veh = static_cast<WrapCtx*>(data)->veh;
    void* cb = Fld<void*>(obj, 0x48);
    if (cb == (void*)RimRenderCB) return obj;
    int slot = -1;
    for (int i = 0; i < g_nWraps; i++) if (g_wraps[i].atomic == obj) { slot = i; break; }
    if (slot < 0) { if (g_nWraps >= 256) return obj; slot = g_nWraps++; }
    g_wraps[slot] = Wrap{obj, veh, cb ? cb : (void*)0x6405A0};
    CallC(kSetRenderCB, obj, (void*)RimRenderCB);
    return obj;
}
static void* CDECL_ WrapTreeCB(void* frame, void* data) {
    CallC(kFrameForAllObjects, frame, (void*)WrapAtomicCB, data);
    CallC(kFrameForAllChildren, frame, (void*)WrapTreeCB, data);
    return frame;
}

void Look_Rim(void* veh, int colour) {
    if (!veh || Fld<int>(veh, kVehClass) != 0) return;
    int slot = -1, freeSlot = -1;
    for (int i = 0; i < 64; i++) {
        if (g_rims[i].veh == veh) slot = i;
        else if (!g_rims[i].veh && freeSlot < 0) freeSlot = i;
    }
    if (colour <= 0) { if (slot >= 0) g_rims[slot].colour = 0; return; }
    if (slot < 0) { if (freeSlot < 0) return; slot = freeSlot; g_rims[slot].veh = veh; }
    g_rims[slot].colour = (uint8_t)colour;
    WrapCtx ctx{veh};
    for (int node = 1; node <= 6; node++) {
        void* fr = Fld<void*>(veh, kCarNodes + node * 4);
        if (fr) WrapTreeCB(fr, &ctx);
    }
}

static void ForgetLow(void* veh) {
    for (auto& l : g_low) if (l.veh == veh) l = Low{};
}

void Look_Forget(void* veh) {     // vehicle deleted: its atomics are gone
    for (auto& r : g_rims) if (r.veh == veh) r = RimCar{};
    for (int i = 0; i < g_nWraps;)
        if (g_wraps[i].veh == veh) g_wraps[i] = g_wraps[--g_nWraps]; else i++;
    ForgetLow(veh);
}

void Look_ForgetAll() {
    for (auto& r : g_rims) r = RimCar{};
    g_nWraps = 0;
    for (auto& l : g_low) l = Low{};
}

void Look_Release(void* veh) {    // the car lives on but we stop looking after it
    for (auto& r : g_rims) if (r.veh == veh) r = RimCar{};
    for (int i = 0; i < g_nWraps;)
        if (g_wraps[i].veh == veh) {
            if (Fld<void*>(g_wraps[i].atomic, 0x48) == (void*)RimRenderCB) CallC(kSetRenderCB, g_wraps[i].atomic, g_wraps[i].orig);
            g_wraps[i] = g_wraps[--g_nWraps];
        } else i++;
    ForgetLow(veh);
}
