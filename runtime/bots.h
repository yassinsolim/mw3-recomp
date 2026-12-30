#pragma once

// Bots for the multiplayer of all three games (bots.cpp): players the host's
// own server adds and plays, so a match can be played alone or filled up.
namespace bots
{
    // A console line the runtime answers itself instead of the title: `bots <n>`,
    // `bots +`, `bots -`, `bots skill <0-3>`. True when the line was one of them;
    // the server acts on it on its next frame. Any thread.
    bool ConsoleLine(const char* text);

    // For a public lobby that is filled (bot_backfill.h).
    int Asked();            // the player's own number
    bool CanFill();         // the mode this run is in has bots
    void Refresh();         // the number changed; main thread
}
