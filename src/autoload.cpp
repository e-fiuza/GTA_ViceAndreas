// Debug: load a save slot automatically from the main menu, so tests can
// run without anyone pressing keys. Replays exactly what the menu does when
// the player confirms "Load game" (code at 0x497306..0x49738D in VC 1.0).
#include "va.h"

static uintptr_t g_prevFrontendIdle;
static int g_slot;            // 1-based, 0 = off
static int g_frames;
static bool g_done;

static constexpr uintptr_t kMenu = A::MenuManager;
static constexpr uintptr_t kDMAudio = 0xA10B8A;

static void CDECL_ hk_FrontendIdle() {
    CallC(g_prevFrontendIdle);
    if (g_done || g_slot <= 0) return;
    if (++g_frames < 90) return;       // let the menu settle (~1.5 s)
    g_done = true;
    int slot = g_slot - 1;
    bool ok = CallC<bool>(0x61A6C0, slot);          // CheckSlotDataValid
    Log("autoload: slot %d valido=%d", g_slot, ok ? 1 : 0);
    if (!ok) return;
    void* menu = reinterpret_cast<void*>(kMenu);
    void* dm = reinterpret_cast<void*>(kDMAudio);
    Mem<int>(kMenu + 0x100) = slot;
    CallT(0x5F9D80, dm);
    CallT(0x5F9E50, dm);
    Mem<uint8_t>(kMenu + 0x11) = 1;
    CallT(0x5F9CC0, dm, 0);
    Mem<uint8_t>(kMenu + 0x39) = 1;
    CallT(0x5F9C90, dm, 0);
    for (int i = 0; i < 10; i++) Mem<int>(0x862460 + i * 4) = 0;
    CallT(0x498E5F, menu);
    CallT(0x5F98D0, dm, Mem<int>(A::TimeMs));
    Mem<uint8_t>(kMenu + 0x3C) = 1;                 // m_bWantToLoad
    Log("autoload: carregando slot %d", g_slot);
}

void AutoLoad_Init(int slot) {
    // Debug only: keep the game running when the window loses focus, so
    // automated tests do not freeze (WndProc clears ForegroundApp 0x6D59FC).
    if (CheckBytes(0x602224, "C7 05 FC 59 6D 00 00 00 00 00") && Unprotect(0x602224, 10)) {
        for (int i = 0; i < 10; i++) Mem<uint8_t>(0x602224 + i) = 0x90;
        Log("debug: jogo continua rodando sem foco");
    }
    g_slot = slot;
    if (slot <= 0) return;
    if (!CheckBytes(0x497306, "FF B5 00 01 00 00 E8 AF 33 18 00")) {
        Log("autoload: codigo do menu diferente - desligado");
        return;
    }
    RedirectCall(0x4A5BF2, (void*)hk_FrontendIdle, &g_prevFrontendIdle, "FrontendIdle");
}
