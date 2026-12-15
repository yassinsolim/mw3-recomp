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
}
