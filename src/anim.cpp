// Our own swim / climb / vault animations (authored from key poses by tools/anim/autor.py).
//
// va_anims.vaifp is loaded once, right after the game loads its own animation files,
// as anim block "vaswim". There is no free association group (the game has a fixed
// 61), so associations are built by hand exactly like CAnimManager::AddAnimation
// links them, with ids from 300 up that no game animation uses. Root motion is not
// in the animations: va_anims_root.txt holds it and the callers move the ped.
#include "va.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {
constexpr uintptr_t kSiteLoadAnimFiles = 0x4A4DBA;   // CGame::Initialise -> CAnimManager::LoadAnimFiles
constexpr uintptr_t kLoadAnimFile = 0x404A50;        // (RwStream*, bool, char(*)[32])
constexpr uintptr_t kGetAnimBlock = 0x405A50;        // (const char*) -> CAnimBlock*
constexpr uintptr_t kGetAnimation = 0x405990;        // (const char*, CAnimBlock*) -> CAnimBlendHierarchy*
constexpr uintptr_t kNumAnims = 0x978540, kNumBlocks = 0x94DDC4, kClumpPlugin = 0x978798;
constexpr int kMaxAnims = 450, kMaxBlocks = 35;
constexpr uintptr_t kNew = 0x6403B0;                 // operator new
constexpr uintptr_t kAssocCtor = 0x401AB0, kAssocInit = 0x4018F0, kAssocStart = 0x401700;
constexpr uintptr_t kStreamOpen = 0x6459C0, kStreamClose = 0x6458F0;
constexpr int kAssocSize = 0x3C;
// CAnimBlendAssociation
constexpr int aLink = 0x04, aBlend = 0x18, aBlendDelta = 0x1C, aTime = 0x20, aSpeed = 0x24, aId = 0x2C, aFlags = 0x2E;
constexpr int hTotal = 0x20;                         // CAnimBlendHierarchy::totalLength
constexpr uint16_t fRunning = 1, fRepeat = 2, fDeleteFaded = 4, fPartial = 0x10, fBlock = 0x800;
constexpr int kIdBase = 300;

const char* const kNames[VA_ANIM_COUNT] = {
    "va_boiar", "va_peito", "va_crawl", "va_mergulho", "va_submerso", "va_deslize", "va_saida_agua",
    "va_esc_pulo", "va_salto_obst", "va_esc_pendurado", "va_esc_puxar", "va_esc_subir", "va_esc_fim"};
// these are useless without their root curve
const bool kNeedsRoot[VA_ANIM_COUNT] = {false, false, false, false, false, false, false,
                                        false, true, true, true, true, true};

struct RootKey { float t; CVector p; };
constexpr int kMaxRootKeys = 64;
struct Root { int n; RootKey k[kMaxRootKeys]; };

uintptr_t g_prevLoadAnimFiles;
void* g_hier[VA_ANIM_COUNT];
Root g_root[VA_ANIM_COUNT];
struct Param { char name[32]; float v; };
Param g_param[32];
int g_nParam;
bool g_hooked, g_ready, g_rootsOk;
}

static void* Clump(void* ped) { return Fld<void*>(ped, 0x4C); }
static uint8_t* ListHead(void* clump) { return Mem<uint8_t*>(reinterpret_cast<uintptr_t>(clump) + Mem<int>(kClumpPlugin)); }

template <class F> static void ForEachAssoc(void* clump, F f) {
    if (!clump) return;
    uint8_t* link = *reinterpret_cast<uint8_t**>(ListHead(clump));
    while (link) {
        uint8_t* next = *reinterpret_cast<uint8_t**>(link);
        f(link - aLink);
        link = next;
    }
}

static int AnimIndex(const char* name) {
    for (int i = 0; i < VA_ANIM_COUNT; i++) if (!_stricmp(kNames[i], name)) return i;
    return -1;
}

static void LoadRoots() {
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s\\va_anims_root.txt", g_modDir);
    FILE* f = fopen(path, "r");
    if (!f) { Log("anim: sem %s (sem movimento de raiz)", path); return; }
    char line[256];
    Root* cur = nullptr;
    while (fgets(line, sizeof line, f)) {
        char name[64];
        float dur;
        int n;
        RootKey k;
        float v;
        if (sscanf(line, "param %31s %f", name, &v) == 2) {
            if (g_nParam < 32) { strncpy(g_param[g_nParam].name, name, 31); g_param[g_nParam].name[31] = 0; g_param[g_nParam++].v = v; }
            cur = nullptr;
        } else if (sscanf(line, "anim %63s %f %d", name, &dur, &n) == 3) {
            int i = AnimIndex(name);
            cur = i >= 0 ? &g_root[i] : nullptr;
            if (cur) cur->n = 0;
        } else if (cur && sscanf(line, "%f %f %f %f", &k.t, &k.p.x, &k.p.y, &k.p.z) == 4 && cur->n < kMaxRootKeys) {
            cur->k[cur->n++] = k;
        }
    }
    fclose(f);
    g_rootsOk = true;
    for (int i = 0; i < VA_ANIM_COUNT; i++)
        if (g_root[i].n == 0 && kNeedsRoot[i]) { Log("anim: %s sem curva de raiz - escalada desligada", kNames[i]); g_rootsOk = false; }
}

static void LoadOurs() {
    if (CallC<void*>(kGetAnimBlock, "vaswim")) return;           // already in (game restart)
    int nA = Mem<int>(kNumAnims), nB = Mem<int>(kNumBlocks);
    if (nA + VA_ANIM_COUNT + 20 > kMaxAnims || nB + 2 > kMaxBlocks) {   // leave room for streamed/cutscene anims
        Log("anim: sem espaco para as animacoes (%d animacoes, %d blocos) - natacao sem animacoes", nA, nB);
        return;
    }
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s\\va_anims.vaifp", g_modDir);
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) { Log("anim: falta %s", path); return; }
    void* s = CallC<void*>(kStreamOpen, 2, 1, path);
    if (!s) { Log("anim: nao abriu %s", path); return; }
    CallC(kLoadAnimFile, s, (uint8_t)1, (void*)nullptr);
    CallC(kStreamClose, s, nullptr);
    void* block = CallC<void*>(kGetAnimBlock, "vaswim");
    int found = 0;
    for (int i = 0; i < VA_ANIM_COUNT; i++) {
        g_hier[i] = block ? CallC<void*>(kGetAnimation, kNames[i], block) : nullptr;
        if (g_hier[i]) found++;
        else Log("anim: %s nao encontrada", kNames[i]);
    }
    g_ready = found == VA_ANIM_COUNT;
    Log("anim: %d/%d animacoes carregadas (total do jogo %d -> %d)", found, VA_ANIM_COUNT, nA, Mem<int>(kNumAnims));
}

static void CDECL_ hk_LoadAnimFiles() {
    CallC(g_prevLoadAnimFiles);
    LoadOurs();
}

void Anim_Init() {
    if (!CheckFn(kLoadAnimFile, "53 56 57 55 81 EC E0 01 00 00") || !CheckFn(kGetAnimBlock, "53 31 DB 83 3D C4 DD 94 00 00") ||
        !CheckFn(kGetAnimation, "53 8B 5C 24 0C 56 8B 73 18") || !CheckFn(kAssocCtor, "89 C8 C7 00 8C 30 68 00") ||
        !CheckFn(kAssocInit, "53 56 57 55 83 EC 10 8B 7C 24 24") || !CheckFn(kAssocStart, "66 83 49 2E 01")) {
        Log("anim: codigo de animacao diferente do esperado - sem animacoes novas");
        return;
    }
    g_hooked = RedirectCall(kSiteLoadAnimFiles, (void*)hk_LoadAnimFiles, &g_prevLoadAnimFiles, "LoadAnimFiles");
    LoadRoots();
}

bool Anim_Ready() { return g_ready; }
bool Anim_RootsReady() { return g_rootsOk; }

bool Anim_IsOurs(void* assoc) {
    int id = Fld<int16_t>(assoc, aId);
    return id >= kIdBase && id < kIdBase + VA_ANIM_COUNT;
}

void* Anim_Find(void* ped, int a) {
    void* hit = nullptr;
    ForEachAssoc(Clump(ped), [&](uint8_t* as) {
        if (!hit && Fld<int16_t>(as, aId) == kIdBase + a && Fld<float>(as, aBlendDelta) >= 0.0f) hit = as;
    });
    return hit;
}

void* Anim_Play(void* ped, int a, float delta, float speed, bool loop) {
    if (!g_ready || a < 0 || a >= VA_ANIM_COUNT) return nullptr;
    void* clump = Clump(ped);
    if (!clump) return nullptr;
    void* cur = Anim_Find(ped, a);
    // fade out every other full-body animation (as CAnimManager::BlendAnimation does)
    ForEachAssoc(clump, [&](uint8_t* as) {
        if (as == cur || (Fld<uint16_t>(as, aFlags) & fPartial)) return;
        float b = Fld<float>(as, aBlend);
        if (b > 0.0f) Fld<float>(as, aBlendDelta) = -delta * b;
        else Fld<float>(as, aBlendDelta) = -delta;
        Fld<uint16_t>(as, aFlags) |= fDeleteFaded;
    });
    if (cur) {                                                  // already playing: blend it back in
        Fld<float>(cur, aBlendDelta) = delta;
        Fld<float>(cur, aSpeed) = speed;
        return cur;
    }
    void* as = CallC<void*>(kNew, kAssocSize);
    if (!as) return nullptr;
    CallT(kAssocCtor, as);
    CallT(kAssocInit, as, clump, g_hier[a]);
    Fld<int16_t>(as, aId) = (int16_t)(kIdBase + a);
    Fld<uint16_t>(as, aFlags) = (uint16_t)(fBlock | fDeleteFaded | (loop ? fRepeat : 0));
    Fld<float>(as, aSpeed) = speed;
    Fld<float>(as, aBlend) = 0.0f;
    Fld<float>(as, aBlendDelta) = delta;
    CallT(kAssocStart, as, 0.0f);
    uint8_t* head = ListHead(clump);                            // link at the head, like AddAnimation
    uint8_t* node = static_cast<uint8_t*>(as) + aLink;
    uint8_t* first = *reinterpret_cast<uint8_t**>(head);
    if (first) *reinterpret_cast<uint8_t**>(first + 4) = node;
    *reinterpret_cast<uint8_t**>(node) = first;
    *reinterpret_cast<uint8_t**>(node + 4) = head;
    *reinterpret_cast<uint8_t**>(head) = node;
    return as;
}

void Anim_StopAll(void* ped, float delta) {
    ForEachAssoc(Clump(ped), [&](uint8_t* as) {
        if (!Anim_IsOurs(as)) return;
        Fld<float>(as, aBlendDelta) = -delta;
        Fld<uint16_t>(as, aFlags) = (uint16_t)((Fld<uint16_t>(as, aFlags) | fDeleteFaded) & ~fBlock);
    });
}

void Anim_FadeGame(void* ped, float delta) {
    ForEachAssoc(Clump(ped), [&](uint8_t* as) {
        if (Anim_IsOurs(as) || Fld<float>(as, aBlendDelta) < 0.0f) return;
        Fld<float>(as, aBlendDelta) = -delta;
        Fld<uint16_t>(as, aFlags) |= fDeleteFaded;
    });
}

bool Anim_AnyOurs(void* ped) {
    bool any = false;
    ForEachAssoc(Clump(ped), [&](uint8_t* as) { if (Anim_IsOurs(as)) any = true; });
    return any;
}

float Anim_Time(void* assoc) { return assoc ? Fld<float>(assoc, aTime) : 0.0f; }
void Anim_SetTime(void* assoc, float t) { if (assoc) CallT(kAssocStart, assoc, t); }   // Start = running + SetCurrentTime
void Anim_SetSpeed(void* assoc, float s) { if (assoc) Fld<float>(assoc, aSpeed) = s; }

float Anim_Duration(int a) {
    if (a < 0 || a >= VA_ANIM_COUNT || !g_hier[a]) return 0.0f;
    return Fld<float>(g_hier[a], hTotal);
}

bool Anim_Done(void* assoc, int a) {
    if (!assoc) return true;
    return !(Fld<uint16_t>(assoc, aFlags) & fRunning) || Fld<float>(assoc, aTime) >= Anim_Duration(a) - 0.001f;
}

CVector Anim_Root(int a, float t) {
    const Root& r = g_root[a];
    if (r.n == 0) return CVector{0, 0, 0};
    if (t <= r.k[0].t) return r.k[0].p;
    for (int i = 1; i < r.n; i++) {
        if (t <= r.k[i].t) {
            const RootKey &p = r.k[i - 1], &q = r.k[i];
            float f = q.t > p.t ? (t - p.t) / (q.t - p.t) : 0.0f;
            return CVector{p.p.x + (q.p.x - p.p.x) * f, p.p.y + (q.p.y - p.p.y) * f, p.p.z + (q.p.z - p.p.z) * f};
        }
    }
    return r.k[r.n - 1].p;
}

const char* Anim_Name(int a) { return a >= 0 && a < VA_ANIM_COUNT ? kNames[a] : "?"; }

float Anim_Param(const char* name, float def) {
    for (int i = 0; i < g_nParam; i++) if (!strcmp(g_param[i].name, name)) return g_param[i].v;
    return def;
}

void Anim_Log(void* ped) {
    ForEachAssoc(Clump(ped), [&](uint8_t* as) {
        void* hier = Fld<void*>(as, 0x14);
        Log("anim: assoc %p %s id %d grupo %d blend %.2f delta %.2f tempo %.2f vel %.2f flags %04X", as,
            hier ? (const char*)hier : "?", Fld<int16_t>(as, aId),
            Fld<int16_t>(as, 0x0E), Fld<float>(as, aBlend), Fld<float>(as, aBlendDelta), Fld<float>(as, aTime),
            Fld<float>(as, aSpeed), Fld<uint16_t>(as, aFlags));
    });
}
