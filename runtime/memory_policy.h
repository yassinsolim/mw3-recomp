#pragma once
// How much of a phone's memory the texture cache may hold, and when it gives some of it back
// (android/perf.cpp). Apart from the Android layer so it can be tested on its own (tests/memory_policy_test.cpp).
//
// From Android 14 on an app in front is no longer told that memory is short (TRIM_MEMORY_RUNNING_LOW and
// RUNNING_CRITICAL are not sent), so what the kernel says is available is read every two seconds as well, and both
// come to the same three levels.
#include <algorithm>
#include <cstdint>

namespace memory_policy
{
    // The texture cache's budget where the player chose none, by what the kernel counts of the phone's memory: a
    // phone sold with 8 GB counts 7.2 to 7.7. One of 8 GB was killed at 3.5 GB with 911 MB of textures held, under
    // the 1024 MB it was given then.
    inline constexpr uint32_t TextureMB(uint32_t totalMB)
    {
        if (totalMB >= 12000) return 1536;
        if (totalMB >= 9000) return 1024;
        if (totalMB >= 6500) return 768;
        if (totalMB >= 4500) return 512;
        return std::clamp(totalMB / 8, 128u, 384u);
    }

    // How long a level plays before the shaders made for it that no draw took are given back; 0 keeps them for the
    // run. A phone sold with 8 GB that keeps them holds those of every level it has loaded.
    inline constexpr uint32_t PreparedReleaseSeconds(uint32_t totalMB) { return totalMB < 9000 ? 60 : 0; }

    enum class Level : uint8_t { None, Low, Critical };

    // Available memory under which the level is entered. The system kills from about 216 MB on an 8 GB phone, and
    // giving memory back takes a second or two of frames.
    inline constexpr uint32_t LowMB(uint32_t totalMB) { return std::clamp(totalMB / 12, 384u, 768u); }
    inline constexpr uint32_t CriticalMB(uint32_t totalMB) { return std::clamp(totalMB / 20, 256u, 448u); }

    // onTrimMemory's levels. 20 says the window went away and 5 that memory is getting short somewhere: neither
    // asks for anything.
    inline constexpr Level OfTrim(int trimLevel)
    {
        if (trimLevel == 20 || trimLevel < 10) return Level::None;
        return trimLevel >= 15 ? Level::Critical : Level::Low;
    }

    // Half the budget, then a quarter, but not below what a view needs: under that each frame uploads what the last
    // one let go.
    inline constexpr uint64_t Budget(uint64_t full, Level level)
    {
        constexpr uint64_t kMB = 1ull << 20;
        switch (level)
        {
        case Level::Low:      return std::max(full / 2, std::min(full, 256 * kMB));
        case Level::Critical: return std::max(full / 4, std::min(full, 192 * kMB));
        default:              return full;
        }
    }

    // The level now. It is entered at once and left a step at a time, each after a minute with a quarter more
    // available than what enters it. Where the memory given back is what takes the phone short again, the wait
    // doubles, up to eight minutes: the cache does not fill and empty in turns.
    class Pressure
    {
    public:
        static constexpr uint64_t kHoldMs = 60000, kLongestHoldMs = 8 * kHoldMs;

        Level Now() const { return level_; }

        // What the system said (OfTrim).
        Level Raise(Level asked, uint64_t nowMs)
        {
            if (asked == Level::None || asked < level_) return level_;
            if (asked > level_ && leftAtMs_ && nowMs - leftAtMs_ < 2 * kHoldMs)
                holdMs_ = std::min(holdMs_ * 2, kLongestHoldMs);
            level_ = asked;
            calm_ = false;
            return level_;
        }

        Level Update(uint64_t nowMs, uint32_t availableMB, uint32_t lowMB, uint32_t criticalMB)
        {
            const Level seen = availableMB < criticalMB ? Level::Critical
                             : availableMB < lowMB      ? Level::Low
                                                        : Level::None;
            if (seen != Level::None && seen >= level_) return Raise(seen, nowMs);
            if (level_ == Level::None) return level_;
            const uint32_t entered = level_ == Level::Critical ? criticalMB : lowMB;
            if (availableMB < entered + entered / 4) { calm_ = false; return level_; }
            if (!calm_) { calm_ = true; calmSinceMs_ = nowMs; }
            if (nowMs - calmSinceMs_ < holdMs_) return level_;
            level_ = Level(uint8_t(level_) - 1);
            leftAtMs_ = nowMs;
            calm_ = false;
            return level_;
        }

        // The game is back in front: what was asked while it was away is over.
        void Reset() { *this = Pressure{}; }

    private:
        Level level_ = Level::None;
        bool calm_ = false;
        uint64_t calmSinceMs_ = 0, leftAtMs_ = 0, holdMs_ = kHoldMs;
    };
}
