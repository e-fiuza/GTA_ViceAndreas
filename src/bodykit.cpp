// Body kit parts (spoilers, scoops, lips, skirts, window tint) on individual cars.
//
// pecas\pecas.vadff is our own part library (tools/kit/biblioteca.py, made from
// code; no texture, colours per material): one atomic per spoiler, scoop and
// wheel. Everything that depends on the car's shape is made in game by
// kitgen.cpp, once per car model, the first time a car of that model needs it:
// where each library part sits, the parts moulded on the car (lips, splitter,
// diffusers, skirts, low spoilers and scoops) and the dark copies of its glass.
// A part on a car = clone of the library/generated atomic on a new frame under
// the car node (boot, bonnet, bumpers, doors or the root), added to the car's
// clump. Our render callback paints the "primary colour" materials with the car
// colour and hides the part while its node is gone (boot/bumper knocked off).
#include "va.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- addresses
namespace {
constexpr uintptr_t kStreamOpen = 0x6459C0, kStreamClose = 0x6458F0, kStreamFindChunk = 0x64FAC0;
constexpr uintptr_t kClumpStreamRead = 0x641A10;
constexpr uintptr_t kClumpForAllAtomics = 0x640D00, kAtomicClone = 0x640FD0, kAtomicDestroy = 0x640F50;
constexpr uintptr_t kAtomicSetFrame = 0x6423C0, kClumpAddAtomic = 0x6415B0, kClumpRemoveAtomic = 0x6415E0;
constexpr uintptr_t kFrameCreate = 0x644AA0, kFrameAddChild = 0x644DA0, kFrameRemoveChild = 0x644F70;
constexpr uintptr_t kFrameDestroy = 0x644AD0, kFrameUpdateObjects = 0x644D00, kMatrixUpdate = 0x6437B0;
constexpr uintptr_t kFrameForAllChildren = 0x645060, kFrameForAllObjects = 0x6453B0;
constexpr uintptr_t kFrameNodeName = 0x580600, kSetRenderCB = 0x581940, kDefaultRenderCB = 0x6405A0;
constexpr uintptr_t kModelInfos = 0x92D4C8, kColours = 0x939228;
constexpr int kRwObject = 0x4C, kCarNodes = 0x394, kVehClass = 0x29C;
constexpr int rwSTREAMFILENAME = 2, rwSTREAMREAD = 1, rwID_CLUMP = 0x10;
}

// ---------------------------------------------------------------- catalogue
// Library names = SPOILERS / BONNETS / ROOFS / WHEELS in tools/kit/biblioteca.py.
// Generated parts (gen = true) have no library atomic: kitgen makes them per car.
struct KitPart { const char* file; const char* label; int price; bool drape; };
static const KitPart kSpoilers[] = {
    {"va_aero_labio", "Lábio", 450, true},   {"va_aero_cauda", "Cauda de pato", 600, true},
    {"va_aero_simples", "Asa simples", 650, false}, {"va_aero_dupla", "Asa dupla", 850, false},
    {"va_aero_gt", "GT", 950, false},        {"va_aero_drag", "Drag", 600, false},
    {"va_aero_alta", "Asa alta", 800, false}, {"va_aero_rally", "Rally", 750, false}};
static const KitPart kBonnets[] = {
    {"va_capo_simples", "Entrada simples", 350, true}, {"va_capo_dupla", "Entrada dupla", 450, true},
    {"va_capo_naca", "Dutos NACA", 300, true},         {"va_capo_bolha", "Bolha", 400, true}};
static const KitPart kRoofs[] = {{"va_teto_entrada", "Entrada de ar", 400, true}, {"va_teto_naca", "Duto NACA", 300, true}};
static const KitPart kFront[] = {
    {"g_lip", "Lábio", 500, false}, {"g_splitter", "Splitter", 650, false}, {"g_lip_sport", "Lábio esportivo", 800, false}};
static const KitPart kRear[] = {{"g_diffuser", "Difusor", 600, false}, {"g_diffuser_sport", "Difusor esportivo", 850, false}};
static const KitPart kSkirts[] = {{"g_saia_lisa", "Lisa", 500, false}, {"g_saia_degrau", "Com degrau", 700, false}};
static const KitPart kTint[] = {{"g_vidro1", "Leve", 300, false}, {"g_vidro2", "Escuro", 400, false}, {"g_vidro3", "Limusine", 500, false}};
struct KitCat { const char* key; const char* label; const KitPart* parts; int n; bool gen; };
static const KitCat kCats[KIT_CATS] = {
    {"aerofolio", "Aerofólio", kSpoilers, 8, false},
    {"capo", "Capô", kBonnets, 4, false},
    {"teto", "Teto", kRoofs, 2, false},
    {"parachoque_d", "Para-choque dianteiro", kFront, 3, true},
    {"parachoque_t", "Para-choque traseiro", kRear, 2, true},
    {"saias", "Saias laterais", kSkirts, 2, true},
    {"vidro", "Vidro fumê", kTint, 3, true},
};
constexpr int kFirstGen = 3;

static const char* const kWheelFile[KIT_WHEELS] = {
    "va_roda_cinco", "va_roda_vdupla", "va_roda_multi", "va_roda_malha", "va_roda_prato", "va_roda_turbina",
    "va_roda_aco", "va_roda_estrela", "va_roda_seis", "va_roda_offroad", "va_roda_classica", "va_roda_aero"};
static const char* const kWheelName[KIT_WHEELS] = {
    "Cinco raios", "Raio duplo", "Multirraios", "Colmeia", "Prato fundo", "Turbina",
    "Aço com calota", "Estrela", "Seis raios", "Off-road", "Clássica cromada", "Aero"};
static void* g_wheel[KIT_WHEELS];

// ---------------------------------------------------------------- state
struct LibPart {
    void* atomic;            // in the library or generated clump
    void* geometry;
    void* prim[8]; int nPrim;   // materials painted with the car's colour 1
    void* sec[8];  int nSec;    // ... colour 2
};
struct Att { void* veh; void* atomic; void* node; uint8_t cat; LibPart* lib; };
struct GenPart { char name[24]; LibPart lp; };
struct GenLib { GenPart p[96]; int n; };
struct ModelKit { int8_t state; KitModel km; GenLib* gen; };   // state 0 not built, 1 built, -1 failed

static bool g_tried, g_loaded;
static void* g_lib;
static LibPart g_parts[kFirstGen][8];
static ModelKit g_model[256];
static Att g_att[512];
static int g_nAtt;

static void* ModelInfo(int id) { return (id >= 0 && id < 6500) ? Mem<void*>(kModelInfos + id * 4) : nullptr; }

// ---------------------------------------------------------------- loading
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
    for (int w = 0; w < KIT_WHEELS; w++) if (!_stricmp(name, kWheelFile[w])) g_wheel[w] = atomic;
    return atomic;
}

static void* CDECL_ GenAtomicCB(void* atomic, void* data) {
    GenLib* L = static_cast<GenLib*>(data);
    const char* name = AtomicName(atomic);
    if (!name || L->n >= 96) return atomic;
    GenPart& g = L->p[L->n++];
    snprintf(g.name, sizeof g.name, "%s", name);
    FillLib(g.lp, atomic);
    return atomic;
}

// the library: one try per session (no library = no spoilers/scoops/wheels; generated parts still work)
static bool Load() {
    if (g_tried) return g_loaded;
    g_tried = true;
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s\\pecas\\pecas.vadff", g_modDir);
    void* s = CallC<void*>(kStreamOpen, rwSTREAMFILENAME, rwSTREAMREAD, path);
    if (!s) { Log("pecas: nao abriu %s", path); return false; }
    if (CallC<int>(kStreamFindChunk, s, rwID_CLUMP, nullptr, nullptr)) g_lib = CallC<void*>(kClumpStreamRead, s);
    CallC(kStreamClose, s, nullptr);
    if (!g_lib) { Log("pecas: %s invalido", path); return false; }
    CallC(kClumpForAllAtomics, g_lib, (void*)LibAtomicCB, nullptr);
    int n = 0, total = 0, w = 0;
    for (int c = 0; c < kFirstGen; c++)
        for (int p = 0; p < kCats[c].n; p++) { total++; if (g_parts[c][p].atomic) n++; else Log("pecas: %s faltando", kCats[c].parts[p].file); }
    for (int i = 0; i < KIT_WHEELS; i++) if (g_wheel[i]) w++; else Log("pecas: %s faltando", kWheelFile[i]);
    Log("pecas: biblioteca com %d/%d pecas e %d/%d rodas", n, total, w, KIT_WHEELS);
    g_loaded = true;
    return true;
}

// parts of one car model, made the first time a car of that model asks
static ModelKit* Model(void* veh) {
    if (!veh || Fld<int>(veh, kVehClass) != 0) return nullptr;      // cars only
    int model = Fld<int16_t>(veh, O::ModelIndex);
    if (model <= 0 || model >= 256) return nullptr;
    ModelKit& mk = g_model[model];
    if (mk.state == 0) {
        mk.state = -1;
        Load();
        if (!KitGen_Build(model, veh, &mk.km)) return nullptr;
        if (mk.km.clump) {
            mk.gen = static_cast<GenLib*>(calloc(1, sizeof(GenLib)));
            if (mk.gen) CallC(kClumpForAllAtomics, mk.km.clump, (void*)GenAtomicCB, mk.gen);
        }
        mk.state = 1;
    }
    return mk.state > 0 ? &mk : nullptr;
}

static LibPart* Lib(const ModelKit& mk, const KitPiece& k) {
    if (!k.lib[0]) return k.cat < kFirstGen && g_parts[k.cat][k.part].atomic ? &g_parts[k.cat][k.part] : nullptr;
    if (!mk.gen) return nullptr;
    for (int i = 0; i < mk.gen->n; i++) if (!_stricmp(mk.gen->p[i].name, k.lib)) return &mk.gen->p[i].lp;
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
const char* Kit_WheelName(int i) { return kWheelName[i]; }
void* Kit_Wheel(int i) { return (i >= 0 && i < KIT_WHEELS && Load()) ? g_wheel[i] : nullptr; }
void* Kit_LibAtomic(int cat, int part) {
    return cat >= 0 && cat < kFirstGen && part >= 0 && part < kCats[cat].n && Load() ? g_parts[cat][part].atomic : nullptr;
}
bool Kit_PartDraped(int cat, int part) { return kCats[cat].parts[part].drape; }

const char* Kit_CatName(int cat) { return kCats[cat].label; }
int Kit_NumParts(int cat) { return kCats[cat].n; }
const char* Kit_PartName(int cat, int part) { return kCats[cat].parts[part].label; }
int Kit_PartPrice(int cat, int part) { return kCats[cat].parts[part].price; }

// every piece of the part must have its atomic
bool Kit_Fits(void* veh, int cat, int part) {
    ModelKit* mk = Model(veh);
    if (!mk) return false;
    int n = 0;
    for (int i = 0; i < mk->km.n; i++) {
        const KitPiece& k = mk->km.p[i];
        if (k.cat != cat || k.part != part) continue;
        if (!Lib(*mk, k)) return false;
        n++;
    }
    return n > 0;
}

int Kit_Count(void* veh, int cat) {
    int n = 0;
    for (int p = 0; p < kCats[cat].n; p++) if (Kit_Fits(veh, cat, p)) n++;
    return n;
}

// frame of the car by name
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

static int NodeIndex(const char* frame) {     // car node, 0 = root, -1 = find the frame by name
    static const char* const kNodes[20] = {"chassis_dummy", "wheel_rf_dummy", "wheel_rm_dummy", "wheel_rb_dummy",
        "wheel_lf_dummy", "wheel_lm_dummy", "wheel_lb_dummy", "bump_front_dummy", "bump_rear_dummy", "wing_rf_dummy",
        "wing_rr_dummy", "door_rf_dummy", "door_rr_dummy", "wing_lf_dummy", "wing_lr_dummy", "door_lf_dummy",
        "door_lr_dummy", "bonnet_dummy", "boot_dummy", "windscreen_dummy"};
    for (int i = 0; i < 20; i++) if (!_stricmp(frame, kNodes[i])) return i;
    return -1;
}

static bool AttachPiece(void* veh, void* clump, const ModelKit& mk, const KitPiece& k) {
    int ni = NodeIndex(k.frame);
    void* node = nullptr;
    if (ni == 0) node = Fld<void*>(clump, 4);
    else if (ni > 0) node = Fld<void*>(veh, kCarNodes + ni * 4);
    else {
        FindData d{k.frame, nullptr};
        FindFrameCB(Fld<void*>(clump, 4), &d);
        node = d.found;
    }
    LibPart* lp = Lib(mk, k);
    if (!node || !lp || g_nAtt >= 512) return false;
    void* atomic = CallC<void*>(kAtomicClone, lp->atomic);
    if (!atomic) return false;
    void* frame = CallC<void*>(kFrameCreate);
    if (!frame) { CallC(kAtomicDestroy, atomic); return false; }
    float* M = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(frame) + 0x10);   // modelling matrix
    memset(M, 0, 64);
    for (int r = 0; r < 4; r++) for (int c = 0; c < 3; c++) M[r * 4 + c] = k.m[r * 3 + c];
    CallC(kMatrixUpdate, M);
    CallC(kFrameAddChild, node, frame);
    CallC(kAtomicSetFrame, atomic, frame);
    CallC(kClumpAddAtomic, clump, atomic);
    // glass copies are drawn like the glass itself (the game's sorted translucent pass);
    // everything else through ours, which paints colour-1/2 materials per car
    void* cb = (void*)PartRenderCB;
    if (k.cat == KIT_CATS - 1) {
        void* src = nullptr;     // the windscreen is always drawn in the translucent pass
        void* ws = Fld<void*>(veh, kCarNodes + 19 * 4);
        if (ws) CallC(kFrameForAllObjects, ws, (void*)FirstAtomicCB, &src);
        if (!src) CallC(kFrameForAllObjects, node, (void*)FirstAtomicCB, &src);
        if (src && Fld<void*>(src, 0x48)) cb = Fld<void*>(src, 0x48);
    }
    CallC(kSetRenderCB, atomic, cb);
    CallC(kFrameUpdateObjects, frame);
    g_att[g_nAtt++] = Att{veh, atomic, ni == 0 ? nullptr : node, k.cat, lp};
    return true;
}

bool Kit_Set(void* veh, int cat, int part) {
    for (int i = 0; i < g_nAtt;)
        if (g_att[i].veh == veh && g_att[i].cat == cat) Detach(i); else i++;
    if (part < 0) return true;
    if (!Kit_Fits(veh, cat, part)) return false;
    void* clump = Fld<void*>(veh, kRwObject);
    ModelKit* mk = Model(veh);
    if (!clump || !mk) return false;
    int n = 0;
    for (int i = 0; i < mk->km.n; i++) {
        const KitPiece& k = mk->km.p[i];
        if (k.cat == cat && k.part == part && AttachPiece(veh, clump, *mk, k)) n++;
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
    int model = Fld<int16_t>(veh, O::ModelIndex);
    ModelKit* mk = Model(veh);
    char buf[256];
    int n = snprintf(buf, sizeof buf, "pecas: carro %d %s -", model, mk ? "gerado" : "sem pecas");
    for (int c = 0; c < KIT_CATS; c++) n += snprintf(buf + n, sizeof buf - n, " %s %d/%d", kCats[c].key, Kit_Count(veh, c), kCats[c].n);
    Log("%s (anexadas no total: %d)", buf, g_nAtt);
}
