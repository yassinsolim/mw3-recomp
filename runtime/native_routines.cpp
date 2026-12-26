// The titles' hottest leaf routines, run as native code (native_routines.h
// has the bodies and what "the same" means for them).
//
// Which: in a profile of Call of Duty 4's campaign on a Retroid Pocket Flip 2
// its skinning, its sound's equaliser and its memcpy took 1.35 of the 13.9 ms
// of processor time a frame that recompiled code did. The app's hook wins over
// the game library's function without that being built again
// (docs/game-library.md).
//
// MW2_NATIVE_ROUTINES=0 runs the recompiled ones, to compare.
#include <cstdint>

#include "title.h"

#if defined(T_memcpy) || defined(T_R_SkinRigid) || defined(T_Eq_Process)
#include "env.h"
#include "native_routines.h"

#include <ppc_recomp_shared.h>

namespace
{
    bool Native()
    {
        static const bool on = env::Number("MW2_NATIVE_ROUTINES", 1) != 0;
        return on;
    }
}

#ifdef T_memcpy
// memcpy(r3 to, r4 from, r5 bytes), which returns r3.
GUEST_HOOK(T_memcpy)
{
    if (!Native() || !native::Copy(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32)) GUEST_ORIG(T_memcpy)(ctx, base);
}
#endif

#ifdef T_R_SkinRigid
namespace
{
    constexpr native::SkinConstants kSkin = T_R_SKIN_CONSTANTS;

    // (r3 vertices, r4 bones, r5 count, r6 matrices, r7 out). The last vertex
    // is left to the recompiled routine, so that every register it leaves
    // behind is what it was.
    template <bool Blended>
    void SkinAllButLast(PPCContext& ctx, uint8_t* base)
    {
        const uint32_t count = ctx.r5.u32;
        if (count < 2 || !Native() || !native::SkinConstantsHold(base, kSkin, Blended)) return;
        ctx.fpscr.enableFlushMode();
        native::Skin<Blended>(base, kSkin, ctx.r3.u32, ctx.r4.u32, ctx.r6.u32, count - 1, ctx.r7.u32);
        ctx.r3.u64 += uint64_t(count - 1) * 32;
        ctx.r4.u64 += uint64_t(count - 1) * (Blended ? 6 : 2);
        ctx.r7.u64 += uint64_t(count - 1) * 32;
        ctx.r5.u64 = 1;
    }
}

GUEST_HOOK(T_R_SkinRigid)
{
    SkinAllButLast<false>(ctx, base);
    GUEST_ORIG(T_R_SkinRigid)(ctx, base);
}

GUEST_HOOK(T_R_SkinBlended)
{
    SkinAllButLast<true>(ctx, base);
    GUEST_ORIG(T_R_SkinBlended)(ctx, base);
}
#endif

#ifdef T_Eq_Process
// The effect's Process(r3 this, r4 the frame's interface, 8 into its object):
// the object has the channels in the byte at +21 and the samples at +28.
GUEST_HOOK(T_Eq_Process)
{
    const uint32_t equaliser = ctx.r3.u32, frame = ctx.r4.u32 - 8;
    const uint32_t channels = ctx.r4.u32 ? base[frame + 21] : ~0u;
    const uint32_t samples = ctx.r4.u32 ? native::Load32(base, frame + 28) : 0;
    const uint32_t bytes = channels * native::kEqualiserSamples * 4;
    if (!Native() || channels > native::kEqualiserChannels
        || (samples < equaliser + native::kEqualiserBytes && equaliser < samples + bytes))
    {
        GUEST_ORIG(T_Eq_Process)(ctx, base);
        return;
    }
    ctx.fpscr.disableFlushMode();
    native::Equalise(base, equaliser, samples, channels, native::LoadFloat(base, T_DATA_EqSilence));
    ctx.r3.u64 = 0;
}
#endif
#endif
