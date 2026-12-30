#pragma once
// Which images the texture cache lets go of once it holds more than its budget (texture_cache.cpp, Evict). Tested
// by tests/texture_eviction_test.cpp.
#include <algorithm>
#include <cstdint>
#include <vector>

namespace vk::eviction
{
    struct Candidate
    {
        uint64_t lastBound = 0;   // the frame a draw last bound it in
        uint64_t id = 0;
        uint64_t bytes = 0;
    };

    // The ids to release, the one bound longest ago first, until `live` is down to `target`. An image bound less
    // than `grace` frames ago stays whatever the budget: commands not yet finished can still name it.
    inline std::vector<uint64_t> Choose(std::vector<Candidate> held, uint64_t frame, uint64_t live, uint64_t target,
                                        uint64_t grace)
    {
        std::vector<uint64_t> chosen;
        std::sort(held.begin(), held.end(), [](const Candidate& a, const Candidate& b) {
            return a.lastBound != b.lastBound ? a.lastBound < b.lastBound : a.id < b.id;
        });
        for (const Candidate& one : held)
        {
            if (live <= target || frame - one.lastBound < grace) break;
            live -= std::min(live, one.bytes);
            chosen.push_back(one.id);
        }
        return chosen;
    }
}
