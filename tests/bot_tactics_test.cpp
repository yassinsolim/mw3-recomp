// Pure tactical helpers for multiplayer bots (runtime/bot_tactics.h):
// match RNG seeding, role/flank distribution, flank heading taper, role- and
// weapon-aware combat motion, and the learned waypoint ring buffer.
#include "bot_tactics.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace
{
    int g_failures = 0;

    void Check(bool ok, const std::string& what)
    {
        if (ok) return;
        ++g_failures;
        std::printf("FAILED: %s\n", what.c_str());
    }
}

int main()
{
    // MatchSeed is always non-zero and varies with serverId and entropy.
    const uint32_t s0 = bots::MatchSeed(0, 0);
    const uint32_t s1 = bots::MatchSeed(1, 0);
    const uint32_t s2 = bots::MatchSeed(1, 123456789ULL);
    Check(s0 != 0 && s1 != 0 && s2 != 0, "MatchSeed is never zero");
    Check(s0 != s1 && s1 != s2, "MatchSeed changes with serverId and entropy");

    // Roles spread across all three archetypes across slots.
    bool sawRole[3]{};
    bool sawPos = false, sawNeg = false;
    for (int slot = 0; slot < 6; ++slot) {
        sawRole[static_cast<int>(bots::RoleFor(slot, s2))] = true;
        if (bots::FlankSideFor(slot, s2) > 0) sawPos = true;
        else sawNeg = true;
    }
    Check(sawRole[0] && sawRole[1] && sawRole[2], "all three tactical roles appear across slots");
    Check(sawPos && sawNeg, "both left and right flank sides appear across slots");

    // FlankHeading arcs off the direct line at range and tapers to 0 up close.
    const float closeYaw = bots::FlankHeading(40.0f, 180.0f, bots::Role::Flanker, 1, false);
    Check(std::fabs(bots::WrapAngle(closeYaw - 40.0f)) < 0.01f, "close range collapses onto direct yaw");

    const float farLeft = bots::FlankHeading(0.0f, 700.0f, bots::Role::Flanker, -1, false);
    const float farRight = bots::FlankHeading(0.0f, 700.0f, bots::Role::Flanker, 1, false);
    const float farBlocked = bots::FlankHeading(0.0f, 700.0f, bots::Role::Flanker, 1, true);
    Check(farLeft < -35.0f && farRight > 35.0f, "flanker arcs left/right at long range");
    Check(farBlocked > farRight + 10.0f, "blocked direct lane widens flank arc");

    const float midYaw = bots::FlankHeading(0.0f, 310.0f, bots::Role::Flanker, 1, false);
    Check(midYaw > 10.0f && midYaw < farRight - 10.0f, "mid range blends smoothly between flank and direct");

    // Riot shield / melee-only bots advance instead of walking backwards.
    const bots::CombatMotion shieldClose = bots::ComputeCombatMotion(
        bots::Role::Skirmisher, 120.0f, true, 1, true, false);
    Check(shieldClose.forward == 127, "melee/shield bot closes distance even inside 200u");

    // Rushers push harder than skirmishers at mid-range.
    const bots::CombatMotion rusherMid = bots::ComputeCombatMotion(
        bots::Role::Rusher, 450.0f, true, 1, true, true);
    const bots::CombatMotion skirmMid = bots::ComputeCombatMotion(
        bots::Role::Skirmisher, 450.0f, true, 1, true, true);
    Check(rusherMid.forward == 127 && skirmMid.forward == 0, "rusher closes at 450u while skirmisher holds range");

    // Non-visible target pursuit always presses forward.
    const bots::CombatMotion pursue = bots::ComputeCombatMotion(
        bots::Role::Flanker, 300.0f, false, -1, true, true);
    Check(pursue.forward == 127 && pursue.right < 0, "flanker pursues last-known position with side weave");

    // WaypointBook enforces spacing, caps capacity, and filters by distance & floor.
    bots::WaypointBook book;
    book.Record({ 0.0f, 0.0f, 0.0f }, 1000);
    book.Record({ 50.0f, 40.0f, 0.0f }, 2000);  // within 300u: refreshes, does not duplicate
    Check(book.Count() == 1, "nearby spot does not duplicate");

    book.Record({ 600.0f, 0.0f, 10.0f }, 3000);   // reachable same floor
    book.Record({ 600.0f, 600.0f, 350.0f }, 4000); // different floor (|dz| >= 160)
    Check(book.Count() == 3, "distinct spots are stored");

    bots::Point3 chosen{};
    Check(book.PickNext({ 0.0f, 0.0f, 0.0f }, 0, chosen), "finds same-floor waypoint");
    Check(std::fabs(chosen.x - 600.0f) < 1.0f && std::fabs(chosen.z - 10.0f) < 1.0f,
          "skips too-close origin and high-floor waypoint");

    for (int i = 0; i < 24; ++i)
        book.Record({ float(i) * 400.0f, 0.0f, 0.0f }, 5000 + i * 100);
    Check(book.Count() == bots::WaypointBook::kCapacity, "ring buffer stays capped at kCapacity");
    book.Clear();
    Check(book.Count() == 0, "Clear resets waypoint count");

    if (g_failures) {
        std::printf("%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("bot tactics: all checks passed\n");
    return 0;
}
