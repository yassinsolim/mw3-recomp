// Where the title's occlusion brackets have their queries reset
// (gpu/vulkan/renderer_frame.cpp, BeginOcclusionQuery; MW2_HOST_QUERY_RESET).
// Nothing of Vulkan in it, so the two rules are checked without a phone
// (tests/occlusion_reset_test.cpp).
//
// A reset recorded in the command buffer has to be outside a rendering
// instance, so a bracket ended the instance it was in as it opened and again
// as it closed. With VK_EXT_host_query_reset the window is reset from the
// host as the bracket opens and the instance goes on.
#pragma once

#include <cstdint>

namespace occlusion_reset
{
    constexpr uint32_t kArm = 0x13B5;

    // Whether a device is asked to reset them from the host: where
    // MW2_HOST_QUERY_RESET says so (`set`: the switch is in the environment,
    // `flag`: it is on), else on a Mali, where the instances it saves were
    // measured. The device is created with the extension only where this is
    // true, so every other device is made as it was.
    constexpr bool Wanted(bool set, bool flag, uint32_t vendor)
    {
        return set ? flag : vendor == kArm;
    }

    // Whether the bracket that is beginning has its window reset from the
    // host. A bracket still open when the next one begins is one the title
    // abandoned: its queries are in the recording, on this very window, so a
    // reset from the host would reach queries a submission still holds, and
    // the new bracket's first begin would find its query used. That one is
    // reset behind them in the recording, as it always was.
    constexpr bool FromHost(bool enabled, bool bracketOpen)
    {
        return enabled && !bracketOpen;
    }
}
