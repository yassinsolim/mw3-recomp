// The launcher's rename of a profile and its choice of who plays at the first
// controller (launcher/profile.cpp, profile::Rename and PlayAs): both rewrite
// saves/profiles.txt, the book of the machine's players, whose lines the game
// reads at its next start (runtime/signin.cpp).
//
//   * The lines the launcher has no use for (`machine`, which tells the game
//     the numbers are this machine's) are written back with the rest.
//   * A write that falls short (the disk is full) leaves the book as it was.
//     Cut off, it loses the profiles after the cut -- and with them the stats
//     kept under their numbers -- and, with `machine` gone, the game takes
//     the profiles for another machine's and gives every one a new number.
//
// It runs in a folder of its own, since the launcher's paths are under
// "saves" in the working directory.
#include "launcher/profile.h"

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
}

int main()
{
    const fs::path folder = fs::temp_directory_path() / "mw3-launcher-profiles-test";
    std::error_code ec;
    fs::remove_all(folder, ec);
    fs::create_directories(folder / "saves");
    fs::current_path(folder);

    const std::string book =
        "machine 00000000deadbeef\n"
        "first 000000000001\n"
        "000000000001 Alice\n"
        "000000000002 Bob\n"
        "000000000003 Carol the Third\n";
    Write("saves/profiles.txt", book);

    profile::Player bob;
    bob.id = 2;
    std::string error;

    Check(profile::PlayAs(bob, error), "a profile is put at the first controller: " + error);
    {
        const std::string now = Read("saves/profiles.txt");
        Check(now.find("first 000000000002\n") != std::string::npos, "first is Bob's");
        Check(now.find("machine 00000000deadbeef\n") != std::string::npos, "the machine line is kept");
        Check(now.find("000000000001 Alice\n") != std::string::npos && now.find("000000000003 Carol the Third\n") != std::string::npos,
              "the other profiles are kept");
    }
    Check(profile::Rename(bob, "Robert", error), "a profile is renamed: " + error);
    Check(Read("saves/profiles.txt").find("000000000002 Robert\n") != std::string::npos, "the new name is written");

#ifndef _WIN32
    // The disk is full part-way through the write: the limit on a file's size
    // stands for it, and the signal that crossing it raises is ignored so that
    // the write fails instead of the test.
    const std::string whole = Read("saves/profiles.txt");
    std::signal(SIGXFSZ, SIG_IGN);
    rlimit before{};
    getrlimit(RLIMIT_FSIZE, &before);
    rlimit limited = before;
    limited.rlim_cur = 50;
    setrlimit(RLIMIT_FSIZE, &limited);
    std::string failure;
    const bool renamed = profile::Rename(bob, "Bobby Tables", failure);
    setrlimit(RLIMIT_FSIZE, &before);
    const std::string cut = Read("saves/profiles.txt");
    std::printf("full disk: result %d, %zu of the %zu bytes left\n", renamed ? 1 : 0, cut.size(), whole.size());
    Check(!renamed, "a write that falls short is reported");
    Check(cut == whole, "a write that falls short leaves the book as it was");
#endif

    fs::current_path(folder.parent_path());
    fs::remove_all(folder, ec);
    if (g_failures) { std::fprintf(stderr, "launcher-profiles-test: %d failed\n", g_failures); return 1; }
    std::printf("launcher-profiles-test ok\n");
    return 0;
}
