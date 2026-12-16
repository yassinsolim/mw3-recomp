// Whether the title's multisampled surfaces are drawn at one sample
// (runtime/gpu/vulkan/msaa_choice.h):
//
//   * MW2_NO_MSAA on and no count: one sample (the app's Off and FXAA, the phone's default);
//   * MW2_NO_MSAA on and MW2_MSAA=2 or more: the count stands, a player's .env line at Off;
//   * MW2_NO_MSAA on and MW2_MSAA of 0 or 1: still one sample;
//   * MW2_NO_MSAA off: multisampling whatever the count (the 2x stop, the 4x stop, a PC).
#include "gpu/vulkan/msaa_choice.h"

#include <cstdint>
#include <cstdio>
#include <string>

namespace
{
    int g_failures = 0;
    int g_checks = 0;

    void Check(bool ok, const std::string& what)
    {
        g_checks++;
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }
}

int main()
{
    Check(msaa::Off(true, 0), "off with no count is 1x");
    Check(msaa::Off(true, 1), "off with a count of 1 is 1x");
    for (uint64_t count : { 2ull, 4ull, 8ull, 16ull })
        Check(!msaa::Off(true, count), "off with MW2_MSAA=" + std::to_string(count) + " draws the count");
    for (uint64_t count : { 0ull, 1ull, 2ull, 4ull, 8ull })
        Check(!msaa::Off(false, count), "not off with MW2_MSAA=" + std::to_string(count) + " is multisampled");

    // MW2_MSAA set empty (what the app writes for a title with no multisampling) reads as no count.
    static_assert(msaa::Off(true, 0), "empty count");
    static_assert(!msaa::Off(true, 4), "a count of 4");

    if (g_failures)
    {
        std::fprintf(stderr, "%d of %d checks failed\n", g_failures, g_checks);
        return 1;
    }
    std::printf("msaa-choice: %d checks passed\n", g_checks);
    return 0;
}
