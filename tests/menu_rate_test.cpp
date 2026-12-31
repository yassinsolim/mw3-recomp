// When a menu is drawn slower (runtime/menu_rate.h): never in play, never with
// other players under a pause or the app's menu, never faster than the limit,
// and evenly.
#include "menu_rate.h"

#include <cstdio>

namespace
{
    int g_failures = 0;

    void Check(bool ok, const char* what)
    {
        if (ok) return;
        g_failures++;
        std::printf("FAILED: %s\n", what);
    }

    constexpr int64_t kSecond = 1'000'000'000, kFrame = kSecond / 60;
}

int main()
{
    {
        menu_rate::Policy policy;
        int64_t now = kSecond;
        // A level that shows the interface alone on two frames of three.
        for (int i = 0; i < 600; i++, now += kFrame)
        {
            policy.Frame(i % 3 == 0, now);
            Check(policy.Rate(30, 60, false, false, now) == 0, "play with interface-only frames is not held");
        }
        for (int i = 0; i < 180; i++, now += kFrame) policy.Frame(false, now);
        Check(policy.Rate(30, 60, false, false, now) == 30, "a menu is held");
        Check(policy.Rate(30, 60, false, true, now) == 30, "a lobby, which draws no world, is held too");
        Check(policy.Rate(0, 60, true, false, now) == 0, "not where the switch is off");
        Check(policy.Rate(30, 0, false, false, now) == 30, "a menu without a limit is held");
        Check(policy.Rate(30, 30, false, false, now) == 0 && policy.Rate(30, 20, true, false, now) == 0,
              "a limit at or under the menu's rate is left alone");
        policy.Frame(true, now);
        Check(policy.Rate(30, 60, false, false, now) == 0, "the first world frame ends the hold");
    }
    {
        menu_rate::Policy policy;
        policy.Frame(true, kSecond);
        policy.SetOverlay(true);
        Check(policy.Rate(30, 60, false, false, kSecond) == 30, "the app's menu over a game alone is held");
        Check(policy.Rate(30, 60, false, true, kSecond) == 0, "a match with others under the app's menu is not");
        policy.SetOverlay(false);
        Check(policy.Rate(30, 60, false, false, kSecond) == 0, "closed, play goes on at once");
        Check(policy.Rate(30, 60, true, false, kSecond) == 30, "a paused campaign is held with its world behind the menu");
        Check(policy.Rate(30, 60, true, true, kSecond) == 0, "a pause in a game with others is not");
    }
    {
        // Every wake-up 2 ms late: the rate is still 30 a second.
        menu_rate::Hold hold;
        int64_t now = kSecond;
        const int64_t began = now;
        for (int i = 0; i < 300; i++)
        {
            now += kSecond / 200;
            if (const int64_t until = hold.Until(30, now); until > now) now = until + 2'000'000;
        }
        const double seconds = double(now - began) / 1e9;
        Check(seconds > 9.9 && seconds < 10.1, "late wake-ups do not add up");
        // After a stall no burst of frames makes up for it.
        now += 5 * kSecond;
        Check(hold.Until(30, now) == 0, "a frame after a stall goes at once");
        Check(hold.Until(30, now + kFrame) > now + kFrame, "and the one after it is held again");
        Check(hold.Until(0, now) == 0 && hold.Until(30, now) == 0, "a new hold starts from its first frame");
        // A hold that has gone on as long as the console keeps its clock
        // (SteadyNs is nanoseconds since the boot): the due time must not
        // wrap into the past and hold the game for ever after.
        menu_rate::Hold years;
        int64_t longAgo = (int64_t(1) << 62); // what a clock years ahead says
        Check(years.Until(30, longAgo) == 0, "a first frame at a very late time is not held");
        Check(years.Until(30, longAgo + kFrame) > longAgo + kFrame, "and the next is held as usual");
        Check(years.Until(0, longAgo) == 0 && years.Until(30, longAgo + 2 * kFrame) == 0,
              "a hold let go at a very late time starts from its next frame without holding it");
    }
    if (g_failures) return 1;
    std::printf("menu rate: all checks passed\n");
    return 0;
}
