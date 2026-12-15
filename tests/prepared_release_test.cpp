// When the shaders the workers made at load and no draw has taken are given back (runtime/prepared_release.h,
// MW2_PREPARED_RELEASE_SECONDS): after the time asked for, once, and only while the world is being drawn.
#include "prepared_release.h"

#include <cstdio>
#include <string>

namespace
{
    int g_failures = 0;

    void Check(bool ok, const std::string& what)
    {
        if (ok) return;
        g_failures++;
        std::printf("FAILED: %s\n", what.c_str());
    }
}

int main()
{
    using prepared_release::Due;
    constexpr int64_t kMinute = 60000;

    Check(!Due(0, 10 * kMinute, true, false), "0 seconds asked is never: they are kept for the run");
    Check(!Due(-1, 10 * kMinute, true, false), "a negative time is never either");
    Check(!Due(kMinute, kMinute - 1, true, false), "a millisecond before the time is up");
    Check(Due(kMinute, kMinute, true, false), "at the time asked");
    Check(Due(kMinute, 5 * kMinute, true, false), "past the time asked, if it has not been done");
    Check(!Due(kMinute, 5 * kMinute, true, true), "not twice in one run of play");
    Check(!Due(kMinute, 5 * kMinute, false, false), "not while the world is not being drawn (a menu, a load)");
    Check(!Due(kMinute, 0, true, false), "not the moment the world's frames begin");
    // The next run of play starts again from nothing: the renderer clears `done` and counts from the new start.
    Check(!Due(kMinute, 10, true, false), "a new run of play has not played for the time yet");
    Check(Due(kMinute, kMinute + 10, true, false), "and gives them back when it has");

    // The seconds asked for count on a device of whole pipelines alone: where pipelines are linked from libraries
    // the pool holds each program compiled, and the clock does not give it back.
    using prepared_release::AfterMs;
    Check(AfterMs(60, false) == kMinute, "a device of whole pipelines takes the seconds asked");
    Check(AfterMs(0, false) == 0 && !Due(AfterMs(0, false), 10 * kMinute, true, false), "and none asked is never");
    Check(AfterMs(60, true) == 0 && !Due(AfterMs(60, true), 10 * kMinute, true, false),
          "a device that links its pipelines from libraries keeps the pool whatever was asked");

    if (g_failures) std::printf("%d check%s failed\n", g_failures, g_failures == 1 ? "" : "s");
    else std::printf("ok\n");
    return g_failures ? 1 : 0;
}
