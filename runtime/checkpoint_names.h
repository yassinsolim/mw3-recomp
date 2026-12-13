// Which committed saves the runtime does not write to the device's file
// (runtime/checkpoint_save.cpp), apart from the guest so that a test can walk
// through the rule.
//
// World at War's device holds one save file and Resume Game loads that one:
// the campaign's. A level that is not of the campaign commits a save of its
// own too -- a Nazi Zombies match at its start
// ("autosave\nazi_zombie_prototype-zombie_start"), the menu's Credits at its
// level's start ("autosave\credits", C0423: after Credits, Solo -> Resume
// Game reached the credits roll instead of the campaign) -- and a file
// written from such a commit takes the place of the campaign's checkpoint. A
// request whose name begins with one of these prefixes keeps its save in
// memory instead; the campaign's file stays. The prefixes mirror the title's
// T_SAVE_NAME_KEPT_IN_MEMORY and T_SAVE_NAME_CREDITS_KEPT_IN_MEMORY
// (title.h); the rule exists only for the title that defines them.
#pragma once
#include <cstring>

namespace checkpoint
{
    inline bool NameKeptInMemory(const char* name)
    {
        if (!name) return false;
        static const char* const kPrefixes[] = {
            "autosave\\nazi_zombie",   // A Nazi Zombies match's own save (title.h).
            "autosave\\credits",       // The menu's Credits level (C0423).
        };
        for (const char* prefix : kPrefixes)
        {
            if (std::strncmp(name, prefix, std::strlen(prefix)) == 0) return true;
        }
        return false;
    }
}
