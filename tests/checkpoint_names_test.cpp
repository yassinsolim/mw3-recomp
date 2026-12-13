// Which committed saves stay in memory instead of taking the device's one
// file (runtime/checkpoint_names.h).
//
// World at War's device holds the campaign's save and Resume Game loads that
// one file. A Nazi Zombies match's start save and the menu's Credits
// level-start save ("autosave\nazi_zombie...", "autosave\credits"; C0423)
// each commit a save of their own; written, either replaced the campaign's
// checkpoint. The rule keeps such names in memory. Nothing here needs the
// guest: the rule is told what the guest's request names say.
#include "runtime/checkpoint_names.h"

#include <cstdio>

namespace
{
    int g_failures = 0;
    int g_checks = 0;

    void Check(bool ok, const char* what)
    {
        g_checks++;
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

int main()
{
    using checkpoint::NameKeptInMemory;

    // A campaign level's saves are the campaign's file: written.
    Check(!NameKeptInMemory("autosave\\mak"), "Semper Fi's level start is the campaign's");
    Check(!NameKeptInMemory("autosave\\pel1a"), "a campaign level's save is the campaign's");
    Check(!NameKeptInMemory("savegame"), "the menu's save is the campaign's");
    Check(!NameKeptInMemory(""), "an empty name is not a kept-in-memory save");

    // A Nazi Zombies match's start save stays in memory (title.h).
    Check(NameKeptInMemory("autosave\\nazi_zombie_prototype-zombie_start"), "a Zombies match's save stays in memory");
    Check(NameKeptInMemory("autosave\\nazi_zombie"), "the exact prefix stays in memory");

    // The menu's Credits level-start save stays in memory (C0423).
    Check(NameKeptInMemory("autosave\\credits"), "Credits' save stays in memory");

    // Boundaries: the match is a prefix, so a name that merely looks like one
    // of the others is the campaign's; a request the guest gave no name for is
    // not kept in memory.
    Check(!NameKeptInMemory("autosave\\credit"), "a name shorter than the prefix is not a match");
    Check(!NameKeptInMemory("AUTOSAVE\\credits"), "the game's names are lower case; another case is not a match");
    Check(NameKeptInMemory("autosave\\credits_mp"), "a name past the prefix still begins with it");
    Check(!NameKeptInMemory(nullptr), "no name is not a kept-in-memory save");

    if (g_failures)
    {
        std::fprintf(stderr, "checkpoint names: %d of %d checks FAILED\n", g_failures, g_checks);
        return 1;
    }
    std::printf("checkpoint names: %d checks passed\n", g_checks);
    return 0;
}
