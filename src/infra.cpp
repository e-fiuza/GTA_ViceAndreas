// Logging, memory patching, config, basic game helpers.
#include "va.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>

static FILE* g_log;
static CRITICAL_SECTION g_logCs;

void LogInit(const char* path) {
    InitializeCriticalSection(&g_logCs);
    g_log = fopen(path, "w");
}

void Log(const char* fmt, ...) {
    if (!g_log) return;
    EnterCriticalSection(&g_logCs);
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_log, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
    LeaveCriticalSection(&g_logCs);
}

// ------------------------------------------------------------ patching
bool Unprotect(uintptr_t a, size_t n) {
    DWORD old;
    return VirtualProtect(reinterpret_cast<void*>(a), n, PAGE_EXECUTE_READWRITE, &old) != 0;
}

bool CheckBytes(uintptr_t a, const char* pat) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(a);
    const char* s = pat;
    int i = 0;
    while (*s) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (s[0] == '?') { s += 2; i++; continue; }
        unsigned v = strtoul(s, nullptr, 16);
        if (p[i] != (uint8_t)v) return false;
        s += 2; i++;
    }
    return true;
}

bool CheckFn(uintptr_t a, const char* pat) {
    if (CheckBytes(a, pat)) return true;
    if (Mem<uint8_t>(a) == 0xE9) {          // another mod (GInput, ...) jumps from here: call through it
        Log("funcao %08X ja tem hook de outro mod (E9 -> %08X) - chamando atraves dele", (unsigned)a,
            (unsigned)(a + 5 + Mem<int32_t>(a + 1)));
        return true;
    }
    Log("assinatura diferente em %08X", (unsigned)a);
    return false;
}

uintptr_t CallTarget(uintptr_t site) {
    uint8_t op = Mem<uint8_t>(site);
    if (op != 0xE8 && op != 0xE9) return 0;
    return site + 5 + Mem<int32_t>(site + 1);
}

static bool InExeText(uintptr_t a) { return a >= 0x401000 && a < 0x67E000; }

bool RedirectCall(uintptr_t site, void* target, uintptr_t* prev, const char* name) {
    if (Mem<uint8_t>(site) != 0xE8) {
        Log("HOOK FALHOU %s @%08X: byte %02X nao e CALL", name, (unsigned)site, Mem<uint8_t>(site));
        return false;
    }
    uintptr_t cur = CallTarget(site);
    if (!InExeText(cur))
        Log("hook %s @%08X: ja redirecionado por outro mod para %08X (encadeando)", name, (unsigned)site, (unsigned)cur);
    *prev = cur;
    if (!Unprotect(site, 5)) return false;
    Mem<int32_t>(site + 1) = (int32_t)(reinterpret_cast<uintptr_t>(target) - (site + 5));
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(site), 5);
    Log("hook %s @%08X OK (anterior %08X)", name, (unsigned)site, (unsigned)cur);
    return true;
}

bool WritePtr(uintptr_t a, uintptr_t v) {
    if (!Unprotect(a, 4)) return false;
    Mem<uintptr_t>(a) = v;
    return true;
}

// ------------------------------------------------------------ game helpers
void* PlayerPed() { return Mem<void*>(A::Players); }
void* PlayerVehicle() {
    void* p = PlayerPed();
    if (!p || !Fld<uint8_t>(p, O::InVehicle)) return nullptr;
    return Fld<void*>(p, O::PedVehicle);
}
bool OnMission() {
    int idx = Mem<int>(A::OnAMissionFlag);
    if (idx <= 0 || idx > 0x40000) return false;
    return Mem<int>(A::ScriptSpace + idx) != 0;
}
bool GamePaused() { return Mem<uint8_t>(A::UserPause) || Mem<uint8_t>(A::CodePause); }
uint32_t TimeMs() { return Mem<uint32_t>(A::TimeMs); }
float TimeStep() { return Mem<float>(A::TimeStep); }
CVector& EntPos(void* e) { return Fld<CVector>(e, O::Pos); }
void SetEntityHeading(void* e, float h) { CallT(A::SetHeading, (char*)e + 4, h); }
int EntState(void* e) { return Fld<uint8_t>(e, O::TypeState) >> 3; }

// ------------------------------------------------------------ config
Config g_cfg;

static bool IniBool(const char* ini, const char* sec, const char* key, bool def) {
    return GetPrivateProfileIntA(sec, key, def ? 1 : 0, ini) != 0;
}
static float IniFloat(const char* ini, const char* sec, const char* key, float def) {
    char buf[64], d[64];
    snprintf(d, sizeof d, "%g", def);
    GetPrivateProfileStringA(sec, key, d, buf, sizeof buf, ini);
    return (float)atof(buf);
}

void LoadConfig() {
    char ini[MAX_PATH];
    snprintf(ini, sizeof ini, "%s\\ViceAndreas.ini", g_modDir);
    Config& c = g_cfg;
    c.enabled        = IniBool(ini, "Geral", "Ativado", c.enabled);
    c.harness        = IniBool(ini, "Debug", "Harness", c.harness);
    c.showDebug      = IniBool(ini, "Debug", "MostrarInfo", c.showDebug);
    c.autoLoadSlot   = GetPrivateProfileIntA("Debug", "AutoCarregarSlot", 0, ini);
    c.pedDensity     = IniFloat(ini, "Ruas", "DensidadePedestres", c.pedDensity);
    c.carDensity     = IniFloat(ini, "Ruas", "DensidadeCarros", c.carDensity);
    c.bikeEnabled    = IniBool(ini, "Motos", "Ativado", c.bikeEnabled);
    c.bikeKnockOff   = IniFloat(ini, "Motos", "ImpactoParaCair", c.bikeKnockOff);
    c.stealthEnabled = IniBool(ini, "StealthKill", "Ativado", c.stealthEnabled);
    c.stealthRange   = IniFloat(ini, "StealthKill", "Alcance", c.stealthRange);
    c.reactAim       = IniBool(ini, "Reacoes", "GangueReageAMira", c.reactAim);
    c.reactAimMs     = GetPrivateProfileIntA("Reacoes", "TempoMiraMs", c.reactAimMs, ini);
    c.reactHelpers   = GetPrivateProfileIntA("Reacoes", "ParceirosQueAjudam", c.reactHelpers, ini);
    c.armPeds        = IniBool(ini, "Reacoes", "PedsArmados", c.armPeds);
    c.armGangChance  = GetPrivateProfileIntA("Reacoes", "ChanceArmaGangue", c.armGangChance, ini);
    c.armCriminalChance = GetPrivateProfileIntA("Reacoes", "ChanceArmaCriminoso", c.armCriminalChance, ini);
    c.armCivilianChance = GetPrivateProfileIntA("Reacoes", "ChanceArmaCivilDurao", c.armCivilianChance, ini);
    c.tuningEnabled  = IniBool(ini, "Tuning", "Ativado", c.tuningEnabled);
    c.priceMult      = IniFloat(ini, "Tuning", "MultiplicadorDePreco", c.priceMult);
    c.nitroEnabled   = IniBool(ini, "Nitro", "Ativado", c.nitroEnabled);
    c.nitroSeconds   = IniFloat(ini, "Nitro", "DuracaoSegundos", c.nitroSeconds);
    c.nitroForce     = IniFloat(ini, "Nitro", "Forca", c.nitroForce);
    c.nitroKey       = GetPrivateProfileIntA("Nitro", "TeclaExtra", c.nitroKey, ini);
    if (c.nitroSeconds < 1) c.nitroSeconds = 1;
    c.swimEnabled    = IniBool(ini, "Natacao", "Ativado", c.swimEnabled);
    c.breathSeconds  = IniFloat(ini, "Natacao", "FolegoSegundos", c.breathSeconds);
    c.climbEnabled   = IniBool(ini, "Natacao", "Escalada", c.climbEnabled);
    c.underwaterTint = IniBool(ini, "Natacao", "NeblinaSubaquatica", c.underwaterTint);
    c.swimFastKey    = GetPrivateProfileIntA("Natacao", "TeclaRapido", c.swimFastKey, ini);
    if (c.breathSeconds < 2) c.breathSeconds = 2;
    Log("config: harness=%d moto=%d(%.0f) stealth=%d(%.2f)", c.harness, c.bikeEnabled,
        c.bikeKnockOff, c.stealthEnabled, c.stealthRange);
}
