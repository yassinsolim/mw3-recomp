// The launcher's .env (launcher/settings.cpp): what the player's own file
// looks like after a setting is changed, and what is left of it when the
// write cannot be finished.
//
//   * A line the player wrote by hand -- a comment, a blank line, a switch
//     the launcher has no row for -- is written back where it was, and the
//     launcher's own change is made in place.
//   * A write that falls short (the disk is full) leaves the file as it was,
//     rather than the cut-off copy a truncating write leaves.
//
// It runs in a folder of its own, since the launcher's file is ".env" in the
// working directory.
#include "launcher/settings.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

namespace fs = std::filesystem;

namespace
{
    int g_failures = 0;

    void Check(bool ok, const std::string& what)
    {
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }

    std::string Read(const fs::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    }

    void Write(const fs::path& path, const std::string& text)
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << text;
    }

    size_t At(const std::string& text, const char* piece)
    {
        return text.find(piece);
    }
}

int main()
{
    const fs::path folder = fs::temp_directory_path() / "mw3-launcher-settings-test";
    std::error_code ec;
    fs::remove_all(folder, ec);
    fs::create_directories(folder);
    fs::current_path(folder);

    // A hand-edited file: notes, a blank line, a switch of the game's own,
    // in an order that is not the alphabet's.
    Write(".env",
          "# my settings: the 144 Hz monitor\n"
          "\n"
          "MW2_ZEBRA=1\n"
          "# MW2_FOV=100 is too wide for me\n"
          "MW2_ALPHA=7\n"
          "# last word\n");
    settings::Load();
    settings::SetFullscreen(true);
    {
        const std::string now = Read(".env");
        Check(At(now, "# my settings: the 144 Hz monitor\n") != std::string::npos, "a comment line is kept");
        Check(At(now, "# MW2_FOV=100 is too wide for me\n") != std::string::npos, "a comment that holds an = is kept");
        Check(At(now, "# last word\n") != std::string::npos, "the last comment is kept");
        Check(At(now, "MW2_ZEBRA=1\n") != std::string::npos && At(now, "MW2_ALPHA=7\n") != std::string::npos,
              "the switches of the player's own are kept");
        Check(At(now, "MW2_ZEBRA=1") < At(now, "MW2_ALPHA=7"), "the player's own order is kept");
        Check(At(now, "MW2_FULLSCREEN=1\n") != std::string::npos, "the change is written");
        Check(At(now, "\n\nMW2_ZEBRA") != std::string::npos, "the blank line is kept");
    }

    // A change to a line that is there is made where it is, and one that goes
    // takes only its own line.
    settings::SetFullscreen(false);
    settings::SetUnlockAll(false);
    settings::SetStretch(true);
    settings::SetStretch(false);
    {
        const std::string now = Read(".env");
        Check(At(now, "MW2_FULLSCREEN=0\n") != std::string::npos && At(now, "MW2_FULLSCREEN=1") == std::string::npos,
              "a changed line is changed in place");
        Check(At(now, "MW2_STRETCH") == std::string::npos, "a line the launcher takes away is gone");
        Check(At(now, "# my settings: the 144 Hz monitor\n") == 0, "the first comment is still first");
    }

    // The next start reads what was written.
    settings::Load();
    Check(!settings::Fullscreen() && !settings::UnlockAll(), "the file reads back");

    // A .env saved with a byte order mark (an editor's "UTF-8 with BOM", older
    // Notepad's "UTF-8") has EF BB BF in front of its first line, the setup's
    // own MW2_UNLOCK_ALL. The launcher must read that line under its own name,
    // as the game does (runtime/settings.cpp), and a change to it must replace
    // it, not leave the old value in front of the new one.
    Write(".env", "\xEF\xBB\xBF" "MW2_UNLOCK_ALL=0\r\nMW2_FULLSCREEN=1\r\n");
    settings::Load();
    Check(!settings::UnlockAll(), "the first line, behind a byte order mark, is read");
    Check(settings::Fullscreen(), "the line after it is read");
    settings::SetUnlockAll(true);
    {
        const std::string now = Read(".env");
        size_t lines = 0;
        for (size_t at = now.find("MW2_UNLOCK_ALL="); at != std::string::npos; at = now.find("MW2_UNLOCK_ALL=", at + 1)) lines++;
        Check(lines == 1, "a change to the first line replaces it: " + std::to_string(lines) + " MW2_UNLOCK_ALL lines");
        Check(now.find("MW2_UNLOCK_ALL=0") == std::string::npos, "the old value is gone");
    }
    settings::Load();
    Check(settings::UnlockAll() && settings::Fullscreen(), "and it reads back");

#ifndef _WIN32
    // The disk is full part-way through the write. Nothing may be left of the
    // file but what was in it before: the limit on a file's size stands for
    // the full disk, and the signal that crossing it raises is ignored so that
    // the write fails instead of the test.
    std::string big = "# a long hand-written file\n";
    for (int i = 0; i < 100; i++) big += "MW2_KEEP_" + std::to_string(100 + i) + "=" + std::string(20, 'x') + "\n";
    Write(".env", big);
    settings::Load();
    std::signal(SIGXFSZ, SIG_IGN);
    rlimit before{};
    getrlimit(RLIMIT_FSIZE, &before);
    rlimit limited = before;
    limited.rlim_cur = 1000;
    setrlimit(RLIMIT_FSIZE, &limited);
    settings::SetFullscreen(true);
    setrlimit(RLIMIT_FSIZE, &before);
    const std::string cut = Read(".env");
    std::printf("full disk: %zu of the %zu bytes left\n", cut.size(), big.size());
    Check(cut == big, "a write that falls short leaves the file as it was");
#endif

    fs::current_path(folder.parent_path());
    fs::remove_all(folder, ec);
    if (g_failures) { std::fprintf(stderr, "launcher-settings-test: %d failed\n", g_failures); return 1; }
    std::printf("launcher-settings-test ok\n");
    return 0;
}
