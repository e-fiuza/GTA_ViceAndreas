// Body kit parts (spoilers, scoops, ...) attached to individual cars.
//
// Assets come from tools/kit/kit.py, written to <mod>\pecas\:
//   pecas_sa.vadff  RW clump, one atomic per part (frame name = part name)
//   pecas.vatxd     RW texture dictionary used by those parts
//   encaixe.dat     per car model: which parts passed the fit tests, on which
//                   car node and with which local matrix
// A part on a car = clone of the library atomic on a new frame under the car
// node (boot, bonnet, bumpers or the root), added to the car's clump. Our
// render callback paints the "primary colour" materials with the car colour
// and hides the part while its node is gone (boot/bumper knocked off).
// If the car model in game is not the one the tool measured (different vertex
// count), that model gets no parts.
#include "va.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- addresses
namespace {
constexpr uintptr_t kStreamOpen = 0x6459C0, kStreamClose = 0x6458F0, kStreamFindChunk = 0x64FAC0;
constexpr uintptr_t kClumpStreamRead = 0x641A10, kTexDictStreamRead = 0x61E710;
constexpr uintptr_t kTexDictGetCurrent = 0x64E100, kTexDictSetCurrent = 0x64E0E0;
constexpr uintptr_t kClumpForAllAtomics = 0x640D00, kAtomicClone = 0x640FD0, kAtomicDestroy = 0x640F50;
constexpr uintptr_t kAtomicSetFrame = 0x6423C0, kClumpAddAtomic = 0x6415B0, kClumpRemoveAtomic = 0x6415E0;
constexpr uintptr_t kFrameCreate = 0x644AA0, kFrameAddChild = 0x644DA0, kFrameRemoveChild = 0x644F70;
constexpr uintptr_t kFrameDestroy = 0x644AD0, kFrameUpdateObjects = 0x644D00, kMatrixUpdate = 0x6437B0;
constexpr uintptr_t kFrameForAllChildren = 0x645060, kFrameForAllObjects = 0x6453B0;
constexpr uintptr_t kFrameNodeName = 0x580600, kSetRenderCB = 0x581940, kDefaultRenderCB = 0x6405A0;
constexpr uintptr_t kModelInfos = 0x92D4C8, kColours = 0x939228;
constexpr int kRwObject = 0x4C, kCarNodes = 0x394, kVehClass = 0x29C;
constexpr int rwSTREAMFILENAME = 2, rwSTREAMREAD = 1, rwID_CLUMP = 0x10, rwID_TEXDICTIONARY = 0x16;
}

// ---------------------------------------------------------------- catalogue
// Order and names must match CATALOG in tools/kit/kit.py.
struct KitPart { const char* file; const char* label; int price; };
static const KitPart kSpoilers[] = {
    {"spl_b_mar_m", "Pro", 700},   {"spl_b_bab_m", "Win", 900},   {"spl_b_bar_l", "Drag", 600},
    {"spl_b_bar_m", "Alpha", 650}, {"spl_b_bbb_m", "Champ", 800}, {"spl_b_bbr_l", "Fury", 950},
    {"spl_b_bbr_m", "Race", 750},  {"spl_b_mab_m", "Worx", 850}};
static const KitPart kBonnets[] = {
    {"bnt_b_sc_m", "Entrada mÃ©dia", 300}, {"bnt_b_sc_l", "Entrada grande", 450},
    {"bnt_b_sc_p_m", "Entrada dupla mÃ©dia", 400}, {"bnt_b_sc_p_l", "Entrada dupla grande", 500}};
static const KitPart kRoofs[] = {{"rf_b_sc_r", "Entrada de ar", 400}};
struct KitCat { const char* key; const char* label; const KitPart* parts; int n; };
static const KitCat kCats[KIT_CATS] = {
    {"aerofolio", "AerofÃ³lio", kSpoilers, 8},
    {"capo", "CapÃ´", kBonnets, 4},
    {"teto", "Teto", kRoofs, 1},
};

// ---------------------------------------------------------------- state
struct LibPart {
    void* atomic;            // in the library clump
    void* geometry;
    void* prim[8]; int nPrim;   // materials painted with the car's colour 1
    void* sec[8];  int nSec;    // ... colour 2
};
struct Fit { int16_t model; uint8_t cat, part; int8_t node; float m[12]; };
struct Att { void* veh; void* atomic; void* node; uint8_t cat; LibPart* lib; };

static bool g_loaded, g_failed;
static void* g_txd;
static void* g_lib;
static LibPart g_parts[KIT_CATS][8];
static Fit g_fits[1024];
static int g_nFits;
static int g_sig[256];        // expected max vertex count per model 0..255 (0 = no data)
static int8_t g_sigState[256];  // 0 unchecked, 1 ok, -1 mismatch
static Att g_att[256];
static int g_nAtt;

static void* ModelInfo(int id) { return (id >= 0 && id < 6500) ? Mem<void*>(kModelInfos + id * 4) : nullptr; }

// ---------------------------------------------------------------- loading
static void* StreamOpen(const char* path) { return CallC<void*>(kStreamOpen, rwSTREAMFILENAME, rwSTREAMREAD, path); }

static void* CDECL_ LibAtomicCB(void* atomic, void*) {
    void* frame = Fld<void*>(atomic, 4);
    const char* name = frame ? CallC<const char*>(kFrameNodeName, frame) : nullptr;
    if (!name) return atomic;
    for (int c = 0; c < KIT_CATS; c++)
        for (int p = 0; p < kCats[c].n; p++) {
            if (_stricmp(name, kCats[c].parts[p].file)) continue;
            LibPart& lp = g_parts[c][p];
            lp.atomic = atomic;
            lp.geometry = Fld<void*>(atomic, 0x18);
            void** mats = Fld<void**>(lp.geometry, 0x20);
            int nm = Fld<int>(lp.geometry, 0x24);
            for (int i = 0; i < nm; i++) {
                CRGBA& col = Fld<CRGBA>(mats[i], 4);
                if (col.r == 60 && col.g == 255 && col.b == 0 && lp.nPrim < 8) lp.prim[lp.nPrim++] = mats[i];
                else if (col.r == 255 && col.g == 0 && col.b == 175 && lp.nSec < 8) lp.sec[lp.nSec++] = mats[i];
            }
        }
    return atomic;
}

static int ModelByName(const char* name) {
    for (int id = 130; id < 256; id++) {
        void* mi = ModelInfo(id);
        if (mi && !_stricmp(reinterpret_cast<const char*>(mi) + 4, name)) return id;
    }
    return -1;
}

static int NodeIndex(const char* frame) {
    if (!_stricmp(frame, "chassis_dummy")) return 0;
    if (!_stricmp(frame, "bump_front_dummy")) return 7;
    if (!_stricmp(frame, "bump_rear_dummy")) return 8;
    if (!_stricmp(frame, "bonnet_dummy")) return 17;
    if (!_stricmp(frame, "boot_dummy")) return 18;
    return -1;
}

static void ReadFits() {
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s\\pecas\\encaixe.dat", g_modDir);
    FILE* f = fopen(path, "r");
    if (!f) { Log("pecas: %s nao encontrado", path); return; }
    char line[512];
    int model = -1, cars = 0;
    while (fgets(line, sizeof line, f)) {
        char a[32], b[32], c[32], d[40];
        if (sscanf(line, "carro %31s %31s", a, b) == 2) {
            model = ModelByName(a);
            if (model > 0 && model < 256) { g_sig[model] = atoi(b); cars++; }
            else Log("pecas: modelo %s nao existe no jogo", a);
            continue;
        }
        float m[12];
        if (model > 0 && model < 256 &&
            sscanf(line, "peca %31s %31s %39s %f %f %f %f %f %f %f %f %f %f %f %f", a, b, d, &m[0], &m[1], &m[2],
                   &m[3], &m[4], &m[5], &m[6], &m[7], &m[8], &m[9], &m[10], &m[11]) == 15 && g_nFits < 1024) {
            (void)c;
            int cat = -1, part = -1;
            for (int i = 0; i < KIT_CATS; i++) if (!_stricmp(a, kCats[i].key)) cat = i;
            if (cat >= 0) for (int p = 0; p < kCats[cat].n; p++) if (!_stricmp(b, kCats[cat].parts[p].file)) part = p;
            int node = NodeIndex(d);
            if (cat < 0 || part < 0 || node < 0) continue;
            Fit& ft = g_fits[g_nFits++];
            ft.model = (int16_t)model; ft.cat = (uint8_t)cat; ft.part = (uint8_t)part; ft.node = (int8_t)node;
            memcpy(ft.m, m, sizeof m);
        }
    }
    fclose(f);
    Log("pecas: encaixes de %d carros, %d combinacoes", cars, g_nFits);
}

static bool Load() {
    if (g_loaded || g_failed) return g_loaded;
    g_failed = true;
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s\\pecas\\pecas.vatxd", g_modDir);
    void* s = StreamOpen(path);
    if (!s) { Log("pecas: nao abriu %s", path); return false; }
    if (CallC<int>(kStreamFindChunk, s, rwID_TEXDICTIONARY, nullptr, nullptr)) g_txd = CallC<void*>(kTexDictStreamRead, s);
    CallC(kStreamClose, s, nullptr);
    if (!g_txd) { Log("pecas: texturas invalidas"); return false; }
    snprintf(path, sizeof path, "%s\\pecas\\pecas_sa.vadff", g_modDir);
    s = StreamOpen(path);
    if (!s) { Log("pecas: nao abriu %s", path); return false; }
    void* prev = CallC<void*>(kTexDictGetCurrent);
    CallC(kTexDictSetCurrent, g_txd);
    if (CallC<int>(kStreamFindChunk, s, rwID_CLUMP, nullptr, nullptr)) g_lib = CallC<void*>(kClumpStreamRead, s);
    CallC(kTexDictSetCurrent, prev);
    CallC(kStreamClose, s, nullptr);
    if (!g_lib) { Log("pecas: modelo das pecas invalido"); return false; }
    CallC(kClumpForAllAtomics, g_lib, (void*)LibAtomicCB, nullptr);
    int n = 0, total = 0;
    for (int c = 0; c < KIT_CATS; c++)
        for (int p = 0; p < kCats[c].n; p++) { total++; if (g_parts[c][p].atomic) n++; else Log("pecas: %s faltando", kCats[c].parts[p].file); }
    ReadFits();
    void* mi = ModelInfo(141);
    Log("pecas: %d/%d pecas carregadas (modelo 141 = %s)", n, total, mi ? reinterpret_cast<const char*>(mi) + 4 : "?");
    g_loaded = n > 0;
    g_failed = !g_loaded;
    return g_loaded;
}

// ---------------------------------------------------------------- car helpers
struct AtomicList { void* a[64]; int n; };
static void* CDECL_ CollectAtomic(void* obj, void* data) {
    auto* l = static_cast<AtomicList*>(data);
    if (*static_cast<uint8_t*>(obj) == 1 && l->n < 64) l->a[l->n++] = obj;
    return obj;
}
static void* CDECL_ CollectTree(void* frame, void* data) {
    CallC(kFrameForAllObjects, frame, (void*)CollectAtomic, data);
    CallC(kFrameForAllChildren, frame, (void*)CollectTree, data);
    return frame;
}
static bool IsOurs(void* atomic) {
    for (int i = 0; i < g_nAtt; i++) if (g_att[i].atomic == atomic) return true;
    return false;
}

struct SigData { int maxv; AtomicList wheels; };
static void* CDECL_ SigCB(void* atomic, void* data) {
    auto* d = static_cast<SigData*>(data);
    for (int i = 0; i < d->wheels.n; i++) if (d->wheels.a[i] == atomic) return atomic;
    if (IsOurs(atomic)) return atomic;
    void* g = Fld<void*>(atomic, 0x18);
    if (g && Fld<int>(g, 0x14) > d->maxv) d->maxv = Fld<int>(g, 0x14);
    return atomic;
}

static bool ModelOk(void* veh) {
    int model = Fld<int16_t>(veh, O::ModelIndex);
    if (model <= 0 || model >= 256 || !g_sig[model] || Fld<int>(veh, kVehClass) != 0) return false;
    if (g_sigState[model]) return g_sigState[model] > 0;
    void* clump = Fld<void*>(veh, kRwObject);
    if (!clump) return false;
    SigData d{};
    for (int node = 1; node <= 6; node++) {
        void* fr = Fld<void*>(veh, kCarNodes + node * 4);
        if (fr) CollectTree(fr, &d.wheels);
    }
    CallC(kClumpForAllAtomics, clump, (void*)SigCB, &d);
    g_sigState[model] = d.maxv == g_sig[model] ? 1 : -1;
    if (g_sigState[model] < 0)
        Log("pecas: modelo %d diferente do medido (%d vertices, esperado %d) - sem pecas para ele. Rode tools/kit/kit.py de novo.",
            model, d.maxv, g_sig[model]);
    return g_sigState[model] > 0;
}

static const Fit* FindFit(int model, int cat, int part) {
    for (int i = 0; i < g_nFits; i++)
        if (g_fits[i].model == model && g_fits[i].cat == cat && g_fits[i].part == part) return &g_fits[i];
    return nullptr;
}

static int g_cbCalls;
static void* CDECL_ PartRenderCB(void* atomic) {
    g_cbCalls++;
    for (int i = 0; i < g_nAtt; i++) {
        Att& a = g_att[i];
        if (a.atomic != atomic) continue;
        CRGBA c1 = Mem<CRGBA>(kColours + Fld<uint8_t>(a.veh, O::Color1) * 4);
        CRGBA c2 = Mem<CRGBA>(kColours + Fld<uint8_t>(a.veh, O::Color2) * 4);
        c1.a = c2.a = 255;
        for (int k = 0; k < a.lib->nPrim; k++) Fld<CRGBA>(a.lib->prim[k], 4) = c1;
        for (int k = 0; k < a.lib->nSec; k++) Fld<CRGBA>(a.lib->sec[k], 4) = c2;
        break;
    }
    return CallC<void*>(kDefaultRenderCB, atomic);
}

static void Detach(int i) {
    Att& a = g_att[i];
    void* clump = Fld<void*>(a.veh, kRwObject);
    void* frame = Fld<void*>(a.atomic, 4);
    if (clump) CallC(kClumpRemoveAtomic, clump, a.atomic);
    CallC(kAtomicDestroy, a.atomic);
    if (frame) {
        CallC(kFrameRemoveChild, frame);
        CallC(kFrameDestroy, frame);
    }
    g_att[i] = g_att[--g_nAtt];
}

// ---------------------------------------------------------------- API
const char* Kit_CatName(int cat) { return kCats[cat].label; }
int Kit_NumParts(int cat) { return kCats[cat].n; }
const char* Kit_PartName(int cat, int part) { return kCats[cat].parts[part].label; }
int Kit_PartPrice(int cat, int part) { return kCats[cat].parts[part].price; }

bool Kit_Fits(void* veh, int cat, int part) {
    if (!Load() || !veh || !ModelOk(veh)) return false;
    return FindFit(Fld<int16_t>(veh, O::ModelIndex), cat, part) && g_parts[cat][part].atomic;
}

int Kit_Count(void* veh, int cat) {
    int n = 0;
    for (int p = 0; p < kCats[cat].n; p++) if (Kit_Fits(veh, cat, p)) n++;
    return n;
}

bool Kit_Set(void* veh, int cat, int part) {
    for (int i = 0; i < g_nAtt; i++)
        if (g_att[i].veh == veh && g_att[i].cat == cat) { Detach(i); break; }
    if (part < 0) return true;
    if (!Kit_Fits(veh, cat, part) || g_nAtt >= 256) return false;
    const Fit* ft = FindFit(Fld<int16_t>(veh, O::ModelIndex), cat, part);
    void* clump = Fld<void*>(veh, kRwObject);
    void* node = ft->node == 0 ? Fld<void*>(clump, 4) : Fld<void*>(veh, kCarNodes + ft->node * 4);
    if (!clump || !node) return false;
    LibPart& lp = g_parts[cat][part];
    void* atomic = CallC<void*>(kAtomicClone, lp.atomic);
    void* frame = CallC<void*>(kFrameCreate);
    if (!atomic || !frame) return false;
    float* M = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(frame) + 0x10);   // modelling matrix
    memset(M, 0, 64);
    for (int r = 0; r < 4; r++) for (int k = 0; k < 3; k++) M[r * 4 + k] = ft->m[r * 3 + k];
    CallC(kMatrixUpdate, M);
    CallC(kFrameAddChild, node, frame);
    CallC(kAtomicSetFrame, atomic, frame);
    CallC(kClumpAddAtomic, clump, atomic);
    CallC(kSetRenderCB, atomic, (void*)PartRenderCB);
    CallC(kFrameUpdateObjects, frame);
    g_att[g_nAtt++] = Att{veh, atomic, ft->node == 0 ? nullptr : node, (uint8_t)cat, &lp};
    return true;
}

void Kit_Forget(void* veh) {     // vehicle deleted: its clump (and our atomics) are gone already
    for (int i = 0; i < g_nAtt;)
        if (g_att[i].veh == veh) g_att[i] = g_att[--g_nAtt]; else i++;
}

void Kit_Frame() {
    // a part on a boot/bonnet/bumper is shown only while that panel is on the car
    for (int i = 0; i < g_nAtt; i++) {
        Att& a = g_att[i];
        if (!a.node) continue;
        AtomicList l{};
        CollectTree(a.node, &l);
        bool vis = false;
        for (int k = 0; k < l.n; k++)
            if (l.a[k] != a.atomic && !IsOurs(l.a[k]) && (Fld<uint8_t>(l.a[k], 2) & 4)) { vis = true; break; }
        uint8_t& fl = Fld<uint8_t>(a.atomic, 2);
        fl = vis ? (fl | 4) : (fl & ~4);
    }
}

void Kit_Debug() {
    for (int i = 0; i < g_nAtt; i++) {
        Att& a = g_att[i];
        void* fr = Fld<void*>(a.atomic, 4);
        float* ltm = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(fr) + 0x50);
        float* mod = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(fr) + 0x10);
        void* g = Fld<void*>(a.atomic, 0x18);
        float* ws = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(a.atomic) + 0x2C);
        void** mats = Fld<void**>(g, 0x20);
        CVector vp = EntPos(a.veh);
        Log("kit dbg %d: cat %d flags %02X frame %p pai %p ltm pos %.2f %.2f %.2f (carro %.2f %.2f %.2f) mod pos %.2f %.2f %.2f right %.2f %.2f %.2f "
            "geo v%d t%d mats %d tex %p cor %08X mesh %p cb %p esfera %.2f %.2f %.2f r%.2f chamadas %d",
            i, a.cat, Fld<uint8_t>(a.atomic, 2), fr, Fld<void*>(fr, 4), ltm[12], ltm[13], ltm[14], vp.x, vp.y, vp.z,
            mod[12], mod[13], mod[14], mod[0], mod[1], mod[2], Fld<int>(g, 0x14), Fld<int>(g, 0x10), Fld<int>(g, 0x24),
            Fld<void*>(mats[0], 0), Fld<uint32_t>(mats[0], 4), Fld<void*>(g, 0x54), Fld<void*>(a.atomic, 0x48),
            ws[0], ws[1], ws[2], ws[3], g_cbCalls);
    }
}

void Kit_Log(void* veh) {
    if (!Load()) return;
    int model = Fld<int16_t>(veh, O::ModelIndex);
    ModelOk(veh);
    char buf[256];
    int n = snprintf(buf, sizeof buf, "pecas: carro %d assinatura %d estado %d -", model, model < 256 ? g_sig[model] : 0,
                     model < 256 ? g_sigState[model] : 0);
    for (int c = 0; c < KIT_CATS; c++) n += snprintf(buf + n, sizeof buf - n, " %s %d/%d", kCats[c].key, Kit_Count(veh, c), kCats[c].n);
    Log("%s (anexadas no total: %d)", buf, g_nAtt);
}
