// Own radar icon for the tuning shops.
//
// The game keeps its radar icons in a fixed table (CRadar::RadarSprites, ids 0..39,
// followed by strings, so it cannot grow). Ids 31..39 are radio station logos that no
// blip of the game uses; we point slot 39 (RWave) at our texture and give our blips
// that id. Anything that draws blips from the table (the game's radar and map, and
// mods with their own map such as MenuMapVC) then finds a valid sprite. The map
// legend label for id 39 (text key LG_34) is replaced at the one call that reads it.
// The .b never holds id 39 from us: the shop blips are removed before the game saves
// (tuning.cpp).
#include "va.h"
#include <stdio.h>
#include <string.h>

namespace {
constexpr uintptr_t kRadarSprites = 0x68F960;          // CSprite2d* RadarSprites[40]
constexpr uintptr_t kWaveSprite = 0x978D9C;            // what the game keeps in slot 39
constexpr uintptr_t kTextGet = 0x584F30;               // CText::Get(key)
constexpr uintptr_t kSiteLegendText = 0x4C5113;        // the label read in CRadar::DrawLegend
constexpr uintptr_t kLegendKey = 0x68FECC;             // "LG_34", the label of id 39
constexpr uintptr_t kStreamOpen = 0x6459C0, kStreamClose = 0x6458F0, kStreamFindChunk = 0x64FAC0;
constexpr uintptr_t kTexDictStreamRead = 0x61E710, kTexDictGetCurrent = 0x64E100, kTexDictSetCurrent = 0x64E0E0;
constexpr uintptr_t kTextureRead = 0x64E110;
constexpr int rwSTREAMFILENAME = 2, rwSTREAMREAD = 1, rwID_TEXDICTIONARY = 0x16;

struct Sprite2d { void* texture; };                    // CSprite2d is just the texture pointer
Sprite2d g_icon;
uintptr_t g_prevText;
bool g_hooks, g_tried;
wchar_t g_label[64];
}

static uintptr_t& Slot() { return Mem<uintptr_t>(kRadarSprites + RADAR_SPRITE_TUNING * 4); }

static void* LoadIcon() {
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s\\icone.vatxd", g_modDir);
    void* s = CallC<void*>(kStreamOpen, rwSTREAMFILENAME, rwSTREAMREAD, path);
    if (!s) { Log("radar: nao abriu %s", path); return nullptr; }
    void* txd = nullptr;
    if (CallC<int>(kStreamFindChunk, s, rwID_TEXDICTIONARY, nullptr, nullptr)) txd = CallC<void*>(kTexDictStreamRead, s);
    CallC(kStreamClose, s, nullptr);
    if (!txd) { Log("radar: textura do icone invalida"); return nullptr; }
    void* prev = CallC<void*>(kTexDictGetCurrent);
    CallC(kTexDictSetCurrent, txd);
    void* tex = CallC<void*>(kTextureRead, "va_oficina", (const char*)nullptr);
    CallC(kTexDictSetCurrent, prev);
    if (!tex) Log("radar: textura va_oficina nao encontrada");
    return tex;
}

static const wchar_t* __fastcall hk_TextGet(void* self, void*, const char* key) {
    if (Slot() == reinterpret_cast<uintptr_t>(&g_icon) && key && !strcmp(key, "LG_34")) return g_label;
    return CallT<const wchar_t*>(g_prevText, self, key);
}

void Radar_Init() {
    if (!CheckFn(kTextGet, "53 55 89 CB 83 EC 40") || Slot() != kWaveSprite ||
        memcmp(reinterpret_cast<const char*>(kLegendKey), "LG_34", 6) != 0) {
        Log("radar: codigo do radar diferente do esperado - oficinas usam o icone padrao");
        return;
    }
    g_hooks = RedirectCall(kSiteLegendText, (void*)hk_TextGet, &g_prevText, "legenda");
    Utf8ToGame("Oficina de tuning", g_label, 64);
}

// id for the shop blips: ours once the texture is in, else the game's hardware icon
int Radar_ShopSprite() {
    if (!g_hooks) return 18;
    if (!g_tried) {
        g_tried = true;
        g_icon.texture = LoadIcon();
        if (g_icon.texture) Slot() = reinterpret_cast<uintptr_t>(&g_icon);
        Log("radar: icone das oficinas %s", g_icon.texture ? "carregado" : "indisponivel (usando o padrao)");
    }
    return g_icon.texture ? RADAR_SPRITE_TUNING : 18;
}
