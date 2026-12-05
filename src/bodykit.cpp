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
// Order and names must match CATALOG / GEN_CATALOG in tools/kit/kit.py.
// SA parts live in pecas_sa.vadff (shared); generated parts (gen = true) are
// made for each car's own shape and live in pecas\gerado\<model>.vadff.
struct KitPart { const char* file; const char* label; int price; };
static const KitPart kSpoilers[] = {
    {"spl_b_mar_m", "Pro", 700},   {"spl_b_bab_m", "Win", 900},   {"spl_b_bar_l", "Drag", 600},
    {"spl_b_bar_m", "Alpha", 650}, {"spl_b_bbb_m", "Champ", 800}, {"spl_b_bbr_l", "Fury", 950},
    {"spl_b_bbr_m", "Race", 750},  {"spl_b_mab_m", "Worx", 850}};
static const KitPart kBonnets[] = {
    {"bnt_b_sc_m", "Entrada média", 300}, {"bnt_b_sc_l", "Entrada grande", 450},
    {"bnt_b_sc_p_m", "Entrada dupla média", 400}, {"bnt_b_sc_p_l", "Entrada dupla grande", 500}};
static const KitPart kRoofs[] = {{"rf_b_sc_r", "Entrada de ar", 400}};
static const KitPart kFront[] = {
    {"g_lip", "Lábio", 500}, {"g_splitter", "Splitter", 650}, {"g_lip_sport", "Lábio esportivo", 800}};
static const KitPart kRear[] = {{"g_diffuser", "Difusor", 600}, {"g_diffuser_sport", "Difusor esportivo", 850}};
static const KitPart kSkirts[] = {{"g_saia_lisa", "Lisa", 500}, {"g_saia_degrau", "Com degrau", 700}};
static const KitPart kTint[] = {{"g_vidro1", "Leve", 300}, {"g_vidro2", "Escuro", 400}, {"g_vidro3", "Limusine", 500}};
struct KitCat { const char* key; const char* label; const KitPart* parts; int n; bool gen; };
static const KitCat kCats[KIT_CATS] = {
    {"aerofolio", "Aerofólio", kSpoilers, 8, false},
    {"capo", "Capô", kBonnets, 4, false},
    {"teto", "Teto", kRoofs, 1, false},
    {"parachoque_d", "Para-choque dianteiro", kFront, 3, true},
    {"parachoque_t", "Para-choque traseiro", kRear, 2, true},
    {"saias", "Saias laterais", kSkirts, 2, true},
    {"vidro", "Vidro fumê", kTint, 3, true},
};
constexpr int kFirstGen = 3;

// SA wheels in pecas_sa.vadff (order = SA_WHEELS in kit.py)
static const char* const kSaWheelFile[KIT_SA_WHEELS] = {
    "wheel_sr6", "wheel_sr3", "wheel_sr2", "wheel_lr4", "wheel_lr1", "wheel_lr3", "wheel_sr1", "wheel_sr5", "wheel_sr4",
    "wheel_gn1", "wheel_lr2", "wheel_lr5", "wheel_gn2", "wheel_gn3", "wheel_gn4", "wheel_gn5", "wheel_or1"};
static const char* const kSaWheelName[KIT_SA_WHEELS] = {
    "Shadow", "Mega", "Rimshine", "Wires", "Classic", "Twist", "Cutter", "Switch", "Grove",
    "Import", "Dollar", "Trance", "Atomic", "Ahab", "Virtual", "Access", "Offroad"};
static void* g_saWheel[KIT_SA_WHEELS];

// ---------------------------------------------------------------- state
struct LibPart {
    void* atomic;            // in the library clump
    void* geometry;
    void* prim[8]; int nPrim;   // materials painted with the car's colour 1
    void* sec[8];  int nSec;    // ... colour 2
};
// one piece of a part on one car model; a part may have several pieces (tint: one per glass)
struct Fit { int16_t model; uint8_t cat, part; int8_t node; char frame[24]; char lib[24]; float m[12]; };
struct Att { void* veh; void* atomic; void* node; uint8_t cat; LibPart* lib; };
struct GenPart { char name[24]; LibPart lp; };
struct GenLib { GenPart p[64]; int n; };

static bool g_loaded, g_failed;
static void* g_txd;
static void* g_lib;
static LibPart g_parts[KIT_CATS][8];
static GenLib* g_gen[256];               // generated parts per car model (by atomic name)
static void* g_genLib[256];
static int8_t g_genState[256];           // 0 not tried, 1 loaded, -1 missing
static Fit g_fits[4096];
static int g_nFits;
static int g_sig[256];        // expected max vertex count per model 0..255 (0 = no data)
static int8_t g_sigState[256];  // 0 unchecked, 1 ok, -1 mismatch
static Att g_att[512];
static int g_nAtt;

static void* ModelInfo(int id) { return (id >= 0 && id < 6500) ? Mem<void*>(kModelInfos + id * 4) : nullptr; }

// ---------------------------------------------------------------- loading
static void* StreamOpen(const char* path) { return CallC<void*>(kStreamOpen, rwSTREAMFILENAME, rwSTREAMREAD, path); }

static void FillLib(LibPart& lp, void* atomic) {
    lp = LibPart{};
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

static const char* AtomicName(void* atomic) {
    void* frame = Fld<void*>(atomic, 4);
    return frame ? CallC<const char*>(kFrameNodeName, frame) : nullptr;
}

static void* CDECL_ LibAtomicCB(void* atomic, void*) {
    const char* name = AtomicName(atomic);
    if (!name) return atomic;
    for (int c = 0; c < kFirstGen; c++)
        for (int p = 0; p < kCats[c].n; p++)
            if (!_stricmp(name, kCats[c].parts[p].file)) FillLib(g_parts[c][p], atomic);
    for (int w = 0; w < KIT_SA_WHEELS; w++) if (!_stricmp(name, kSaWheelFile[w])) g_saWheel[w] = atomic;
    return atomic;
}

static void* CDECL_ GenAtomicCB(void* atomic, void* data) {
    GenLib* L = static_cast<GenLib*>(data);
    const char* name = AtomicName(atomic);
    if (!name || L->n >= 64) return atomic;
    GenPart& g = L->p[L->n++];
    strncpy(g.name, name, sizeof g.name - 1);
    FillLib(g.lp, atomic);
    return atomic;
}

static int ModelByName(const char* name) {
    for (int id = 130; id < 256; id++) {
        void* mi = ModelInfo(id);
        if (mi && !_stricmp(reinterpret_cast<const char*>(mi) + 4, name)) return id;
    }
    return -1;
}

static int NodeIndex(const char* frame) {     // car node, 0 = root, -1 = find the frame by name
    static const char* const kNodes[20] = {"chassis_dummy", "wheel_rf_dummy", "wheel_rm_dummy", "wheel_rb_dummy",
        "wheel_lf_dummy", "wheel_lm_dummy", "wheel_lb_dummy", "bump_front_dummy", "bump_rear_dummy", "wing_rf_dummy",
        "wing_rr_dummy", "door_rf_dummy", "door_rr_dummy", "wing_lf_dummy", "wing_lr_dummy", "door_lf_dummy",
        "door_lr_dummy", "bonnet_dummy", "boot_dummy", "windscreen_dummy"};
    for (int i = 0; i < 20; i++) if (!_stricmp(frame, kNodes[i])) return i;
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
        char lib[40] = "";
        int got = model > 0 && model < 256 ?
            sscanf(line, "peca %31s %31s %39s %f %f %f %f %f %f %f %f %f %f %f %f %39s", a, b, d, &m[0], &m[1], &m[2],
                   &m[3], &m[4], &m[5], &m[6], &m[7], &m[8], &m[9], &m[10], &m[11], lib) : 0;
        if (got >= 15 && g_nFits < 4096) {
            (void)c;
            int cat = -1, part = -1;
            for (int i = 0; i < KIT_CATS; i++) if (!_stricmp(a, kCats[i].key)) cat = i;
            if (cat >= 0) for (int p = 0; p < kCats[cat].n; p++) if (!_stricmp(b, kCats[cat].parts[p].file)) part = p;
            if (cat < 0 || part < 0 || strlen(d) >= 24) continue;
            Fit& ft = g_fits[g_nFits++];
            ft.model = (int16_t)model; ft.cat = (uint8_t)cat; ft.part = (uint8_t)part; ft.node = (int8_t)NodeIndex(d);
            strncpy(ft.frame, d, sizeof ft.frame - 1); ft.frame[23] = 0;
            strncpy(ft.lib, got == 16 ? lib : b, sizeof ft.lib - 1); ft.lib[23] = 0;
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
    for (int c = 0; c < kFirstGen; c++)
        for (int p = 0; p < kCats[c].n; p++) { total++; if (g_parts[c][p].atomic) n++; else Log("pecas: %s faltando", kCats[c].parts[p].file); }
    ReadFits();
    void* mi = ModelInfo(141);
    Log("pecas: %d/%d pecas carregadas (modelo 141 = %s)", n, total, mi ? reinterpret_cast<const char*>(mi) + 4 : "?");
    g_loaded = n > 0;
    g_failed = !g_loaded;
    return g_loaded;
}

static bool LoadGen(int model) {
    if (model <= 0 || model >= 256) return false;
    if (g_genState[model]) return g_genState[model] > 0;
    g_genState[model] = -1;
    void* mi = ModelInfo(model);
    if (!mi) return false;
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s\\pecas\\gerado\\%s.vadff", g_modDir, reinterpret_cast<const char*>(mi) + 4);
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return false;
    void* s = StreamOpen(path);
    if (!s) return false;
    void* prev = CallC<void*>(kTexDictGetCurrent);
    CallC(kTexDictSetCurrent, g_txd);
    void* clump = nullptr;
    if (CallC<int>(kStreamFindChunk, s, rwID_CLUMP, nullptr, nullptr)) clump = CallC<void*>(kClumpStreamRead, s);
    CallC(kTexDictSetCurrent, prev);
    CallC(kStreamClose, s, nullptr);
    if (!clump) { Log("pecas: %s invalido", path); return false; }
    g_genLib[model] = clump;
    g_gen[model] = static_cast<GenLib*>(calloc(1, sizeof(GenLib)));
    if (!g_gen[model]) return false;
    CallC(kClumpForAllAtomics, clump, (void*)GenAtomicCB, g_gen[model]);
    g_genState[model] = 1;
    return true;
}

static LibPart* Lib(const Fit& ft) {
    if (!kCats[ft.cat].gen) return g_parts[ft.cat][ft.part].atomic ? &g_parts[ft.cat][ft.part] : nullptr;
    if (!LoadGen(ft.model)) return nullptr;
    GenLib* L = g_gen[ft.model];
    for (int i = 0; i < L->n; i++) if (!_stricmp(L->p[i].name, ft.lib)) return &L->p[i].lp;
    return nullptr;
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
const char* Kit_SaWheelName(int i) { return kSaWheelName[i]; }
void* Kit_SaWheel(int i) { return (i >= 0 && i < KIT_SA_WHEELS && Load()) ? g_saWheel[i] : nullptr; }

const char* Kit_CatName(int cat) { return kCats[cat].label; }
int Kit_NumParts(int cat) { return kCats[cat].n; }
const char* Kit_PartName(int cat, int part) { return kCats[cat].parts[part].label; }
int Kit_PartPrice(int cat, int part) { return kCats[cat].parts[part].price; }

// every piece of the part must have its library atomic
bool Kit_Fits(void* veh, int cat, int part) {
    if (!Load() || !veh || !ModelOk(veh)) return false;
    int model = Fld<int16_t>(veh, O::ModelIndex);
    int n = 0;
    for (int i = 0; i < g_nFits; i++) {
        const Fit& f = g_fits[i];
        if (f.model != model || f.cat != cat || f.part != part) continue;
        if (!Lib(f)) return false;
        n++;
    }
    return n > 0;
}

int Kit_Count(void* veh, int cat) {
    int n = 0;
    for (int p = 0; p < kCats[cat].n; p++) if (Kit_Fits(veh, cat, p)) n++;
    return n;
}

// frame of the car by name (glass pieces sit on the frame of the glass they copy)
struct FindData { const char* name; void* found; };
static void* CDECL_ FindFrameCB(void* frame, void* data) {
    auto* d = static_cast<FindData*>(data);
    if (d->found) return frame;
    const char* n = CallC<const char*>(kFrameNodeName, frame);
    if (n && !_stricmp(n, d->name)) { d->found = frame; return frame; }
    CallC(kFrameForAllChildren, frame, (void*)FindFrameCB, data);
    return frame;
}
static void* CDECL_ FirstAtomicCB(void* obj, void* data) {
    if (*static_cast<uint8_t*>(obj) == 1 && !*static_cast<void**>(data) && !IsOurs(obj)) *static_cast<void**>(data) = obj;
    return obj;
}

static bool AttachPiece(void* veh, void* clump, const Fit& ft, int cat) {
    void* node = nullptr;
    if (ft.node == 0) node = Fld<void*>(clump, 4);
    else if (ft.node > 0) node = Fld<void*>(veh, kCarNodes + ft.node * 4);
    else {
        FindData d{ft.frame, nullptr};
        FindFrameCB(Fld<void*>(clump, 4), &d);
        node = d.found;
    }
    LibPart* lp = Lib(ft);
    if (!node || !lp || g_nAtt >= 512) return false;
    void* atomic = CallC<void*>(kAtomicClone, lp->atomic);
    void* frame = CallC<void*>(kFrameCreate);
    if (!atomic || !frame) return false;
    float* M = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(frame) + 0x10);   // modelling matrix
    memset(M, 0, 64);
    for (int r = 0; r < 4; r++) for (int k = 0; k < 3; k++) M[r * 4 + k] = ft.m[r * 3 + k];
    CallC(kMatrixUpdate, M);
    CallC(kFrameAddChild, node, frame);
    CallC(kAtomicSetFrame, atomic, frame);
    CallC(kClumpAddAtomic, clump, atomic);
    // glass copies are drawn like the glass itself (the game's sorted translucent pass);
    // everything else through ours, which paints colour-1/2 materials per car
    void* cb = (void*)PartRenderCB;
    if (!strcmp(kCats[cat].key, "vidro")) {
        void* src = nullptr;     // the windscreen is always drawn in the translucent pass
        void* ws = Fld<void*>(veh, kCarNodes + 19 * 4);
        if (ws) CallC(kFrameForAllObjects, ws, (void*)FirstAtomicCB, &src);
        if (!src) CallC(kFrameForAllObjects, node, (void*)FirstAtomicCB, &src);
        if (src && Fld<void*>(src, 0x48)) cb = Fld<void*>(src, 0x48);
    }
    CallC(kSetRenderCB, atomic, cb);
    CallC(kFrameUpdateObjects, frame);
    g_att[g_nAtt++] = Att{veh, atomic, ft.node == 0 ? nullptr : node, (uint8_t)cat, lp};
    return true;
}

bool Kit_Set(void* veh, int cat, int part) {
    for (int i = 0; i < g_nAtt;)
        if (g_att[i].veh == veh && g_att[i].cat == cat) Detach(i); else i++;
    if (part < 0) return true;
    if (!Kit_Fits(veh, cat, part)) return false;
    void* clump = Fld<void*>(veh, kRwObject);
    if (!clump) return false;
    int model = Fld<int16_t>(veh, O::ModelIndex), n = 0;
    for (int i = 0; i < g_nFits; i++) {
        const Fit& f = g_fits[i];
        if (f.model == model && f.cat == cat && f.part == part && AttachPiece(veh, clump, f, cat)) n++;
    }
    return n > 0;
}

void Kit_ForgetAll() { g_nAtt = 0; }   // save loaded: every vehicle (and its clump) is gone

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
