// Vice Andreas - San Andreas mechanics for GTA Vice City 1.0
// Common declarations: game addresses (VC 1.0 US), call helpers, utilities.
#pragma once
#include <windows.h>
#include <stdint.h>
#include <stddef.h>

#define VA_VERSION "0.6.0"
#define THISCALL __attribute__((thiscall))
#define CDECL_   __attribute__((cdecl))

struct CVector { float x, y, z; };
struct CRGBA { uint8_t r, g, b, a; };
struct CRect { float left, bottom, right, top; };  // VC CRect order

// ---------------------------------------------------------------- addresses
namespace A {
// globals
constexpr uintptr_t TimeMs          = 0x974B2C;  // CTimer::m_snTimeInMilliseconds
constexpr uintptr_t TimeStep        = 0x975424;  // CTimer::ms_fTimeStep (1.0 = 1/50 s)
constexpr uintptr_t UserPause       = 0xA10B36;
constexpr uintptr_t CodePause       = 0xA10B76;
constexpr uintptr_t Players         = 0x94AD28;  // CPlayerInfo[], 0x170 each; +0 m_pPed, +0xA0 money
constexpr uintptr_t PedPool         = 0x97F2AC;  // CPool<CPed>*
constexpr uintptr_t VehiclePool     = 0xA0FDE4;  // CPool<CVehicle>*
constexpr uintptr_t MenuManager     = 0x869630;  // FrontEndMenuManager
constexpr uintptr_t ScriptSpace     = 0x821280;
constexpr uintptr_t OnAMissionFlag  = 0x978748;  // int: index into ScriptSpace

// functions
constexpr uintptr_t CGame_Process        = 0x4A4410;
constexpr uintptr_t CallSite_GameProcess = 0x4A5DA0;   // call CGame::Process  (in main loop)
constexpr uintptr_t Render2dStuff        = 0x4A6190;
constexpr uintptr_t CallSite_Render2d    = 0x4A608E;   // call Render2dStuff
constexpr uintptr_t FindPlayerPed        = 0x4BC120;
constexpr uintptr_t FindPlayerVehicle    = 0x4BC1E0;
constexpr uintptr_t IsPlayerOnAMission   = 0x44FE30;
constexpr uintptr_t GetPed               = 0x4C0000;   // CPools::GetPed(int handle)
constexpr uintptr_t GetVehicle           = 0x4BFFC0;
constexpr uintptr_t RequestModel         = 0x40E310;   // (int id, int flags)
constexpr uintptr_t LoadAllRequested     = 0x40B5F0;   // (bool onlyPriority)
constexpr uintptr_t VehicleNew           = 0x5BAB20;   // CVehicle::operator new(uint)
constexpr uintptr_t CAutomobile_ctor     = 0x59E620;   // thiscall (int model, uint8 createdBy)
constexpr uintptr_t CBike_ctor           = 0x615740;
constexpr uintptr_t SetHeading           = 0x4BBA80;   // CPlaceable::SetHeading thiscall(float); this = entity+4 !
constexpr uintptr_t ClearSpaceForMission = 0x45F180;   // (CVector const&, CEntity*)
constexpr uintptr_t WorldAdd             = 0x4DB3F0;
constexpr uintptr_t WorldRemove          = 0x4DB310;
constexpr uintptr_t GiveWeapon           = 0x4FFA30;   // thiscall(int type, uint ammo, bool)
constexpr uintptr_t SetCurrentWeaponType = 0x4FF8E0;   // thiscall(int type)
constexpr uintptr_t GetWeaponInfo        = 0x5D5710;   // cdecl(int type)
// CFont
constexpr uintptr_t Font_SetDropShadow   = 0x54FF20;
constexpr uintptr_t Font_SetDropColor    = 0x54FF30;
constexpr uintptr_t Font_SetFontStyle    = 0x54FFE0;
constexpr uintptr_t Font_SetPropOn       = 0x550020;
constexpr uintptr_t Font_SetRightJustOff = 0x550040;
constexpr uintptr_t Font_SetRightJustOn  = 0x550060;
constexpr uintptr_t Font_SetBackgroundOff= 0x5500D0;
constexpr uintptr_t Font_SetCentreSize   = 0x5500F0;
constexpr uintptr_t Font_SetWrapx        = 0x550100;
constexpr uintptr_t Font_SetCentreOff    = 0x550110;
constexpr uintptr_t Font_SetCentreOn     = 0x550120;
constexpr uintptr_t Font_SetJustifyOff   = 0x550140;
constexpr uintptr_t Font_SetJustifyOn    = 0x550150;
constexpr uintptr_t Font_SetColor        = 0x550170;
constexpr uintptr_t Font_SetScale        = 0x550230;
constexpr uintptr_t Font_DrawFonts       = 0x550250;
constexpr uintptr_t Font_PrintString     = 0x551040;
constexpr uintptr_t Sprite2d_DrawRect    = 0x577B00;   // (CRect const&, CRGBA const&)
}

// ---------------------------------------------------------------- offsets
namespace O {
// CEntity
constexpr int Pos = 0x34, Right = 0x04, Fwd = 0x14, Up = 0x24;
constexpr int TypeState = 0x50;      // type:3 | state:5
constexpr int ModelIndex = 0x5C;
// CPhysical
constexpr int MoveSpeed = 0x70, TurnSpeed = 0x7C, Mass = 0xB8;
// CPed
constexpr int PedFlags = 0x14C, PedStatus = 0x160, Objective = 0x164, PedState = 0x244;
constexpr int Health = 0x354, Armour = 0x358, Heading = 0x374, PedVehicle = 0x3A8;
constexpr int InVehicle = 0x3AC, PedType = 0x3D4, Weapons = 0x408, CurWeapon = 0x504;
// CVehicle
constexpr int Handling = 0x120, Color1 = 0x1A0, Color2 = 0x1A1, Driver = 0x1A8;
constexpr int Passengers = 0x1AC, CreatedBy = 0x1F8, VehHealth = 0x204, DoorLock = 0x230;
}

// ---------------------------------------------------------------- helpers
template <class T> inline T& Mem(uintptr_t a) { return *reinterpret_cast<T*>(a); }
template <class T> inline T& Fld(const void* base, int off) {
    return *reinterpret_cast<T*>(reinterpret_cast<uintptr_t>(base) + off);
}

template <class R = void, class... Args> inline R CallC(uintptr_t a, Args... args) {
    return reinterpret_cast<R(CDECL_*)(Args...)>(a)(args...);
}
template <class R = void, class... Args> inline R CallT(uintptr_t a, void* self, Args... args) {
    return reinterpret_cast<R(THISCALL*)(void*, Args...)>(a)(self, args...);
}

// game helpers
void* PlayerPed();
void* PlayerVehicle();
bool  OnMission();
bool  GamePaused();
uint32_t TimeMs();
float TimeStep();
CVector& EntPos(void* e);
int   EntState(void* e);
void  SetEntityHeading(void* e, float h);   // calls CPlaceable::SetHeading on entity+4

template <class F> void ForEachPed(F f);
template <class F> void ForEachVehicle(F f);

// ---------------------------------------------------------------- infra
void Log(const char* fmt, ...);
void LogInit(const char* path);

// memory patching
bool Unprotect(uintptr_t a, size_t n);
bool CheckBytes(uintptr_t a, const char* hexPattern);       // "E8 ?? ?? ?? ?? 8B"
bool CheckFn(uintptr_t a, const char* hexPattern);          // CheckBytes, or a hook jump (E9) of another mod
uintptr_t CallTarget(uintptr_t callSite);                   // current E8 target
bool RedirectCall(uintptr_t callSite, void* newTarget, uintptr_t* prevTarget, const char* name);
bool WritePtr(uintptr_t a, uintptr_t value);

// config
struct Config {
    // [General]
    bool  enabled = true;
    // [Debug]
    bool  harness = false;
    bool  showDebug = false;
    int   autoLoadSlot = 0;
    // [Ruas] street density multipliers (game clamps 0.5-3.0; vanilla 0.6); 0 = leave the game's value
    float pedDensity = 1.6f;
    float carDensity = 1.8f;
    // [Bikes]
    bool  bikeEnabled = true;
    float bikeKnockOff = 175.0f;
    // [Stealth]
    bool  stealthEnabled = true;
    float stealthRange = 1.6f;
    // [Reactions]
    bool  reactAim = true;
    int   reactAimMs = 700;
    int   reactHelpers = 3;
    bool  armPeds = true;
    int   armGangChance = 45;
    int   armCriminalChance = 50;
    int   armCivilianChance = 6;
    // [Tuning] / [Nitro]
    bool  tuningEnabled = true;
    float priceMult = 1.0f;
    bool  nitroEnabled = true;
    float nitroSeconds = 10.0f;
    float nitroForce = 1.0f;
    int   nitroKey = 0;          // extra keyboard key (virtual-key code), 0 = only the fire button
    // [Natacao]
    bool  swimEnabled = true;
    float breathSeconds = 10.0f;
    bool  climbEnabled = true;
    bool  underwaterTint = true;
    int   swimFastKey = 0x10;    // extra keyboard key for the fast stroke (Shift); the game's sprint button also works
};
extern Config g_cfg;
extern char g_modDir[MAX_PATH];
extern char g_gameDir[MAX_PATH];

// text (Portuguese -> VC translation font encoding)
void Utf8ToGame(const char* utf8, wchar_t* out, int max);
void VaText(float x, float y, const char* utf8, CRGBA col, float scale = 0.6f, int align = 0 /*0 L,1 C,2 R*/);
void DrawBox(float x0, float y0, float x1, float y1, CRGBA col);
float ScreenW();
float ScreenH();
void ShowNotice(const char* utf8, uint32_t ms = 4000);   // our own centred message
void DrawNotices();

// features
void Harness_Frame();
void AutoLoad_Init(int slot);
void Bikes_Init();
void Stealth_Init();
void Stealth_Frame();
void Stealth_Draw();
void Reactions_Init();
void Reactions_Frame();
constexpr int RADAR_SPRITE_TUNING = 39;   // radar.cpp: radio slot repointed at our icon (never saved in the .b)
void Radar_Init();
int Radar_ShopSprite();                   // RADAR_SPRITE_TUNING, or 18 (hardware) if unavailable
void Tuning_Init();
void Tuning_Frame();
void Tuning_Draw();
// body kit parts (bodykit.cpp)
constexpr int KIT_CATS = 7;      // aerofolio, capo, teto, parachoque_d, parachoque_t, saias, vidro
const char* Kit_CatName(int cat);
int  Kit_NumParts(int cat);
const char* Kit_PartName(int cat, int part);
int  Kit_PartPrice(int cat, int part);
bool Kit_Fits(void* veh, int cat, int part);
int  Kit_Count(void* veh, int cat);
bool Kit_Set(void* veh, int cat, int part);     // part -1 = remove
void Kit_Forget(void* veh);
void Kit_ForgetAll();
void Kit_Frame();
void Kit_Log(void* veh);
constexpr int KIT_WHEELS = 12;   // our wheels in pecas.vadff (tools/kit/biblioteca.py)
const char* Kit_WheelName(int i);
void* Kit_Wheel(int i);          // library atomic (clone it), null if missing
void* Kit_LibAtomic(int cat, int part);   // library part (categories 0-2), null if missing
bool Kit_PartDraped(int cat, int part);   // moulded on each car instead of placed rigidly
// parts generated for one car model (kitgen.cpp)
struct KitPiece {
    uint8_t cat, part;
    char frame[24];          // car frame the piece hangs on ("chassis_dummy" = the car's root)
    float m[12];             // local matrix: right, up, at, pos
    char lib[24];            // "" = library part, else the atomic of that name in the generated clump
};
struct KitModel { KitPiece* p; int n; void* clump; };
bool KitGen_Build(int model, void* veh, KitModel* out);
// neon, ride height, tyre smoke (looks.cpp)
constexpr int LOOK_COLOURS = 9;   // 0 = off
constexpr int LOOK_HEIGHTS = 4;   // 0 = stock
const char* Look_ColourName(int i);
CRGBA Look_Colour(int i);
const char* Look_HeightName(int i);
void Look_Neon(void* veh, int colour);
void Look_Height(void* veh, int level);     // call every frame while the car is lowered
void Look_Smoke(void* veh, int colour);
constexpr int LOOK_RIMS = 9;      // 0 = original
const char* Look_RimName(int i);
CRGBA Look_RimColour(int i);
void Look_Rim(void* veh, int colour);
void Look_Forget(void* veh);      // vehicle deleted
void Look_ForgetAll();            // save loaded: all vehicles deleted
void Look_Release(void* veh);     // live vehicle no longer ours: undo the rim wrap, free its slots

// swimming + climbing (swim.cpp, climb.cpp)
void Swim_Init();
void Swim_Frame();
void Swim_Draw();
void Swim_DrawUnderHud();          // under-water tint, before the HUD
bool Swim_Active();                 // player is swimming / climbing out
void Climb_Init();
bool Climb_Active();
// shared by swim.cpp / climb.cpp
bool  Climb_TryStart(void* ped, bool fromWater, float waterZ);   // probe for a ledge ahead and start climbing it
void  Climb_Update(void* ped);                                   // every frame while Climb_Active()
void  Climb_Cancel(void* ped);
void  Climb_Finished(void* ped);                                 // swim.cpp: climb ended, ped back on foot
bool  Water_Level(float x, float y, float z, float* level, bool anyDepth);
float Ground_Below(float x, float y, float z, bool* found);
void  Ped_MoveTo(void* ped, const CVector& target);             // velocity that lands exactly on target this step
void  Ped_SetHeading(void* ped, float h);
float Ped_Health(void* ped);

// extra animations (anim.cpp; our own swim/climb/vault animations, authored by tools/anim/autor.py)
enum VaAnim {
    VA_TREAD, VA_BREAST, VA_CRAWL, VA_DIVE, VA_UNDER, VA_GLIDE, VA_JUMPOUT,
    VA_CL_JUMP, VA_VAULT, VA_CL_IDLE, VA_CL_PULL, VA_CL_STAND, VA_CL_FINISH,
    VA_ANIM_COUNT
};
void  Anim_Init();
bool  Anim_Ready();
bool  Anim_RootsReady();                                         // root-motion curves loaded (climbing needs them)
void* Anim_Play(void* ped, int a, float delta = 4.0f, float speed = 1.0f, bool loop = true);  // blends the rest out
void* Anim_Find(void* ped, int a);
void  Anim_StopAll(void* ped, float delta = 4.0f);    // fade all of ours out (game anims come back)
bool  Anim_AnyOurs(void* ped);
void  Anim_FadeGame(void* ped, float delta = 6.0f);          // fade out every game animation (partial ones too)
float Anim_Time(void* assoc);
void  Anim_SetTime(void* assoc, float t);
void  Anim_SetSpeed(void* assoc, float s);
float Anim_Duration(int a);
bool  Anim_Done(void* assoc, int a);                  // non-looping animation reached its end
CVector Anim_Root(int a, float t);                    // root motion (ped space: x right, y forward, z up)
const char* Anim_Name(int a);
float Anim_Param(const char* name, float def);        // "param" lines of va_anims_root.txt (authoring geometry)

// ---------------------------------------------------------------- pool iteration
struct VCPool { uint8_t* objects; uint8_t* byteMap; int size; int firstFree; };

template <class F> void ForEachPed(F f) {
    VCPool* p = Mem<VCPool*>(A::PedPool);
    if (!p) return;
    for (int i = 0; i < p->size; i++) {
        uint8_t fl = p->byteMap[i];
        if (fl & 0x80) continue;
        void* ped = CallC<void*>(A::GetPed, (i << 8) | fl);
        if (ped) f(ped);
    }
}
template <class F> void ForEachVehicle(F f) {
    VCPool* p = Mem<VCPool*>(A::VehiclePool);
    if (!p) return;
    for (int i = 0; i < p->size; i++) {
        uint8_t fl = p->byteMap[i];
        if (fl & 0x80) continue;
        void* v = CallC<void*>(A::GetVehicle, (i << 8) | fl);
        if (v) f(v);
    }
}
