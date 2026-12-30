// Fills a public lobby this copy hosts with bots when too few people come
// (bot_backfill.h). The bots are bots.cpp's or, in Advanced Warfare and Ghosts,
// the title's own (aw_bots.cpp). What is done here is the wait, and the start:
// a title starts no public match below its dvar party_minplayers, 2 by default
// and set by the relay's playlists, so the dvar's value is 1 while the lobby is
// being filled. It is put back as soon as that ends: a lobby whose minimum is
// always 1 searches for nobody and starts at once.
//
// MW2_BACKFILL=0 turns it off, MW2_BACKFILL_PLAYERS=<2-18> is the number of
// people and bots together (6), MW2_BACKFILL_WAIT=<seconds> the wait (12).
#include "bot_backfill.h"
#include "bots.h"
#include "env.h"
#include "guest.h"
#include "log.h"
#include "title.h"

#include <atomic>
#include <chrono>
#include <mutex>

namespace
{
    std::atomic<int> g_target{ 0 }, g_bots{ 0 };
    std::atomic<bool> g_public{ false };
}

int backfill::Target() { return g_target.load(std::memory_order_relaxed); }
int backfill::Bots() { return g_bots.load(std::memory_order_relaxed); }
bool backfill::Public() { return g_public.load(std::memory_order_relaxed); }

#ifdef T_DATA_PartyMinPlayersDvar

namespace
{
    std::mutex g_lock;
    backfill::Lobby g_lobby;            // under g_lock

    // Main thread only.
    backfill::Machine g_machine;
    backfill::Phase g_phase = backfill::Phase::Off;
    uint32_t g_minimum = 0;             // the title's own, while 1 stands in its place

    const backfill::Rules& TheRules()
    {
        static const backfill::Rules rules = [] {
            backfill::Rules r;
            r.on = env::Number("MW2_BACKFILL", 1) != 0 && bots::CanFill();
            r.target = int(std::clamp<uint64_t>(env::Number("MW2_BACKFILL_PLAYERS", uint64_t(r.target)), 2, 18));
            r.waitMs = int64_t(std::min<uint64_t>(env::Number("MW2_BACKFILL_WAIT", uint64_t(r.waitMs / 1000)), 600)) * 1000;
            return r;
        }();
        return rules;
    }

    // The value of party_minplayers, or null while the dvar is not registered.
    // Its name is read first: a pointer of another executable's is not written to.
    be32* Minimum()
    {
        const uint32_t dvar = *GuestPtr<be32>(T_DATA_PartyMinPlayersDvar);
        if (!dvar) return nullptr;
        if (GuestAnsi(*GuestPtr<be32>(dvar)) != "party_minplayers")
        {
            static bool said = false;
            if (!said) LOGW("backfill: %08x is not party_minplayers; the lobby's minimum is left alone", dvar);
            said = true;
            return nullptr;
        }
        return GuestPtr<be32>(dvar + T_DVAR_CURRENT);
    }

    void AllowOne(bool allow)
    {
        if (!allow && !g_minimum) return;
        be32* const minimum = Minimum();
        if (!minimum) return;
        const uint32_t now = *minimum;
        if (!allow)
        {
            if (now == 1) *minimum = g_minimum;
            g_minimum = 0;
            return;
        }
        // Asked every frame: a playlist's rules write the dvar again.
        if (now <= 1) return;
        g_minimum = now;
        *minimum = 1;
        LOGI("backfill: the lobby may start with one player (party_minplayers was %u)", now);
    }
}

void backfill::SetLobby(const Lobby& lobby)
{
    g_public.store(lobby.hosting, std::memory_order_relaxed);
    std::lock_guard g(g_lock);
    g_lobby = lobby;
}

void backfill::Frame()
{
    Lobby lobby;
    {
        std::lock_guard g(g_lock);
        lobby = g_lobby;
    }
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const Rules& rules = TheRules();
    const int asked = bots::Asked();
    const Plan plan = g_machine.Step(rules, lobby, now, asked);
    const bool filling = plan.phase == Phase::Filling;
    const int count = filling ? plan.bots : lobby.hosting ? BotsFor(0, lobby.humans, lobby.slots, asked) : 0;
    const int target = filling ? rules.target : 0;
    if (plan.phase != g_phase)
        LOGI("backfill: %s", filling ? "nobody else came; bots make up the number"
                             : plan.phase == Phase::Waiting ? "a public lobby waits for players" : "no public lobby to fill");
    g_phase = plan.phase;
    if (count != Bots() || target != Target())
    {
        if (filling) LOGI("backfill: %d of %d slots are players'; %d bots", lobby.humans, lobby.slots, count);
        g_target.store(target, std::memory_order_relaxed);
        g_bots.store(count, std::memory_order_relaxed);
        bots::Refresh();
    }
    AllowOne(plan.startAlone);
}

#else

// Black Ops III has no bots in its multiplayer here, and Black Ops and Black
// Ops II make Combat Training's before a match is made, not during one
// (docs/multiplayer.md, "Bots in a public lobby").
void backfill::SetLobby(const Lobby&) {}
void backfill::Frame() {}

#endif
