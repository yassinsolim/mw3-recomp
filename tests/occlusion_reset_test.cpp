// Where the title's occlusion brackets have their queries reset
// (runtime/occlusion_reset.h): which devices are asked to reset them from the
// host, and which bracket is. The renderer reads the same two functions.
#include "occlusion_reset.h"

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

    constexpr uint32_t kQualcomm = 0x5143, kImagination = 0x1010, kSamsung = 0x144D, kMesa = 0x10005;
}

int main()
{
    // MW2_HOST_QUERY_RESET unset: a Mali, and no other chip.
    Check(occlusion_reset::Wanted(false, false, occlusion_reset::kArm), "unset: a Mali is asked");
    for (uint32_t vendor : { kQualcomm, kImagination, kSamsung, kMesa, uint32_t(0) })
        Check(!occlusion_reset::Wanted(false, false, vendor), "unset: vendor " + std::to_string(vendor) + " is not");
    // =1 asks any device, =0 asks none (a Mali included).
    for (uint32_t vendor : { occlusion_reset::kArm, kQualcomm, kImagination, kSamsung, kMesa })
    {
        Check(occlusion_reset::Wanted(true, true, vendor), "=1: vendor " + std::to_string(vendor) + " is asked");
        Check(!occlusion_reset::Wanted(true, false, vendor), "=0: vendor " + std::to_string(vendor) + " is not");
    }

    // A bracket resets from the host when the device is asked to and no
    // bracket is still open: an open one is one the title abandoned, and its
    // queries are in the recording on this window.
    Check(occlusion_reset::FromHost(true, false), "a bracket beginning after the last one ended resets from the host");
    Check(!occlusion_reset::FromHost(true, true), "a bracket beginning while another is open resets in the recording");
    Check(!occlusion_reset::FromHost(false, false), "a device not asked to resets in the recording");
    Check(!occlusion_reset::FromHost(false, true), "a device not asked to, and an abandoned bracket, reset in the recording");

    // The title's usual run of brackets, one opening after the other has
    // closed, takes the host path every time; one abandoned in the middle
    // takes the recording once and the host again at the next.
    bool open = false;
    int fromHost = 0, inRecording = 0;
    const bool abandonedAt[] = { false, false, true, false, false };
    for (bool abandoned : abandonedAt)
    {
        (occlusion_reset::FromHost(true, open) ? fromHost : inRecording)++;
        open = true;                // the bracket is open
        if (!abandoned) open = false;   // its end
    }
    Check(fromHost == 4 && inRecording == 1,
          "five brackets, the third never ended: the one after it, and no other, resets in the recording (host " +
              std::to_string(fromHost) + ", recording " + std::to_string(inRecording) + ")");

    if (g_failures) std::printf("%d failed\n", g_failures);
    return g_failures ? 1 : 0;
}
