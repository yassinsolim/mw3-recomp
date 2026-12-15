// The field of view's hooks (runtime/field_of_view.cpp) of Modern Warfare 2's
// multiplayer, the disc's executable (its block of runtime/title.h): no
// CG_CalcFov, the aim state in a register, and a turn rate's factor that the
// title keeps against 65 degrees alone, with no cg_fovScale in it. Against
// stand-ins for the title's three functions that do what the title's are
// derived to do:
//
//   the view's angle is the title's times cg_fovScale times MW2_FOV / 65, and
//   the distance culls' zoom is divided by MW2_FOV / 65;
//   from the hip the pad's turn rate factor (state + 288) is the console's at
//   any view: 1 on the whole screen, and in split screen (cg_fovScale 0.75)
//   the 0.71 the console has there, which a hip read as 32.5 degrees made
//   9.5% slower at a view of 100;
//   down a sight it is that view's against the hip's;
//   the second factor (state + 292) is left as the title keeps it;
//   cg_fovScale's setting not made yet counts as 1, and the console's 65
//   changes nothing.
//
// The guest's memory is reserved here and only the pages the hooks touch have
// memory behind them. No game code or data is involved.
#include <ppc_recomp_shared.h>
#include "title.h"
#include "live_options.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace
{
    constexpr double kRadians = 3.14159265358979323846 / 180.0;
    constexpr uint32_t kState = 0x40000000u;         // where the test keeps the one client's aim state
    constexpr uint32_t kFovScaleSetting = 0x40010000u;  // and cg_fovScale's setting
    constexpr uint32_t kSecondFactor = 292u;
    constexpr float kTurnRatePerTangent = 2.0929139f;   // one over tan(32.5 degrees) * 0.75

    uint8_t* g_base;
    double g_titleAngle = 65.0;     // cg_fov, or the weapon's while aiming

    void Commit(uint32_t address, uint32_t size)
    {
        const uint32_t from = address & ~0xFFFFu;
        const uint32_t bytes = ((address + size + 0xFFFFu) & ~0xFFFFu) - from;
#ifdef _WIN32
        assert(VirtualAlloc(g_base + from, bytes, MEM_COMMIT, PAGE_READWRITE));
#else
        (void)from; (void)bytes;    // the whole space is mapped without reserve
#endif
    }

    float Real(uint32_t address)
    {
        const uint32_t bits = PpcLoad32(g_base, address);
        float value;
        std::memcpy(&value, &bits, 4);
        return value;
    }

    void Store(uint32_t address, float value)
    {
        uint32_t bits;
        std::memcpy(&bits, &value, 4);
        PpcStore32(g_base, address, bits);
    }

    bool Near(double a, double b) { return std::fabs(a - b) < 1e-4; }

    double Tangent(double angle) { return std::tan(angle * 0.5 * kRadians); }

    // cg_fovScale as the scripts write it: 1, or 0.75 in split screen.
    double FovScale()
    {
        const uint32_t setting = PpcLoad32(g_base, T_DATA_CgFovScaleDvar);
        return setting ? Real(setting + T_DVAR_REAL) : 1.0;
    }
}

// The hooks under test.
PPC_FUNC(GUEST_FUNC(T_CG_ViewFov));
PPC_FUNC(GUEST_FUNC(T_CG_CullZoom));
PPC_FUNC(GUEST_FUNC(T_AimAssist_FovScale));

// The title's: the view's angle of a client, times cg_fovScale.
PPC_FUNC_IMPL(GUEST_ORIG(T_CG_ViewFov))
{
    (void)base;
    ctx.f1.f64 = g_titleAngle * FovScale();
}

// The title's: the zoom the distance culls take from the view, 1 here.
PPC_FUNC_IMPL(GUEST_ORIG(T_CG_CullZoom))
{
    (void)base;
    ctx.f1.f64 = 1.0;
}

// The title's: (aim state, tan(half the view's height)), which keeps the turn
// rate's factor, the tangent times one constant, and the second factor,
// tan(cg_fov / 2) over the tangent (sub_820F44A8).
PPC_FUNC_IMPL(GUEST_ORIG(T_AimAssist_FovScale))
{
    (void)base;
    const uint32_t state = ctx.r3.u32;
    Store(state + T_AIM_TURN_RATE_SCALE, float(ctx.f1.f64) * kTurnRatePerTangent);
    Store(state + kSecondFactor, float(Tangent(65.0) * 0.75 / ctx.f1.f64));
}

namespace
{
    // One frame of the client: the view is set and the aim assist updated
    // with the tangent of half its height. Answers the angle the view was
    // drawn at.
    double Frame()
    {
        PPCContext view;
        GUEST_FUNC(T_CG_ViewFov)(view, g_base);
        const double angle = view.f1.f64;

        PPCContext aim;
        aim.r3.u32 = kState;
        aim.f1.f64 = Tangent(angle) * 0.75;
        GUEST_FUNC(T_AimAssist_FovScale)(aim, g_base);
        return angle;
    }

    double TurnRate() { return Real(kState + T_AIM_TURN_RATE_SCALE); }
}

int main()
{
#ifdef _WIN32
    g_base = static_cast<uint8_t*>(VirtualAlloc(nullptr, 1ull << 32, MEM_RESERVE, PAGE_READWRITE));
#else
    g_base = static_cast<uint8_t*>(mmap(nullptr, 1ull << 32, PROT_READ | PROT_WRITE,
                                        MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
#endif
    assert(g_base && g_base != reinterpret_cast<uint8_t*>(-1));
    Commit(T_DATA_CgFovScaleDvar, 4);
    Commit(kFovScaleSetting, 16);
    Commit(kState, 512);
    PpcStore32(g_base, T_DATA_CgFovScaleDvar, kFovScaleSetting);
    Store(kFovScaleSetting + T_DVAR_REAL, 1.0f);

    // MW2_FOV=100, read at the first hook.
#ifdef _WIN32
    _putenv("MW2_FOV=100");
#else
    setenv("MW2_FOV", "100", 1);
#endif

    // The whole screen, from the hip: the view is 100 and the turn rate the
    // console's 1; the second factor is the title's own, the console's view
    // over this one.
    g_titleAngle = 65.0;
    assert(Near(Frame(), 100.0));
    assert(Near(TurnRate(), 1.0));
    assert(Near(Real(kState + kSecondFactor), Tangent(65.0) / Tangent(100.0)));
    PPCContext cull;
    GUEST_FUNC(T_CG_CullZoom)(cull, g_base);
    assert(Near(cull.f1.f64, 65.0 / 100.0));

    // Down a sight of 40 degrees the view is 40 * 100 / 65, and the factor
    // is that view's against the hip's 100: less than 1.
    g_titleAngle = 40.0;
    const double sight = 40.0 * 100.0 / 65.0;
    assert(Near(Frame(), sight));
    assert(Near(TurnRate(), Tangent(sight) / Tangent(100.0)));

    // Split screen: cg_fovScale 0.75, the hip's view 48.75 * 100 / 65 = 75,
    // and the turn rate the console's split-screen one, tan(48.75 / 2) over
    // tan(65 / 2), 0.71 -- not the 0.64 a hip of 32.5 degrees gave.
    Store(kFovScaleSetting + T_DVAR_REAL, 0.75f);
    g_titleAngle = 65.0;
    assert(Near(Frame(), 75.0));
    const double splitHip = Tangent(48.75) / Tangent(65.0);
    assert(Near(TurnRate(), splitHip));
    // ...and down a sight there, that view's against the split hip's 75.
    g_titleAngle = 40.0;
    const double splitSight = 40.0 * 0.75 * 100.0 / 65.0;
    assert(Near(Frame(), splitSight));
    assert(Near(TurnRate(), Tangent(splitSight) / Tangent(75.0) * splitHip));

    // cg_fovScale's setting not made yet: the whole screen's hip.
    PpcStore32(g_base, T_DATA_CgFovScaleDvar, 0);
    g_titleAngle = 65.0;
    assert(Near(Frame(), 100.0));
    assert(Near(TurnRate(), 1.0));

    // The console's 65: nothing is changed, in split screen either.
    PpcStore32(g_base, T_DATA_CgFovScaleDvar, kFovScaleSetting);
    assert(live::SetFieldOfView(65.0));
    assert(Near(Frame(), 48.75));
    assert(Near(TurnRate(), splitHip));

    std::puts("field of view (MW2 multiplayer): ok");
    return 0;
}
