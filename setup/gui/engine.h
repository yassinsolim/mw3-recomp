// Runs what the player asked for: gets the port's source, hands it to its own
// setup.ps1, follows what that says, and starts the finished game.
#pragma once
#include "core.h"

#include <atomic>

namespace setup {

extern const char* const kTag;              // the release this program was built for, or ""

struct Update {
    double fraction = 0;
    std::wstring step;                      // for the window
    std::wstring line;                      // for the details; may be empty
};

struct Outcome {
    Work work = Work::Failed;
    std::wstring message;
};

// Blocks until it is over; run on a thread of its own. `cancel` ends every
// process it started. A later run goes on where this one stopped.
Outcome build(const Choices& choices, const std::function<void(const Update&)>& tell, const std::atomic<bool>& cancel);

// The version whose source is in the folder: "v0.1.23", or empty.
std::wstring installedVersion(const fs::path& folder);

std::wstring powershellPath();

// Both return what went wrong, or nothing.
std::wstring play(const Mode& mode);
std::wstring makeShortcut(const Game& game, const Mode& mode, const fs::path& desktop);
fs::path desktopFolder();

} // namespace setup
