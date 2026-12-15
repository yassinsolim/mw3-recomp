#pragma once
// When the shaders the workers made while a level loaded, and no draw has taken, are given back
// (gpu/vulkan/renderer_libraries.cpp, MW2_PREPARED_RELEASE_SECONDS): once a run of the world's frames has gone
// on for as long as was asked, and not again in the same run. A run of play ends at half a second without the
// world -- a loading screen, a menu -- and the next load fills the pool again where the title's loader hands its
// programs over again (shader_preload.cpp).
#include <cstdint>

namespace prepared_release
{
    // `afterMs` is the time asked for in milliseconds (0 keeps them for the whole run), `playedMs` how long the world
    // has been drawn since this run of it began, `playing` whether it is being drawn now, and `done` that they were
    // given back in this run of play already.
    inline constexpr bool Due(int64_t afterMs, int64_t playedMs, bool playing, bool done)
    {
        return afterMs > 0 && playing && !done && playedMs >= afterMs;
    }

    // The time Due takes, from the seconds asked for and the device: by the clock only on a device of whole
    // pipelines, where what the pool holds of a program is its translation and its module, and a draw that finds them
    // gone makes both in a millisecond or two (the workers' own time: 1.0 to 1.5 ms a program on a K56) beside a
    // pipeline it has to compile anyway. Where pipelines are linked from libraries the pool holds each program
    // compiled, and a draw without it compiles where it stands: the stall the workers are there to prevent. No such
    // device was measured, so there the pool is kept until Android asks for memory back.
    inline constexpr int64_t AfterMs(uint64_t seconds, bool linkedFromLibraries)
    {
        return linkedFromLibraries ? 0 : int64_t(seconds) * 1000;
    }
}
