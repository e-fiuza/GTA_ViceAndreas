// Vice Andreas - entry point and core hooks.
#include "va.h"
#include <stdio.h>
#include <string.h>

char g_modDir[MAX_PATH];
char g_gameDir[MAX_PATH];
void LoadConfig();

static uintptr_t g_prevProcess, g_prevRender2d;
static bool g_ready;
int g_nProcess, g_nRender;

static void CDECL_ hk_GameProcess() {
    CallC(g_prevProcess);
    g_nProcess++;
    if (!g_ready || !g_cfg.enabled) return;
    if (!PlayerPed()) return;
    if (g_cfg.harness) Harness_Frame();
    if (g_cfg.stealthEnabled) Stealth_Frame();
    Reactions_Frame();
    if (g_cfg.tuningEnabled) Tuning_Frame();
}

static void DrawDebug() {
    void* p = PlayerPed();
    if (!p) return;
    CVector& v = EntPos(p);
    char b[256];
    snprintf(b, sizeof b, "VA  x %.1f  y %.1f  z %.1f  vida %.0f  missão %d", v.x, v.y, v.z,
             Fld<float>(p, O::Health), OnMission() ? 1 : 0);
    VaText(ScreenW() * 0.02f, ScreenH() * 0.02f, b, CRGBA{255, 255, 255, 220}, 0.4f, 0);
}

static void CDECL_ hk_Render2d() {
    if (g_ready && g_cfg.enabled && g_cfg.swimEnabled && PlayerPed()) Swim_DrawUnderHud();
    CallC(g_prevRender2d);
    g_nRender++;
    if (!g_ready || !g_cfg.enabled || !PlayerPed()) return;
    if (g_cfg.showDebug) DrawDebug();
    if (g_cfg.stealthEnabled) Stealth_Draw();
    if (g_cfg.tuningEnabled) Tuning_Draw();
    if (g_cfg.swimEnabled) Swim_Draw();
    DrawNotices();
    CallC(A::Font_DrawFonts);
}

static bool VerifyExe() {
    // A few fingerprints of VC 1.0 code we depend on.
    struct { uintptr_t a; const char* pat; const char* what; } checks[] = {
        {A::CGame_Process,      "53 55 E8",                "CGame::Process"},
        {A::Render2dStuff,      "53 83 EC 70 6A 00 6A 06", "Render2dStuff"},
        {A::FindPlayerPed,      nullptr,                   nullptr},
        {0x614860,              "53 55 89 CD 83 EC 28",    "CBike::VehicleDamage"},
        {0x627FE0,              "53 83 EC 10 68 08 BA 6D 00", "gta3.ini loader"},
    };
    bool ok = true;
    for (auto& c : checks) {
        if (!c.pat) continue;
        bool r = CheckBytes(c.a, c.pat);
        Log("verificar %-22s @%08X: %s", c.what, (unsigned)c.a, r ? "OK" : "DIFERENTE");
        ok &= r;
    }
    return ok;
}

static void Init() {
    Log("Vice Andreas 0.1 - iniciando (mods dir %s)", g_modDir);
    LoadConfig();
    if (!g_cfg.enabled) { Log("desativado no ini"); return; }
    if (!VerifyExe()) {
        Log("ERRO: executavel nao e o GTA VC 1.0 esperado - mod desligado");
        return;
    }
    bool ok = RedirectCall(A::CallSite_GameProcess, (void*)hk_GameProcess, &g_prevProcess, "CGame::Process");
    ok &= RedirectCall(A::CallSite_Render2d, (void*)hk_Render2d, &g_prevRender2d, "Render2dStuff");
    if (!ok) { Log("ERRO: hooks basicos falharam - mod desligado"); return; }
    if (g_cfg.harness) AutoLoad_Init(g_cfg.autoLoadSlot);
    if (g_cfg.swimEnabled) { Anim_Init(); Swim_Init(); }
    if (g_cfg.bikeEnabled) Bikes_Init();
    if (g_cfg.stealthEnabled) Stealth_Init();
    Reactions_Init();
    if (g_cfg.tuningEnabled) Tuning_Init();
    g_ready = true;
    Log("pronto");
}

extern "C" BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        GetModuleFileNameA(inst, g_modDir, MAX_PATH);
        char* s = strrchr(g_modDir, '\\'); if (s) *s = 0;
        GetModuleFileNameA(nullptr, g_gameDir, MAX_PATH);
        s = strrchr(g_gameDir, '\\'); if (s) *s = 0;
        char logPath[MAX_PATH];
        snprintf(logPath, sizeof logPath, "%s\\ViceAndreas.log", g_modDir);
        LogInit(logPath);
        Init();
    }
    return TRUE;
}
