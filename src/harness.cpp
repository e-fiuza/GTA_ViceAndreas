// Debug-only test harness. Only active with [Debug] Harness=1.
// Each line of <mod>\ViceAndreas_cmd.txt is executed once, then the file is
// deleted. Results go to ViceAndreas.log.
#include "va.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

void Stealth_HarnessTest(const char* args);

static bool LoadModelNow(int id) {
    CallC(A::RequestModel, id, 0);
    CallC(A::LoadAllRequested, false);
    return true;
}

static void Teleport(float x, float y, float z) {
    void* veh = PlayerVehicle();
    void* e = veh ? veh : PlayerPed();
    uintptr_t fn = Mem<uintptr_t>(Mem<uintptr_t>((uintptr_t)e) + 11 * 4);   // CEntity::Teleport
    CallT(fn, e, x, y, z);
}

static void* g_lastSpawn;   // "drive" prefers the vehicle "car"/"bike" just made

static void* SpawnVehicle(int id, bool bike) {
    if (id < 130 || id > 236) { Log("harness: modelo de veiculo invalido %d", id); return nullptr; }
    LoadModelNow(id);
    void* p = PlayerPed();
    CVector pp = EntPos(p);
    CVector f = Fld<CVector>(p, O::Fwd);
    CVector pos = {pp.x + f.x * 5.0f, pp.y + f.y * 5.0f, pp.z + 1.0f};
    void* mem = CallC<void*>(A::VehicleNew, bike ? 0x4EC : 0x5DC);
    if (!mem) { Log("harness: pool de veiculos cheio"); return nullptr; }
    CallT(bike ? A::CBike_ctor : A::CAutomobile_ctor, mem, id, (uint8_t)1);
    EntPos(mem) = pos;
    float heading = Fld<float>(p, O::Heading) + 1.5708f;
    SetEntityHeading(mem, heading);
    uint8_t& ts = Fld<uint8_t>(mem, O::TypeState);
    ts = (ts & 7) | (4 << 3);                 // STATUS_ABANDONED
    Fld<int>(mem, O::DoorLock) = 1;           // unlocked
    CallC(A::ClearSpaceForMission, (const CVector*)&pos, mem);
    CallC(A::WorldAdd, mem);
    Log("harness: veiculo %d criado em %.1f %.1f %.1f (%p)", id, pos.x, pos.y, pos.z, mem);
    g_lastSpawn = mem;
    return mem;
}

static void GiveWeapon(int type, int ammo) {
    void* info = CallC<void*>(A::GetWeaponInfo, type);
    int model = info ? Fld<int>(info, 0x54) : -1;
    if (model > 0) LoadModelNow(model);
    CallT(A::GiveWeapon, PlayerPed(), type, (unsigned)ammo, true);
    CallT(A::SetCurrentWeaponType, PlayerPed(), type);
    Log("harness: arma %d (modelo %d) municao %d", type, model, ammo);
}

static void DumpPos() {
    void* p = PlayerPed();
    CVector v = EntPos(p);
    void* veh = PlayerVehicle();
    Log("pos: %.2f %.2f %.2f heading %.2f vida %.0f colete %.0f estado %d arma %d veiculo %p(modelo %d) missao %d",
        v.x, v.y, v.z, Fld<float>(p, O::Heading), Fld<float>(p, O::Health), Fld<float>(p, O::Armour),
        Fld<int>(p, O::PedState), Fld<uint8_t>(p, O::CurWeapon), veh,
        veh ? Fld<int16_t>(veh, O::ModelIndex) : -1, OnMission() ? 1 : 0);
}

static void Count() {
    void* p = PlayerPed();
    CVector pp = EntPos(p);
    int peds = 0, nearPeds = 0, cars = 0, nearCars = 0;
    ForEachPed([&](void* e) {
        peds++;
        CVector v = EntPos(e);
        if (hypotf(v.x - pp.x, v.y - pp.y) < 80) nearPeds++;
    });
    ForEachVehicle([&](void* e) {
        cars++;
        CVector v = EntPos(e);
        if (hypotf(v.x - pp.x, v.y - pp.y) < 120) nearCars++;
    });
    Log("contagem: peds %d (perto %d)  veiculos %d (perto %d)  maxPeds %d maxCarros %d densPed %.2f densCarro %.2f",
        peds, nearPeds, cars, nearCars, Mem<int>(0x694DC8), Mem<int>(0x686FCC), Mem<float>(0x694DC0),
        Mem<float>(0x686FC8));
}

static void Exec(char* line) {
    char* nl = strpbrk(line, "\r\n"); if (nl) *nl = 0;
    if ((uint8_t)line[0] == 0xEF && (uint8_t)line[1] == 0xBB && (uint8_t)line[2] == 0xBF) line += 3;  // UTF-8 BOM
    while (*line == ' ') line++;
    if (!*line || *line == '#') return;
    Log("> %s", line);
    char cmd[32] = {0};
    sscanf(line, "%31s", cmd);
    const char* args = line + strlen(cmd);
    while (*args == ' ') args++;
    float a = 0, b = 0, c = 0, d = 0;
    int n = sscanf(args, "%f %f %f %f", &a, &b, &c, &d);
    void* p = PlayerPed();

    if (!strcmp(cmd, "pos")) DumpPos();
    else if (!strcmp(cmd, "tp") && n >= 3) { Teleport(a, b, c); if (n >= 4) SetEntityHeading(p, d); DumpPos(); }
    else if (!strcmp(cmd, "car") && n >= 1) SpawnVehicle((int)a, false);
    else if (!strcmp(cmd, "bike") && n >= 1) SpawnVehicle((int)a, true);
    else if (!strcmp(cmd, "weapon") && n >= 1) GiveWeapon((int)a, n >= 2 ? (int)b : 100);
    else if (!strcmp(cmd, "health") && n >= 1) Fld<float>(p, O::Health) = a;
    else if (!strcmp(cmd, "money") && n >= 1) Mem<int>(A::Players + 0xA0) = (int)a;
    else if (!strcmp(cmd, "hora") && n >= 1) {        // hora H [M]: set the game clock (CClock::SetGameClock)
        if (CheckFn(0x487160, "8B 4C 24 08 A1 2C 4B 97 00")) {
            CallC(0x487160, (uint8_t)a, (uint8_t)(n >= 2 ? b : 0));
            Log("harness: hora %02d:%02d", (int)a, n >= 2 ? (int)b : 0);
        } else Log("harness: SetGameClock nao confere");
    }
    else if (!strcmp(cmd, "count")) Count();
    else if (!strcmp(cmd, "frames")) { extern int g_nProcess, g_nRender; Log("frames: process %d render %d", g_nProcess, g_nRender); }
    else if (!strcmp(cmd, "msg")) ShowNotice(args, 8000);
    else if (!strcmp(cmd, "debug") && n >= 1) g_cfg.showDebug = a != 0;
    else if (!strcmp(cmd, "peek") && *args) {
        uintptr_t addr = strtoul(args, nullptr, 16);
        Log("peek %08X: %08X (%f)", (unsigned)addr, Mem<uint32_t>(addr), Mem<float>(addr));
    }
    else if (!strcmp(cmd, "drive")) {                 // get into the nearest vehicle as driver
        void* best = nullptr; float bd = 12.0f;
        CVector pp = EntPos(p);
        void* cur = PlayerVehicle();
        ForEachVehicle([&](void* v) {
            if (v == cur) return;
            CVector q = EntPos(v);
            float dd = hypotf(q.x - pp.x, q.y - pp.y);
            if (v == g_lastSpawn && dd < 12.0f) { bd = -1; best = v; }   // still in the pool and close
            if (dd < bd) { bd = dd; best = v; }
        });
        if (best && strstr(args, "warp")) {           // drive warp: straight into the seat (bikes too)
            CallT(0x521F10, p, 18 /*ENTER_CAR_AS_DRIVER*/, best);
            CallT(0x4EF8B0, p, best);                    // CPed::WarpPedIntoCar
        } else if (best) CallT(0x521F10, p, 18 /*ENTER_CAR_AS_DRIVER*/, best);
        Log("harness: entrar em %p (%.1fm)", best, bd);
    }
    else if (!strcmp(cmd, "exit")) {                  // leave the current vehicle
        void* v = PlayerVehicle();
        if (v) CallT(0x521F10, p, 16 /*LEAVE_CAR*/, v);
        Log("harness: sair de %p", v);
    }
    else if (!strcmp(cmd, "push") && n >= 1) {        // launch the player's vehicle forward (m/frame)
        void* v = PlayerVehicle();
        if (v) {
            CVector f = Fld<CVector>(v, O::Fwd);
            Fld<CVector>(v, O::MoveSpeed) = CVector{f.x * a, f.y * a, f.z * a};
        }
        Log("harness: empurrao %.2f em %p", a, v);
    }
    else if (!strcmp(cmd, "stealth")) Stealth_HarnessTest(args);
    else if (!strcmp(cmd, "react")) { void Reactions_HarnessTest(const char*); Reactions_HarnessTest(args); }
    else if (!strcmp(cmd, "tune")) { void Tuning_HarnessTest(const char*); Tuning_HarnessTest(args); }
    else if (!strcmp(cmd, "anim")) {                  // anim <name|index> [speed] | anim stop
        if (!strncmp(args, "stop", 4)) { Anim_StopAll(p); Log("anim: paradas"); }
        else if (!strncmp(args, "list", 4)) { void Anim_Log(void*); Anim_Log(p); }
        else {
            char nm[64] = {0};
            float sp = 1.0f;
            sscanf(args, "%63s %f", nm, &sp);
            int idx = -1;
            for (int i = 0; i < VA_ANIM_COUNT; i++) if (!_stricmp(Anim_Name(i), nm)) idx = i;
            if (idx < 0 && nm[0] >= '0' && nm[0] <= '9') idx = atoi(nm);
            void* as = Anim_Play(p, idx, 4.0f, sp, true);
            Log("anim: %s (%d) -> %p, duracao %.2f", Anim_Name(idx), idx, as, Anim_Duration(idx));
        }
    }
    else if (!strcmp(cmd, "swim")) { void Swim_HarnessTest(const char*); Swim_HarnessTest(args); }
    else if (!strcmp(cmd, "kit")) { void Kit_HarnessTest(const char*); Kit_HarnessTest(args); }
    else if (!strcmp(cmd, "climb")) { void Climb_HarnessTest(const char*); Climb_HarnessTest(args); }
    else Log("comando desconhecido: %s", cmd);
}

void Harness_Frame() {
    static DWORD last;
    DWORD now = GetTickCount();
    if (now - last < 250) return;
    last = now;
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s\\ViceAndreas_cmd.txt", g_modDir);
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return;
    FILE* f = fopen(path, "r");
    if (!f) return;
    char lines[32][256];
    int count = 0;
    while (count < 32 && fgets(lines[count], 256, f)) count++;
    fclose(f);
    DeleteFileA(path);
    for (int i = 0; i < count; i++) Exec(lines[i]);
}
