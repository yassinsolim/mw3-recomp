#include "dirty_disc.h"
#include "../log.h"

#include <array>
#include <cstring>
#include <mutex>

namespace
{
    std::mutex g_lock;
    std::string g_cutOff;       // the first file the title asked for that the image was cut short of
    std::string g_absent;       // the last fastfile the title asked for that is nowhere
    bool g_said = false;        // the log has the line

    struct LastRead { std::string name; uint64_t at = 0; uint32_t asked = 0; size_t got = 0; int error = 0; };
    std::array<LastRead, 3> g_reads;    // the loader's last reads, a ring
    size_t g_nextRead = 0;
}

void kernel::dirtydisc::TitleAsked()
{
    std::lock_guard g(g_lock);
    g_said = true;
    LOGE("the title reported a dirty disc and asked for the error UI");
    for (size_t i = 0; i < g_reads.size(); i++)
    {
        const LastRead& read = g_reads[(g_nextRead + i) % g_reads.size()];
        if (read.name.empty()) continue;
        LOGI_EVERY("disc: before it the title read %s: %zu of %u bytes at %llu%s%s", read.name.c_str(), read.got, read.asked,
             static_cast<unsigned long long>(read.at), read.error ? ", " : "", read.error ? std::strerror(read.error) : "");
    }
}

void kernel::dirtydisc::NoteRead(const std::string& name, uint64_t at, uint32_t asked, size_t got, int error)
{
    std::lock_guard g(g_lock);
    g_reads[g_nextRead] = { name, at, asked, got, error };
    g_nextRead = (g_nextRead + 1) % g_reads.size();
}

void kernel::dirtydisc::NoteCutOff(const std::string& name)
{
    std::lock_guard g(g_lock);
    if (!g_cutOff.empty()) return;
    g_cutOff = name;
    LOGW("disc: the title asked for %s, which the disc image names but is cut short of", name.c_str());
}

bool kernel::dirtydisc::OnRestart(bool leftError)
{
    std::lock_guard g(g_lock);
    if (!leftError || g_cutOff.empty() || g_said) return false;
    g_said = true;
    LOGE("the title reported a dirty disc: it ended on an error after asking for %s, which the disc image names "
         "but is cut short of", g_cutOff.c_str());
    return true;
}

void kernel::dirtydisc::NoteAbsent(const std::string& name)
{
    if (name.size() < 3 || name.compare(name.size() - 3, 3, ".ff") != 0) return;
    std::lock_guard g(g_lock);
    g_absent = name;
}

bool kernel::dirtydisc::OnSameErrorAgain(const std::string& startedWith, const std::string& left, double seconds)
{
    // A run a player was in for minutes ended on its own account.
    constexpr double kSoon = 180;
    std::lock_guard g(g_lock);
    // The same text, or the same with the title's one-letter mark before it:
    // a campaign started after "eTEXT" leaves "TEXT" behind a zero and the
    // run after that "eTEXT" again (seen on a phone: 84 starts).
    const auto same = [](const std::string& a, const std::string& b) { return a == b || a == "e" + b; };
    if (left.empty() || startedWith.empty() || !(same(left, startedWith) || same(startedWith, left)) ||
        seconds > kSoon || g_said) return false;
    g_said = true;
    LOGE("the title reported a dirty disc: started after the error \"%s\", it ended on the same error %.0f s later; "
         "the last fastfile it asked for that is not among the game's files: %s",
         left.c_str(), seconds, g_absent.empty() ? "none" : g_absent.c_str());
    return true;
}

void kernel::dirtydisc::Reset()
{
    std::lock_guard g(g_lock);
    g_cutOff.clear();
    g_absent.clear();
    g_said = false;
    g_reads.fill({});
}
