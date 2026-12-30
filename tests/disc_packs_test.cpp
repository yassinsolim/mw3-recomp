// Asset-free test of a title whose disc executable asks for a map pack's
// fastfiles on the disc alone (DeviceOf in runtime/kernel/files.cpp): they
// are found in the player's packages, the disc's own file comes first, and
// the update drive, which is not the disc, is given nothing. The package is
// built here, byte by byte. No game files are involved.
#include "tests/fake_guest.h"
#include "tests/fake_crash.h"
#include "runtime/kernel/objects.h"
#include "runtime/kernel/volume.h"
#include "runtime/install/crypto.h"
#include "runtime/movie_trace.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace kernel;

PPC_FUNC(__imp__NtOpenFile);
PPC_FUNC(__imp__NtReadFile);

// ---- what the file sources link against ------------------------------------
static fs::path g_discRoot;
static std::vector<std::shared_ptr<ReadVolume>> g_packs;
const fs::path& kernel::GameRoot() { return g_discRoot; }
std::vector<std::shared_ptr<ReadVolume>> kernel::DownloadedContentVolumes() { return g_packs; }
void kernel::QueueUserApc(uint32_t, uint32_t, uint32_t, std::function<void()> work) { if (work) work(); }
#if MW2_DIAGNOSTICS
bool movies::On() { return false; }
double movies::Clock() { return 0.0; }
void movies::Read(const char*, uint32_t, long long, double) {}
#endif

namespace
{
    constexpr uint32_t kHandleOut = 0x3000, kAttributes = 0x3010, kAnsi = 0x3020, kName = 0x3030,
                       kIosb = 0x3200, kBuffer = 0x10000, kStack = 0x8000;

    // What the title reads from a file, or "(none)" where it is not there.
    std::string Read(const std::string& name)
    {
        std::memcpy(guest::Base() + kName, name.c_str(), name.size() + 1);
        *GuestPtr<be16>(kAnsi) = uint16_t(name.size());
        *GuestPtr<be16>(kAnsi + 2) = uint16_t(name.size() + 1);
        *GuestPtr<be32>(kAnsi + 4) = kName;
        *GuestPtr<be32>(kAttributes) = 0;
        *GuestPtr<be32>(kAttributes + 4) = kAnsi;
        *GuestPtr<be32>(kAttributes + 8) = 0;
        PPCContext open;
        open.r1.u64 = kStack;
        open.r3.u64 = kHandleOut;
        open.r4.u64 = 0x80000000u;
        open.r5.u64 = kAttributes;
        open.r6.u64 = kIosb;
        __imp__NtOpenFile(open, guest::Base());
        if (uint32_t(open.r3.u64) != X_STATUS_SUCCESS) return "(none)";
        const uint32_t handle = *GuestPtr<be32>(kHandleOut);
        PPCContext read;
        read.r1.u64 = kStack;
        read.r3.u64 = handle;
        read.r7.u64 = kIosb;
        read.r8.u64 = kBuffer;
        read.r9.u64 = 64;
        __imp__NtReadFile(read, guest::Base());
        const std::string text(reinterpret_cast<const char*>(guest::Base() + kBuffer), *GuestPtr<be32>(kIosb + 4));
        CloseHandle(handle);
        return text;
    }

    // A read-only package of small files at its root, one block each after
    // the file table's.
    std::string Package(const std::vector<std::pair<std::string, std::string>>& files)
    {
        constexpr size_t kBlock = 0x1000, kData = 0xC000;
        const uint32_t blocks = uint32_t(files.size() + 1);
        std::string p(kData + blocks * kBlock, '\0');
        const auto put32 = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; i++) p[at + i] = char(v >> (24 - 8 * i)); };
        std::memcpy(p.data(), "LIVE", 4);
        put32(0x340, 0xAD0E);
        put32(0x344, 2);
        p[0x37C] = 1;
        put32(0x395, blocks);
        for (size_t i = 0; i < files.size(); i++)
        {
            const auto& [name, text] = files[i];
            const size_t at = kData + i * 0x40;
            std::memcpy(&p[at], name.data(), name.size());
            p[at + 0x28] = char(name.size());
            p[at + 0x2F] = text.empty() ? 0 : char(i + 1);
            p[at + 0x32] = p[at + 0x33] = char(0xFF);
            put32(at + 0x34, uint32_t(text.size()));
            std::memcpy(&p[kData + (i + 1) * kBlock], text.data(), text.size());
        }
        const auto hash = install::crypto::Sha1(p.data() + 0x344, 0xB000 - 0x344);
        std::memcpy(&p[0x32C], hash.data(), hash.size());
        return p;
    }
}

int main()
{
    const fs::path base = fs::temp_directory_path() / ("disc-packs-test-" + std::to_string(std::hash<std::string>{}(__FILE__ DISC_PACKS_NAME)));
    fs::remove_all(base);
    g_discRoot = base / "game";
    fs::create_directories(g_discRoot);
    { std::ofstream(g_discRoot / "common.ff", std::ios::binary) << "the disc's"; }
    { std::ofstream(base / "pack", std::ios::binary) << Package({
        { "mappack1.id", "" }, { "nazi_zombie_asylum.ff", "the pack's map" }, { "common.ff", "the pack's" } }); }
    std::string error;
    g_packs.push_back(ReadVolume::OpenPackage(base / "pack", error));
    assert(g_packs.back() && error.empty());

    assert(Read("D:\\common.ff") == "the disc's");
#if DISC_PACKS_JOINED
    assert(Read("D:\\nazi_zombie_asylum.ff") == "the pack's map");
    assert(Read("D:\\NAZI_ZOMBIE_ASYLUM.FF") == "the pack's map");
#else
    // The title's own mount of a pack is where its files are.
    assert(Read("D:\\nazi_zombie_asylum.ff") == "(none)");
#endif
    assert(Read("D:\\nazi_zombie_sumpf.ff") == "(none)");
    // Mounted by the title, the pack has its own drive as well.
    MountVolume("mappack1", g_packs[0]);
    assert(Read("mappack1:\\nazi_zombie_asylum.ff") == "the pack's map");
    UnmountDevice("mappack1");

    // The mount keeps the package open for as long as the title runs, and
    // Windows leaves an open file where it is; the next run clears it away.
    std::error_code left;
    fs::remove_all(base, left);
    std::puts("disc-packs-test ok");
    return 0;
}
