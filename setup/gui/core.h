// What the Windows setup program decides, apart from its window and the
// processes it starts: the games it knows, whether a disc image is the right
// one, which folder will do, the command line of setup.ps1, how far a build is,
// and how a built game is started. Everything here is run by tests.cpp.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace setup {

namespace fs = std::filesystem;

// ---- text -------------------------------------------------------------------

std::wstring wide(std::string_view utf8);
std::string utf8(std::wstring_view text);
// The console code page's text, which Windows PowerShell writes to a pipe.
std::wstring wideFromConsole(std::string_view bytes);

// ---- the games --------------------------------------------------------------

struct Executable {
    const char* name;                       // in the disc's root folder
    std::array<const char*, 2> sha256;      // the builds setup.ps1 takes
};

enum class Extra { None, Optional, Required };

struct Game {
    const char* key;                        // setup.ps1's -Game
    const wchar_t* title;
    const char* repository;                 // whose releases have the source
    uint32_t titleId;
    uint32_t colour;                        // of the window's band, 0xRRGGBB
    const char* pcFolder;                   // under out/, where setup.ps1 puts the Windows game
    std::array<Executable, 2> executables;
    std::vector<const char*> installPackages;  // the second disc's; empty: one disc
    Extra packages;                         // the title update and map packs folder
    bool packagesNeedUpdate;                // setup.ps1 stops when the folder has no title update
    const wchar_t* packagesHelp;
};

const std::vector<Game>& games();
const Game* gameNamed(std::string_view key);
// The game a renamed copy is for: "bo3-windows-setup.exe", "mw2-setup (1).exe".
const Game* gameOfFileName(const std::wstring& name);

// ---- disc images -------------------------------------------------------------

std::string sha256(const std::function<size_t(uint8_t*, size_t)>& read);
std::string sha256(std::string_view bytes);

enum class DiscVerdict {
    Good,
    Missing,            // no such file, or it cannot be opened
    NotADisc,           // no Xbox 360 file system in it
    CutShort,           // a file of the disc lies past the image's end
    OtherGame,
    OtherBuild,         // this game, in a version the port is not made for
    WrongDisc,          // disc 2 where disc 1 belongs, or the other way round
    Cancelled,
};

struct DiscResult {
    DiscVerdict verdict = DiscVerdict::Missing;
    std::wstring message;                   // a sentence for the player
    uint64_t bytes = 0;                     // of the files on the disc
};

// `progress` is called with 0..1 and stops the check by returning false.
DiscResult checkDisc(const Game& game, int disc, const fs::path& image,
                     const std::function<bool(double)>& progress = {});

struct PackagesResult {
    bool good = false;
    bool update = false;
    int packs = 0;
    std::wstring message;
};

// The folder with a player's title update and map packs (STFS packages).
PackagesResult checkPackages(const Game& game, const fs::path& folder);

// ---- the install folder --------------------------------------------------------

struct FolderResult {
    bool good = false;
    std::wstring message;                   // why not, or what to know; may be empty when good
};

inline constexpr size_t kLongestFolder = 40;
inline constexpr const wchar_t* kFolderMark = L"cod-setup.txt";   // what this program leaves in its folder

std::wstring defaultFolder(const Game& game);
// The path's form alone; checkFolder looks at the disk as well.
FolderResult checkFolderPath(const std::wstring& path);
FolderResult checkFolder(const Game& game, const std::wstring& path, uint64_t discBytes);
uint64_t bytesNeeded(uint64_t discBytes);

// ---- the build -----------------------------------------------------------------

// One argument as CommandLineToArgvW and the C runtime read it back.
std::wstring quoted(const std::wstring& argument);
std::wstring commandLine(const std::vector<std::wstring>& arguments);

struct Choices {
    const Game* game = nullptr;
    fs::path disc, installDisc, packages, folder;
    fs::path archive;                       // a source archive to use instead of the release's (tests)
    bool cleanAfter = true;

    fs::path source() const { return folder / L"src"; }
    fs::path play() const { return source() / L"out" / wide(game->pcFolder); }
};

std::wstring setupCommand(const Choices& choices, const std::wstring& powershell);

// Brings `target` to what `fresh` has: a file that is the same stays, with its
// date, so that what was built from it is not built again; one the new version
// no longer has is deleted if it is in `previous`, the version's list before.
// Returns the new list. Throws std::filesystem::filesystem_error.
std::vector<std::string> updateTree(const fs::path& fresh, const fs::path& target,
                                    const std::vector<std::string>& previous);

// How far setup.ps1 is, read from the lines it prints.
class Progress {
public:
    // One line of its output. True when what the window shows changed.
    bool line(const std::wstring& text);
    // The end of the running compile's log: ninja's last "[n/m]".
    bool compileLog(std::string_view tail);
    bool copied(uint64_t bytes, uint64_t total);

    double fraction() const { return at_; }
    const std::wstring& step() const { return step_; }
    // The log the running step writes, from the source folder; empty when it has none to follow.
    const std::wstring& log() const { return log_; }
    bool copying() const { return copying_; }
    // The last line that is an error's text rather than a step or a note.
    const std::wstring& lastProblem() const { return problem_; }

private:
    void enter(std::wstring step, double from, double to);
    void inside(double part);

    std::wstring step_, log_, problem_;
    double at_ = 0, from_ = 0, to_ = 0;
    int recompiled_ = 0, built_ = 0;
    bool copying_ = false;
};

// What to tell the player when setup.ps1 stopped.
std::wstring explainFailure(const std::wstring& problem);

// ---- playing --------------------------------------------------------------------

struct Mode {
    std::wstring name;                      // the launcher's: "Campaign"
    fs::path launcher;                      // the .cmd
    fs::path executable;
    std::vector<std::wstring> arguments;
    std::string launchData;                 // MW2_LAUNCH_DATA, or empty
};

// The ways to play that a finished build left in its folder, campaign first.
std::vector<Mode> modesIn(const fs::path& play);
bool readLauncher(const std::string& text, const fs::path& launcher, Mode& mode);

// ---- the window's steps ----------------------------------------------------------

enum class Page { Discs, Folder, Build };
enum class Work { Idle, Running, Failed, Cancelled, Done };

// Which page is shown and what may be pressed. A check's answer counts only
// for the file it was asked about: `ticket` tells a late one apart.
class Wizard {
public:
    explicit Wizard(const Game& game) { setGame(game); }

    void setGame(const Game& game);
    const Game& game() const { return *game_; }

    enum Slot { Disc1, Disc2, Packages, Slots };
    int choose(Slot slot, const std::wstring& path);         // returns the check's ticket; 0 for an empty path
    bool checked(Slot slot, int ticket, bool good, std::wstring message, uint64_t bytes = 0);
    bool needs(Slot slot) const;                             // is it shown at all
    bool required(Slot slot) const;
    bool checking(Slot slot) const { return slots_[slot].checking; }
    bool good(Slot slot) const { return slots_[slot].good; }
    const std::wstring& path(Slot slot) const { return slots_[slot].path; }
    const std::wstring& message(Slot slot) const { return slots_[slot].message; }
    uint64_t discBytes() const { return slots_[Disc1].bytes; }

    void setFolder(FolderResult result) { folder_ = std::move(result); }
    const FolderResult& folder() const { return folder_; }

    Page page() const { return page_; }
    Work work() const { return work_; }
    bool canNext() const;
    bool canBack() const { return page_ != Page::Discs && work_ != Work::Running; }
    bool canBuild() const;
    bool canPlay() const { return page_ == Page::Build && work_ == Work::Done; }
    bool next();
    bool back();
    bool start();
    void finished(Work how);                                 // Failed, Cancelled or Done
    void alreadyBuilt();                                     // a folder that has the game: straight to playing

private:
    bool discsGood() const;

    struct State {
        std::wstring path, message;
        uint64_t bytes = 0;
        int ticket = 0;
        bool checking = false, good = false;
    };
    const Game* game_ = nullptr;
    std::array<State, Slots> slots_;
    FolderResult folder_;
    Page page_ = Page::Discs;
    Work work_ = Work::Idle;
    int tickets_ = 0;
};

// ---- the command line --------------------------------------------------------------

struct Options {
    enum class Mode { Window, Help, Check, DryRun, Build, SelfTest, Version } mode = Mode::Window;
    Choices choices;
    std::wstring error;
};

Options readArguments(const std::vector<std::wstring>& arguments, const Game* branded);
extern const wchar_t* const kUsage;

} // namespace setup
