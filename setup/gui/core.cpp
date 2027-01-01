#include "core.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <memory>
#include <set>
#include <stdexcept>

namespace setup {

// ---- text -------------------------------------------------------------------

static std::wstring fromCodePage(std::string_view bytes, UINT page) {
    if (bytes.empty()) return {};
    const int length = MultiByteToWideChar(page, 0, bytes.data(), int(bytes.size()), nullptr, 0);
    std::wstring text(size_t(length), L'\0');
    MultiByteToWideChar(page, 0, bytes.data(), int(bytes.size()), text.data(), length);
    return text;
}

std::wstring wide(std::string_view text) { return fromCodePage(text, CP_UTF8); }
std::wstring wideFromConsole(std::string_view bytes) { return fromCodePage(bytes, CP_OEMCP); }

std::string utf8(std::wstring_view text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string bytes(size_t(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), bytes.data(), length, nullptr, nullptr);
    return bytes;
}

static std::wstring lower(std::wstring text) {
    for (wchar_t& c : text) c = wchar_t(std::towlower(c));
    return text;
}

static bool starts(std::wstring_view text, std::wstring_view with) { return text.substr(0, with.size()) == with; }
static bool has(std::wstring_view text, std::wstring_view part) { return text.find(part) != text.npos; }

static std::wstring gigabytes(uint64_t bytes) {
    const uint64_t tenths = bytes / 107374182;      // 2^30 / 10
    return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10) + L" GB";
}

// ---- the games --------------------------------------------------------------

// The executables' hashes are the ones setup.ps1 takes: tools/check_*_xex.py,
// and for Modern Warfare 2 and Black Ops II and III its own table.
const std::vector<Game>& games() {
    static const std::vector<Game> all = {
        { "mw3", L"Call of Duty: Modern Warfare 3", "yassinsolim/mw3-recomp", 0x415608CB, 0x3F6B52, "pc",
          { { { "default.xex", { "e94de720373d668a2bd592dfc74339bfbbc98cca993176fcd055b1449633bcd1",
                                 "d90bc8d93b7b8f6001ead8330271196a6ef7a5c2e4a9e9b63118f47d58a05912" } },
              { "default_mp.xex", { "0d7669844122b8f94e29ec87baf6bf0a7b84ab4abad8a82b43aa444682f90f7c", nullptr } } } },
          {}, Extra::Optional, false, L"Map packs from your console: the folder 415608CB" },
        { "mw2", L"Call of Duty: Modern Warfare 2", "yassinsolim/mw2-recomp", 0x41560817, 0x4F7A3A, "pc-mw2",
          { { { "default.xex", { "990e640d3a92544f9d585e71faf1ab65082d37ec6f5865b2599335fa123bf6ff", nullptr } },
              { "default_mp.xex", { "aacc47aff3221f3bd9129e80827fd3bcd74aa43bf74bb5c5ddbd0597c0d5fcde", nullptr } } } },
          {}, Extra::Optional, false, L"Map packs from your console: the folder 41560817" },
        { "cod4", L"Call of Duty 4: Modern Warfare", "yassinsolim/cod4-recomp", 0x415607E6, 0x5C7F2B, "pc-cod4",
          { { { "default.xex", { "f6b848ac4ecf2b12881223e4c3cd63c49ae36e1fadc6f2179428033274602739", nullptr } },
              { "default_mp.xex", { "9aae8db5b38f0b394f9052d1ee9c8b1f18038ff86fc5f4110f173f66043a0cc6", nullptr } } } },
          {}, Extra::Optional, false, L"Map packs from your console: the folder 415607E6" },
        { "aw", L"Call of Duty: Advanced Warfare", "yassinsolim/aw-recomp", 0x41560914, 0x2C6E9B, "pc-aw",
          { { { "default.xex", { "a8b1e99c27d6d03a0b0700e6eada1e7d24ee4b194e3c9fa844f16c25f8376a73", nullptr } },
              { "default_mp.xex", { "3ef96359f96ee7994e43de70f56a9c2a019d5b841f11318ca2dffdb717b265f8", nullptr } } } },
          { "content/0000000000000000/41560914/00000002/41560914051BF3C0",
            "content/0000000000000000/41560914/00000002/4156091407406280" },
          Extra::Optional, true, L"Title update and map packs from your console (Exo Zombies): the folder 41560914" },
        { "bo3", L"Call of Duty: Black Ops III", "yassinsolim/bo3-recomp", 0x4156091D, 0xB4571A, "pc-bo3",
          { { { "default.xex", { "e64ed5fa25ca8c97d3970efc9b0d17bc32253cc43dbf9f5f96637aada064d8bb", nullptr } },
              { "default_zm.xex", { "d0eb63c97f69cf14ecaf5171429fa4afcce6f0fd5ca3d774c7a0af343f33fe4e", nullptr } } } },
          {}, Extra::Required, true, L"Title update 5 and add-ons from your console: the folder 4156091D" },
        { "waw", L"Call of Duty: World at War", "yassinsolim/waw-recomp", 0x4156081C, 0x7A4B2A, "pc-waw",
          { { { "default.xex", { "a2ab3112c97c6e41203e557cef8f30fe4e58aeee3dc77e6804a7426013a53954", nullptr } },
              { "default_mp.xex", { "d0559721e86aabb9ca38720504719d36b4873827960a7efb0e87cc562d6abce9", nullptr } } } },
          {}, Extra::Optional, false, L"Map packs from your console: the folder 4156081C" },
        { "bo1", L"Call of Duty: Black Ops", "yassinsolim/bo1-recomp", 0x41560855, 0x8C3B2E, "pc-bo1",
          { { { "default.xex", { "6027bd4fa4edc750fc60f544ef51feca766290f8a2785e91ebdda6368f281851", nullptr } },
              { "default_mp.xex", { "b76de77a5b29994579f01d8bfd1f14bc902505dff366ced150851a0c8a7b17f5", nullptr } } } },
          {}, Extra::Optional, false, L"Map packs from your console: the folder 41560855" },
        { "ghosts", L"Call of Duty: Ghosts", "yassinsolim/ghosts-recomp", 0x415608FC, 0x4A5560, "pc-ghosts",
          { { { "default.xex", { "3e6f27984e295394abb16d9e24662c73162ccc98c09161e5fcfa39a2c9c363f0", nullptr } },
              { "default_mp.xex", { "342ac383bdcee178666c5f1cab39e32b51744bf2e8d06c5a6741da45164b8c1c", nullptr } } } },
          { "content/0000000000000000/415608FC/00000002/8C7CB7BEC20F69AFB35D9D2461CD7C528BD1714141" },
          Extra::Optional, false, L"Map packs from your console: the folder 415608FC" },
        { "bo2", L"Call of Duty: Black Ops II", "yassinsolim/bo2-recomp", 0x415608C3, 0xB06A10, "pc-bo2",
          { { { "default.xex", { "3b679d48bfee1d2fdd6fdb826bd30481607c45307fd74aaa949045182ab3b3f4", nullptr } },
              { "default_mp.xex", { "f6827cbbef86b18728097114f772f48961a84e4d67f3aa754df37c0284ee74f6", nullptr } } } },
          {}, Extra::Optional, true, L"Title update 18 and map packs from your console: the folder 415608C3" },
    };
    return all;
}

const Game* gameNamed(std::string_view key) {
    for (const Game& game : games())
        if (key == game.key) return &game;
    return nullptr;
}

const Game* gameOfFileName(const std::wstring& name) {
    const std::wstring file = lower(fs::path(name).filename().wstring());
    const size_t dash = file.find(L'-');
    return dash == file.npos ? nullptr : gameNamed(utf8(file.substr(0, dash)));
}

// ---- SHA-256 -------------------------------------------------------------------

std::string sha256(const std::function<size_t(uint8_t*, size_t)>& read) {
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0) != 0)
        throw std::runtime_error("Windows could not start a SHA-256");
    std::unique_ptr<void, void (*)(void*)> close(hash, [](void* h) { BCryptDestroyHash(h); });
    std::vector<uint8_t> buffer(1 << 20);
    while (const size_t got = read(buffer.data(), buffer.size()))
        BCryptHashData(hash, buffer.data(), ULONG(got), 0);
    uint8_t digest[32];
    BCryptFinishHash(hash, digest, sizeof digest, 0);
    std::string text;
    for (const uint8_t byte : digest) {
        text += "0123456789abcdef"[byte >> 4];
        text += "0123456789abcdef"[byte & 15];
    }
    return text;
}

std::string sha256(std::string_view bytes) {
    return sha256([&](uint8_t* into, size_t room) {
        const size_t count = std::min(room, bytes.size());
        std::copy_n(bytes.data(), count, into);
        bytes.remove_prefix(count);
        return count;
    });
}

// ---- disc images ----------------------------------------------------------------

namespace {

class File {
public:
    explicit File(const fs::path& path)
        : handle_(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                              FILE_FLAG_SEQUENTIAL_SCAN, nullptr)) {
        LARGE_INTEGER size{};
        if (handle_ != INVALID_HANDLE_VALUE && GetFileSizeEx(handle_, &size)) size_ = uint64_t(size.QuadPart);
    }
    ~File() { if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    bool open() const { return handle_ != INVALID_HANDLE_VALUE; }
    uint64_t size() const { return size_; }
    size_t read(uint64_t at, void* into, size_t count) const {
        OVERLAPPED where{};
        where.Offset = DWORD(at);
        where.OffsetHigh = DWORD(at >> 32);
        DWORD got = 0;
        return ReadFile(handle_, into, DWORD(count), &got, &where) ? got : 0;
    }

private:
    HANDLE handle_;
    uint64_t size_ = 0;
};

uint32_t little(const uint8_t* at) { return at[0] | at[1] << 8 | at[2] << 16 | uint32_t(at[3]) << 24; }
uint32_t big(const uint8_t* at) { return uint32_t(at[0]) << 24 | at[1] << 16 | at[2] << 8 | at[3]; }

struct Entry { uint64_t at; uint32_t size; };

// The Xbox 360's disc file system (tools/xdvdfs.py): the files of the disc by
// their path in small letters.
class Disc {
public:
    explicit Disc(const File& file) : file_(file) {
        static constexpr char magic[] = "MICROSOFT*XBOX*MEDIA";
        for (const uint64_t base : { 0ull, 0xFD90000ull, 0x2080000ull, 0x18300000ull, 0x18310000ull }) {
            uint8_t sector[kSector];
            if (file.read(base + 32 * kSector, sector, sizeof sector) != sizeof sector ||
                std::memcmp(sector, magic, 20) || std::memcmp(sector + 0x7EC, magic, 20)) continue;
            found_ = true;
            base_ = base;
            folder("", little(sector + 0x14), little(sector + 0x18), 0);
            return;
        }
    }

    bool found() const { return found_; }
    bool cutShort() const { return damaged_ || end_ > file_.size(); }
    uint64_t bytes() const { return bytes_; }
    const Entry* file(const std::string& name) const {
        std::string key = name;
        for (char& c : key) if (c >= 'A' && c <= 'Z') c += 32;
        const auto at = files_.find(key);
        return at == files_.end() ? nullptr : &at->second;
    }

private:
    static constexpr uint64_t kSector = 2048;
    static constexpr uint32_t kMostTables = 16u << 20;  // bytes of all folders' tables

    void folder(const std::string& path, uint32_t sector, uint32_t size, int depth) {
        if (!size) return;
        const uint64_t at = base_ + sector * kSector;
        std::vector<uint8_t> table;
        // A folder is listed once: folders that hold each other would never end.
        if (depth > 16 || size > kMostTables - tables_ || at + size > file_.size() || !folders_.insert(at).second) { damaged_ = true; return; }
        tables_ += size;
        table.resize(size);
        if (file_.read(at, table.data(), size) != size) { damaged_ = true; return; }
        // The entries are a binary tree, their children at offsets of 4 bytes.
        std::vector<uint32_t> waiting{ 0 };
        std::set<uint32_t> seen;
        while (!waiting.empty()) {
            const uint32_t offset = waiting.back();
            waiting.pop_back();
            if (!seen.insert(offset).second) continue;
            if (uint64_t(offset) + 14 > size) { damaged_ = true; continue; }
            const uint8_t* entry = table.data() + offset;
            const uint32_t left = entry[0] | entry[1] << 8, right = entry[2] | entry[3] << 8;
            if (left == 0xFFFF) continue;
            if (left) waiting.push_back(left * 4);
            if (right) waiting.push_back(right * 4);
            const uint32_t start = little(entry + 4), length = little(entry + 8);
            const uint32_t name = entry[13];
            if (uint64_t(offset) + 14 + name > size) { damaged_ = true; continue; }
            std::string full = path + std::string(reinterpret_cast<const char*>(entry + 14), name);
            for (char& c : full) if (c >= 'A' && c <= 'Z') c += 32;
            if (entry[12] & 0x10) {
                folder(full + "/", start, length, depth + 1);
            } else {
                const uint64_t from = base_ + start * kSector;
                files_[full] = { from, length };
                bytes_ += length;
                if (length) end_ = std::max(end_, from + length);
            }
        }
    }

    const File& file_;
    std::map<std::string, Entry> files_;
    uint64_t base_ = 0, bytes_ = 0, end_ = 0;
    uint32_t tables_ = 0;
    std::set<uint64_t> folders_;
    bool found_ = false, damaged_ = false;
};

// The title id in an executable's header (XEX2, the execution info 0x40006).
uint32_t titleOf(const File& file, const Entry& xex) {
    uint8_t head[0x1000];
    const size_t got = file.read(xex.at, head, std::min<size_t>(sizeof head, xex.size));
    if (got < 0x18 || std::memcmp(head, "XEX2", 4)) return 0;
    const uint32_t count = big(head + 0x14);
    for (uint32_t i = 0; i < count && 0x18 + uint64_t(i) * 8 + 8 <= got; ++i) {
        if (big(head + 0x18 + i * 8) != 0x00040006) continue;
        uint8_t info[16];
        const uint32_t at = big(head + 0x18 + i * 8 + 4);
        return uint64_t(at) + 16 <= xex.size && file.read(xex.at + at, info, 16) == 16 ? big(info + 12) : 0;
    }
    return 0;
}

bool hasPackages(const Disc& disc, const Game& game) {
    return !game.installPackages.empty() &&
           std::all_of(game.installPackages.begin(), game.installPackages.end(),
                       [&](const char* name) { return disc.file(name) != nullptr; });
}

std::wstring hexadecimal(uint32_t value) {
    std::wstring text;
    for (int shift = 28; shift >= 0; shift -= 4) text += L"0123456789ABCDEF"[value >> shift & 15];
    return text;
}

} // namespace

DiscResult checkDisc(const Game& game, int number, const fs::path& image, const std::function<bool(double)>& progress) {
    const File file(image);
    if (!file.open())
        return { DiscVerdict::Missing, L"This file cannot be opened. Is it still there, and not in use by another program?" };
    const Disc disc(file);
    if (!disc.found())
        return { DiscVerdict::NotADisc, L"This is not an Xbox 360 disc image. A .iso of the whole disc is needed, not an archive or an extracted folder." };

    const Entry* main = disc.file("default.xex");
    const uint32_t title = main && main->at + main->size <= file.size() ? titleOf(file, *main) : 0;
    const bool second = hasPackages(disc, game);
    // What the disc is comes before whether it is whole: a cut-short image of
    // another game is another game's.
    if (title && title != game.titleId && !second) {
        for (const Game& other : games())
            if (other.titleId == title)
                return { DiscVerdict::OtherGame, L"This is the disc of " + std::wstring(other.title) + L", not of " + game.title + L"." };
        return { DiscVerdict::OtherGame, L"This is another game's disc (title " + hexadecimal(title) + L"), not " + game.title + L"." };
    }
    if (disc.cutShort())
        return { DiscVerdict::CutShort, L"This image is incomplete: files at its end are missing. Copy or dump the disc again." };
    if (number == 2) {
        if (second) return { DiscVerdict::Good, L"Disc 2 recognised.", disc.bytes() };
        if (title == game.titleId)
            return { DiscVerdict::WrongDisc, L"This is disc 1, the game disc. Disc 2 is the install disc." };
        return { DiscVerdict::OtherGame, L"This is not the install disc of " + std::wstring(game.title) + L"." };
    }
    if (second)
        return { DiscVerdict::WrongDisc, L"This is disc 2, the install disc. Disc 1 is the game disc." };

    uint64_t total = 0, done = 0;
    for (const Executable& executable : game.executables) {
        const Entry* entry = disc.file(executable.name);
        if (!entry)
            return { DiscVerdict::OtherBuild, L"This disc has no " + wide(executable.name) + L", so it is not a version of the game this port can use." };
        total += entry->size;
    }
    bool stopped = false;
    for (const Executable& executable : game.executables) {
        const Entry& entry = *disc.file(executable.name);
        uint64_t at = 0;
        bool failed = false;
        const std::string hash = sha256([&](uint8_t* into, size_t room) -> size_t {
            if (progress && !progress(total ? double(done) / double(total) : 0)) { stopped = true; return 0; }
            const size_t wanted = size_t(std::min<uint64_t>(room, entry.size - at));
            const size_t got = wanted ? file.read(entry.at + at, into, wanted) : 0;
            failed |= got != wanted;
            at += got;
            done += got;
            return got;
        });
        if (stopped) return { DiscVerdict::Cancelled, L"" };
        if (failed)
            return { DiscVerdict::CutShort, L"Windows could not read this image to its end. Is the drive it is on all right?" };
        if (std::none_of(executable.sha256.begin(), executable.sha256.end(), [&](const char* known) { return known && hash == known; }))
            return { DiscVerdict::OtherBuild, L"This is " + std::wstring(game.title) + L", but a version this port does not support (" +
                     wide(executable.name) + L" is " + wide(hash.substr(0, 12)) + L"…). The original disc, unmodified, is needed." };
    }
    if (progress) progress(1);
    return { DiscVerdict::Good, game.installPackages.empty() ? L"Disc recognised." : L"Disc 1 recognised.", disc.bytes() };
}

PackagesResult checkPackages(const Game& game, const fs::path& folder) {
    PackagesResult result;
    std::error_code error;
    if (!fs::is_directory(folder, error)) {
        result.message = L"This folder is not there.";
        return result;
    }
    int others = 0, incomplete = 0, looked = 0;
    const auto options = fs::directory_options::skip_permission_denied;
    for (fs::recursive_directory_iterator at(folder, options, error), end; at != end; at.increment(error)) {
        if (error) break;
        // A console's folder has a few dozen files; a whole drive chosen by
        // mistake would be searched for minutes.
        if (++looked > 20000) { result.message = L"This folder has too much in it. Choose the one copied from your console."; return result; }
        std::error_code ignored;
        if (!at->is_regular_file(ignored)) continue;
        const File file(at->path());
        uint8_t head[0x3A0];
        if (!file.open() || file.read(0, head, sizeof head) != sizeof head) continue;
        if (std::memcmp(head, "LIVE", 4) && std::memcmp(head, "PIRS", 4)) continue;
        if (big(head + 0x360) != game.titleId) { ++others; continue; }
        if (file.size() < 0xB000 + uint64_t(big(head + 0x395)) * 0x1000) { ++incomplete; continue; }
        const uint32_t kind = big(head + 0x344);
        if (kind == 0x000B0000) result.update = true;
        else if (kind == 0x00000002) ++result.packs;
    }
    const std::wstring id = hexadecimal(game.titleId);
    if (game.packagesNeedUpdate && !result.update)
        result.message = L"The title update is not in this folder. On the console it is in Content\\0000000000000000\\" + id + L"\\000B0000.";
    else if (!game.packagesNeedUpdate && !result.packs)
        result.message = L"No map pack of this game is in this folder. On the console they are in Content\\0000000000000000\\" + id + L"\\00000002.";
    else {
        result.good = true;
        result.message = (game.packagesNeedUpdate ? std::wstring(L"Title update and ") : std::wstring()) +
                         std::to_wstring(result.packs) + (result.packs == 1 ? L" add-on found." : L" add-ons found.");
    }
    if (incomplete) result.message += L" " + std::to_wstring(incomplete) + L" package(s) are incomplete.";
    else if (others && !result.good) result.message += L" It has packages of another game.";
    return result;
}

// ---- the install folder ------------------------------------------------------------

std::wstring defaultFolder(const Game& game) { return L"C:\\Games\\" + wide(game.key); }

FolderResult checkFolderPath(const std::wstring& path) {
    const bool drive = path.size() >= 3 && ((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')) &&
                       path[1] == L':' && path[2] == L'\\';
    if (!drive) return { false, L"Choose a folder on a drive of this PC, such as C:\\Games\\game." };
    if (path.find_first_not_of(L'\\', 3) == path.npos) return { false, L"Choose a folder, not the whole drive." };
    if (path.size() > kLongestFolder)
        return { false, L"This path is too long for the build tools: " + std::to_wstring(kLongestFolder) + L" characters at most. C:\\Games is a good place." };
    for (const wchar_t c : path.substr(3)) {
        if (c == L' ') return { false, L"The build tools cannot work in a path with a space in it. C:\\Games is a good place." };
        const bool plain = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'\\' || c == L'-' || c == L'_' || c == L'.';
        if (!plain) return { false, L"Use only plain letters, digits, - and _ in the path: the build tools cannot work with others." };
    }
    if (has(path, L"..") || has(path, L"\\\\")) return { false, L"This is not a complete path." };
    const std::wstring small = lower(path) + L"\\";
    if (starts(small.substr(3), L"windows\\") || starts(small.substr(3), L"program"))
        return { false, L"Windows protects this folder. C:\\Games is a good place." };
    if (has(small, L"\\onedrive")) return { false, L"OneDrive would upload the whole game. C:\\Games is a good place." };
    return { true, {} };
}

// The tools and the build took 4 GB beside the game (Black Ops III); Microsoft's Build Tools, where
// they are missing, about 5 more.
uint64_t bytesNeeded(uint64_t discBytes) {
    return discBytes + (15ull << 30);
}

FolderResult checkFolder(const Game& game, const std::wstring& path, uint64_t discBytes) {
    FolderResult result = checkFolderPath(path);
    if (!result.good) return result;
    const std::wstring root = path.substr(0, 3);
    const UINT type = GetDriveTypeW(root.c_str());
    if (type == DRIVE_NO_ROOT_DIR) return { false, L"There is no drive " + root.substr(0, 2) + L" on this PC." };
    if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE) return { false, L"Choose a drive inside this PC or a USB one, not a network drive or a disc." };
    wchar_t system[32] = L"";
    if (GetVolumeInformationW(root.c_str(), nullptr, 0, nullptr, nullptr, nullptr, system, 32) && starts(system, L"FAT"))
        return { false, L"This drive is formatted as " + std::wstring(system) + L", which cannot hold files as large as the game's." };

    std::error_code error;
    bool ours = false;
    if (fs::exists(path, error)) {
        if (!fs::is_directory(path, error)) return { false, L"There is a file with this name." };
        std::ifstream mark(fs::path(path) / kFolderMark);
        std::string key;
        if (mark && std::getline(mark, key)) {
            if (!key.empty() && key.back() == '\r') key.pop_back();
            if (key != game.key) return { false, L"Another game was set up in this folder. Give each game its own." };
            ours = true;
        } else if (!fs::is_empty(path, error)) {
            return { false, L"This folder has other files in it. Choose an empty or a new one." };
        }
    }
    // The nearest folder that exists has to let this user make one in it.
    fs::path above = path;
    while (!fs::exists(above, error) && above.has_relative_path()) above = above.parent_path();
    const fs::path probe = above / (L"cod-setup-" + std::to_wstring(GetCurrentProcessId()));
    if (!CreateDirectoryW(probe.c_str(), nullptr)) return { false, L"Windows does not let you write here. C:\\Games is a good place." };
    RemoveDirectoryW(probe.c_str());

    ULARGE_INTEGER free{};
    GetDiskFreeSpaceExW(above.c_str(), &free, nullptr, nullptr);
    const uint64_t needed = bytesNeeded(discBytes);
    const std::wstring space = gigabytes(free.QuadPart) + L" free on " + root.substr(0, 2);
    if (ours) return { true, L"Continues the setup in this folder. " + space + L"." };
    if (free.QuadPart < needed)
        return { false, L"Not enough space: about " + gigabytes(needed) + L" is needed, " + space + L"." };
    return { true, space + L"; up to " + gigabytes(needed) + L" is used while building." };
}

// ---- the build ------------------------------------------------------------------------

std::wstring quoted(const std::wstring& argument) {
    if (!argument.empty() && argument.find_first_of(L" \t\n\v\"") == argument.npos) return argument;
    std::wstring text = L"\"";
    size_t slashes = 0;
    for (const wchar_t c : argument) {
        if (c == L'\\') { ++slashes; continue; }
        text.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        text += c;
    }
    text.append(slashes * 2, L'\\');
    return text + L"\"";
}

std::wstring commandLine(const std::vector<std::wstring>& arguments) {
    std::wstring line;
    for (const std::wstring& argument : arguments) line += (line.empty() ? L"" : L" ") + quoted(argument);
    return line;
}

std::wstring setupCommand(const Choices& choices, const std::wstring& powershell) {
    std::vector<std::wstring> arguments = {
        powershell, L"-NoProfile", L"-NonInteractive", L"-ExecutionPolicy", L"Bypass",
        L"-File", (choices.source() / L"setup" / L"setup.ps1").wstring(),
        L"-Game", wide(choices.game->key), L"-Build", L"pc", L"-Yes", L"-Iso", choices.disc.wstring() };
    if (!choices.installDisc.empty()) { arguments.push_back(L"-InstallIso"); arguments.push_back(choices.installDisc.wstring()); }
    if (!choices.packages.empty()) { arguments.push_back(L"-Dlc"); arguments.push_back(choices.packages.wstring()); }
    return commandLine(arguments);
}

static bool sameFile(const fs::path& a, const fs::path& b) {
    std::error_code error;
    if (!fs::is_regular_file(b, error) || fs::file_size(a) != fs::file_size(b, error)) return false;
    std::ifstream one(a, std::ios::binary), two(b, std::ios::binary);
    std::vector<char> x(1 << 16), y(1 << 16);
    while (one && two) {
        one.read(x.data(), std::streamsize(x.size()));
        two.read(y.data(), std::streamsize(y.size()));
        if (one.gcount() != two.gcount() || std::memcmp(x.data(), y.data(), size_t(one.gcount()))) return false;
    }
    return one.eof() && two.eof();
}

std::vector<std::string> updateTree(const fs::path& fresh, const fs::path& target, const std::vector<std::string>& previous) {
    std::vector<std::string> now;
    for (const auto& entry : fs::recursive_directory_iterator(fresh)) {
        if (!entry.is_regular_file()) continue;
        const fs::path relative = entry.path().lexically_relative(fresh);
        const auto name = relative.generic_u8string();
        now.emplace_back(name.begin(), name.end());
        const fs::path into = target / relative;
        if (sameFile(entry.path(), into)) continue;
        fs::create_directories(into.parent_path());
        fs::copy_file(entry.path(), into, fs::copy_options::overwrite_existing);
        fs::last_write_time(into, fs::file_time_type::clock::now());
    }
    const std::set<std::string> kept(now.begin(), now.end());
    for (const std::string& name : previous) {
        const fs::path relative = wide(name);
        // The list is a file in the player's folder: nothing outside it is deleted.
        if (kept.count(name) || relative.is_absolute() || relative.has_root_name() || has(relative.wstring(), L"..")) continue;
        std::error_code ignored;
        fs::remove(target / relative, ignored);
    }
    return now;
}

// The parts of the bar. The compile is most of the time, the disc copy next.
static constexpr double kTools = 0.05, kRecompiler = 0.08, kRecompiled = 0.18, kCopied = 0.24, kDone = 1.0;
static constexpr int kPrograms = 2;     // of a game; Advanced Warfare with its update has three

void Progress::enter(std::wstring step, double from, double to) {
    step_ = std::move(step);
    from_ = std::min(kDone, std::max(at_, from));
    to_ = std::min(kDone, std::max(from_, to));
    at_ = from_;
    log_.clear();
    problem_.clear();
    copying_ = false;
}

void Progress::inside(double part) {
    at_ = std::max(at_, from_ + (to_ - from_) * std::clamp(part, 0.0, 1.0));
}

bool Progress::line(const std::wstring& text) {
    // "[00:12:34] what it does now", and four spaces before a note.
    const bool step = text.size() > 11 && text[0] == L'[' && text[3] == L':' && text[6] == L':' && text[9] == L']' && text[10] == L' ';
    if (!step) {
        if (text.empty() || text[0] == L' ' || text[0] == L'+' || starts(text, L"At ")) {
            if (starts(text, L"At ")) problem_ += L'\0';        // PowerShell's own account of where: not for a player
        } else if (problem_.empty() || problem_.back() != L'\0') {
            problem_ += (problem_.empty() ? L"" : L" ") + text;
        }
        return false;
    }
    const std::wstring what = text.substr(11);
    if (what == L"done") {
        enter(L"Finishing", kDone, kDone);
    } else if (starts(what, L"build the Windows ")) {
        const double each = (kDone - kCopied) / std::max(kPrograms, recompiled_);
        const double from = kCopied + each * built_++;
        const size_t log = what.find(L" (log: ");
        const std::wstring part = what.substr(18, log == what.npos ? what.npos : log - 18);
        enter(L"Compiling the " + part, from, from + each);
        if (log != what.npos) log_ = what.substr(log + 7, what.rfind(L')') - log - 7);
    } else if (starts(what, L"recompile ")) {
        const double each = (kRecompiled - kRecompiler) / std::max(kPrograms, recompiled_ + 1);
        const double from = kRecompiler + each * recompiled_++;
        enter(L"Translating the game's code (" + std::to_wstring(recompiled_) + L")", from, from + each);
    } else if (starts(what, L"copy the game files")) {
        enter(L"Copying the game files from the disc image", kRecompiled, kCopied);
        copying_ = true;
    } else if (starts(what, L"download ")) {
        const double at = at_;
        enter(has(what, L"Build Tools") || has(what, L"installer of") ? L"Downloading Microsoft's C++ Build Tools"
                                                                    : L"Downloading " + what.substr(9), at, at + 0.005);
    } else if (starts(what, L"unpack ")) {
        const double at = at_;
        enter(L"Unpacking the build tools", at, at + 0.005);
    } else if (starts(what, L"install the Build Tools")) {
        enter(L"Installing Microsoft's C++ Build Tools (see their own window)", at_, kTools);
    } else if (has(what, L"XenonRecomp") || starts(what, L"the recompiler changed")) {
        enter(L"Building the recompiler", kTools, kRecompiler);
    } else if (starts(what, L"extract ")) {
        enter(L"Reading the game's programs from the disc image", at_, at_);
    } else if (starts(what, L"copy the content packages")) {
        enter(L"Copying the content of disc 2", at_, at_ + 0.01);
    } else if (starts(what, L"copy the install disc")) {
        enter(L"Copying the languages of disc 2", at_, at_);
    } else if (starts(what, L"look at the downloadable")) {
        enter(L"Checking the title update and add-ons", at_, at_);
    } else if (starts(what, L"apply the title update")) {
        enter(L"Applying the title update", at_, at_);
    } else if (starts(what, L"generate the shared header")) {
        return false;
    } else if (what == L"tools") {
        enter(L"Looking for the build tools", 0.01, kTools);
    } else {
        enter(what, at_, at_);
    }
    return true;
}

bool Progress::compileLog(std::string_view tail) {
    // Ninja's "[12/345] Building ...", the last complete one.
    for (size_t at = tail.rfind('['); at != tail.npos; at = at ? tail.rfind('[', at - 1) : tail.npos) {
        size_t i = at + 1;
        uint32_t done = 0, all = 0;
        const auto number = [&](uint32_t& value) {
            const size_t first = i;
            for (; i < tail.size() && tail[i] >= '0' && tail[i] <= '9' && i - first < 8; ++i) value = value * 10 + uint32_t(tail[i] - '0');
            return i > first;
        };
        if (!number(done) || i >= tail.size() || tail[i++] != '/' || !number(all) || i >= tail.size() || tail[i] != ']' || !all || done > all) continue;
        const double before = at_;
        inside(double(done) / all);
        return at_ != before;
    }
    return false;
}

bool Progress::copied(uint64_t bytes, uint64_t total) {
    const double before = at_;
    if (copying_ && total) inside(double(bytes) / double(total));
    return at_ != before;
}

std::wstring explainFailure(const std::wstring& found) {
    const std::wstring problem = found.substr(0, found.find(L'\0'));
    const std::wstring small = lower(problem);
    if (has(small, L"curl") || has(small, L"could not resolve host") || has(small, L"unable to access"))
        return L"A download failed. Check the internet connection and press Try again: what was downloaded is kept.";
    if (has(small, L"build tools"))
        return L"Microsoft's C++ Build Tools were not installed. Press Try again and answer Yes when Windows asks for permission.";
    if (has(small, L"not enough space") || has(small, L"no space left"))
        return L"The drive is full. Make room and press Try again: the setup continues where it stopped.";
    if (has(small, L"that title update does not make"))
        return L"The title update in the folder is not the version this port needs. Update the game on your console and copy the folder again.";
    if (has(small, L"out of memory"))
        return L"This PC ran out of memory. Close other programs and press Try again: the setup continues where it stopped.";
    if (problem.empty()) return L"The setup stopped without saying why. The details below have its last lines.";
    return problem;
}

// ---- playing ----------------------------------------------------------------------------

bool readLauncher(const std::string& text, const fs::path& launcher, Mode& mode) {
    mode = {};
    mode.name = launcher.stem().wstring();
    mode.launcher = launcher;
    size_t at = 0;
    while (at < text.size()) {
        const size_t end = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        static constexpr std::string_view data = "set MW2_LAUNCH_DATA=";
        if (line.compare(0, data.size(), data) == 0) { mode.launchData = line.substr(data.size()); continue; }
        // "mw3.exe game\default.xex game"
        const size_t space = line.find(".exe ");
        if (space == line.npos || line.find_first_of(" \\/:\"") != space + 4) continue;
        mode.executable = launcher.parent_path() / wide(line.substr(0, space + 4));
        for (size_t from = space + 5; from < line.size();) {
            const size_t to = std::min(line.find(' ', from), line.size());
            if (to > from) mode.arguments.push_back(wide(line.substr(from, to - from)));
            from = to + 1;
        }
    }
    return !mode.executable.empty();
}

std::vector<Mode> modesIn(const fs::path& play) {
    std::vector<Mode> modes;
    std::error_code error;
    // A disc copy or a build that stopped halfway is not a game yet.
    if (fs::exists(play / L"game-copy-unfinished.txt", error) || !fs::exists(play / L"game" / L"default.xex", error)) return modes;
    for (fs::directory_iterator at(play, error), end; at != end; at.increment(error)) {
        if (error) break;
        if (lower(at->path().extension().wstring()) != L".cmd") continue;
        std::ifstream file(at->path(), std::ios::binary);
        const std::string text(std::istreambuf_iterator<char>(file), {});
        Mode mode;
        if (readLauncher(text, at->path(), mode) && fs::exists(mode.executable, error)) modes.push_back(std::move(mode));
    }
    const auto rank = [](const Mode& mode) { return mode.name == L"Campaign" ? 0 : mode.name == L"Multiplayer" ? 1 : 2; };
    std::sort(modes.begin(), modes.end(), [&](const Mode& a, const Mode& b) {
        return rank(a) != rank(b) ? rank(a) < rank(b) : a.name < b.name;
    });
    return modes;
}

// ---- the window's steps --------------------------------------------------------------------

void Wizard::setGame(const Game& game) {
    game_ = &game;
    slots_ = {};
    folder_ = {};
    page_ = Page::Discs;
    work_ = Work::Idle;
}

int Wizard::choose(Slot slot, const std::wstring& path) {
    State& state = slots_[slot];
    state = {};
    state.path = path;
    if (path.empty()) return 0;
    state.checking = true;
    return state.ticket = ++tickets_;
}

bool Wizard::checked(Slot slot, int ticket, bool good, std::wstring message, uint64_t bytes) {
    State& state = slots_[slot];
    if (!state.checking || state.ticket != ticket) return false;
    state.checking = false;
    state.good = good;
    state.message = std::move(message);
    state.bytes = bytes;
    return true;
}

bool Wizard::needs(Slot slot) const {
    return slot == Disc1 || (slot == Disc2 ? !game_->installPackages.empty() : game_->packages != Extra::None);
}

bool Wizard::required(Slot slot) const {
    return needs(slot) && (slot != Packages || game_->packages == Extra::Required);
}

bool Wizard::discsGood() const {
    for (const Slot slot : { Disc1, Disc2, Packages }) {
        if (!needs(slot)) continue;
        // An optional one left empty is fine; one that was given has to be right.
        if (slots_[slot].path.empty() ? required(slot) : !slots_[slot].good) return false;
    }
    return true;
}

bool Wizard::canNext() const {
    return page_ == Page::Discs ? discsGood() : page_ == Page::Folder && folder_.good;
}

// A finished game opens on its last page before its discs are looked at again,
// so the way there is no proof of them.
bool Wizard::canBuild() const {
    return page_ == Page::Build && work_ != Work::Running && discsGood() && folder_.good;
}

bool Wizard::next() {
    if (!canNext()) return false;
    page_ = page_ == Page::Discs ? Page::Folder : Page::Build;
    work_ = Work::Idle;
    return true;
}

bool Wizard::back() {
    if (!canBack()) return false;
    page_ = page_ == Page::Build && folder_.good && !slots_[Disc1].path.empty() ? Page::Folder : Page::Discs;
    work_ = Work::Idle;
    return true;
}

bool Wizard::start() {
    if (!canBuild()) return false;
    work_ = Work::Running;
    return true;
}

void Wizard::finished(Work how) {
    if (work_ == Work::Running && how != Work::Idle) work_ = how;
}

void Wizard::alreadyBuilt() {
    if (work_ == Work::Running) return;
    page_ = Page::Build;
    work_ = Work::Done;
}

// ---- the command line ------------------------------------------------------------------------

const wchar_t* const kUsage =
    L"Sets up the Windows version of a Call of Duty port from your own Xbox 360 disc image.\n"
    L"Started without arguments it shows its window.\n"
    L"\n"
    L"  --game <name>         mw3, mw2, cod4, aw, bo3, waw, bo1, ghosts or bo2\n"
    L"  --iso <file>          the disc image (disc 1)\n"
    L"  --install-iso <file>  disc 2, the install disc (aw, ghosts)\n"
    L"  --dlc <folder>        the title update and map packs from your console (bo3 needs it)\n"
    L"  --folder <folder>     where to install; C:\\Games\\<name> when not given\n"
    L"  --source <zip>        a source archive to build instead of the release's\n"
    L"  --keep-build-files    do not delete the build's own files at the end\n"
    L"\n"
    L"  --check               check the images and the folder, and stop\n"
    L"  --dry-run             the same, and print the command that would be run\n"
    L"  --build               do everything without a window\n"
    L"  --self-test           make the window, go through its pages, and stop\n"
    L"  --version, --help\n"
    L"\n"
    L"Exit code: 0 done, 1 something is wrong with what was given, 2 the build failed.\n";

Options readArguments(const std::vector<std::wstring>& arguments, const Game* branded) {
    Options options;
    options.choices.game = branded;
    using Mode = Options::Mode;
    static const std::map<std::wstring, Mode> modes = {
        { L"--help", Mode::Help }, { L"-h", Mode::Help }, { L"/?", Mode::Help }, { L"--check", Mode::Check }, { L"--dry-run", Mode::DryRun },
        { L"--build", Mode::Build }, { L"--self-test", Mode::SelfTest }, { L"--version", Mode::Version } };
    for (size_t i = 0; i < arguments.size(); ++i) {
        const std::wstring& argument = arguments[i];
        if (const auto mode = modes.find(argument); mode != modes.end()) { options.mode = mode->second; continue; }
        if (argument == L"--keep-build-files") { options.choices.cleanAfter = false; continue; }
        const auto path = argument == L"--iso" ? &options.choices.disc : argument == L"--install-iso" ? &options.choices.installDisc
                        : argument == L"--dlc" ? &options.choices.packages : argument == L"--folder" ? &options.choices.folder
                        : argument == L"--source" ? &options.choices.archive : nullptr;
        if (!path && argument != L"--game") { options.error = L"Unknown argument: " + argument; return options; }
        if (++i == arguments.size() || arguments[i].empty()) { options.error = argument + L" needs a value."; return options; }
        if (path) { *path = arguments[i]; continue; }
        const Game* game = gameNamed(utf8(arguments[i]));
        if (!game) { options.error = L"Unknown game: " + arguments[i]; return options; }
        if (branded && game != branded) { options.error = L"This setup is for " + std::wstring(branded->title) + L" alone."; return options; }
        options.choices.game = game;
    }
    const bool works = options.mode == Mode::Check || options.mode == Mode::DryRun || options.mode == Mode::Build;
    if (works && !options.choices.game) options.error = L"Say which game with --game.";
    else if (works && options.choices.disc.empty()) options.error = L"Give the disc image with --iso.";
    if (options.choices.game && options.choices.folder.empty()) options.choices.folder = defaultFolder(*options.choices.game);
    return options;
}

} // namespace setup
