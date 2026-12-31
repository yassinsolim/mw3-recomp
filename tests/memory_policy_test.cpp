// How much of a phone's memory the texture cache may hold and when it gives some of it back
// (runtime/memory_policy.h).
#include "memory_policy.h"

#include <cstdio>
#include <string>

namespace
{
    using namespace memory_policy;
    int g_failures = 0;

    void Check(bool ok, const std::string& what)
    {
        if (ok) return;
        g_failures++;
        std::printf("FAILED: %s\n", what.c_str());
    }

    constexpr uint64_t kMB = 1ull << 20;

    void Tiers()
    {
        // What the kernel counts on phones sold with 3, 4, 6, 8, 12 and 16 GB.
        Check(TextureMB(2800) == 350, "3 GB: an eighth");
        Check(TextureMB(900) == 128, "never under 128");
        Check(TextureMB(3600) == 384, "4 GB");
        Check(TextureMB(5600) == 512, "6 GB");
        Check(TextureMB(7319) == 768, "8 GB, the POCO X6 Pro of mw3-recomp#80");
        Check(TextureMB(11200) == 1024, "12 GB that count under 12000");
        Check(TextureMB(15500) == 1536, "16 GB keep what they had");
        for (uint32_t mb = 1000; mb < 17000; mb += 50)
            Check(TextureMB(mb) <= TextureMB(mb + 50), "more memory never gets less at " + std::to_string(mb));
        Check(PreparedReleaseSeconds(5600) == 60 && PreparedReleaseSeconds(7700) == 60,
              "6 and 8 GB phones give the unused shaders back");
        Check(PreparedReleaseSeconds(11200) == 0, "12 GB phones keep them");
        // The boundaries of the tiers themselves: the line is the phone that
        // has it, not the one under it; under the 4.5 GB line the eighth is
        // taken, at no more than 384 MB.
        Check(TextureMB(4499) == 384 && TextureMB(4500) == 512, "the 4.5 GB line enters the 512 tier");
        Check(TextureMB(6499) == 512 && TextureMB(6500) == 768, "the 6.5 GB line enters the 768 tier");
        Check(TextureMB(8999) == 768 && TextureMB(9000) == 1024, "the 9 GB line enters the 1024 tier");
        Check(TextureMB(11999) == 1024 && TextureMB(12000) == 1536, "the 12 GB line enters the 1536 tier");
    }

    void Budgets()
    {
        Check(Budget(768 * kMB, Level::None) == 768 * kMB, "no pressure, the whole budget");
        Check(Budget(768 * kMB, Level::Low) == 384 * kMB, "short: half");
        Check(Budget(768 * kMB, Level::Critical) == 192 * kMB, "very short: a quarter");
        Check(Budget(384 * kMB, Level::Critical) == 192 * kMB, "but what a view needs is left");
        Check(Budget(128 * kMB, Level::Critical) == 128 * kMB, "and a cut never raises a small budget");
    }

    void Trims()
    {
        Check(OfTrim(5) == Level::None, "RUNNING_MODERATE asks for nothing");
        Check(OfTrim(10) == Level::Low, "RUNNING_LOW");
        Check(OfTrim(15) == Level::Critical, "RUNNING_CRITICAL");
        Check(OfTrim(20) == Level::None, "UI_HIDDEN is a player looking away, not pressure");
        Check(OfTrim(40) == Level::Critical && OfTrim(80) == Level::Critical, "BACKGROUND and COMPLETE");
    }

    // The memory available, looked at every two seconds until the level changes or `limitMs` is over.
    uint64_t LeavesAfter(Pressure& pressure, uint64_t& now, uint32_t available, uint64_t limitMs)
    {
        const Level from = pressure.Now();
        const uint64_t start = now;
        while (now - start < limitMs)
        {
            now += 2000;
            if (pressure.Update(now, available, 600, 360) != from) break;
        }
        return now - start;
    }

    void Levels()
    {
        const uint32_t total = 7319;
        Check(LowMB(total) == 609 && CriticalMB(total) == 365, "the 8 GB phone, which kills below 216 MB");
        for (uint32_t mb = 1000; mb < 17000; mb += 100)
            Check(CriticalMB(mb) < LowMB(mb), "very short is under short at " + std::to_string(mb));

        Pressure p;
        uint64_t now = 1000000;
        Check(p.Update(now, 2984, 600, 360) == Level::None, "plenty");
        Check(p.Update(now += 2000, 599, 600, 360) == Level::Low, "short at once");
        Check(p.Update(now += 2000, 300, 600, 360) == Level::Critical, "very short at once");
        Check(LeavesAfter(p, now, 440, 600000) == 600000, "just above the line it stays: it needs a quarter more");
        const uint64_t down = LeavesAfter(p, now, 1000, 600000);
        Check(p.Now() == Level::Low && down >= 60000 && down <= 64000, "a minute of calm is one step down");
        const uint64_t out = LeavesAfter(p, now, 1000, 600000);
        Check(p.Now() == Level::None && out >= 60000 && out <= 64000, "and another minute the next");

        // The budget given back is what takes the phone short again.
        uint64_t waited = 0;
        for (int n = 0; n < 8; n++)
        {
            p.Update(now += 2000, 500, 600, 360);
            const uint64_t next = LeavesAfter(p, now, 1000, 3600000);
            Check(next >= waited, "each return waits no less than the one before");
            waited = next;
        }
        Check(waited >= Pressure::kLongestHoldMs && waited <= Pressure::kLongestHoldMs + 4000, "up to eight minutes");

        // Calm broken by one short look starts over.
        Pressure q;
        q.Update(now, 500, 600, 360);
        for (int n = 0; n < 25; n++) q.Update(now += 2000, 1000, 600, 360);
        q.Update(now += 2000, 500, 600, 360);
        Check(LeavesAfter(q, now, 1000, 600000) >= 60000, "the minute is one without a break");

        // What the system asked for ends in play too, and a softer word does not undo a harder one.
        Pressure r;
        Check(r.Raise(Level::Critical, now) == Level::Critical, "the system's word counts with memory available");
        Check(r.Raise(Level::Low, now) == Level::Critical && r.Raise(Level::None, now) == Level::Critical,
              "a softer word leaves it");
        LeavesAfter(r, now, 3000, 600000);
        LeavesAfter(r, now, 3000, 600000);
        Check(r.Now() == Level::None, "and it is over after two minutes of calm");
        r.Raise(Level::Critical, now);
        r.Reset();
        Check(r.Now() == Level::None, "back in front it is over at once");

        // MW2_MEMORY_LOW_MB=0: both lines are 0.
        Pressure off;
        Check(off.Update(now, 1, 0, 0) == Level::None, "with the lines at 0 it never cuts");
    }
}

int main()
{
    Tiers();
    Budgets();
    Trims();
    Levels();
    if (g_failures) return 1;
    std::printf("memory policy: ok\n");
    return 0;
}
