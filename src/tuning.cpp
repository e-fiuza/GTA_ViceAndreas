// Tuning (San Andreas mod garages) + nitro.
//
// Oficinas: unused garage buildings get a marker and a radar icon. Driving
// into the marker opens a menu (fixed camera on the car) where the player buys
// engine / brakes / tyres / suspension / armour levels, nitro (2x/5x/10x),
// paint and wheels. Upgrades live on the vehicle: each tuned car gets its own
// copy of tHandlingData, so other cars of the same model stay stock.
//
// Persistence: when a tuned car disappears (stored in a safehouse garage, or
// despawned) we keep its record; a car of the same model and colours that
// appears on the same spot (the garage restoring it) gets the upgrades back.
// Records are written next to the save (GTAVCsfN.va); the .b stays vanilla
// (our radar icons are removed while the game saves).
//
// Nitro (SA): fire button in a car with nitro and not looking sideways
// starts a shot; while it lasts the car gets extra push when accelerating,
// with flames at the exhausts and a bar on the HUD.
#include "va.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- addresses
static constexpr uintptr_t kPad0 = 0x7DBCB0;
static constexpr uintptr_t kCarGunJustDown = 0x4AA9F0, kGetLookLeft = 0x4AAC90, kGetLookRight = 0x4AAC60;
static constexpr uintptr_t kInitGearRatios = 0x5B3120;          // cTransmission::InitGearRatios
static constexpr uintptr_t kAddParticle = 0x563CC0;             // with colour
static constexpr uintptr_t kPlaceMarkerSet = 0x570270;          // C3dMarkers::PlaceMarkerSet
static constexpr uintptr_t kSetShortBlip = 0x4C3C00, kSetBlipSprite = 0x4C3780, kClearBlip = 0x4C3990;
static constexpr uintptr_t kCamera = 0x7E4688, kCamFixed = 0x46BA72, kCamTakeNoEnt = 0x46A494, kCamRestore = 0x46BC7D;
static constexpr uintptr_t kModelInfos = 0x92D4C8;               // CModelInfo::ms_modelInfoPtrs
static constexpr uintptr_t kColours = 0x939228;                  // CVehicleModelInfo::ms_colourTextureTable (RGBA)
static constexpr uintptr_t kGetVehicleRef = 0x4BFFE0;
static constexpr uintptr_t kFrameForAllChildren = 0x645060;
static constexpr uintptr_t kFrameForAllObjects = 0x6453B0, kAtomicSetFrame = 0x6423C0, kClumpAddAtomic = 0x6415B0,
    kClumpRemoveAtomic = 0x6415E0, kAtomicDestroy = 0x640F50, kFrameDestroy = 0x644AD0,
    kSetRenderCB = 0x581940, kWheelRenderCB = 0x5826B0;
static constexpr uintptr_t kSaveCall = 0x49728C;                 // call C_PcSave::SaveSlot (save menu)
static constexpr uintptr_t kLoadCall = 0x4A470F;                 // call GenericLoad
static constexpr uintptr_t kSaveDir = 0x97509C;                  // "...\GTAVCsf" (slot number appended)

static constexpr int kVehClass = 0x29C;                          // 0 automobile, 5 bike
static constexpr int kGasPedal = 0x1F0;
static constexpr int kCarNodes = 0x394;                          // CAutomobile::m_aCarNodes
static constexpr int kWheelsOnGround = 0x5C4;
static constexpr int kRwObject = 0x4C;

// ---------------------------------------------------------------- shops
struct Shop {
    const char* name;
    float x, y, z;        // marker (car stops here)
    float heading;        // car heading inside the shop (radians, game convention)
    int blip;
};
static Shop g_shops[] = {
    // lock-up garages in Washington Beach (wshgarage02, no script uses them); doors face east
    // (car stops 4.5 m out from the doors, clear of the awning posts, so the menu cameras see it)
    {"Oficina de Washington Beach", -94.0f, -1333.2f, 10.5f, -1.5708f, -1},
    // mansion garage on Starfish Island (Man4garagedoors, unused); doors face south
    {"Oficina de Starfish Island", -490.5f, -433.5f, 10.7f, 3.1416f, -1},
};
static constexpr int kNumShops = sizeof(g_shops) / sizeof(g_shops[0]);

// ---------------------------------------------------------------- upgrades
enum { U_ENGINE, U_BRAKES, U_TYRES, U_SUSP, U_ARMOUR, U_COUNT };
static const char* kUpName[U_COUNT] = {"Motor", "Freios", "Pneus", "Suspensão", "Blindagem"};
static const int kUpPrice[U_COUNT][3] = {
    {1000, 2500, 5000}, {400, 900, 1600}, {300, 700, 1200}, {300, 650, 1100}, {1000, 2200, 4000}};
static const int kNitroShots[3] = {2, 5, 10};
static const int kNitroPrice[3] = {200, 500, 1000};
static const int kPaintPrice = 150, kWheelPrice = 500;

// model >= kOurWheel: one of our wheels (kOurWheel + index into pecas.vadff's wheels);
// 1000..1016 were the San Andreas wheels of 0.5 (saves holding them get the stock wheels back)
constexpr int kOurWheel = 1100;
struct WheelOpt { int16_t model; const char* name; };
static const WheelOpt kWheels[] = {
    {-1, "Original"}, {250, "Esportiva"}, {254, "Liga leve"}, {253, "Clássica"}, {237, "Aro cromado"},
    {251, "Sedã"}, {256, "Compacta"}, {238, "Off-road"}, {239, "Caminhão"}, {255, "Picape"},
    {252, "Van"}, {1100, "VA Cinco raios"}, {1101, "VA Raio duplo"}, {1102, "VA Multirraios"}, {1103, "VA Colmeia"},
    {1104, "VA Prato fundo"}, {1105, "VA Turbina"}, {1106, "VA Aço com calota"}, {1107, "VA Estrela"},
    {1108, "VA Seis raios"}, {1109, "VA Off-road"}, {1110, "VA Clássica cromada"}, {1111, "VA Aero"}};
static constexpr int kNumWheels = sizeof(kWheels) / sizeof(kWheels[0]);
static_assert(kNumWheels == 11 + KIT_WHEELS, "one menu entry per wheel of the library");
static int16_t ValidWheel(int w) {   // saved/typed wheel id -> one we know, else -1 (stock)
    for (int i = 0; i < kNumWheels; i++) if (kWheels[i].model == w) return (int16_t)w;
    return -1;
}

struct Tune {
    uint8_t lvl[U_COUNT];
    uint8_t nitro;          // shots left
    int16_t wheel;          // wheel model, -1 = stock
    int8_t kit[KIT_CATS];   // body kit part per category, -1 = stock
    uint8_t neon, height, smoke;   // looks.cpp: colour (0 off), ride height level, tyre smoke colour (0 normal)
    uint8_t rim;                   // rim colour (0 = original)
};

struct Car {
    bool used;
    void* veh;              // null = vehicle gone (garage / despawned), waiting to be matched
    int handle;
    int16_t model;
    uint8_t c1, c2;
    CVector pos;
    Tune t;
    uint8_t* hcopy;         // our tHandlingData copy
    uint8_t* horig;
    void* wheelAtomics[6];  // wheels we attached (hidden originals are shown again for "stock")
    uint32_t stamp;
};
static Car g_cars[64];

static bool g_ok, g_wheelsOk;
static uintptr_t g_prevSave, g_prevLoad;

// nitro state (player only)
static void* g_nitroVeh;
static float g_nitroLeft;          // seconds of the current shot
static uint32_t g_lastFlame;

// ---------------------------------------------------------------- helpers
static int Money() { return Mem<int>(A::Players + 0xA0); }
static void AddMoney(int d) { Mem<int>(A::Players + 0xA0) += d; }
static int Price(int base) { return (int)(base * g_cfg.priceMult + 0.5f); }
static int VehClass(void* v) { return Fld<int>(v, kVehClass); }
static bool Tunable(void* v) { int c = VehClass(v); return c == 0 || c == 5; }
static void* ModelInfo(int id) { return (id >= 0 && id < 6500) ? Mem<void*>(kModelInfos + id * 4) : nullptr; }
static int WantedLevel() {
    void* w = Fld<void*>(PlayerPed(), 0x5F4);
    return w ? Fld<int>(w, 0x20) : 0;
}
static float Speed(void* v) {
    CVector s = Fld<CVector>(v, O::MoveSpeed);
    return sqrtf(s.x * s.x + s.y * s.y + s.z * s.z);
}
static bool AnyUpgrade(const Tune& t) {
    for (int i = 0; i < U_COUNT; i++) if (t.lvl[i]) return true;
    return false;
}
static bool AnyKit(const Tune& t) {
    for (int i = 0; i < KIT_CATS; i++) if (t.kit[i] >= 0) return true;
    return false;
}
static bool HasTuning(const Tune& t) {
    return AnyUpgrade(t) || t.nitro || t.wheel >= 0 || AnyKit(t) || t.neon || t.height || t.smoke || t.rim;
}

static Car* FindCar(void* veh) {
    for (auto& c : g_cars) if (c.used && c.veh == veh) return &c;
    return nullptr;
}
static Car* NewCar(void* veh) {
    Car* best = nullptr;
    for (auto& c : g_cars) if (!c.used) { best = &c; break; }
    if (!best) {   // full: drop the oldest record of a vehicle that is gone
        for (auto& c : g_cars) if (!c.veh && (!best || c.stamp < best->stamp)) best = &c;
        if (!best) return nullptr;
    }
    memset(best, 0, sizeof *best);
    best->used = true;
    best->veh = veh;
    best->t.wheel = -1;
    for (auto& k : best->t.kit) k = -1;
    best->stamp = TimeMs();
    if (veh) {
        best->handle = CallC<int>(kGetVehicleRef, veh);
        best->model = Fld<int16_t>(veh, O::ModelIndex);
    }
    return best;
}

// ---------------------------------------------------------------- handling
static void ApplyHandling(Car& c) {
    void* v = c.veh;
    if (!v) return;
    if (!c.hcopy) {
        if (!AnyUpgrade(c.t)) return;
        c.horig = Fld<uint8_t*>(v, O::Handling);
        c.hcopy = static_cast<uint8_t*>(malloc(0xDC));
        if (!c.horig || !c.hcopy) return;
    }
    uint8_t* h = c.hcopy;
    memcpy(h, c.horig, 0xDC);
    static const float eng[4] = {1.0f, 1.18f, 1.36f, 1.58f};
    static const float top[4] = {1.0f, 1.05f, 1.10f, 1.16f};
    static const float brk[4] = {1.0f, 1.25f, 1.5f, 1.8f};
    static const float grip[4] = {1.0f, 1.07f, 1.14f, 1.22f};
    static const float susp[4] = {1.0f, 1.12f, 1.24f, 1.36f};
    static const float arm[4] = {1.0f, 0.75f, 0.5f, 0.3f};
    const uint8_t* L = c.t.lvl;
    Fld<float>(h, 0x80) *= eng[L[U_ENGINE]];                 // engine acceleration
    Fld<float>(h, 0x84) *= top[L[U_ENGINE]];                 // max velocity
    Fld<float>(h, 0x94) *= brk[L[U_BRAKES]];                 // brake deceleration
    if (L[U_BRAKES] >= 3) Fld<uint8_t>(h, 0x9C) = 1;         // ABS
    Fld<float>(h, 0x30) *= grip[L[U_TYRES]];                 // traction multiplier
    float& loss = Fld<float>(h, 0xA4);                       // traction loss (closer to 1 = less sliding)
    loss = loss + (1.0f - loss) * 0.25f * L[U_TYRES];
    Fld<float>(h, 0xB0) *= susp[L[U_SUSP]];                  // spring force
    Fld<float>(h, 0xB4) *= susp[L[U_SUSP]];                  // damping
    Fld<float>(h, 0xC4) *= 1.0f - 0.15f * L[U_SUSP];         // less nose dive
    Fld<float>(h, 0xC8) *= arm[L[U_ARMOUR]];                 // collision damage
    CallT(kInitGearRatios, h + 0x34);
    Fld<uint8_t*>(v, O::Handling) = h;
}

static void ReleaseHandling(Car& c, bool restorePointer) {
    if (restorePointer && c.veh && c.hcopy && Fld<uint8_t*>(c.veh, O::Handling) == c.hcopy)
        Fld<uint8_t*>(c.veh, O::Handling) = c.horig;
    free(c.hcopy);
    c.hcopy = nullptr;
    c.horig = nullptr;
}

// ---------------------------------------------------------------- wheels
// Each wheel node (wheel_xx_dummy) carries the game's wheel atomic and, on cars
// from the 80s Atmosphere pack (wheel id 249 = invisible), the car's own wheel
// meshes on child frames. A new wheel = hide everything under the node and
// attach a wheel atomic of our own; "stock" = remove ours, show the rest again.
struct AtomicList { void* a[16]; int n; };
static void* CDECL_ CollectAtomic(void* obj, void* data) {
    auto* l = static_cast<AtomicList*>(data);
    if (*static_cast<uint8_t*>(obj) == 1 && l->n < 16) l->a[l->n++] = obj;   // rpATOMIC
    return obj;
}
static void* CDECL_ CollectTree(void* frame, void* data) {
    CallC(kFrameForAllObjects, frame, (void*)CollectAtomic, data);
    CallC(kFrameForAllChildren, frame, (void*)CollectTree, data);
    return frame;
}

static bool SetWheels(Car& c, int model) {
    void* v = c.veh;
    if (!g_wheelsOk || !v || VehClass(v) != 0) return false;
    void* clump = Fld<void*>(v, kRwObject);
    if (!clump) return false;
    bool ourWheel = model >= kOurWheel;
    void* mi = model >= 0 && !ourWheel ? ModelInfo(model) : nullptr;
    void* lib = ourWheel ? Kit_Wheel(model - kOurWheel) : nullptr;
    if (model >= 0 && !mi && !lib) return false;
    int changed = 0;
    for (int node = 1; node <= 6; node++) {                  // CAR_WHEEL_RF .. CAR_WHEEL_LB
        void*& ours = c.wheelAtomics[node - 1];
        if (ours) {                                          // drop the wheel we attached before
            CallC(kClumpRemoveAtomic, clump, ours);
            CallC(kAtomicDestroy, ours);
            ours = nullptr;
        }
        void* frame = Fld<void*>(v, kCarNodes + node * 4);
        if (!frame) continue;
        AtomicList l{};
        CollectTree(frame, &l);
        if (l.n == 0) continue;                              // no wheel on this node
        for (int i = 0; i < l.n; i++) {                      // show/hide the car's own wheel (rpATOMICRENDER)
            uint8_t& fl = Fld<uint8_t>(l.a[i], 2);
            fl = model >= 0 ? (fl & ~4) : (fl | 4);
        }
        if (model >= 0) {
            void* atomic;
            if (ourWheel) atomic = CallC<void*>(0x640FD0, lib);                       // RpAtomicClone
            else {
                uintptr_t create = Mem<uintptr_t>(Mem<uintptr_t>((uintptr_t)mi) + 0xC);   // CreateInstance()
                atomic = CallT<void*>(create, mi);
            }
            if (!atomic) continue;
            void* own = Fld<void*>(atomic, 4);
            if (own) CallC(kFrameDestroy, own);
            CallC(kAtomicSetFrame, atomic, frame);
            CallC(kClumpAddAtomic, clump, atomic);
            // the game's wheel callback picks an LOD through the atomic's model info, which
            // our library atomics don't have
            CallC(kSetRenderCB, atomic, ourWheel ? (void*)0x6405A0 : (void*)kWheelRenderCB);
            ours = atomic;
        }
        changed++;
    }
    return changed > 0;
}

static void ApplyAll(Car& c) {
    ApplyHandling(c);
    bool ours = false;
    for (void* w : c.wheelAtomics) ours |= w != nullptr;
    if (c.t.wheel >= 0 || ours) SetWheels(c, c.t.wheel);
    for (int k = 0; k < KIT_CATS; k++) if (c.t.kit[k] >= 0 && c.veh) Kit_Set(c.veh, k, c.t.kit[k]);
}

// ---------------------------------------------------------------- tracking
struct Menu;
static bool MenuOwns(const Car* c);
static void TrackCars() {
    static uint32_t lastMatch;
    for (auto& c : g_cars) {
        if (!c.used || !c.veh) continue;
        if (CallC<void*>(A::GetVehicle, c.handle) != c.veh) {
            ReleaseHandling(c, false);                       // the vehicle no longer exists
            Kit_Forget(c.veh);
            Look_Forget(c.veh);
            c.veh = nullptr;
            memset(c.wheelAtomics, 0, sizeof c.wheelAtomics);
            c.stamp = TimeMs();
            Log("tuning: carro %d sumiu (guardado/removido) em %.1f %.1f %.1f", c.model, c.pos.x, c.pos.y, c.pos.z);
            continue;
        }
        c.pos = EntPos(c.veh);
        if (MenuOwns(&c)) continue;                          // colours on the car are only a preview now
        c.c1 = Fld<uint8_t>(c.veh, O::Color1);
        c.c2 = Fld<uint8_t>(c.veh, O::Color2);
    }
    if (TimeMs() - lastMatch < 400) return;
    lastMatch = TimeMs();
    for (auto& c : g_cars) {
        if (!c.used || c.veh) continue;
        ForEachVehicle([&](void* v) {
            if (c.veh || Fld<int16_t>(v, O::ModelIndex) != c.model) return;
            if (Fld<uint8_t>(v, O::Color1) != c.c1 || Fld<uint8_t>(v, O::Color2) != c.c2) return;
            CVector p = EntPos(v);
            if (fabsf(p.x - c.pos.x) > 3.0f || fabsf(p.y - c.pos.y) > 3.0f || fabsf(p.z - c.pos.z) > 3.0f) return;
            if (FindCar(v)) return;
            c.veh = v;
            c.handle = CallC<int>(kGetVehicleRef, v);
            ApplyAll(c);
            Log("tuning: carro %d voltou (%p) - upgrades reaplicados", c.model, v);
        });
    }
}

// ---------------------------------------------------------------- nitro
static void ExhaustPoints(void* v, CVector out[2], int& n) {
    void* mi = ModelInfo(Fld<int16_t>(v, O::ModelIndex));
    CVector d = mi ? Fld<CVector>(mi, 0x50 + 4 * 12) : CVector{0, 0, 0};
    uint8_t* h = Fld<uint8_t*>(v, O::Handling);
    if (d.x == 0 && d.y == 0 && d.z == 0 && h) d = CVector{0.4f, -Fld<CVector>(h, 0x10).y * 0.5f, -0.2f};
    uint32_t flags = h ? Fld<uint32_t>(h, 0xCC) : 0;
    n = 0;
    CVector r = Fld<CVector>(v, O::Right), f = Fld<CVector>(v, O::Fwd), u = Fld<CVector>(v, O::Up), p = EntPos(v);
    for (int side = 0; side < ((flags & 0x100) ? 2 : 1); side++) {
        float x = side ? -d.x : d.x;
        out[n++] = CVector{p.x + r.x * x + f.x * d.y + u.x * d.z, p.y + r.y * x + f.y * d.y + u.y * d.z,
                           p.z + r.z * x + f.z * d.y + u.z * d.z};
    }
}

static void NitroFlames(void* v) {
    CVector pts[2]; int n;
    ExhaustPoints(v, pts, n);
    CVector f = Fld<CVector>(v, O::Fwd), ms = Fld<CVector>(v, O::MoveSpeed);
    for (int i = 0; i < n; i++) {
        CVector vel = {ms.x * 0.6f - f.x * 0.06f, ms.y * 0.6f - f.y * 0.06f, ms.z * 0.6f + 0.005f};
        uint8_t col[4] = {120, 170, 255, 255};
        CallC(kAddParticle, 14 /*FIREBALL*/, (const CVector*)&pts[i], (const CVector*)&vel, (void*)nullptr, 0.18f,
              (const void*)col, 0, 0, 0, 70);
        CVector vel2 = {ms.x * 0.8f - f.x * 0.03f, ms.y * 0.8f - f.y * 0.03f, ms.z * 0.8f};
        CallC(kAddParticle, 16 /*GUNFLASH_NOANIM*/, (const CVector*)&pts[i], (const CVector*)&vel2, (void*)nullptr,
              0.35f, (const void*)col, 0, 0, 0, 0);
    }
}

static bool NitroPressed() {
    void* pad = reinterpret_cast<void*>(kPad0);
    bool fire = CallT<bool>(kCarGunJustDown, pad);
    if (fire && (CallT<bool>(kGetLookLeft, pad) || CallT<bool>(kGetLookRight, pad))) fire = false;  // drive-by
    if (!fire && g_cfg.nitroKey > 0) {
        static bool was;
        bool now = (GetAsyncKeyState(g_cfg.nitroKey) & 0x8000) != 0;
        fire = now && !was;
        was = now;
    }
    return fire;
}

static void StartNitro(void* v, Car& c) {
    c.t.nitro--;
    g_nitroVeh = v;
    g_nitroLeft = g_cfg.nitroSeconds;
    Log("nitro: ativado (restam %d cargas)", c.t.nitro);
}

static void NitroFrame(void* v) {
    Car* c = v ? FindCar(v) : nullptr;
    if (g_nitroVeh && g_nitroVeh != v) g_nitroLeft = 0;     // left the car: shot ends
    if (!c) return;
    if (g_nitroLeft <= 0 && c->t.nitro > 0 && NitroPressed()) StartNitro(v, *c);
    if (g_nitroLeft <= 0 || g_nitroVeh != v) return;
    float ts = TimeStep();
    g_nitroLeft -= ts / 50.0f;
    float gas = Fld<float>(v, kGasPedal);
    uint8_t* h = Fld<uint8_t*>(v, O::Handling);
    if (gas > 0.05f && h) {
        bool ground = VehClass(v) != 0 || Fld<uint8_t>(v, kWheelsOnGround) > 0;
        CVector f = Fld<CVector>(v, O::Fwd);
        CVector& ms = Fld<CVector>(v, O::MoveSpeed);
        float along = ms.x * f.x + ms.y * f.y + ms.z * f.z;
        float vmax = Fld<float>(h, 0x84);
        if (vmax < 0.3f || vmax > 3.0f) vmax = 1.2f;
        float cap = vmax * 1.15f;
        if (ground && along < cap) {
            float acc = Fld<float>(h, 0x80);
            if (acc <= 0 || acc > 0.05f) acc = 0.003f;
            float dv = acc * 0.5f * g_cfg.nitroForce * gas * ts;   // roughly doubles the car's pull, like SA
            ms.x += f.x * dv; ms.y += f.y * dv; ms.z += f.z * dv;
        }
    }
    if (TimeMs() - g_lastFlame > 30) { g_lastFlame = TimeMs(); NitroFlames(v); }
    if (g_nitroLeft <= 0) Log("nitro: carga acabou");
}

// ---------------------------------------------------------------- menu
// Two levels: categories, then the items of one category. Left/Right previews an
// option live on the car (paint, wheels, parts, neon, height); Enter buys it;
// Backspace goes back (unbought previews are undone).
enum { K_UPG, K_NITRO, K_KIT, K_COLOR1, K_COLOR2, K_WHEELS, K_NEON, K_HEIGHT, K_SMOKE, K_RIM };
enum { C_PERF, C_BODY, C_WHEELS, C_PAINT, C_LOOKS, C_EXIT, C_COUNT };
static const char* kCatLabel[C_COUNT] = {"Desempenho", "Carroceria", "Rodas e pneus", "Pintura", "Visual",
                                         "Sair da oficina"};
static const int kNeonPrice = 800, kHeightPrice = 350, kSmokePrice = 300, kRimPrice = 250;
struct Item { uint8_t kind; int8_t arg; };

struct Menu {
    bool open;
    int shop;
    void* veh;
    Car* car;
    int level;                  // 0 categories, 1 items
    int cat, catSel;
    Item items[16];
    int nItems, item;
    int opt[16];
    int kitOpt[KIT_CATS][10];   // option index -> part id (0 = stock / -1)
    int kitN[KIT_CATS];
    Tune show;                  // what the car shows now (owned + preview of the current option)
    int8_t shownKit[KIT_CATS];
    uint8_t showC1, showC2;
    int16_t shownWheel;
    uint32_t msgUntil;
    char msg[128];
    int leftShop;               // shop the player must leave before it opens again (-1 none)
};
static Menu g_menu = {false, 0, nullptr, nullptr, 0, 0, 0, {}, 0, 0, {}, {}, {}, {}, {}, 0, 0, -1, 0, "", -1};

static bool MenuOwns(const Car* c) { return g_menu.open && g_menu.car == c; }
static const Tune& ShownTune(const Car& c) { return MenuOwns(&c) ? g_menu.show : c.t; }

static int NumColours() {
    int n = 0;
    for (int i = 0; i < 256; i++) {
        if (Mem<uint8_t>(kColours + i * 4 + 3) == 0xFF) n = i + 1;
    }
    return n > 0 ? n : 95;
}

static void MenuMsg(const char* s) {
    strncpy(g_menu.msg, s, sizeof g_menu.msg - 1);
    g_menu.msgUntil = GetTickCount() + 2500;
}

static void SetControls(bool disabled) {
    uint16_t& d = Mem<uint16_t>(kPad0 + 0xF0);
    if (disabled) d |= 0x200; else d &= (uint16_t)~0x200;
}

// camera = car + fwd*a*dist + right*b*dist + up*h*dist, looking at the car
constexpr uintptr_t kLineOfSightClear = 0x4DA560;   // CWorld::GetIsLineOfSightClear
static bool g_camLog;
static void LookAtCar(void* v, float a, float b, float h, float dist, float tz = 0.2f, bool menu = false) {
    CVector f = Fld<CVector>(v, O::Fwd), r = Fld<CVector>(v, O::Right), p = EntPos(v);
    CVector up = {0, 0, 0}, tg = {p.x, p.y, p.z + tz};
    auto at = [&](float bb, float dd) {
        return CVector{p.x + (f.x * a + r.x * bb) * dd, p.y + (f.y * a + r.y * bb) * dd, p.z + h * dd};
    };
    // the shops are cramped (walls, pillars, poles): of the asked view, its mirror on the
    // other side and closer versions, keep the one that sees most of the car (front,
    // middle and rear, low and high; buildings, objects and dummies block, cars don't)
    static const float kTry[][2] = {{1, 1}, {-1, 1}, {1, 0.75f}, {-1, 0.75f}, {1, 0.55f}, {-1, 0.55f}, {1, 0.4f}, {-1, 0.4f}};
    CVector cam = at(b, dist);
    int best = -1, bi = 0;
    for (auto& t : kTry) {
        CVector c = at(b * t[0], dist * t[1]);
        int score = 0;
        for (float al = -1.8f; al <= 1.81f; al += 1.8f)
            for (float up = -0.2f; up <= 0.41f; up += 0.6f) {
                CVector q = {p.x + f.x * al, p.y + f.y * al, p.z + up};
                if (CallC<bool>(kLineOfSightClear, (const CVector*)&c, (const CVector*)&q, true, false, false, true, true,
                                true, false)) score++;
            }
        if (score > best) { best = score; cam = c; bi = int(&t - kTry); }
        if (score == 6) break;
    }
    if (g_camLog) Log("camera: vista %d, %d/6 pontos do carro visiveis", bi, best);
    if (menu) {         // the menu covers the left of the screen: aim left of the car so it shows on the right
        float dx = tg.x - cam.x, dy = tg.y - cam.y, l = sqrtf(dx * dx + dy * dy);
        if (l > 0.1f) { float k = 0.17f * dist / l; tg.x -= dy * k; tg.y += dx * k; }
    }
    CallT(kCamFixed, reinterpret_cast<void*>(kCamera), (const CVector*)&cam, (const CVector*)&up);
    CallT(kCamTakeNoEnt, reinterpret_cast<void*>(kCamera), (const CVector*)&tg, (short)2, 1);
}

static void ItemCamera() {
    const Menu& m = g_menu;
    void* v = m.veh;
    if (m.level == 0 || m.nItems == 0) { LookAtCar(v, 0.78f, 0.45f, 0.24f, 7.0f, 0.2f, true); return; }
    const Item& it = m.items[m.item];
    switch (it.kind) {
    case K_KIT:
        switch (it.arg) {
        case 0: case 4: LookAtCar(v, -0.80f, 0.45f, 0.22f, 6.0f, 0.1f, true); break;        // spoiler, diffuser
        case 1: LookAtCar(v, 0.80f, 0.40f, 0.40f, 5.5f, 0.2f, true); break;                       // bonnet
        case 2: LookAtCar(v, -0.35f, 0.40f, 0.85f, 5.5f, 0.2f, true); break;                      // roof
        case 3: LookAtCar(v, 0.85f, 0.42f, 0.08f, 5.5f, -0.1f, true); break;                // front bumper
        case 5: LookAtCar(v, 0.10f, 1.00f, 0.08f, 5.5f, -0.1f, true); break;                // skirts
        default: LookAtCar(v, 0.35f, 0.95f, 0.18f, 5.5f, 0.2f, true); break;                      // windows
        }
        break;
    case K_WHEELS: case K_HEIGHT: case K_RIM: LookAtCar(v, 0.25f, 1.00f, 0.06f, 5.5f, -0.1f, true); break;
    case K_SMOKE: LookAtCar(v, -0.55f, 0.85f, 0.10f, 6.0f, 0.2f, true); break;
    case K_NEON: LookAtCar(v, 0.45f, 0.90f, 0.30f, 6.5f, -0.3f, true); break;
    default: LookAtCar(v, 0.78f, 0.45f, 0.24f, 7.0f, 0.2f, true); break;
    }
}

static void BuildItems() {
    Menu& m = g_menu;
    Car& c = *m.car;
    bool bike = VehClass(m.veh) == 5;
    m.nItems = 0;
    auto add = [&](int kind, int arg, int opt) { m.items[m.nItems] = Item{(uint8_t)kind, (int8_t)arg}; m.opt[m.nItems++] = opt; };
    auto kitOpt = [&](int k) { for (int i = 0; i < m.kitN[k]; i++) if (m.kitOpt[k][i] == c.t.kit[k]) return i; return 0; };
    switch (m.cat) {
    case C_PERF:
        for (int u = 0; u < U_COUNT; u++) add(K_UPG, u, c.t.lvl[u] < 3 ? c.t.lvl[u] : 2);
        add(K_NITRO, 0, 0);
        break;
    case C_BODY:
        if (!bike) for (int k = 0; k < KIT_CATS - 1; k++) if (m.kitN[k] > 1) add(K_KIT, k, kitOpt(k));
        break;
    case C_WHEELS:
        if (!bike) {
            int w = 0;
            for (int i = 0; i < kNumWheels; i++) if (kWheels[i].model == c.t.wheel) w = i;
            add(K_WHEELS, 0, w);
            add(K_RIM, 0, c.t.rim);
            add(K_SMOKE, 0, c.t.smoke);
        }
        break;
    case C_PAINT:
        add(K_COLOR1, 0, c.c1);
        add(K_COLOR2, 0, c.c2);
        break;
    case C_LOOKS:
        if (!bike && m.kitN[KIT_CATS - 1] > 1) add(K_KIT, KIT_CATS - 1, kitOpt(KIT_CATS - 1));
        if (!bike) {
            add(K_NEON, 0, c.t.neon);
            add(K_HEIGHT, 0, c.t.height);
        }
        break;
    }
    m.item = 0;
}

static int OptCount(const Item& it) {
    switch (it.kind) {
    case K_NITRO: return 3;
    case K_KIT: return g_menu.kitN[it.arg];
    case K_COLOR1: case K_COLOR2: return NumColours();
    case K_WHEELS: return kNumWheels;
    case K_NEON: case K_SMOKE: return LOOK_COLOURS;
    case K_HEIGHT: return LOOK_HEIGHTS;
    case K_RIM: return LOOK_RIMS;
    default: return 3;
    }
}

static int ItemPrice(const Item& it, int o) {
    switch (it.kind) {
    case K_UPG: return Price(kUpPrice[it.arg][o]);
    case K_NITRO: return Price(kNitroPrice[o]);
    case K_KIT: { int p = g_menu.kitOpt[it.arg][o]; return p < 0 ? 0 : Price(Kit_PartPrice(it.arg, p)); }
    case K_COLOR1: case K_COLOR2: return Price(kPaintPrice);
    case K_WHEELS: return Price(kWheelPrice);
    case K_NEON: return o ? Price(kNeonPrice) : 0;
    case K_HEIGHT: return o ? Price(kHeightPrice * o) : 0;
    case K_SMOKE: return o ? Price(kSmokePrice) : 0;
    case K_RIM: return o ? Price(kRimPrice) : 0;
    }
    return 0;
}

// what the car shows = what it owns, plus the option under the cursor
static void Preview() {
    Menu& m = g_menu;
    Car& c = *m.car;
    m.show = c.t;
    m.showC1 = c.c1; m.showC2 = c.c2;
    if (m.level == 1 && m.nItems > 0) {
        const Item& it = m.items[m.item];
        int o = m.opt[m.item];
        switch (it.kind) {
        case K_KIT: m.show.kit[it.arg] = (int8_t)m.kitOpt[it.arg][o]; break;
        case K_COLOR1: m.showC1 = (uint8_t)o; break;
        case K_COLOR2: m.showC2 = (uint8_t)o; break;
        case K_WHEELS: m.show.wheel = kWheels[o].model; break;
        case K_NEON: m.show.neon = (uint8_t)o; break;
        case K_HEIGHT: m.show.height = (uint8_t)o; break;
        case K_SMOKE: m.show.smoke = (uint8_t)o; break;
        case K_RIM: m.show.rim = (uint8_t)o; break;
        default: break;
        }
    }
    Fld<uint8_t>(m.veh, O::Color1) = m.showC1;
    Fld<uint8_t>(m.veh, O::Color2) = m.showC2;
    if (m.show.wheel != m.shownWheel && VehClass(m.veh) == 0) { SetWheels(c, m.show.wheel); m.shownWheel = m.show.wheel; }
    for (int k = 0; k < KIT_CATS; k++)
        if (m.show.kit[k] != m.shownKit[k]) { Kit_Set(m.veh, k, m.show.kit[k]); m.shownKit[k] = m.show.kit[k]; }
}

static void OpenMenu(int shop, void* v) {
    Menu& m = g_menu;
    Car* c = FindCar(v);
    if (!c) c = NewCar(v);
    if (!c) { ShowNotice("Oficina lotada (limite de carros tunados)."); return; }
    c->c1 = Fld<uint8_t>(v, O::Color1);
    c->c2 = Fld<uint8_t>(v, O::Color2);
    c->pos = EntPos(v);
    m.open = true; m.shop = shop; m.veh = v; m.car = c; m.level = 0; m.cat = 0; m.catSel = 0; m.nItems = 0;
    m.shownWheel = c->t.wheel;
    for (int k = 0; k < KIT_CATS; k++) {
        m.shownKit[k] = c->t.kit[k];
        m.kitN[k] = 0;
        m.kitOpt[k][m.kitN[k]++] = -1;
        for (int p = 0; p < Kit_NumParts(k) && m.kitN[k] < 10; p++) if (Kit_Fits(v, k, p)) m.kitOpt[k][m.kitN[k]++] = p;
    }
    const Shop& s = g_shops[shop];
    uintptr_t tp = Mem<uintptr_t>(Mem<uintptr_t>((uintptr_t)v) + 11 * 4);   // CEntity::Teleport
    CallT(tp, v, s.x, s.y, s.z);
    SetEntityHeading(v, s.heading);
    Fld<CVector>(v, O::MoveSpeed) = CVector{0, 0, 0};
    Fld<CVector>(v, O::TurnSpeed) = CVector{0, 0, 0};
    SetControls(true);
    Preview();
    ItemCamera();
    Log("oficina: aberta (%s) carro %d dinheiro %d", s.name, Fld<int16_t>(v, O::ModelIndex), Money());
}

static void CloseMenu() {
    Menu& m = g_menu;
    if (!m.open) return;
    if (m.veh && m.car->veh == m.veh) {   // undo previews that were not bought (car still there)
        m.level = 0;
        Preview();
    }
    m.open = false;
    if (!HasTuning(m.car->t) && m.car->veh) {
        Look_Release(m.car->veh);
        ReleaseHandling(*m.car, true);
        m.car->used = false;
    }
    m.leftShop = m.shop;
    SetControls(false);
    CallT(kCamRestore, reinterpret_cast<void*>(kCamera));
    Log("oficina: fechada, dinheiro %d", Money());
}

static void Buy() {
    Menu& m = g_menu;
    Car& c = *m.car;
    if (m.nItems == 0) return;
    const Item& it = m.items[m.item];
    int o = m.opt[m.item];
    switch (it.kind) {   // already installed?
    case K_UPG: if (c.t.lvl[it.arg] >= o + 1) { MenuMsg("Já instalado."); return; } break;
    case K_NITRO: if (c.t.nitro >= kNitroShots[o]) { MenuMsg("O tanque já tem essa carga."); return; } break;
    case K_KIT: if (c.t.kit[it.arg] == m.kitOpt[it.arg][o]) { MenuMsg("Já está no carro."); return; } break;
    case K_COLOR1: if (o == c.c1) { MenuMsg("O carro já tem essa cor."); return; } break;
    case K_COLOR2: if (o == c.c2) { MenuMsg("O carro já tem essa cor."); return; } break;
    case K_WHEELS: if (kWheels[o].model == c.t.wheel) { MenuMsg("Essas rodas já estão no carro."); return; } break;
    case K_NEON: if (o == c.t.neon) { MenuMsg("Já está no carro."); return; } break;
    case K_HEIGHT: if (o == c.t.height) { MenuMsg("Já está nessa altura."); return; } break;
    case K_SMOKE: if (o == c.t.smoke) { MenuMsg("Já está no carro."); return; } break;
    case K_RIM: if (o == c.t.rim) { MenuMsg("Já está no carro."); return; } break;
    }
    // never charge for something that could not be put on the car
    if (it.kind == K_WHEELS && kWheels[o].model >= kOurWheel && !Kit_Wheel(kWheels[o].model - kOurWheel)) {
        MenuMsg("Peça indisponível.");
        return;
    }
    if (it.kind == K_KIT && m.kitOpt[it.arg][o] >= 0 && !Kit_Set(m.veh, it.arg, m.kitOpt[it.arg][o])) {
        MenuMsg("Não foi possível instalar essa peça.");
        return;
    }
    int price = ItemPrice(it, o);
    if (Money() < price) { MenuMsg("Dinheiro insuficiente."); return; }
    AddMoney(-price);
    switch (it.kind) {
    case K_UPG: c.t.lvl[it.arg] = (uint8_t)(o + 1); ApplyHandling(c); break;
    case K_NITRO: c.t.nitro = (uint8_t)kNitroShots[o]; break;
    case K_KIT: c.t.kit[it.arg] = (int8_t)m.kitOpt[it.arg][o]; break;
    case K_COLOR1: c.c1 = (uint8_t)o; break;
    case K_COLOR2: c.c2 = (uint8_t)o; break;
    case K_WHEELS: c.t.wheel = kWheels[o].model; break;
    case K_NEON: c.t.neon = (uint8_t)o; break;
    case K_HEIGHT: c.t.height = (uint8_t)o; break;
    case K_SMOKE: c.t.smoke = (uint8_t)o; break;
    case K_RIM: c.t.rim = (uint8_t)o; break;
    }
    MenuMsg(price ? "Comprado!" : "Peça original de volta.");
    Log("oficina: comprou tipo %d/%d opcao %d por %d (dinheiro %d)", it.kind, it.arg, o, price, Money());
}

// keyboard + gamepad with edge detection and auto-repeat
static bool GameFocused() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}
enum { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_OK, KEY_BACK, KEY_N };
static int g_injectQ[160], g_injectN;   // harness: queued menu keys, one per frame

static void MenuInput() {
    static bool prev[KEY_N];
    static uint32_t held[KEY_N];
    bool now[KEY_N] = {};
    if (GameFocused()) {
        auto k = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
        now[KEY_UP] = k(VK_UP) || k('W');
        now[KEY_DOWN] = k(VK_DOWN) || k('S');
        now[KEY_LEFT] = k(VK_LEFT) || k('A');
        now[KEY_RIGHT] = k(VK_RIGHT) || k('D');
        now[KEY_OK] = k(VK_RETURN) || k(VK_SPACE);
        now[KEY_BACK] = k(VK_BACK) || k('F');
        uintptr_t ns = kPad0;   // CPad::NewState (gamepad)
        now[KEY_UP] |= Mem<int16_t>(ns + 0x10) != 0;
        now[KEY_DOWN] |= Mem<int16_t>(ns + 0x12) != 0;
        now[KEY_LEFT] |= Mem<int16_t>(ns + 0x14) != 0;
        now[KEY_RIGHT] |= Mem<int16_t>(ns + 0x16) != 0;
        now[KEY_OK] |= Mem<int16_t>(ns + 0x20) != 0;
        now[KEY_BACK] |= Mem<int16_t>(ns + 0x1E) != 0;
    }
    uint32_t t = GetTickCount();
    bool hit[KEY_N] = {};
    for (int i = 0; i < KEY_N; i++) {
        if (now[i] && !prev[i]) { hit[i] = true; held[i] = t + 380; }
        else if (now[i] && i <= KEY_RIGHT && t > held[i]) { hit[i] = true; held[i] = t + 90; }
        prev[i] = now[i];
    }
    if (g_injectN > 0) {
        hit[g_injectQ[0]] = true;
        memmove(g_injectQ, g_injectQ + 1, sizeof(int) * --g_injectN);
    }
    Menu& m = g_menu;
    bool moved = false;
    if (m.level == 0) {
        if (hit[KEY_UP]) { m.catSel = (m.catSel + C_COUNT - 1) % C_COUNT; moved = true; }
        if (hit[KEY_DOWN]) { m.catSel = (m.catSel + 1) % C_COUNT; moved = true; }
        if (hit[KEY_OK]) {
            if (m.catSel == C_EXIT) { CloseMenu(); return; }
            m.cat = m.catSel;
            BuildItems();
            if (m.nItems == 0) { MenuMsg("Nada disponível para este veículo."); return; }
            m.level = 1;
            moved = true;
        } else if (hit[KEY_BACK]) { CloseMenu(); return; }
    } else {
        if (hit[KEY_UP]) { m.item = (m.item + m.nItems - 1) % m.nItems; moved = true; }
        if (hit[KEY_DOWN]) { m.item = (m.item + 1) % m.nItems; moved = true; }
        int n = OptCount(m.items[m.item]);
        int step = hit[KEY_LEFT] ? n - 1 : hit[KEY_RIGHT] ? 1 : 0;
        if (step) {
            int& o = m.opt[m.item];
            o = (o + step) % n;
            // our wheels need pecas.vadff: skip them if it is missing
            for (int guard = 0; guard < n && m.items[m.item].kind == K_WHEELS && kWheels[o].model >= kOurWheel &&
                                !Kit_Wheel(kWheels[o].model - kOurWheel); guard++)
                o = (o + step) % n;
            moved = true;
        }
        if (hit[KEY_OK]) { Buy(); moved = true; }
        else if (hit[KEY_BACK]) { m.level = 0; moved = true; }
    }
    if (moved) { Preview(); ItemCamera(); }
}

static void MenuFrame() {
    Menu& m = g_menu;
    void* v = PlayerVehicle();
    if (v != m.veh || !m.car->veh) { CloseMenu(); return; }
    Fld<CVector>(v, O::MoveSpeed) = CVector{0, 0, 0};
    Fld<CVector>(v, O::TurnSpeed) = CVector{0, 0, 0};
    MenuInput();
}

static void ItemTexts(const Item& it, int o, const char*& label, char* val, char* st, size_t n) {
    const Car& c = *g_menu.car;
    switch (it.kind) {
    case K_UPG:
        label = kUpName[it.arg];
        snprintf(val, n, "nível %d", o + 1);
        snprintf(st, n, c.t.lvl[it.arg] ? "tem %d" : "original", c.t.lvl[it.arg]);
        break;
    case K_NITRO:
        label = "Nitro";
        snprintf(val, n, "%d cargas", kNitroShots[o]);
        snprintf(st, n, "tem %d", c.t.nitro);
        break;
    case K_KIT: {
        label = Kit_CatName(it.arg);
        int p = g_menu.kitOpt[it.arg][o];
        snprintf(val, n, "%s", p < 0 ? "Original" : Kit_PartName(it.arg, p));
        snprintf(st, n, "%s", c.t.kit[it.arg] == p ? "no carro" : "");
        break;
    }
    case K_COLOR1: case K_COLOR2:
        label = it.kind == K_COLOR1 ? "Cor principal" : "Cor secundária";
        snprintf(val, n, "cor %d", o);
        break;
    case K_WHEELS:
        label = "Rodas";
        snprintf(val, n, "%s", kWheels[o].name);
        snprintf(st, n, "%s", kWheels[o].model == c.t.wheel ? "no carro" : "");
        break;
    case K_NEON:
        label = "Neon";
        snprintf(val, n, "%s", Look_ColourName(o));
        snprintf(st, n, "%s", c.t.neon == o ? "no carro" : "");
        break;
    case K_SMOKE:
        label = "Fumaça dos pneus";
        snprintf(val, n, "%s", o ? Look_ColourName(o) : "Normal");
        snprintf(st, n, "%s", c.t.smoke == o ? "no carro" : "");
        break;
    case K_RIM:
        label = "Cor da roda";
        snprintf(val, n, "%s", Look_RimName(o));
        snprintf(st, n, "%s", c.t.rim == o ? "no carro" : "");
        break;
    case K_HEIGHT:
        label = "Altura";
        snprintf(val, n, "%s", Look_HeightName(o));
        snprintf(st, n, "%s", c.t.height == o ? "no carro" : "");
        break;
    }
}

static void DrawMenu() {
    const Menu& m = g_menu;
    float W = ScreenW(), H = ScreenH();
    const float sc = 0.42f;
    float x0 = W * 0.035f, x1 = W * 0.585f, y = H * 0.10f, lh = H * 0.045f;
    float cLabel = x0 + W * 0.012f, cValue = x0 + W * 0.245f, cStatus = x0 + W * 0.395f, cPrice = x1 - W * 0.010f;
    int rows = m.level == 0 ? C_COUNT : m.nItems;
    DrawBox(x0, y, x1, y + lh * (rows + 4.6f), CRGBA{0, 0, 0, 175});
    char b[160];
    if (m.level == 0) VaText(cLabel, y + lh * 0.3f, g_shops[m.shop].name, CRGBA{255, 200, 90, 255}, 0.55f, 0);
    else {
        snprintf(b, sizeof b, "%s  >  %s", g_shops[m.shop].name, kCatLabel[m.cat]);
        VaText(cLabel, y + lh * 0.3f, b, CRGBA{255, 200, 90, 255}, 0.50f, 0);
    }
    y += lh * 1.3f;
    snprintf(b, sizeof b, "Dinheiro: $%d", Money());
    VaText(cLabel, y, b, CRGBA{120, 220, 120, 255}, sc, 0);
    y += lh * 1.2f;
    for (int i = 0; i < rows; i++) {
        bool sel = i == (m.level == 0 ? m.catSel : m.item);
        if (sel) DrawBox(x0 + W * 0.004f, y - lh * 0.15f, x1 - W * 0.004f, y + lh * 0.80f, CRGBA{255, 200, 90, 70});
        CRGBA col = sel ? CRGBA{255, 255, 255, 255} : CRGBA{195, 195, 195, 230};
        CRGBA dim = {150, 150, 150, 230};
        if (m.level == 0) {
            VaText(cLabel, y, kCatLabel[i], col, sc, 0);
        } else {
            const Item& it = m.items[i];
            int o = m.opt[i];
            const char* label = "";
            char val[64] = "", st[64] = "";
            ItemTexts(it, o, label, val, st, sizeof val);
            VaText(cLabel, y, label, col, sc, 0);
            if (val[0]) VaText(cValue, y, val, col, sc, 0);
            if (st[0]) VaText(cStatus, y, st, dim, sc * 0.9f, 0);
            if (it.kind == K_COLOR1 || it.kind == K_COLOR2 || ((it.kind == K_NEON || it.kind == K_SMOKE || it.kind == K_RIM) && o > 0)) {
                CRGBA sw = (it.kind == K_COLOR1 || it.kind == K_COLOR2) ? Mem<CRGBA>(kColours + o * 4)
                         : it.kind == K_RIM ? Look_RimColour(o) : Look_Colour(o);
                sw.a = 255;
                DrawBox(cValue + W * 0.112f, y + lh * 0.05f, cValue + W * 0.140f, y + lh * 0.62f, sw);
            }
            int price = ItemPrice(it, o);
            if (price && strcmp(st, "no carro")) { snprintf(b, sizeof b, "$%d", price); VaText(cPrice, y, b, col, sc, 2); }
        }
        y += lh;
    }
    y += lh * 0.3f;
    if (GetTickCount() < m.msgUntil) VaText(cLabel, y, m.msg, CRGBA{255, 220, 120, 255}, sc, 0);
    y += lh * 0.9f;
    VaText(cLabel, y, m.level == 0 ? "Cima/Baixo: categoria   Enter: abrir   Backspace: sair"
                                   : "Cima/Baixo: item   Esq/Dir: opção   Enter: comprar   Backspace: voltar",
           CRGBA{170, 170, 170, 230}, 0.30f, 0);
}

// ---------------------------------------------------------------- shops: markers, blips, entering
// our handle still names our blip? A new game resets the radar without a load, and
// its handle counters restart, so an old handle may be gone or belong to a script blip
static bool BlipIsOurs(const Shop& s) {
    constexpr uintptr_t kTrace = 0x7D7D38;                   // CRadar::ms_RadarTrace[75], 0x38 bytes each
    uint32_t h = (uint32_t)s.blip, i = h & 0xFFFF;
    if (s.blip == -1 || i >= 75) return false;
    uintptr_t e = kTrace + i * 0x38;
    return Mem<uint8_t>(e + 0x27) && Mem<uint16_t>(e + 0x24) == (h >> 16) &&
           Mem<float>(e + 0x18) == s.x && Mem<float>(e + 0x1C) == s.y;
}

static void Blips(bool on) {
    for (auto& s : g_shops) {
        if (s.blip != -1 && !BlipIsOurs(s)) s.blip = -1;      // gone: never clear someone else's blip
        if (on && s.blip == -1) {
            s.blip = CallC<int>(kSetShortBlip, 4 /*BLIP_COORD*/, s.x, s.y, s.z, 5u, 2 /*BLIP_ONLY*/);
            CallC(kSetBlipSprite, s.blip, Radar_ShopSprite());
        } else if (!on && s.blip != -1) {
            CallC(kClearBlip, s.blip);
            s.blip = -1;
        }
    }
}

static void ShopsFrame() {
    void* p = PlayerPed();
    CVector pp = EntPos(p);
    void* v = PlayerVehicle();
    for (int i = 0; i < kNumShops; i++) {
        Shop& s = g_shops[i];
        float dx = pp.x - s.x, dy = pp.y - s.y, d = sqrtf(dx * dx + dy * dy);
        if (g_menu.leftShop == i && d > 7.0f) g_menu.leftShop = -1;
        if (d < 90.0f && !g_menu.open) {
            CVector mp = {s.x, s.y, s.z - 0.9f};
            CallC(kPlaceMarkerSet, 0x7A560000u + i, (unsigned short)4, &mp, 2.2f, (uint8_t)255, (uint8_t)150,
                  (uint8_t)40, (uint8_t)200, (unsigned short)2048, 0.2f, (short)0);
        }
        if (g_menu.open || g_menu.leftShop == i || d > 2.6f || fabsf(pp.z - s.z) > 2.5f) continue;
        if (!v || Fld<void*>(v, O::Driver) != p) {
            static uint32_t lastHint;
            if (TimeMs() - lastHint > 6000) { lastHint = TimeMs(); ShowNotice("Oficina: entre aqui com um carro ou moto.", 3000); }
            continue;
        }
        if (!Tunable(v)) { ShowNotice("A oficina só atende carros e motos.", 3000); g_menu.leftShop = i; continue; }
        if (WantedLevel() > 0) { ShowNotice("A oficina não atende procurados. Despiste a polícia!", 3500); g_menu.leftShop = i; continue; }
        if (Speed(v) > 0.25f) continue;
        OpenMenu(i, v);
    }
}

// ---------------------------------------------------------------- save / load
static void SidecarPath(int slot, char* out, size_t n) {
    snprintf(out, n, "%s%d.va", reinterpret_cast<const char*>(kSaveDir), slot + 1);
}

static void WriteSidecar(int slot) {
    char path[MAX_PATH];
    SidecarPath(slot, path, sizeof path);
    FILE* f = fopen(path, "w");
    if (!f) { Log("tuning: nao consegui gravar %s", path); return; }
    fprintf(f, "VICEANDREAS-TUNING 3\n");                    // 3: 0.6 parts catalogue
    int n = 0;
    for (auto& c : g_cars) {
        if (!c.used || !HasTuning(c.t)) continue;
        if (c.veh) {                                         // live car: take its current spot and paint
            c.pos = EntPos(c.veh);
            if (!MenuOwns(&c)) { c.c1 = Fld<uint8_t>(c.veh, O::Color1); c.c2 = Fld<uint8_t>(c.veh, O::Color2); }
        }
        fprintf(f, "car %d %d %d %.2f %.2f %.2f %d %d %d %d %d %d %d kit", c.model, c.c1, c.c2, c.pos.x, c.pos.y,
                c.pos.z, c.t.lvl[0], c.t.lvl[1], c.t.lvl[2], c.t.lvl[3], c.t.lvl[4], c.t.nitro, c.t.wheel);
        for (int k = 0; k < KIT_CATS; k++) fprintf(f, " %d", c.t.kit[k]);
        fprintf(f, " look %d %d %d %d\n", c.t.neon, c.t.height, c.t.smoke, c.t.rim);
        n++;
    }
    fclose(f);
    Log("tuning: %d carros gravados em %s", n, path);
}

static void ReadSidecar(int slot) {
    // the game has deleted every vehicle already: forget their atomics, frames and slots
    Kit_ForgetAll();
    Look_ForgetAll();
    if (g_menu.open) { g_menu.open = false; SetControls(false); }
    for (auto& c : g_cars) {
        if (c.used) ReleaseHandling(c, false);
        c.used = false; c.veh = nullptr;
        memset(c.wheelAtomics, 0, sizeof c.wheelAtomics);
    }
    char path[MAX_PATH];
    SidecarPath(slot, path, sizeof path);
    FILE* f = fopen(path, "r");
    if (!f) { Log("tuning: sem arquivo de tuning para o slot %d", slot + 1); return; }
    char line[512];
    int n = 0, ver = 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "VICEANDREAS-TUNING %d", &ver) == 1) continue;
        int model, c1, c2, l[5], nitro, wheel;
        float x, y, z;
        if (sscanf(line, "car %d %d %d %f %f %f %d %d %d %d %d %d %d", &model, &c1, &c2, &x, &y, &z, &l[0], &l[1],
                   &l[2], &l[3], &l[4], &nitro, &wheel) != 13) continue;
        Car* c = NewCar(nullptr);
        if (!c) break;
        c->model = (int16_t)model; c->c1 = (uint8_t)c1; c->c2 = (uint8_t)c2; c->pos = CVector{x, y, z};
        for (int i = 0; i < 5; i++) c->t.lvl[i] = (uint8_t)(l[i] < 0 ? 0 : l[i] > 3 ? 3 : l[i]);
        c->t.nitro = (uint8_t)(nitro < 0 ? 0 : nitro > 10 ? 10 : nitro);
        c->t.wheel = ValidWheel(wheel);
        const char* kit = strstr(line, " kit");          // version 2: body kit parts
        if (kit) {
            kit += 4;
            for (int k = 0; k < KIT_CATS; k++) {
                int v = -1, used = 0;
                if (sscanf(kit, "%d%n", &v, &used) != 1) break;
                c->t.kit[k] = (int8_t)(v < -1 || v >= Kit_NumParts(k) ? -1 : v);
                if (ver < 3 && k < 3) c->t.kit[k] = -1;      // 0.5 numbered spoilers, bonnets and roofs differently
                kit += used;
            }
        }
        const char* look = strstr(line, " look");
        int ne = 0, he = 0, sm = 0, ri = 0;
        if (look && sscanf(look + 5, "%d %d %d %d", &ne, &he, &sm, &ri) >= 3) {
            c->t.rim = (uint8_t)(ri > 0 && ri < LOOK_RIMS ? ri : 0);
            c->t.neon = (uint8_t)(ne > 0 && ne < LOOK_COLOURS ? ne : 0);
            c->t.height = (uint8_t)(he > 0 && he < LOOK_HEIGHTS ? he : 0);
            c->t.smoke = (uint8_t)(sm > 0 && sm < LOOK_COLOURS ? sm : 0);
        }
        n++;
    }
    fclose(f);
    Log("tuning: %d carros lidos de %s", n, path);
}

// C_PcSave::SaveSlot returns 0 on success (else an error code)
static uint8_t THISCALL hk_SaveSlot(void* self, int slot) {
    if (g_menu.open) CloseMenu();
    Blips(false);                                            // keep the .b free of our icons
    // mission cars left parked are written to the .b byte for byte: give them
    // back the stock handling pointer while the game saves
    for (auto& c : g_cars)
        if (c.used && c.veh && c.hcopy && Fld<uint8_t*>(c.veh, O::Handling) == c.hcopy) Fld<uint8_t*>(c.veh, O::Handling) = c.horig;
    uint8_t err = CallT<uint8_t>(g_prevSave, self, slot);
    for (auto& c : g_cars)
        if (c.used && c.veh && c.hcopy && Fld<uint8_t*>(c.veh, O::Handling) == c.horig) Fld<uint8_t*>(c.veh, O::Handling) = c.hcopy;
    if (err == 0) WriteSidecar((int8_t)slot);
    else Log("tuning: jogo nao salvou (erro %d)", err);
    Blips(true);
    return err;
}

static bool CDECL_ hk_GenericLoad() {
    Log("tuning: carregando save (slot %d)...", Mem<int>(A::MenuManager + 0x100) + 1);
    for (auto& s : g_shops) s.blip = -1;                     // radar is replaced by the save's blips
    g_menu.open = false;
    g_menu.leftShop = -1;
    g_nitroVeh = nullptr;
    g_nitroLeft = 0;
    bool ok = CallC<bool>(g_prevLoad);
    Log("tuning: GenericLoad devolveu %d", ok ? 1 : 0);
    ReadSidecar(Mem<int>(A::MenuManager + 0x100));
    return ok;
}

// ---------------------------------------------------------------- entry points
void Tuning_Init() {
    g_ok = CheckFn(kInitGearRatios, "57 55 83 EC 08") && CheckFn(kPlaceMarkerSet, "53 56 57 55 83 EC 08") &&
           CheckFn(kCamTakeNoEnt, "8B 44 24 0C 53 83 F8 02") && CheckFn(kCamFixed, "8B 54 24 04 8B 44 24 08") &&
           CheckFn(kCamRestore, "30 C0 53 89 CB") && CheckFn(kSetShortBlip, "8B 44 24 14 8B 54 24 18") &&
           CheckFn(kCarGunJustDown, "53 89 CB 66 83 BB F0 00 00 00 00") && CheckFn(kAddParticle, "53 56 57 55 81 EC 98 00") &&
           CheckFn(kGetVehicleRef, "8B 44 24 04 8B 0D E4 FD") && CheckFn(0x61A700, "53 56 57 55 83 EC 70") &&
           CheckFn(kSetBlipSprite, "8B 4C 24 04 53 89 C8") && CheckFn(kClearBlip, "8B 54 24 04 53 89 D0") &&
           CheckFn(kGetLookLeft, "66 83 B9 F0 00 00 00 00") && CheckFn(kGetLookRight, "66 83 B9 F0 00 00 00 00") &&
           CheckFn(0x61D8B0, "0F BE 44 24 04 53 55 89 CB");
    g_wheelsOk = CheckFn(kAtomicSetFrame, "8B 44 24 08 56 8B 74 24") && CheckFn(kFrameForAllObjects, "8B 44 24 04 53 55 56 57") &&
                 CheckFn(kClumpAddAtomic, "8B 44 24 04 56 8B 74 24") && CheckFn(kClumpRemoveAtomic, "8B 44 24 08 8B 48 44") &&
                 CheckFn(kAtomicDestroy, "56 8B 74 24 08 57 56 68") && CheckFn(kFrameDestroy, "56 8B 74 24 08 56 68 38") &&
                 CheckFn(kSetRenderCB, "8B 44 24 08 8B 4C 24 04") && CheckFn(kFrameForAllChildren, "53 55 8B 6C 24 0C 56 57") && CheckFn(0x579DE2, "E8 D9 85 0C 00") &&
                 CheckFn(0x579DEE, "E8 BD 77 0C 00") && CheckFn(0x579DFB, "E8 40 7B 00 00");
    if (!g_ok) { Log("tuning: assinaturas diferentes - desligado"); return; }
    bool hooks = RedirectCall(kSaveCall, (void*)hk_SaveSlot, &g_prevSave, "SaveSlot") &&
                 RedirectCall(kLoadCall, (void*)hk_GenericLoad, &g_prevLoad, "GenericLoad");
    if (!hooks) { g_ok = false; Log("tuning: hooks de save falharam - desligado"); return; }
    Radar_Init();
    Log("tuning: ativo (%d oficinas, rodas %s, nitro %s)", kNumShops, g_wheelsOk ? "sim" : "nao",
        g_cfg.nitroEnabled ? "sim" : "nao");
}

static void LooksFrame() {
    void* pv = PlayerVehicle();
    for (auto& c : g_cars) {
        if (!c.used || !c.veh) continue;
        const Tune& t = ShownTune(c);
        if (t.height) Look_Height(c.veh, t.height);
        if (t.neon) Look_Neon(c.veh, t.neon);
        if (t.smoke && c.veh == pv) Look_Smoke(c.veh, t.smoke);
        Look_Rim(c.veh, t.rim);
    }
}

void Tuning_Frame() {
    if (!g_ok || GamePaused()) return;
    Blips(true);
    TrackCars();
    Kit_Frame();
    LooksFrame();
    if (g_menu.open) { MenuFrame(); return; }
    ShopsFrame();
    if (g_cfg.nitroEnabled) NitroFrame(PlayerVehicle());
}

void Tuning_Draw() {
    if (!g_ok) return;
    if (g_menu.open) { DrawMenu(); return; }
    void* v = PlayerVehicle();
    Car* c = v ? FindCar(v) : nullptr;
    if (!g_cfg.nitroEnabled || !c || (!c->t.nitro && !(g_nitroVeh == v && g_nitroLeft > 0))) return;
    float W = ScreenW(), H = ScreenH();
    float x0 = W * 0.80f, x1 = W * 0.96f, y = H * 0.30f, h = H * 0.018f;
    char b[48];
    snprintf(b, sizeof b, "NITRO x%d", c->t.nitro);
    VaText(x1, y - H * 0.04f, b, CRGBA{140, 190, 255, 255}, 0.45f, 2);
    DrawBox(x0, y, x1, y + h, CRGBA{0, 0, 0, 180});
    float frac = (g_nitroVeh == v && g_nitroLeft > 0) ? g_nitroLeft / g_cfg.nitroSeconds : 1.0f;
    DrawBox(x0 + 2, y + 2, x0 + 2 + (x1 - x0 - 4) * frac, y + h - 2, CRGBA{90, 160, 255, 230});
}

// ---------------------------------------------------------------- harness
void Tuning_HarnessTest(const char* args) {
    char sub[16] = {0};
    sscanf(args, "%15s", sub);
    const char* rest = args + strlen(sub);
    void* v = PlayerVehicle();
    if (!strcmp(sub, "dump")) {
        if (!v) { Log("tune dump: fora de carro"); return; }
        uint8_t* h = Fld<uint8_t*>(v, O::Handling);
        Car* c = FindCar(v);
        Log("tune dump: carro %d classe %d handling %p (copia %d) accel %.5f vmax %.4f [0x88]=%.4f freio %.4f tracao %.3f "
            "perda %.3f susp %.3f/%.3f dano %.3f flags %08X vel %.1f km/h gas %.2f", Fld<int16_t>(v, O::ModelIndex),
            VehClass(v), h, c && c->hcopy == h, Fld<float>(h, 0x80), Fld<float>(h, 0x84), Fld<float>(h, 0x88),
            Fld<float>(h, 0x94), Fld<float>(h, 0x30), Fld<float>(h, 0xA4), Fld<float>(h, 0xB0), Fld<float>(h, 0xB4),
            Fld<float>(h, 0xC8), Fld<uint32_t>(h, 0xCC), Speed(v) * 180.0f, Fld<float>(v, kGasPedal));
        if (c) Log("  tuning: motor %d freio %d pneu %d susp %d blind %d nitro %d roda %d cores %d/%d",
                   c->t.lvl[0], c->t.lvl[1], c->t.lvl[2], c->t.lvl[3], c->t.lvl[4], c->t.nitro, c->t.wheel, c->c1, c->c2);
    } else if (!strcmp(sub, "set") && v) {           // tune set e b t s a nitro wheel
        int l[5] = {0}, nitro = 0, wheel = -1;
        sscanf(rest, "%d %d %d %d %d %d %d", &l[0], &l[1], &l[2], &l[3], &l[4], &nitro, &wheel);
        Car* c = FindCar(v); if (!c) c = NewCar(v);
        for (int i = 0; i < 5; i++) c->t.lvl[i] = (uint8_t)l[i];
        c->t.nitro = (uint8_t)nitro;
        c->t.wheel = (int16_t)wheel;
        c->c1 = Fld<uint8_t>(v, O::Color1); c->c2 = Fld<uint8_t>(v, O::Color2);
        ApplyAll(*c);
        Log("tune set: aplicado");
    } else if (!strcmp(sub, "wheel") && v) {
        int w = -1; sscanf(rest, "%d", &w);
        Car* c = FindCar(v); if (!c) c = NewCar(v);
        Log("tune wheel %d: %s", w, c && SetWheels(*c, w) ? "trocou" : "nao trocou");
    } else if (!strcmp(sub, "nitro")) {
        Car* c = v ? FindCar(v) : nullptr;
        if (c && c->t.nitro) StartNitro(v, *c); else Log("tune nitro: carro sem nitro");
    } else if (!strcmp(sub, "shop")) {             // tune shop i [dist]: car/player in front of shop i
        int i = 0; float d = 8.0f; sscanf(rest, "%d %f", &i, &d);
        if (i < 0 || i >= kNumShops) return;
        Shop& s = g_shops[i];
        float fx = -sinf(s.heading), fy = cosf(s.heading);
        void* e = v ? v : PlayerPed();
        uintptr_t tp = Mem<uintptr_t>(Mem<uintptr_t>((uintptr_t)e) + 11 * 4);
        CallT(tp, e, s.x + fx * d, s.y + fy * d, s.z);
        SetEntityHeading(e, s.heading + 3.1416f);
        Log("tune shop %d: em frente a %s (%.1f m)", i, s.name, d);
    } else if (!strcmp(sub, "key")) {              // tune key up|down|left|right|ok|back
        char kn[16] = {0}; int times = 1;
        sscanf(rest, "%15s %d", kn, &times);
        static const char* names[KEY_N] = {"up", "down", "left", "right", "ok", "back"};
        for (int i = 0; i < KEY_N; i++)
            if (!strcmp(kn, names[i])) for (int t = 0; t < times && g_injectN < 160; t++) g_injectQ[g_injectN++] = i;
    } else if (!strcmp(sub, "open") && v) {        // tune open [shop]
        int i = 0; sscanf(rest, "%d", &i);
        OpenMenu(i >= 0 && i < kNumShops ? i : 0, v);
    } else if (!strcmp(sub, "cam")) {              // tune cam x y z tx ty tz
        float c[6] = {0};
        if (sscanf(rest, "%f %f %f %f %f %f", &c[0], &c[1], &c[2], &c[3], &c[4], &c[5]) == 6) {
            CVector cam = {c[0], c[1], c[2]}, up = {0, 0, 0}, t = {c[3], c[4], c[5]};
            CallT(kCamFixed, reinterpret_cast<void*>(kCamera), (const CVector*)&cam, (const CVector*)&up);
            CallT(kCamTakeNoEnt, reinterpret_cast<void*>(kCamera), (const CVector*)&t, (short)2, 1);
        } else CallT(kCamRestore, reinterpret_cast<void*>(kCamera));
    } else if (!strcmp(sub, "save")) {             // tune save N: save to slot N (tests only)
        int slot = 8; sscanf(rest, "%d", &slot);
        uint8_t err = hk_SaveSlot(reinterpret_cast<void*>(0x9753C4), slot - 1);
        Log("tune save %d: %s", slot, err == 0 ? "ok" : "falhou");
    } else if (!strcmp(sub, "forget") && v) {    // pretend the car was stored: drop the link, keep the record
        Car* c = FindCar(v);
        if (c) {
            SetWheels(*c, -1);
            for (int k = 0; k < KIT_CATS; k++) Kit_Set(v, k, -1);
            Look_Release(v);
            ReleaseHandling(*c, true);
            c->veh = nullptr;
        }
        Log("tune forget: %s", c ? "registro solto" : "carro sem tuning");
    } else if (!strcmp(sub, "kit") && v) {          // tune kit cat part (-1 = remove)
        int cat = 0, part = -1; sscanf(rest, "%d %d", &cat, &part);
        if (cat < 0 || cat >= KIT_CATS) return;
        Car* c = FindCar(v); if (!c) c = NewCar(v);
        c->c1 = Fld<uint8_t>(v, O::Color1); c->c2 = Fld<uint8_t>(v, O::Color2);
        bool ok = Kit_Set(v, cat, part);
        if (ok) c->t.kit[cat] = (int8_t)part;
        Log("tune kit %d %d: %s", cat, part, ok ? "ok" : "nao encaixa neste carro");
    } else if (!strcmp(sub, "kitlog") && v) {
        Kit_Log(v);
    } else if (!strcmp(sub, "camlog")) {
        g_camLog = !g_camLog;
    } else if (!strcmp(sub, "look") && v) {        // tune look tras|frente|lado|cima|atras|dfrente|dtras|rodas [dist]
        char vw[16] = "tras"; float dist = 5.5f;
        sscanf(rest, "%15s %f", vw, &dist);
        float a = -0.75f, b = 0.55f, h = 0.45f, tz = 0.3f;
        if (!strcmp(vw, "frente")) { a = 0.75f; b = 0.55f; }
        else if (!strcmp(vw, "lado")) { a = 0.0f; b = 1.0f; h = 0.12f; }
        else if (!strcmp(vw, "cima")) { a = -0.25f; b = 0.05f; h = 1.0f; }
        else if (!strcmp(vw, "atras")) { a = -1.0f; b = 0.0f; h = 0.25f; }
        else if (!strcmp(vw, "dfrente")) { a = 0.85f; b = 0.42f; h = 0.06f; tz = -0.15f; }
        else if (!strcmp(vw, "dtras")) { a = -0.85f; b = 0.42f; h = 0.06f; tz = -0.15f; }
        else if (!strcmp(vw, "rodas")) { a = 0.2f; b = 1.0f; h = 0.03f; tz = -0.2f; }
        LookAtCar(v, a, b, h, dist, tz);
    } else if (!strcmp(sub, "vis") && v) {          // tune vis neon altura fumaca
        int ne = 0, he = 0, sm = 0, ri = 0;
        sscanf(rest, "%d %d %d %d", &ne, &he, &sm, &ri);
        Car* c = FindCar(v); if (!c) c = NewCar(v);
        if (!c) return;
        c->t.neon = (uint8_t)(ne >= 0 && ne < LOOK_COLOURS ? ne : 0);
        c->t.height = (uint8_t)(he >= 0 && he < LOOK_HEIGHTS ? he : 0);
        c->t.smoke = (uint8_t)(sm >= 0 && sm < LOOK_COLOURS ? sm : 0);
        c->t.rim = (uint8_t)(ri >= 0 && ri < LOOK_RIMS ? ri : 0);
        Log("tune vis: neon %d altura %d fumaca %d roda %d", c->t.neon, c->t.height, c->t.smoke, c->t.rim);
    } else if (!strcmp(sub, "susp") && v) {         // suspension state of the current car
        Car* c = FindCar(v);
        float* r = &Fld<float>(v, 0x484); float* ls = &Fld<float>(v, 0x510); float* ll = &Fld<float>(v, 0x520);
        Log("tune susp: z %.3f s %.3f %.3f %.3f %.3f  Ls %.3f %.3f %.3f %.3f  Ll %.3f %.3f %.3f %.3f  altura %d",
            EntPos(v).z, r[0], r[1], r[2], r[3], ls[0], ls[1], ls[2], ls[3], ll[0], ll[1], ll[2], ll[3],
            c ? c->t.height : -1);
        void* mi = Mem<void*>(0x92D4C8 + Fld<int16_t>(v, O::ModelIndex) * 4);
        void* col = mi ? Fld<void*>(mi, 0x1C) : nullptr;
        if (col) {
            uint8_t* ln = Fld<uint8_t*>(col, 0x38);
            Log("tune susp: %d linhas, roda 0 p0.z %.3f p1.z %.3f, wheelpos %.3f", Fld<int8_t>(col, 0x2E),
                ln ? Fld<float>(ln, 8) : 0.0f, ln ? Fld<float>(ln, 0x18) : 0.0f, Fld<float>(v, 0x4E0));
        }
    } else if (!strcmp(sub, "kitdbg")) {
        void Kit_Debug(); Kit_Debug();
    } else if (!strcmp(sub, "list")) {
        for (auto& c : g_cars) if (c.used)
            Log("  carro %d veh %p pos %.1f %.1f %.1f cores %d/%d motor %d nitro %d roda %d", c.model, c.veh, c.pos.x,
                c.pos.y, c.pos.z, c.c1, c.c2, c.t.lvl[0], c.t.nitro, c.t.wheel);
    } else {
        Log("tune: menu %d item %d nitroLeft %.1f dinheiro %d procurado %d", g_menu.open, g_menu.item, g_nitroLeft,
            Money(), WantedLevel());
    }
}
