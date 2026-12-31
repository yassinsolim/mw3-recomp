// What the texture cache lets go of past its budget (runtime/gpu/vulkan/texture_eviction.h) and how large the
// staging of its uploads is (runtime/gpu/vulkan/staging_size.h).
#include "gpu/vulkan/staging_size.h"
#include "gpu/vulkan/texture_eviction.h"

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

    constexpr uint64_t kMB = 1ull << 20;
    using Ids = std::vector<uint64_t>;

    void Eviction()
    {
        using vk::eviction::Choose;
        // Bound at 100, 900, 500 and 990; the frame is 1000.
        const std::vector<vk::eviction::Candidate> held = {
            { 100, 1, 10 }, { 900, 2, 10 }, { 500, 3, 10 }, { 990, 4, 10 } };
        Check(Choose(held, 1000, 40, 40, 32).empty(), "at the target nothing goes");
        Check(Choose(held, 1000, 40, 35, 32) == Ids{ 1 }, "the one bound longest ago goes first, and no more than needed");
        Check(Choose(held, 1000, 40, 20, 32) == Ids{ 1, 3 }, "then the next oldest, whatever their order in the cache");
        Check(Choose(held, 1000, 40, 0, 32) == Ids{ 1, 3, 2 }, "one bound within the grace stays though the target is not met");
        Check(Choose(held, 1000, 40, 0, 10) == Ids{ 1, 3, 2, 4 }, "at the grace exactly it may go");
        Check(Choose({ { 5, 9, 1 }, { 5, 2, 1 } }, 100, 2, 1, 32) == Ids{ 2 }, "of two as old, the lower id");
        Check(Choose({}, 1000, 40, 0, 32).empty(), "nothing the cache may release (all borrowed or pinned)");
    }

    void Staging()
    {
        using namespace vk::staging;
        {
            Size size;
            Check(size.Next(0, 0, false, false) == kLeast, "a slot starts with the least");
            Check(size.Next(8 * kMB, 40 * kMB, true, false) == 40 * kMB, "an overflow grows it to what was asked");
            Check(size.Next(40 * kMB, 41 * kMB, true, false) == 80 * kMB, "and at least doubles it");
            Check(size.Next(200 * kMB, 900 * kMB, true, false) == kMost, "and never past the most");
        }
        {
            // A load took it to 256 MB; play asks for 5 MB a submission.
            Size size;
            uint64_t now = size.Next(128 * kMB, 200 * kMB, true, false);
            uint32_t uses = 0;
            while (now == kMost && uses < 10 * kWindow) { now = size.Next(now, 5 * kMB, false, false); uses++; }
            Check(uses == kWindow, "it is kept for a window of play");
            Check(now == 10 * kMB, "then twice what the busiest submission of the window asked for");
            for (uint32_t n = 0; n < 3 * kWindow; n++) now = size.Next(now, 5 * kMB, false, false);
            Check(now == 10 * kMB, "and stays there: the same play does not make it again and again");
        }
        {
            Size size;
            uint64_t now = 64 * kMB;
            for (uint32_t n = 0; n < 4 * kWindow; n++) now = size.Next(now, n % 200 ? kMB : 40 * kMB, false, false);
            Check(now == 64 * kMB, "a burst inside every window keeps it");
        }
        {
            Size size;
            size.Next(256 * kMB, 3 * kMB, false, false);
            Check(size.Next(256 * kMB, 2 * kMB, false, true) == kLeast, "short of memory it does not wait for the window");
            Check(size.Next(8 * kMB, 0, false, true) == 8 * kMB, "nor goes under the least");
            Check(size.Next(64 * kMB, 60 * kMB, false, true) == 64 * kMB, "nor under what is in use");
            // Trim and overflow together: what overflows under a trim is
            // still grown to what it needs, and the window starts over.
            Size hard;
            Check(hard.Next(32 * kMB, 96 * kMB, true, true) == 96 * kMB, "an overflow under a trim is still grown to what was asked");
            Check(hard.Next(96 * kMB, 30 * kMB, false, true) == 96 * kMB, "and what the window has seen keeps it: the busiest of it is what it holds");
            Check(hard.Next(96 * kMB, 400 * kMB, true, true) == kMost, "an overflow under a trim grows no further than the most");
        }
    }
}

int main()
{
    Eviction();
    Staging();
    if (g_failures) return 1;
    std::printf("texture eviction and staging size: ok\n");
    return 0;
}
