// The back end sleeps where it waits for the frame it presented to be shown (Black Ops III).
//
// After a present the back end goes round the title's wait-and-help loop (the zombies' sub_826A8818: ask the
// predicate, hand in or take a piece of the D3D device's work, ask again) with T_R_SwapsDone for its predicate,
// which reads the count of presents not shown yet out of the D3D device. Nothing in the loop is a system call, so
// none of the waits busy_waits.h answers for is reached from it: with the title's polls and yields asleep the back
// end still took 93 to 95% of an AYN Thor's core in a menu of 72 draws.
//
// Black Ops II has the same loop (the campaign's sub_823B4918) and the same predicate, and took 87% of a core
// there in Angola, 60 frames a second both ways.
//
// Black Ops asks the same predicate in both executables (the campaign's sub_825AF918, multiplayer's sub_826140D0),
// inside its wait for jobs after a present.
//
// A "not yet" is a yield of the kind kernel::Yield counts: the second within 50 us sleeps, as long as the title's
// other waits do, and not at all where those are awake (waits::YieldSleepUs). The loop looks for work between two
// sleeps as it did between two spins.
#include <ppc_recomp_shared.h>
#include "title.h"
#include "busy_waits.h"
#include "guest.h"
#include "kernel/objects.h"

#ifdef T_R_SwapsDone
GUEST_HOOK(T_R_SwapsDone)
{
    GUEST_ORIG(T_R_SwapsDone)(ctx, base);
    if (!ctx.r3.u32 && waits::YieldSleepUs()) kernel::Yield();
}
#endif
