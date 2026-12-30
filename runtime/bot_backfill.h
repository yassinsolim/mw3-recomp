#pragma once
#include <algorithm>
#include <cstdint>

// Bots for a public lobby nobody has come to. A title waits for its
// party_minplayers before a public match starts, for ever when the player is
// the only one on the relay. Once the lobby has been open for `waitMs` with
// fewer people than `target`, the match may start with one person and bots make
// up the number: one leaves for each person who joins, and one comes back for
// each who goes. This header is the decision alone (tests/bot_backfill_test.cpp);
// bot_backfill.cpp feeds it the lobby and tells the title.
namespace backfill
{
    struct Rules
    {
        bool on = false;
        int target = 6;             // people and bots together
        int64_t waitMs = 12000;     // an open lobby is given this long to fill
    };

    // The public lobby this copy hosts.
    struct Lobby
    {
        bool hosting = false;
        uint64_t session = 0;
        int humans = 0;
        int slots = 0;
        bool open = false;          // it takes strangers: before that nobody could have come
    };

    enum class Phase { Off, Waiting, Filling };

    struct Plan
    {
        Phase phase = Phase::Off;
        int bots = 0;               // how many the match should have now
        bool startAlone = false;    // the title may start it without a second person
        bool operator==(const Plan&) const = default;
    };

    // The bots that make `humans` up to `target`. `asked` is the player's own
    // number (MW2_BOTS), kept when it is more. A person's slot is never a bot's.
    constexpr int BotsFor(int target, int humans, int slots, int asked)
    {
        humans = std::max(humans, 1);   // the host, before the title has counted him
        return std::clamp(std::max(asked, target - humans), 0, std::max(slots - humans, 0));
    }

    class Machine
    {
    public:
        Plan Step(const Rules& rules, const Lobby& lobby, int64_t nowMs, int asked = 0)
        {
            if (!rules.on || !lobby.hosting) { *this = {}; return {}; }
            if (phase_ == Phase::Off || session_ != lobby.session)
            {
                phase_ = Phase::Waiting;
                session_ = lobby.session;
                since_ = nowMs;
            }
            const int target = std::min(rules.target, lobby.slots);
            const bool enough = lobby.humans >= target;
            if (phase_ == Phase::Waiting)
            {
                // Joins do not restart the clock: two people who arrive ten
                // seconds apart are not made to wait twice.
                if (enough || !lobby.open) since_ = nowMs;
                else if (nowMs - since_ >= rules.waitMs) phase_ = Phase::Filling;
            }
            // Filling lasts as long as the session, so a person who leaves is
            // replaced at once and the next match of the lobby does not wait.
            if (phase_ != Phase::Filling) return { phase_, 0, false };
            return { phase_, BotsFor(target, lobby.humans, lobby.slots, asked), !enough };
        }

    private:
        Phase phase_ = Phase::Off;
        uint64_t session_ = 0;
        int64_t since_ = 0;
    };

    // ---- bot_backfill.cpp -----------------------------------------------------

    // The lobby as the title's sessions have it now; any thread.
    void SetLobby(const Lobby& lobby);
    // Once a frame, on the title's main thread.
    void Frame();
    // People and bots together that the match should have, 0 while it is not
    // being filled; any thread. A server that counts its own players uses this.
    int Target();
    // How many bots the match has or will start with, the player's own number
    // among them, for the title's own bots and the lobby's listing; any thread.
    int Bots();
    // Whether this copy hosts a public lobby or its match, filled or not; any thread.
    bool Public();
}
