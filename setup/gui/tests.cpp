// Tests of core.h and engine.h with made-up discs, packages and scripts: no
// game file and no network is needed.
#include "engine.h"

#include <windows.h>
#include <shellapi.h>
#include <objbase.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>

using namespace setup;

static int failures = 0, checks = 0;
#define CHECK(what) (++checks, (what) ? void() : (++failures, void(std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what))))

static fs::path scratch;

static void write(const fs::path& path, const std::string& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary | std::ios::trunc) << bytes;
}

static std::string read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(file), {} };
}

static std::string littleBytes(uint32_t value, int count = 4) {
    std::string text;
    for (int i = 0; i < count; ++i) text += char(value >> (8 * i));
    return text;
}

static std::string bigBytes(uint32_t value) {
    std::string text;
    for (int i = 24; i >= 0; i -= 8) text += char(value >> i);
    return text;
}

// ---- a disc ---------------------------------------------------------------------------

struct Made { std::string name, bytes; };

// One folder per level, each entry the right child of the one before.
static void put(std::string& image, uint64_t at, const std::string& bytes) {
    if (image.size() < at + bytes.size()) image.resize(size_t(at + bytes.size()));
    std::copy(bytes.begin(), bytes.end(), image.begin() + std::ptrdiff_t(at));
}

static std::pair<uint32_t, uint32_t> folder(std::string& image, uint64_t base, uint32_t& sector, const std::vector<Made>& files, const std::string& path) {
    std::vector<std::pair<std::string, bool>> names;
    for (const Made& file : files) {
        if (file.name.compare(0, path.size(), path)) continue;
        const std::string rest = file.name.substr(path.size());
        const std::string name = rest.substr(0, rest.find('/'));
        if (std::none_of(names.begin(), names.end(), [&](const auto& other) { return other.first == name; })) names.emplace_back(name, rest != name);
    }
    std::string table;
    for (size_t i = 0; i < names.size(); ++i) {
        const auto& [name, inner] = names[i];
        uint32_t start = 0, size = 0;
        if (inner) {
            std::tie(start, size) = folder(image, base, sector, files, path + name + "/");
        } else {
            const auto file = std::find_if(files.begin(), files.end(), [&](const Made& other) { return other.name == path + name; });
            start = sector;
            size = uint32_t(file->bytes.size());
            put(image, base + start * 2048ull, file->bytes);
            sector += size / 2048 + 1;
        }
        const size_t end = (table.size() + 14 + name.size() + 3) / 4 * 4;
        table += littleBytes(0, 2) + littleBytes(i + 1 < names.size() ? uint32_t(end / 4) : 0, 2) + littleBytes(start) + littleBytes(size);
        table += char(inner ? 0x10 : 0x80);
        table += char(name.size());
        table += name;
        table.resize(end, '\xFF');
    }
    const uint32_t start = sector;
    put(image, base + start * 2048ull, table);
    sector += uint32_t(table.size() / 2048 + 1);
    return { start, uint32_t(table.size()) };
}

static fs::path disc(const std::wstring& name, const std::vector<Made>& files, uint64_t base = 0) {
    std::string image;
    uint32_t sector = 40;
    const auto [start, size] = folder(image, base, sector, files, "");
    image.resize(size_t(base + sector * 2048ull));
    put(image, base + 32 * 2048, "MICROSOFT*XBOX*MEDIA" + littleBytes(start) + littleBytes(size));
    put(image, base + 32 * 2048 + 0x7EC, "MICROSOFT*XBOX*MEDIA");
    const fs::path path = scratch / name;
    write(path, image);
    return path;
}

static std::string xex(uint32_t title, const std::string& more) {
    std::string bytes = "XEX2" + std::string(16, '\0') + bigBytes(1) + bigBytes(0x00040006) + bigBytes(0x40);
    bytes.resize(0x40);
    return bytes + std::string(12, '\0') + bigBytes(title) + more;
}

static bool says(const std::wstring& message, const wchar_t* part) { return message.find(part) != message.npos; }

static void testDiscs() {
    CHECK(sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(games().size() == 9);

    // The real game's executables cannot be here: a game with made-up ones.
    const std::string main = xex(0x41560914, std::string(3000, 'a')), online = xex(0x41560914, std::string(5000, 'b'));
    const std::string mainHash = sha256(main), onlineHash = sha256(online);
    Game game = *gameNamed("aw");
    game.executables[0].sha256 = { nullptr, mainHash.c_str() };
    game.executables[1].sha256 = { onlineHash.c_str(), nullptr };
    const std::vector<Made> files = { { "Default.xex", main }, { "default_mp.xex", online }, { "video/intro.bik", std::string(9000, 'v') } };

    // At the start of the file, and behind the video partition of a full dump.
    for (const uint64_t base : { 0ull, 0x2080000ull }) {
        const DiscResult good = checkDisc(game, 1, disc(L"good.iso", files, base));
        CHECK(good.verdict == DiscVerdict::Good);
        CHECK(good.bytes == main.size() + online.size() + 9000);
    }
    const fs::path one = disc(L"good.iso", files);
    CHECK(checkDisc(game, 2, one).verdict == DiscVerdict::WrongDisc);
    CHECK(checkDisc(game, 1, one, [](double) { return false; }).verdict == DiscVerdict::Cancelled);
    CHECK(checkDisc(*gameNamed("aw"), 1, one).verdict == DiscVerdict::OtherBuild);
    const DiscResult other = checkDisc(*gameNamed("mw2"), 1, one);
    CHECK(other.verdict == DiscVerdict::OtherGame && says(other.message, L"disc of Call of Duty: Advanced Warfare"));

    std::vector<Made> second;
    for (const char* name : game.installPackages) second.push_back({ name, "package" });
    const fs::path two = disc(L"two.iso", second);
    CHECK(checkDisc(game, 2, two).verdict == DiscVerdict::Good);
    CHECK(checkDisc(game, 1, two).verdict == DiscVerdict::WrongDisc);
    CHECK(checkDisc(*gameNamed("ghosts"), 2, two).verdict == DiscVerdict::OtherGame);
    second.pop_back();
    CHECK(checkDisc(game, 2, disc(L"half.iso", second)).verdict == DiscVerdict::OtherGame);

    const std::vector<Made> single = { files[0] };
    CHECK(checkDisc(game, 1, disc(L"single.iso", single)).verdict == DiscVerdict::OtherBuild);
    std::vector<Made> patched = files;
    patched[1].bytes.back() = 'c';
    const DiscResult changed = checkDisc(game, 1, disc(L"patched.iso", patched));
    CHECK(changed.verdict == DiscVerdict::OtherBuild && says(changed.message, L"default_mp.xex"));

    const std::string whole = read(one);
    write(scratch / L"short.iso", whole.substr(0, 40 * 2048 + 6000));
    CHECK(checkDisc(game, 1, scratch / L"short.iso").verdict == DiscVerdict::CutShort);
    write(scratch / L"text.iso", "not a disc");
    CHECK(checkDisc(game, 1, scratch / L"text.iso").verdict == DiscVerdict::NotADisc);
    CHECK(checkDisc(game, 1, scratch / L"none.iso").verdict == DiscVerdict::Missing);
    CHECK(checkDisc(game, 1, scratch).verdict == DiscVerdict::Missing);

    // Damaged tables end the check, whatever they point at.
    for (size_t at = 40 * 2048; at < whole.size(); at += 7) {
        std::string broken = whole.substr(0, 60 * 2048);
        for (size_t i = at; i < broken.size() && i < at + 4; ++i) broken[i] = '\xEE';
        if (at > 60 * 2048) break;
        if (at % 5 == 0) { write(scratch / L"broken.iso", broken); checkDisc(game, 1, scratch / L"broken.iso"); }
    }
    // Folders that hold themselves, over and over, are listed once.
    std::string looped = whole, table;
    for (uint32_t i = 0; i < 64; ++i)
        table += littleBytes(0, 2) + littleBytes(i < 63 ? (i + 1) * 4 : 0, 2) + littleBytes(40) + littleBytes(1024) + "\x10\x01" "a\xFF";
    looped.replace(40 * 2048, table.size(), table);
    looped.replace(32 * 2048 + 20, 8, littleBytes(40) + littleBytes(1024));
    write(scratch / L"looped.iso", looped);
    CHECK(checkDisc(game, 1, scratch / L"looped.iso").verdict == DiscVerdict::CutShort);
}

static std::string package(uint32_t title, uint32_t kind, uint32_t blocks = 1, size_t cut = 0) {
    std::string bytes(0xB000 + size_t(blocks) * 0x1000 - cut, '\0');
    put(bytes, 0, "LIVE");
    put(bytes, 0x344, bigBytes(kind));
    put(bytes, 0x360, bigBytes(title));
    put(bytes, 0x395, bigBytes(blocks));
    return bytes;
}

static void testPackages() {
    const Game &bo3 = *gameNamed("bo3"), &mw3 = *gameNamed("mw3");
    const fs::path dlc = scratch / L"dlc";
    write(dlc / L"000B0000" / L"TU", package(bo3.titleId, 0x000B0000));
    write(dlc / L"00000002" / L"PACK", package(bo3.titleId, 2));
    write(dlc / L"readme", "text");
    const PackagesResult both = checkPackages(bo3, dlc);
    CHECK(both.good && both.update && both.packs == 1);
    const PackagesResult wrong = checkPackages(mw3, dlc);
    CHECK(!wrong.good && says(wrong.message, L"another game"));
    write(dlc / L"000B0000" / L"TU", package(bo3.titleId, 0x000B0000, 3, 10));
    const PackagesResult cut = checkPackages(bo3, dlc);
    CHECK(!cut.good && says(cut.message, L"incomplete"));
    CHECK(!checkPackages(bo3, scratch / L"nowhere").good);
    write(scratch / L"maps" / L"PACK", package(mw3.titleId, 2));
    CHECK(checkPackages(mw3, scratch / L"maps").good);
}

// ---- folders and arguments ---------------------------------------------------------------

static void testFolders() {
    for (const Game& game : games()) CHECK(checkFolderPath(defaultFolder(game)).good);
    CHECK(checkFolderPath(L"D:\\Games\\mw3").good);
    for (const wchar_t* bad : { L"", L"C:", L"C:\\", L"C:\\\\", L"Games\\mw3", L"\\\\server\\share\\mw3", L"C:\\My Games\\mw3", L"C:\\Spiele\\\u00fc",
                                L"C:\\Games\\a&b", L"C:\\Games\\..\\mw3", L"C:\\Games\\%TEMP%", L"C:\\Windows\\mw3", L"C:\\Program", L"C:\\Users\\a\\OneDrive\\mw3" })
        CHECK(!checkFolderPath(bad).good);
    const std::wstring longest = L"C:\\" + std::wstring(kLongestFolder - 3, L'a');
    CHECK(checkFolderPath(longest).good);
    CHECK(!checkFolderPath(longest + L"a").good);

    // On the disk: the scratch folder is too deep for the rule, so its drive's root would do; the
    // checks that need one are made where the path is short enough.
    const fs::path base = fs::path(L"C:\\cod-setup-test-" + std::to_wstring(GetCurrentProcessId() % 100000));
    std::error_code error;
    if (!fs::create_directory(base, error)) { std::printf("skipped: no folder can be made in C:\\\n"); return; }
    const Game &mw3 = *gameNamed("mw3"), &mw2 = *gameNamed("mw2");
    const auto check = [&](const Game& game, const wchar_t* name, uint64_t bytes = 0) { return checkFolder(game, (base / name).wstring(), bytes); };
    CHECK(!check(mw3, L"new", 1ull << 60).good);                // no drive has that much room
    CHECK(says(check(mw3, L"new", 1ull << 60).message, L"Not enough space"));
    CHECK(!fs::exists(base / L"new"));                          // looking makes nothing
    write(base / L"full" / L"letter.txt", "mine");
    CHECK(!check(mw3, L"full").good);
    CHECK(!checkFolder(mw3, (base / L"full" / L"letter.txt").wstring(), 0).good);
    write(base / L"ours" / kFolderMark, "mw3\r\nmore\n");
    CHECK(check(mw3, L"ours", 1ull << 60).good);                // what it needs may be in it already
    CHECK(says(check(mw2, L"ours").message, L"Another game"));
    fs::remove_all(base, error);
}

static std::vector<std::wstring> readBack(const std::wstring& line) {
    int count = 0;
    LPWSTR* const list = CommandLineToArgvW(line.c_str(), &count);
    std::vector<std::wstring> arguments(list, list + count);
    LocalFree(list);
    return arguments;
}

static void testQuoting() {
    const std::vector<std::wstring> hard = {
        L"program.exe", L"", L"plain", L"two words", L"C:\\ends in a slash\\", L"C:\\plain\\", L"a\"quote", L"slash\\\"quote", L"\\\\\"", L"tab\there",
        L"(brackets) & 100% ^ !", L"D:\\Spiele\\\u00dcber (USA, Europe) [disc 1].iso", L"it's; $env:PATH `n" };
    CHECK(readBack(commandLine(hard)) == hard);

    Choices choices;
    choices.game = gameNamed("aw");
    choices.disc = L"D:\\My discs\\it's (Disc 1).iso";
    choices.installDisc = L"D:\\My discs\\disc 2.iso";
    choices.packages = L"D:\\dlc\\";
    choices.folder = L"C:\\Games\\aw";
    const std::vector<std::wstring> expected = {
        L"C:\\Windows\\powershell.exe", L"-NoProfile", L"-NonInteractive", L"-ExecutionPolicy", L"Bypass", L"-File", L"C:\\Games\\aw\\src\\setup\\setup.ps1",
        L"-Game", L"aw", L"-Build", L"pc", L"-Yes", L"-Iso", L"D:\\My discs\\it's (Disc 1).iso", L"-InstallIso", L"D:\\My discs\\disc 2.iso", L"-Dlc", L"D:\\dlc\\" };
    CHECK(readBack(setupCommand(choices, L"C:\\Windows\\powershell.exe")) == expected);
}

static void testArguments() {
    using Mode = Options::Mode;
    const Options build = readArguments({ L"--build", L"--game", L"bo3", L"--iso", L"D:\\a b.iso", L"--dlc", L"D:\\x", L"--keep-build-files" }, nullptr);
    CHECK(build.error.empty() && build.mode == Mode::Build && build.choices.game == gameNamed("bo3"));
    CHECK(build.choices.disc == L"D:\\a b.iso" && build.choices.folder == L"C:\\Games\\bo3" && !build.choices.cleanAfter);
    CHECK(readArguments({}, nullptr).mode == Mode::Window);
    CHECK(!readArguments({ L"--check", L"--iso", L"x" }, nullptr).error.empty());           // which game?
    CHECK(readArguments({ L"--check", L"--iso", L"x" }, gameNamed("mw2")).error.empty());
    CHECK(!readArguments({ L"--check" }, gameNamed("mw2")).error.empty());
    CHECK(!readArguments({ L"--game", L"mw3" }, gameNamed("mw2")).error.empty());
    CHECK(!readArguments({ L"--iso" }, gameNamed("mw2")).error.empty());
    CHECK(!readArguments({ L"--isso", L"x" }, gameNamed("mw2")).error.empty());
    CHECK(gameOfFileName(L"C:\\Downloads\\bo3-windows-setup.exe") == gameNamed("bo3"));
    CHECK(gameOfFileName(L"MW2-setup (1).exe") == gameNamed("mw2"));
    CHECK(gameOfFileName(L"cod-setup-gui.exe") == nullptr);
}

// ---- the build -----------------------------------------------------------------------------

static void testUpdate() {
    const fs::path fresh = scratch / L"fresh", target = scratch / L"target";
    write(fresh / L"same.cpp", "same");
    write(fresh / L"changed.cpp", "new");
    write(fresh / L"in" / L"added.cpp", "added");
    write(target / L"same.cpp", "same");
    write(target / L"changed.cpp", "old");
    write(target / L"gone.cpp", "gone");
    write(target / L"out" / L"game.exe", "built");
    write(scratch / L"outside.txt", "keep");
    const auto old = fs::file_time_type::clock::now() - std::chrono::hours(48);
    fs::last_write_time(target / L"same.cpp", old);
    fs::last_write_time(fresh / L"changed.cpp", old - std::chrono::hours(48));      // the archive's date
    fs::last_write_time(target / L"changed.cpp", old);

    std::vector<std::string> list = updateTree(fresh, target, { "same.cpp", "gone.cpp", "../outside.txt", "C:/Windows/none" });
    std::sort(list.begin(), list.end());
    CHECK((list == std::vector<std::string>{ "changed.cpp", "in/added.cpp", "same.cpp" }));
    CHECK(fs::last_write_time(target / L"same.cpp") == old);            // not compiled again
    CHECK(read(target / L"changed.cpp") == "new");
    CHECK(fs::last_write_time(target / L"changed.cpp") > old);          // compiled again
    CHECK(!fs::exists(target / L"gone.cpp"));
    CHECK(read(target / L"in" / L"added.cpp") == "added");
    CHECK(fs::exists(target / L"out" / L"game.exe") && fs::exists(scratch / L"outside.txt"));
}

static void testProgress() {
    Progress progress;
    double last = 0;
    const auto line = [&](const wchar_t* text) {
        progress.line(text);
        CHECK(progress.fraction() >= last && progress.fraction() <= 1);
        last = progress.fraction();
    };
    line(L"[00:00:01] tools");
    line(L"    cmake: C:\\cmake.exe");
    line(L"[00:00:09] download cmake 3.31");
    line(L"[00:01:00] build XenonRecomp");
    line(L"[00:02:00] recompile default.xex");
    line(L"[00:02:30] recompile default_mp.xex");
    line(L"[00:03:00] copy the game files (one time)");
    CHECK(progress.copying());
    const double before = progress.fraction();
    CHECK(progress.copied(50, 100) && progress.fraction() > before);
    line(L"[00:09:00] build the Windows campaign (log: out\\logs\\pc_sp.log)");
    CHECK(!progress.copying());
    CHECK(progress.log() == L"out\\logs\\pc_sp.log");
    CHECK(progress.step() == L"Compiling the campaign");
    const double start = progress.fraction();
    CHECK(progress.compileLog("[10/100] Building a\r\n[50/100] Building b\r\n[51/1"));       // cut off while written
    const double half = progress.fraction();
    CHECK(progress.compileLog("[100/100] Linking mw2.exe\n"));
    CHECK(std::abs((half - start) * 2 - (progress.fraction() - start)) < 1e-9);
    CHECK(!progress.compileLog("warning: a[3/4 b [x/y] [5/0]"));
    line(L"[00:20:00] build the Windows multiplayer (log: out\\logs\\pc_mp.log)");
    line(L"[00:30:00] done");
    CHECK(progress.fraction() == 1);

    Progress failed;
    failed.line(L"[00:00:01] build XenonRecomp");
    failed.line(L"ninja.exe failed with exit code 1 (log: C:\\Games\\mw3\\src\\out\\logs\\x.log). The last");
    failed.line(L"lines are above.");
    failed.line(L"At C:\\Games\\mw3\\src\\setup\\setup.ps1:1202 char:9");
    failed.line(L"+         throw");
    failed.line(L"CategoryInfo");
    CHECK(explainFailure(failed.lastProblem()) == L"ninja.exe failed with exit code 1 (log: C:\\Games\\mw3\\src\\out\\logs\\x.log). The last lines are above.");
    CHECK(says(explainFailure(L"curl.exe failed with exit code 6"), L"internet"));
    CHECK(!explainFailure(L"").empty());
}

static void testLaunchers() {
    const fs::path play = scratch / L"pc-bo2";
    write(play / L"Multiplayer.cmd", "@echo off\r\nrem x.exe y\r\ncd /d \"%~dp0\"\r\nbo2mp.exe game\\default_mp.xex game\r\n");
    write(play / L"Zombies.cmd", "@echo off\r\ncd /d \"%~dp0\"\r\nset MW2_LAUNCH_DATA=0000000b01\r\nbo2mp.exe game\\default_mp.xex game\r\n");
    write(play / L"Campaign.cmd", "@echo off\r\ncd /d \"%~dp0\"\r\nbo2.exe game\\default.xex game\r\n");
    write(play / L"bo2.exe", "");
    write(play / L"bo2mp.exe", "");
    CHECK(modesIn(play).empty());                               // no game files yet
    write(play / L"game" / L"default.xex", "");
    const std::vector<Mode> modes = modesIn(play);
    CHECK(modes.size() == 3 && modes[0].name == L"Campaign" && modes[1].name == L"Multiplayer" && modes[2].name == L"Zombies");
    if (modes.size() == 3) {
        CHECK(modes[2].launchData == "0000000b01" && modes[1].launchData.empty());
        CHECK((modes[2].arguments == std::vector<std::wstring>{ L"game\\default_mp.xex", L"game" }));
        CHECK(modes[2].executable == play / L"bo2mp.exe");
    }
    fs::remove(play / L"bo2.exe");
    CHECK(modesIn(play).size() == 2);
    write(play / L"game-copy-unfinished.txt", "");
    CHECK(modesIn(play).empty());
}

static void testWizard() {
    Wizard wizard(*gameNamed("aw"));
    CHECK(!wizard.next() && !wizard.canBack());
    const int first = wizard.choose(Wizard::Disc1, L"a.iso");
    const int again = wizard.choose(Wizard::Disc1, L"b.iso");
    CHECK(!wizard.checked(Wizard::Disc1, first, true, L"late"));    // of a file no longer chosen
    CHECK(wizard.checking(Wizard::Disc1) && !wizard.canNext());
    CHECK(wizard.checked(Wizard::Disc1, again, true, L"", 7) && wizard.discBytes() == 7);
    CHECK(!wizard.canNext());                                       // the second disc
    wizard.checked(Wizard::Disc2, wizard.choose(Wizard::Disc2, L"c.iso"), true, L"");
    CHECK(wizard.canNext());                                        // the update is optional
    wizard.checked(Wizard::Packages, wizard.choose(Wizard::Packages, L"dlc"), false, L"");
    CHECK(!wizard.canNext());                                       // but not a wrong one
    wizard.choose(Wizard::Packages, L"");
    CHECK(wizard.next() && wizard.page() == Page::Folder && !wizard.next());
    wizard.setFolder({ true, L"" });
    CHECK(wizard.next() && wizard.page() == Page::Build && !wizard.canPlay());
    CHECK(wizard.start() && !wizard.start() && !wizard.back());
    wizard.finished(Work::Failed);
    CHECK(!wizard.canPlay() && wizard.start());                     // try again
    wizard.finished(Work::Done);
    CHECK(wizard.canPlay());

    wizard.setGame(*gameNamed("bo3"));
    CHECK(wizard.page() == Page::Discs && !wizard.needs(Wizard::Disc2));
    wizard.checked(Wizard::Disc1, wizard.choose(Wizard::Disc1, L"a.iso"), true, L"");
    CHECK(!wizard.canNext());                                       // its update is needed

    wizard.setGame(*gameNamed("mw3"));
    wizard.setFolder({ true, L"" });
    wizard.alreadyBuilt();
    CHECK(wizard.canPlay() && !wizard.canBuild() && wizard.back() && wizard.page() == Page::Discs);
}

// A whole run with a script in setup.ps1's place, from an archive.
static void testBuild() {
    const fs::path base = scratch / L"build";
    const fs::path tree = base / L"port-1";
    write(tree / L"setup" / L"setup.ps1", R"(param($Game, $Build, [switch]$Yes, $Iso)
Write-Host "[00:00:01] tools"
if ((Split-Path $Iso -Leaf) -eq 'bad.iso') { throw 'The disc is not right.' }
if ((Split-Path $Iso -Leaf) -eq 'slow.iso') { Set-Content "$PSScriptRoot\..\pid.txt" $PID; Start-Sleep 60 }
$pc = "$PSScriptRoot\..\out\pc"
New-Item -ItemType Directory -Force "$pc\game", "$PSScriptRoot\..\out\build-pc-sp", "$PSScriptRoot\..\ppc" | Out-Null
Set-Content "$pc\game\default.xex" $Iso
Set-Content "$pc\mw3.exe" ''
Set-Content "$pc\Campaign.cmd" 'mw3.exe game\default.xex game'
Write-Host "[00:00:02] done"
)");
    const auto archive = [&](const wchar_t* name) {
        wchar_t folder[MAX_PATH];
        GetSystemDirectoryW(folder, MAX_PATH);
        std::wstring command = commandLine({ (fs::path(folder) / L"tar.exe").wstring(), L"-a", L"-cf", (base / name).wstring(), L"-C", base.wstring(), L"port-1" });
        STARTUPINFOW startup{ sizeof startup };
        PROCESS_INFORMATION started{};
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &started)) return false;
        WaitForSingleObject(started.hProcess, INFINITE);
        CloseHandle(started.hProcess);
        CloseHandle(started.hThread);
        return fs::exists(base / name);
    };
    CHECK(archive(L"port.zip"));

    Choices choices;
    choices.game = gameNamed("mw3");
    choices.folder = base / L"to";
    choices.archive = base / L"port.zip";
    std::atomic<bool> cancel{ false };
    double last = 0;
    std::wstring lines;
    const auto tell = [&](const Update& update) { last = update.fraction; lines += update.line + L"\n"; };

    choices.disc = base / L"bad.iso";
    Outcome outcome = build(choices, tell, cancel);
    CHECK(outcome.work == Work::Failed && outcome.message == L"The disc is not right.");

    choices.disc = base / L"it's good (1).iso";
    lines.clear();
    outcome = build(choices, tell, cancel);
    CHECK(outcome.work == Work::Done && last == 1);
    CHECK(says(lines, L"is here already"));                         // not unpacked twice
    CHECK(read(choices.play() / L"game" / L"default.xex").rfind(choices.disc.string(), 0) == 0);
    CHECK(modesIn(choices.play()).size() == 1);
    CHECK(!fs::exists(choices.source() / L"out" / L"build-pc-sp") && fs::exists(choices.source() / L"ppc"));
    CHECK(read(choices.folder / kFolderMark).rfind("mw3\n", 0) == 0);
    CHECK(says(wide(read(choices.folder / L"setup-log.txt")), L"[00:00:02] done"));

    // A new version of the archive replaces the source and keeps the game.
    write(tree / L"new.txt", "new");
    fs::remove(base / L"port.zip");
    CHECK(archive(L"port.zip"));
    outcome = build(choices, tell, cancel);
    CHECK(outcome.work == Work::Done && fs::exists(choices.source() / L"new.txt"));

    // Stopping ends the script itself, not only the wait for it.
    choices.disc = base / L"slow.iso";
    const ULONGLONG before = GetTickCount64();
    outcome = build(choices, [&](const Update& update) { if (update.line == L"[00:00:01] tools") cancel = true; }, cancel);
    CHECK(outcome.work == Work::Cancelled && GetTickCount64() - before < 30000);
    const DWORD process = DWORD(std::atoi(read(choices.source() / L"pid.txt").c_str()));
    if (process) {
        const HANDLE still = OpenProcess(SYNCHRONIZE, FALSE, process);
        CHECK(!still || WaitForSingleObject(still, 2000) == WAIT_OBJECT_0);
        if (still) CloseHandle(still);
    }

    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    const std::vector<Mode> modes = modesIn(choices.play());
    CHECK(!modes.empty() && makeShortcut(*choices.game, modes[0], base).empty());
    CHECK(fs::exists(base / L"Call of Duty Modern Warfare 3 - Campaign.lnk"));
    CoUninitialize();
}

int main() {
    wchar_t temporary[MAX_PATH];
    GetTempPathW(MAX_PATH, temporary);
    scratch = fs::path(temporary) / (L"cod-setup-tests-" + std::to_wstring(GetCurrentProcessId()));
    fs::create_directories(scratch);
    testDiscs();
    testPackages();
    testFolders();
    testQuoting();
    testArguments();
    testUpdate();
    testProgress();
    testLaunchers();
    testWizard();
    testBuild();
    std::error_code ignored;
    fs::remove_all(scratch, ignored);
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
