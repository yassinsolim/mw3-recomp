// When a public lobby is filled with bots, and with how many
// (runtime/bot_backfill.h).
#include "bot_backfill.h"

#include <cstdio>
#include <string>

namespace
{
    using backfill::Lobby;
    using backfill::Machine;
    using backfill::Phase;
    using backfill::Plan;
    using backfill::Rules;

    int g_failures = 0;

    void Is(const Plan& got, const Plan& want, const std::string& what)
    {
        if (got == want) return;
        g_failures++;
        std::printf("FAILED: %s: phase %d, %d bots, start alone %d; wanted %d, %d, %d\n", what.c_str(), int(got.phase),
                    got.bots, got.startAlone, int(want.phase), want.bots, want.startAlone);
    }

    constexpr Rules kRules{ true, 6, 10000 };
    constexpr Plan kOff{}, kWaiting{ Phase::Waiting, 0, false };

    Lobby Of(int humans, uint64_t session = 1, int slots = 12, bool open = true)
    {
        return { true, session, humans, slots, open };
    }
    Plan Fill(int bots, bool alone = true) { return { Phase::Filling, bots, alone }; }

    Machine Filled(int humans = 1)
    {
        Machine m;
        m.Step(kRules, Of(humans), 0);
        m.Step(kRules, Of(humans), 10000);
        return m;
    }
}

int main()
{
    {
        Machine m;
        Is(m.Step(kRules, Of(1), 5000), kWaiting, "a new lobby waits");
        Is(m.Step(kRules, Of(1), 14999), kWaiting, "until the time is up");
        Is(m.Step(kRules, Of(1), 15000), Fill(5), "then it is filled to the target");
    }
    {
        Machine m;
        m.Step(kRules, Of(1), 0);
        Is(m.Step(kRules, Of(3), 9000), kWaiting, "people join while it waits");
        Is(m.Step(kRules, Of(3), 10000), Fill(3), "which does not restart the clock");
    }
    {
        Machine m;
        m.Step(kRules, Of(1), 0);
        Is(m.Step(kRules, Of(6), 9000), kWaiting, "enough people need no bot");
        Is(m.Step(kRules, Of(6), 60000), kWaiting, "however long they stay");
        Is(m.Step(kRules, Of(5), 61000), kWaiting, "one leaves: the lobby gets the whole wait again");
        Is(m.Step(kRules, Of(5), 70000), Fill(1), "and is then filled");
    }
    {
        Machine m = Filled();
        int now = 10000;
        for (int humans = 2; humans <= 5; humans++)
            Is(m.Step(kRules, Of(humans), now += 50), Fill(6 - humans), "one bot leaves for each person");
        Is(m.Step(kRules, Of(6), now += 50), Fill(0, false), "at the target none is left, and the title's own minimum is back");
        Is(m.Step(kRules, Of(9), now += 50), Fill(0, false), "nor past it");
        for (int humans = 5; humans >= 1; humans--)
            Is(m.Step(kRules, Of(humans), now += 50), Fill(6 - humans), "one comes back for each who leaves, without a wait");
    }
    {
        Machine m;
        Is(m.Step(kRules, Of(1, 1, 12, false), 0), kWaiting, "a lobby that takes nobody yet");
        Is(m.Step(kRules, Of(1, 1, 12, false), 30000), kWaiting, "has not been waiting for anyone");
        Is(m.Step(kRules, Of(1), 39999), kWaiting, "the clock starts when it opens");
        Is(m.Step(kRules, Of(1), 40000), Fill(5), "and runs from there");
        Is(m.Step(kRules, Of(1, 1, 12, false), 41000), Fill(5), "a match that closes stays filled");
    }
    {
        Machine m = Filled();
        Is(m.Step(kRules, Of(1, 2), 10050), kWaiting, "another lobby waits for itself");
        Is(m.Step(kRules, {}, 10100), kOff, "no lobby, no bots");
        Is(m.Step(kRules, Of(1, 2), 10150), kWaiting, "coming back to one starts over");
    }
    {
        Rules off = kRules;
        off.on = false;
        Machine m;
        Is(m.Step(off, Of(1), 0), kOff, "switched off");
        Is(m.Step(off, Of(1), 60000), kOff, "switched off, whatever the wait");
        m = Filled();
        Is(m.Step(off, Of(1), 10050), kOff, "switched off while it was filled");
    }
    {
        const Rules many{ true, 12, 0 };
        Machine m;
        Is(m.Step(many, Of(1, 1, 8), 0), Fill(7), "a small match is filled to its slots");
        Is(m.Step(many, Of(8, 1, 8), 1), Fill(0, false), "and a full one has no bot");
        Is(m.Step(many, Of(0, 1, 8), 2), Fill(7), "the host's slot is kept before he is counted");
        Is(m.Step(many, Of(1, 1, 0), 3), Fill(0, false), "a match of no size gets nobody");
        Is(m.Step({ true, 6, 0 }, Of(1), 4, 9), Fill(9), "the player's own number is kept when it is more");
        Is(m.Step({ true, 6, 0 }, Of(5), 5, 9), Fill(7), "inside the match's slots");
    }
    if (g_failures) return 1;
    std::printf("bot backfill: all checks passed\n");
    return 0;
}
