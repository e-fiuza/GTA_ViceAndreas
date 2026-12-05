// Fewer bike falls (San Andreas is much more forgiving than VC).
// CBike::VehicleDamage compares the collision impulse against a constant
// 75.0 (0x6D7950) at 0x614BC0 and knocks the rider off above it. We point
// that fcomp at our own float and set it per call: higher only when the
// player is the rider. Other causes (shots, tyre burst, water, jacking)
// are untouched.
#include "va.h"

static float g_threshold = 75.0f;
static uintptr_t g_prevVehicleDamage;
static constexpr uintptr_t kCallSite = 0x60F7E1;   // call CBike::VehicleDamage (from ProcessControl)
static constexpr uintptr_t kFcomp = 0x614BC0;      // D8 1D <ptr 0x6D7950>

static void THISCALL hk_VehicleDamage(void* bike) {
    void* drv = Fld<void*>(bike, O::Driver);
    bool player = drv && drv == PlayerPed();
    g_threshold = player ? g_cfg.bikeKnockOff : 75.0f;
    float impulse = Fld<float>(bike, 0x104);          // CPhysical::m_fDamageImpulse
    CallT(g_prevVehicleDamage, bike);
    if (player && g_cfg.harness && impulse > 5.0f)
        Log("moto: impacto %.0f, jogador %s", impulse,
            Fld<void*>(bike, O::Driver) == drv ? "continua na moto" : "caiu");
}

void Bikes_Init() {
    if (!CheckBytes(kFcomp, "D8 1D 50 79 6D 00")) {
        Log("motos: bytes em %08X diferentes - desligado", (unsigned)kFcomp);
        return;
    }
    if (!RedirectCall(kCallSite, (void*)hk_VehicleDamage, &g_prevVehicleDamage, "CBike::VehicleDamage"))
        return;
    WritePtr(kFcomp + 2, reinterpret_cast<uintptr_t>(&g_threshold));
    Log("motos: limiar de queda do jogador = %.0f (padrao 75)", g_cfg.bikeKnockOff);
}
