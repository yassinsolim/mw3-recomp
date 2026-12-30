#pragma once
// How large the buffer a frame slot's texture uploads go through is (texture_cache.cpp, BeginUploads). A level's
// load overflows it and it grows, up to 256 MB in each of three slots; play uploads a few megabytes a frame, so
// it shrinks again once the slot has gone kWindow submissions without needing a quarter of it. Tested by
// tests/texture_eviction_test.cpp.
#include <algorithm>
#include <cstdint>

namespace vk::staging
{
    constexpr uint64_t kLeast = 8ull << 20, kMost = 256ull << 20;
    // A slot takes every third submission, so about 90 seconds at 60 a second: longer than the quiet between a
    // level's own bursts, which would each overflow a buffer made smaller too soon.
    constexpr uint32_t kWindow = 1800;

    class Size
    {
    public:
        // The size the slot's buffer has from here on. `current` is its size (0: there is none), `wanted` what the
        // submission that just finished asked for, `overflowed` that it did not fit, `trim` that memory is short.
        uint64_t Next(uint64_t current, uint64_t wanted, bool overflowed, bool trim)
        {
            most_ = std::max(most_, wanted);
            if (overflowed || !current)
            {
                Restart();
                return std::clamp(std::max(wanted, current * 2), kLeast, kMost);
            }
            if (++uses_ < kWindow && !trim) return current;
            const uint64_t enough = std::clamp(most_ * 2, kLeast, kMost);
            Restart();
            return enough <= current / 2 ? enough : current;
        }

    private:
        void Restart() { most_ = 0; uses_ = 0; }
        uint64_t most_ = 0;   // the most a submission has asked for in this window
        uint32_t uses_ = 0;
    };
}
