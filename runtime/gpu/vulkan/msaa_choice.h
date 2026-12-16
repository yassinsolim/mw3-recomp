// Whether the title's multisampled surfaces are drawn at one sample.
//
// MW2_NO_MSAA=1 is the phone's default (runtime/android/perf.cpp) and what the
// Android app's Anti-aliasing setting writes at Off and FXAA, so a player who
// wrote MW2_MSAA=<n> in the .env beside the game folder and left the setting at
// Off still drew 1x: the off switch was read first and the count never looked
// at. A count of two or more is the player's own word for multisampling, given
// to a setting that has no stop for it; it stands over the default. The app
// keeps it out of a title that has no multisampling by setting MW2_MSAA empty
// there (Title.hasMultisampling, AntiAliasing.switches), and at its 4x stop the
// count is its own.
//
// "MW2_MSAA=1" and "MW2_MSAA=0" are not a count: they leave MW2_NO_MSAA in force.
// Neither is anything past what a sample count can be: "-1" wraps to the largest
// number there is and "4294967296" to zero in the renderer's 32-bit count, so
// a count is read only from 2 to 8 and every other number is none.
#pragma once

#include "../../env.h"

#include <cstdint>

namespace msaa
{
    constexpr uint32_t kMostForced = 8;

    // MW2_MSAA as a count the player means, 0 for none: unset, empty, not a number,
    // 0, 1, and every number past 8 (a typo, or a wrapped negative).
    constexpr uint32_t Forced(uint64_t count) { return count >= 2 && count <= kMostForced ? uint32_t(count) : 0; }

    // `noMsaa`: MW2_NO_MSAA is on. `count`: MW2_MSAA as a number, 0 when unset or empty.
    constexpr bool Off(bool noMsaa, uint64_t count) { return noMsaa && Forced(count) == 0; }

    // What the Windows launcher shows for the same two settings: 0 for one sample, the
    // count a player forced, or 2, the console's own count, for the title's.
    constexpr uint32_t Shown(bool noMsaa, uint64_t count)
    {
        return Off(noMsaa, count) ? 0 : (Forced(count) ? Forced(count) : 2);
    }

    // The two readers of the environment, so that the renderer and the test ask it one way.
    inline bool OffFromEnv() { return Off(env::Flag("MW2_NO_MSAA"), env::Number("MW2_MSAA")); }
    inline uint32_t ForcedFromEnv() { return Forced(env::Number("MW2_MSAA")); }
}
