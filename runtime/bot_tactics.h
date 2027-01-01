#pragma once

// Pure tactical decision helpers for multiplayer bots (runtime/bots.cpp):
//   - Per-bot tactical role & flank bias so teammates fan out instead of
//     marching single-file down one lane (C0727).
//   - Lightweight match-wide waypoint ring buffer learned from combat & open
//     traversal (multiplayer maps carry no navmesh).
//   - Role- and weapon-aware combat spacing (melee/riot-shield bots advance
//     instead of walking backwards; rushers close distance; flankers strafe).
//   - Non-zero match RNG seeding so matches vary across runs.
//
// Pure C++ with no guest memory dependency so tests/bot_tactics_test.cpp
// verifies every rule on its own.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace bots
{
    struct Point3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    enum class Role : uint8_t
    {
        Rusher = 0,
        Flanker = 1,
        Skirmisher = 2,
    };

    constexpr float WrapAngle(float degrees)
    {
        while (degrees > 180.0f) degrees -= 360.0f;
        while (degrees < -180.0f) degrees += 360.0f;
        return degrees;
    }

    // Mixes server id and wall-clock/entropy bits into a non-zero 32-bit RNG seed.
    constexpr uint32_t MatchSeed(uint32_t serverId, uint64_t entropy)
    {
        uint64_t z = entropy ^ (uint64_t(serverId) * 0x9E3779B97F4A7C15ULL) ^ 0x5EEDBEEFCAFEBABEULL;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        z = z ^ (z >> 31);
        const uint32_t out = uint32_t(z ^ (z >> 32));
        return out ? out : 0x5EEDu;
    }

    constexpr Role RoleFor(int slot, uint32_t seed)
    {
        const uint32_t h = (uint32_t(slot < 0 ? -slot : slot) + (seed % 3u)) % 3u;
        return static_cast<Role>(h);
    }

    constexpr int FlankSideFor(int slot, uint32_t seed)
    {
        return ((uint32_t(slot) ^ (seed >> 3)) & 1u) ? 1 : -1;
    }

    // Computes a flanking travel heading toward a distant enemy.
    // Beyond 420 units bots arc off the direct line by their role's angle;
    // between 200 and 420 units the offset tapers smoothly to 0 so the bot
    // collapses onto the target instead of orbiting.
    inline float FlankHeading(float directYaw, float distance, Role role, int flankSide, bool directBlocked)
    {
        const int side = flankSide >= 0 ? 1 : -1;
        if (distance <= 200.0f) return WrapAngle(directYaw);

        float baseAngle = 30.0f;
        switch (role) {
            case Role::Rusher:     baseAngle = 18.0f; break;
            case Role::Flanker:    baseAngle = 46.0f; break;
            case Role::Skirmisher: baseAngle = 30.0f; break;
        }
        if (directBlocked) baseAngle += 14.0f;

        const float blend = std::clamp((distance - 200.0f) / 220.0f, 0.0f, 1.0f);
        return WrapAngle(directYaw + float(side) * baseAngle * blend);
    }

    struct CombatMotion
    {
        int forward = 0;   // -127..127
        int right = 0;     // -127..127
    };

    // Role- and weapon-aware movement during an active engagement.
    inline CombatMotion ComputeCombatMotion(Role role, float distance, bool visible,
                                            int strafeDir, bool canStrafe, bool hasRangedWeapon)
    {
        CombatMotion m{};
        const int dir = strafeDir >= 0 ? 1 : -1;

        if (!visible) {
            // Pursue last-known position aggressively so enemies behind cover get flushed.
            m.forward = 127;
            if (canStrafe && role == Role::Flanker) m.right = dir * 64;
            return m;
        }

        if (!hasRangedWeapon) {
            // Riot shield / melee-only: never walk backward away from the target.
            m.forward = 127;
            if (canStrafe && distance > 90.0f) m.right = dir * 72;
            return m;
        }

        switch (role) {
            case Role::Rusher:
                if (distance > 340.0f) m.forward = 127;
                else if (distance < 130.0f) m.forward = -80;
                if (canStrafe) m.right = dir * 110;
                break;
            case Role::Flanker:
                if (distance > 520.0f) m.forward = 127;
                else if (distance < 210.0f) m.forward = -96;
                if (canStrafe) m.right = dir * 127;
                break;
            case Role::Skirmisher:
                if (distance > 680.0f) m.forward = 127;
                else if (distance < 240.0f) m.forward = -100;
                if (canStrafe) m.right = dir * 96;
                break;
        }
        return m;
    }

    // Compact match-wide memory of reachable combat / traversal spots.
    // Built purely from observed live positions during the match (no static navmesh).
    class WaypointBook
    {
    public:
        static constexpr int kCapacity = 16;
        static constexpr float kMinSpacing = 300.0f;

        void Clear()
        {
            count_ = 0;
            next_ = 0;
        }

        int Count() const { return count_; }

        // Records `pos` if no existing spot is within kMinSpacing (otherwise
        // refreshes that spot's timestamp).
        void Record(const Point3& pos, int32_t nowMs)
        {
            const float minSq = kMinSpacing * kMinSpacing;
            for (int i = 0; i < count_; ++i) {
                const float dx = spots_[i].pos.x - pos.x;
                const float dy = spots_[i].pos.y - pos.y;
                const float dz = spots_[i].pos.z - pos.z;
                if (dx * dx + dy * dy + dz * dz < minSq) {
                    spots_[i].seenMs = nowMs;
                    return;
                }
            }
            if (count_ < kCapacity) {
                spots_[count_++] = { pos, nowMs };
            } else {
                spots_[next_] = { pos, nowMs };
                next_ = (next_ + 1) % kCapacity;
            }
        }

        // Picks a recorded spot on a similar floor (`|dz| < 160`) between 280
        // and 2400 units away so a bot can patrol across the map or recover
        // from a dead end / floor mismatch.
        bool PickNext(const Point3& from, uint32_t draw, Point3& out) const
        {
            int candidates[kCapacity];
            int found = 0;
            constexpr float kMinSq = 280.0f * 280.0f;
            constexpr float kMaxSq = 2400.0f * 2400.0f;
            for (int i = 0; i < count_; ++i) {
                const float dz = std::fabs(spots_[i].pos.z - from.z);
                if (dz >= 160.0f) continue;
                const float dx = spots_[i].pos.x - from.x;
                const float dy = spots_[i].pos.y - from.y;
                const float d2 = dx * dx + dy * dy;
                if (d2 < kMinSq || d2 > kMaxSq) continue;
                candidates[found++] = i;
            }
            if (found == 0) return false;
            out = spots_[candidates[draw % uint32_t(found)]].pos;
            return true;
        }

    private:
        struct Spot
        {
            Point3 pos;
            int32_t seenMs = 0;
        };
        Spot spots_[kCapacity]{};
        int count_ = 0;
        int next_ = 0;
    };
}
