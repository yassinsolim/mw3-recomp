// The back end sleeps where it waits for the frame it presented to be shown (runtime/swap_wait.cpp).
//
// After a present the title's back end goes round the wait-and-help loop with T_R_SwapsDone for its
// predicate, and nothing in the loop is a system call: with the title's polls and yields asleep the
// back end still took 93 to 95% of a core in a menu. What the hook does with a "not yet" is a yield of
// the kind kernel::Yield counts -- the second within 50 us sleeps, as long as the title's other waits
// do, and not at all where those are awake (waits::YieldSleepUs).
//
// Here the real hook is compiled against a fake guest and the loop is this test's own: run with the
// sleeping wait off (as the Thor has it) the rounds come as fast as the processor takes them and
// nothing sleeps; with it on (MW2_YIELD_SLEEP_US, as a K56 has it) the first "not yet" is a plain
// yield and every one that follows as fast as it sleeps, and a "shown" (the predicate's 1) never
// yields, sleeping wait or not. Synthetic data only; no game code or data is involved.
#include "tests/fake_guest.h"
#include "runtime/busy_waits.h"
#include "runtime/spin_counts.h"
#include "runtime/title.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>

#ifndef T_R_SwapsDone
#error "this executable's table names no present check (runtime/title.h)"
#endif

// The thread label kernel::Yield records its sleeps under (spin_counts.h): the title's back end.
namespace crash
{
    const char* CurrentThreadName() { return "Back End 1"; }
}

namespace
{
    using Clock = std::chrono::steady_clock;

    std::atomic<uint64_t> g_asks{ 0 };
    std::atomic<int> g_done{ 0 };       // the predicate's answer: the frame has been shown (1) or not (0)
}

// The hooks, as the runtime defines them.
PPC_FUNC(GUEST_FUNC(T_R_SwapsDone));

// The title's own predicate: the count of presents not shown yet, read out of the D3D device. Here the
// test's: `g_done` says whether the frame has been shown.
PPC_FUNC_IMPL(GUEST_ORIG(T_R_SwapsDone))
{
    g_asks.fetch_add(1);
    ctx.r3.u64 = g_done.load() ? 1 : 0;
}

namespace
{
    // One round of the wait-and-help loop: ask the predicate.
    void Round()
    {
        PPCContext ctx{};
        GUEST_FUNC(T_R_SwapsDone)(ctx, guest::Base());
    }

    // Rounds, back to back, until the condition holds or the time is out.
    template <class Condition>
    bool Within(Condition condition, int milliseconds = 3000)
    {
        const auto end = Clock::now() + std::chrono::milliseconds(milliseconds);
        while (Clock::now() < end)
        {
            if (condition()) return true;
            Round();
        }
        return condition();
    }
}

int main(int argc, char** argv)
{
    const bool sleeping = argc > 1 && std::strcmp(argv[1], "sleeping") == 0;
    // Decided before the first round: the sleeping wait (200 us, as a K56's) or none.
    if (sleeping)
    {
#ifdef _WIN32
        _putenv_s("MW2_YIELD_SLEEP_US", "200");
#else
        setenv("MW2_YIELD_SLEEP_US", "200", 1);
#endif
    }
    assert(waits::YieldSleepUs() == (sleeping ? 200u : 0u));
    std::printf("swap wait: the predicate asked round and round, the sleeping wait %s\n",
                sleeping ? "200 us" : "off");

    // The frame not shown: with the sleeping wait off the hook leaves the loop to the title, and
    // nothing sleeps, in a hundred thousand rounds as fast as the processor takes them. With it on,
    // the rounds that come within 50 us of the last yield sleep, which is every one after the first:
    // a few hundred of those, because a sleep is as long as the system makes it -- 200 us asked for is
    // 0.25 ms on Linux and 1 to 15.6 ms on Windows, where a hundred thousand took up to 26 minutes
    // and the test was ended by its time limit.
    const int rounds = sleeping ? 300 : 100000;
    g_done.store(0);
    for (int i = 0; i < rounds; i++) Round();
    assert(g_asks.load() == uint64_t(rounds) && "the hook asks the predicate every round");
    const uint64_t slept = spins::Count(spins::kSlept);
    if (sleeping) assert(slept > 0 && slept < uint64_t(rounds) && "the first not-yet yields and the ones right after it sleep");
    else assert(slept == 0 && "no sleep where the title's waits are awake");

    // A frame shown: the hook does nothing with it, sleeping wait or not.
    g_done.store(1);
    for (int i = 0; i < 1000; i++) Round();
    const uint64_t shownAt = spins::Count(spins::kSlept);
    if (!sleeping) assert(shownAt == 0 && "a shown frame is not yielded for");

    if (sleeping)
    {
        // Not yet, with the sleeping wait on. Nothing has yielded since the rounds above: every
        // "not yet" here comes within 50 us of the last and sleeps, as the title's other yields do.
        g_done.store(0);
        assert(Within([&] { return spins::Count(spins::kSlept) > shownAt; }) &&
               "a not-yet within 50 us of the last sleeps");

        // A frame shown still asks nothing of the kernel's yields.
        g_done.store(1);
        const uint64_t at = spins::Count(spins::kSlept);
        for (int i = 0; i < 1000; i++) Round();
        assert(spins::Count(spins::kSlept) == at && "a shown frame is not yielded for, sleeping wait or not");
    }
    std::printf("swap wait: ok\n");
    return 0;
}
