// The player's choice of custom camouflage per slot (runtime/camo_choices.cpp,
// saves/custom_camos.txt): what is saved is read back, and a write that falls
// short (the disk is full) leaves the file as it was. Cut off, it loses the
// choices of the slots after the cut and the one the player just made with them.
#include "runtime/camo_choices.h"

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
}

int main()
{
    const fs::path folder = fs::temp_directory_path() / "mw3-camo-choices-test";
    std::error_code ec;
    fs::remove_all(folder, ec);
    const fs::path file = folder / "saves" / "custom_camos.txt";

    camo_choices::Choices choices;
    choices["active"] = "solid/nebula";
    choices["primary"] = "solid/gold";
    choices["secondary"] = "solid/red";

    Check(camo_choices::Save(file, choices), "a choice is saved, the folder made if it is not there");
    camo_choices::Choices back;
    camo_choices::Load(file, back);
    Check(back == choices, "what is saved is read back");

    camo_choices::Choices none;
    camo_choices::Load(folder / "no-such-file.txt", none);
    Check(none.empty(), "a file that is not there adds nothing");

    // Many slots, as a player who has chosen for each weapon of a class has.
    for (int weapon = 0; weapon < 60; weapon++)
        choices["slot-" + std::to_string(weapon) + ".weapon"] = "a-pack-of-camouflage/a-camouflage-" + std::to_string(weapon);
    Check(camo_choices::Save(file, choices), "many choices are saved");
    const std::string whole = Read(file);

#ifndef _WIN32
    // The disk is full part-way through the write: the limit on a file's size
    // stands for it, and the signal that crossing it raises is ignored so that
    // the write fails instead of the test.
    std::signal(SIGXFSZ, SIG_IGN);
    rlimit before{};
    getrlimit(RLIMIT_FSIZE, &before);
    rlimit limited = before;
    limited.rlim_cur = 1000;
    setrlimit(RLIMIT_FSIZE, &limited);
    choices["primary"] = "solid/blue";
    const bool saved = camo_choices::Save(file, choices);
    setrlimit(RLIMIT_FSIZE, &before);
    const std::string cut = Read(file);
    std::printf("full disk: result %d, %zu of the %zu bytes left\n", saved ? 1 : 0, cut.size(), whole.size());
    Check(!saved, "a write that falls short is reported");
    Check(cut == whole, "a write that falls short leaves the file as it was");
#endif

    fs::remove_all(folder, ec);
    if (g_failures) { std::fprintf(stderr, "camo-choices-test: %d failed\n", g_failures); return 1; }
    std::printf("camo-choices-test ok\n");
    return 0;
}
