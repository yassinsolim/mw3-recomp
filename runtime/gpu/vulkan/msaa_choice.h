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
#pragma once

#include <cstdint>

namespace msaa
{
    // `noMsaa`: MW2_NO_MSAA is on. `count`: MW2_MSAA as a number, 0 when unset or empty.
    constexpr bool Off(bool noMsaa, uint64_t count) { return noMsaa && count <= 1; }
}
