#include "settings.h"
#include "../runtime/gpu/vulkan/msaa_choice.h"
#include "../runtime/kernel/durable.h"
#include "../runtime/render_size.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
    constexpr const char* kFile = ".env";
    // Every line, so the ones a player wrote by hand are written back.
    std::map<std::string, std::string> g_kept;
    // The file as it was read, line by line: the order the player gave it, and
    // the comments and blank lines between.
    std::vector<std::string> g_lines;

    // The name a line sets; none for a comment, a blank line or text with no =.
    std::optional<std::string> NameOf(const std::string& line)
    {
        const size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line[first] == '#') return std::nullopt;
        const size_t equals = line.find('=');
        if (equals == std::string::npos) return std::nullopt;
        return line.substr(0, equals);
    }

    // The file is written whole beside itself and renamed over the old one
    // (kernel::WriteFileAtomically), so that a disk that fills or a power cut
    // part-way leaves the file the player had, not a cut-off one. Each change
    // is made where its line is; what the launcher took away is gone, what it
    // added is at the end, and the player's comments stay where they were.
    void Save()
    {
        std::string text;
        std::vector<std::string> lines;
        std::set<std::string> written;
        auto add = [&](std::string line) {
            text += line;
            text += '\n';
            lines.push_back(std::move(line));
        };
        for (const std::string& line : g_lines)
        {
            const std::optional<std::string> name = NameOf(line);
            if (!name) { add(line); continue; }
            const auto kept = g_kept.find(*name);
            if (kept != g_kept.end() && written.insert(*name).second) add(*name + '=' + kept->second);
        }
        for (const auto& [name, value] : g_kept)
            if (!written.count(name)) add(name + '=' + value);
        g_lines = std::move(lines);
        if (!kernel::WriteFileAtomically(kFile, text.data(), text.size()))
            std::fprintf(stderr, "settings: %s could not be written; the change lasts until the launcher is closed\n", kFile);
    }
}

void settings::Load()
{
    g_kept.clear();
    g_lines.clear();
    std::ifstream file(kFile);
    for (std::string line; std::getline(file, line);)
    {
        // A file saved as "UTF-8 with BOM" starts with EF BB BF; the first
        // line is read past it, as the game reads it (runtime/settings.cpp),
        // and written back without it.
        if (g_lines.empty() && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        g_lines.push_back(line);
        const std::optional<std::string> name = NameOf(line);
        if (!name) continue;
        g_kept[*name] = line.substr(name->size() + 1);
    }
}

bool settings::Fullscreen()
{
    const auto kept = g_kept.find("MW2_FULLSCREEN");
    return kept != g_kept.end() && !kept->second.empty() && kept->second != "0";
}

void settings::SetFullscreen(bool on)
{
    g_kept["MW2_FULLSCREEN"] = on ? "1" : "0";
    Save();
}

int settings::Scale()
{
    const auto kept = g_kept.find("MW2_SCALE");
    return std::clamp(kept == g_kept.end() ? 1 : std::atoi(kept->second.c_str()), 1, kMaxScale);
}

namespace
{
    // Every row is a frame the game takes.
    constexpr bool RowsValid()
    {
        for (int ratio = 0; ratio < settings::kRatios; ratio++)
            for (const auto& row : settings::Resolutions(settings::Ratio(ratio)))
                if (!render::FrameValid({ row.width, row.height })) return false;
        return true;
    }
    static_assert(RowsValid());

    // MW2_RENDER's frame, the console's when there is none or it is no size.
    std::pair<unsigned, unsigned> KeptFrame()
    {
        const auto kept = g_kept.find("MW2_RENDER");
        unsigned width = 0, height = 0;
        if (kept == g_kept.end() || std::sscanf(kept->second.c_str(), "%ux%u", &width, &height) != 2 || !height)
            return { 1280, 720 };
        return { width, height };
    }
}

const char* settings::RatioName(Ratio ratio)
{
    return ratio == Ratio::Wider ? "16:10" : ratio == Ratio::Standard ? "4:3" : "16:9";
}

float settings::Aspect(Ratio ratio)
{
    return ratio == Ratio::Wider ? 16.0f / 10.0f : ratio == Ratio::Standard ? 4.0f / 3.0f : 16.0f / 9.0f;
}

settings::Ratio settings::AspectRatio()
{
    const auto [width, height] = KeptFrame();
    if (width * 10 == height * 16) return Ratio::Wider;
    if (width * 3 == height * 4) return Ratio::Standard;
    return Ratio::Wide;
}

int settings::ResolutionRow()
{
    const auto [width, height] = KeptFrame();
    const auto rows = Resolutions(AspectRatio());
    for (size_t row = 0; row < rows.size(); row++)
        if (rows[row].width == width && rows[row].height == height && rows[row].scale == Scale()) return int(row);
    for (size_t row = 0; row < rows.size(); row++)
        if (rows[row].scale == Scale()) return int(row);
    return 0;
}

const settings::Resolution& settings::CurrentResolution()
{
    return Resolutions(AspectRatio())[ResolutionRow()];
}

void settings::NextAspectRatio()
{
    const Resolution& kept = CurrentResolution();
    const unsigned height = kept.height * unsigned(kept.scale);
    const Ratio next = Ratio((int(AspectRatio()) + 1) % kRatios);
    const auto rows = Resolutions(next);
    int nearest = 0;
    for (size_t row = 1; row < rows.size(); row++)
    {
        auto off = [&](size_t at) { return std::abs(int(rows[at].height) * rows[at].scale - int(height)); };
        if (off(row) < off(nearest)) nearest = int(row);
    }
    SetResolution(next, nearest);
}

void settings::SetResolution(Ratio ratio, int row)
{
    const auto rows = Resolutions(ratio);
    const Resolution& chosen = rows[std::clamp(row, 0, int(rows.size()) - 1)];
    if (chosen.width == 1280 && chosen.height == 720) g_kept.erase("MW2_RENDER");
    else g_kept["MW2_RENDER"] = std::to_string(chosen.width) + "x" + std::to_string(chosen.height);
    g_kept["MW2_SCALE"] = std::to_string(chosen.scale);
    Save();
}

bool settings::HasFpsLimit() { return g_kept.count("MW2_FPS_LIMIT") != 0; }

int settings::FpsLimit()
{
    const auto kept = g_kept.find("MW2_FPS_LIMIT");
    return kept == g_kept.end() ? kConsoleFps : std::clamp(std::atoi(kept->second.c_str()), 0, 1000);
}

void settings::SetFpsLimit(int limit)
{
    g_kept["MW2_FPS_LIMIT"] = std::to_string(limit);
    Save();
}

int settings::Fov()
{
    const auto kept = g_kept.find("MW2_FOV");
    return kept == g_kept.end() ? kConsoleFov : std::clamp(std::atoi(kept->second.c_str()), kConsoleFov, kWidestFov);
}

void settings::SetFov(int fov)
{
    g_kept["MW2_FOV"] = std::to_string(std::clamp(fov, kConsoleFov, kWidestFov));
    Save();
}

int settings::Msaa()
{
    // What the game draws for the two lines (msaa::Off): a count of two or more in
    // MW2_MSAA stands over MW2_NO_MSAA, which a hand-edited file can hold with it.
    const auto off = g_kept.find("MW2_NO_MSAA");
    const bool noMsaa = off != g_kept.end() && !off->second.empty() && off->second != "0";
    const auto kept = g_kept.find("MW2_MSAA");
    const unsigned long long count = kept == g_kept.end() ? 0 : std::strtoull(kept->second.c_str(), nullptr, 10);
    return int(msaa::Shown(noMsaa, count));
}

void settings::SetMsaa(int samples)
{
    g_kept.erase("MW2_NO_MSAA");
    g_kept.erase("MW2_MSAA");
    if (samples == 0) g_kept["MW2_NO_MSAA"] = "1";
    else if (samples > 2) g_kept["MW2_MSAA"] = std::to_string(samples);
    Save();
}

int settings::ShadowScale()
{
    const auto kept = g_kept.find("MW2_SHADOW_SCALE");
    return std::clamp(kept == g_kept.end() ? 1 : std::atoi(kept->second.c_str()), 1, kMaxShadowScale);
}

void settings::SetShadowScale(int scale)
{
    if (scale > 1) g_kept["MW2_SHADOW_SCALE"] = std::to_string(std::min(scale, kMaxShadowScale));
    else g_kept.erase("MW2_SHADOW_SCALE");
    Save();
}

int settings::Anisotropy()
{
    const auto kept = g_kept.find("MW2_ANISOTROPY");
    const int filtering = kept == g_kept.end() ? 1 : std::atoi(kept->second.c_str());
    return filtering == 2 || filtering == 4 || filtering == 8 || filtering == 16 ? filtering : 1;
}

void settings::SetAnisotropy(int filtering)
{
    if (filtering > 1) g_kept["MW2_ANISOTROPY"] = std::to_string(filtering);
    else g_kept.erase("MW2_ANISOTROPY");
    Save();
}

bool settings::Stretch()
{
    const auto kept = g_kept.find("MW2_STRETCH");
    return kept != g_kept.end() && !kept->second.empty() && kept->second != "0";
}

void settings::SetStretch(bool on)
{
    // Off is the game's own way: the line goes.
    if (on) g_kept["MW2_STRETCH"] = "1";
    else g_kept.erase("MW2_STRETCH");
    Save();
}

bool settings::CustomMaps()
{
    const auto kept = g_kept.find("MW2_CUSTOM_MAPS");
    return kept != g_kept.end() && !kept->second.empty() && kept->second != "0";
}

void settings::SetCustomMaps(bool on)
{
    // Off is the game's own way: the line goes.
    if (on) g_kept["MW2_CUSTOM_MAPS"] = "1";
    else g_kept.erase("MW2_CUSTOM_MAPS");
    Save();
}

bool settings::UnlockAll()
{
    // On unless it says 0, as the game reads it (runtime/unlock_switch.h).
    const auto kept = g_kept.find("MW2_UNLOCK_ALL");
    return kept == g_kept.end() || kept->second != "0";
}

void settings::SetUnlockAll(bool on)
{
    g_kept["MW2_UNLOCK_ALL"] = on ? "1" : "0";
    Save();
}

bool settings::LanAccept()
{
    const auto kept = g_kept.find("MW2_LAN_ACCEPT");
    return kept != g_kept.end() && kept->second == "1";
}

void settings::SetLanAccept(bool accept)
{
    if (accept) g_kept["MW2_LAN_ACCEPT"] = "1";
    else g_kept.erase("MW2_LAN_ACCEPT");
    Save();
}

std::string settings::LanName()
{
    const auto kept = g_kept.find("MW2_NAME");
    return kept == g_kept.end() ? std::string() : kept->second.substr(0, 15);
}

void settings::SetLanName(const std::string& name)
{
    if (name.empty()) g_kept.erase("MW2_NAME");
    else g_kept["MW2_NAME"] = name.substr(0, 15);
    Save();
}

std::string settings::LanJoin()
{
    const auto kept = g_kept.find("MW2_LAN_JOIN");
    return kept == g_kept.end() ? std::string() : kept->second;
}

void settings::SetLanJoin(const std::string& name)
{
    if (name.empty()) g_kept.erase("MW2_LAN_JOIN");
    else g_kept["MW2_LAN_JOIN"] = name;
    Save();
}

std::string settings::LanIface()
{
    const auto kept = g_kept.find("MW2_LAN_IFACE");
    return kept == g_kept.end() ? std::string() : kept->second;
}

void settings::SetLanIface(const std::string& value)
{
    if (value.empty()) g_kept.erase("MW2_LAN_IFACE");
    else g_kept["MW2_LAN_IFACE"] = value;
    Save();
}

bool settings::Sounds()
{
    const auto kept = g_kept.find("MW2_LAUNCHER_SOUNDS");
    return kept == g_kept.end() || kept->second != "0";
}

std::optional<std::string> settings::PcGame()
{
    const auto kept = g_kept.find("MW2_PC_GAME");
    return kept == g_kept.end() ? std::nullopt : std::optional(kept->second);
}

void settings::SetPcGame(const std::string& folder)
{
    g_kept["MW2_PC_GAME"] = folder;
    Save();
}

namespace
{
    constexpr const char* kNetworkValues[] = { "none", "lan", "server", "steam" };
    constexpr const char* kNetworkNames[] = { "NONE", "LAN", "SERVER", "STEAM" };
    static_assert(std::size(kNetworkValues) == settings::kNetworks && std::size(kNetworkNames) == settings::kNetworks);

    std::string Kept(const char* name)
    {
        const auto kept = g_kept.find(name);
        return kept == g_kept.end() ? std::string() : kept->second;
    }

    // An empty value is the game's own way: the line goes.
    void Keep(const char* name, const std::string& value)
    {
        if (value.empty()) g_kept.erase(name);
        else g_kept[name] = value;
        Save();
    }
}

const char* settings::NetworkName(Network network) { return kNetworkNames[int(network)]; }

settings::Network settings::CurrentNetwork()
{
    const std::string kept = Kept("MW2_NETWORK");
    for (int i = 0; i < kNetworks; i++)
        if (kept == kNetworkValues[i]) return Network(i);
    return Network::None;
}

void settings::SetNetwork(Network network)
{
    Keep("MW2_NETWORK", network == Network::None ? "" : kNetworkValues[int(network)]);
}

std::string settings::Server() { return Kept("MW2_SERVER"); }
void settings::SetServer(const std::string& address) { Keep("MW2_SERVER", address); }
std::string settings::ServerPassword() { return Kept("MW2_SERVER_PASSWORD"); }
void settings::SetServerPassword(const std::string& password) { Keep("MW2_SERVER_PASSWORD", password); }
