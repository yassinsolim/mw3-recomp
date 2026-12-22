#pragma once
// A fault after the app chose to end the run is not a crash in play.
//
// The shutdown (crash::RequestExit, runtime/main.cpp) runs on a thread of its
// own while the guest's threads go on: the guest never returns and cannot be
// unwound. What they use is taken down under them, so one of them can fault
// in the second it takes. The fault handler (crash.cpp) reported that like
// any other: the whole report, the end-of-run reports a second time, written
// across the shutdown's own, and the process dead of the signal in place of
// the exit it had begun. A player's log (mw3-recomp issue 93) had "exiting:
// the title left for the dashboard", "ring consumer stopped" and then a jump
// to address 0 with all its registers; Android recorded a native crash and
// the app's Log screen showed "The last run stopped".
//
// So the one who chooses the exit says so here first (Chosen), and a fatal
// signal's handler asks before it reports (Hold):
//   * no exit chosen: Hold returns at once and has written nothing. The
//     fault is reported and ends the process exactly as before.
//   * an exit chosen, the fault on another thread than the shutdown's: three
//     lines (what and where, the thread, why the exit was chosen and how
//     long before), at [w], with none of the markers the app reads a crash
//     from (LogSummary.kt, DriverRescue.kt). The thread stops there; the
//     shutdown goes on and ends the process with its own status. A second
//     thread that faults does the same.
//   * the shutdown does not end the process within kWaitMs of the fault (it
//     waits for the thread that faulted, or hangs for a reason of its own):
//     a line that says so, and Hold returns: the fault is reported in full
//     and ends the process as a fault does. A hang is not hidden.
//   * the fault is on the thread that runs the shutdown: nothing would end
//     the process, so a line and the full report at once.
// A fault taken before the exit was chosen is not affected: its handler
// asked before, and goes on with its report.
//
// Hold runs in a signal handler: atomic reads, the clock, write() and
// nanosleep(), into a buffer on the stack. No allocation and no lock.
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#ifndef _WIN32
#include <ctime>
#include <unistd.h>
#endif

namespace exit_fault
{
    // How long a thread that faulted after the exit was chosen waits for the
    // shutdown to end the process. A shutdown takes a second or two (it
    // joins the ring consumer and writes the end-of-run reports); the
    // desktop's own guard on it is 15 s from the choice (main.cpp).
    constexpr int64_t kWaitMs = 10'000;

    namespace detail
    {
        inline std::atomic<const char*> g_why{ nullptr };
        inline std::atomic<int64_t> g_chosenNs{ 0 };
        inline thread_local bool t_runsShutdown = false;

        inline int64_t NowNs()
        {
            return std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        // Text into a buffer that is never overrun; what does not fit is cut.
        struct Text
        {
            char* at;
            char* end;

            Text& Add(const char* text)
            {
                for (; text && *text && at < end; text++) *at++ = *text;
                return *this;
            }
            Text& Number(uint64_t value, unsigned base)
            {
                char digits[24];
                int count = 0;
                do { digits[count++] = "0123456789ABCDEF"[value % base]; value /= base; } while (value);
                while (count && at < end) *at++ = digits[--count];
                return *this;
            }
            // The length, with a line's end as the last character even when the text was cut.
            size_t Finish(char* from)
            {
                if (at == end && at > from) at[-1] = '\n';
                return size_t(at - from);
            }
        };
    }

    // The exit is chosen, for [why] (a text that outlives the process): called
    // before anything of the shutdown runs. The first call is the one kept.
    inline void Chosen(const char* why)
    {
        int64_t never = 0;
        detail::g_chosenNs.compare_exchange_strong(never, detail::NowNs());
        const char* none = nullptr;
        detail::g_why.compare_exchange_strong(none, why ? why : "no reason given");
    }

    // Why the exit was chosen, or null while none is.
    inline const char* Why() { return detail::g_why.load(std::memory_order_acquire); }

    // Said by the thread that runs the shutdown and ends the process.
    inline void ThisThreadRunsShutdown() { detail::t_runsShutdown = true; }

    // The lines of a fault on a thread the shutdown does not run on. [place]
    // and [address] say where ("at host", "to guest"), or [place] is null
    // for a signal that has no address. Returns the length written.
    inline size_t Describe(char* out, size_t room, const char* what, const char* place, uint64_t address,
                           const char* thread, const char* why, int64_t msAfter)
    {
        detail::Text text{ out, out + room };
        text.Add("\n[w] ---- a fault after the exit was chosen: ").Add(what);
        if (place) text.Add(" ").Add(place).Add(" 0x").Number(address, 16);
        text.Add(" on thread ").Add(thread ? thread : "?").Add(" ----\n");
        text.Add("[w] the exit was chosen ").Number(uint64_t(msAfter < 0 ? 0 : msAfter), 10)
            .Add(" ms before it (").Add(why)
            .Add("): the game was already closing, so this is not a crash in play\n");
        text.Add("[w] this thread stops here; the shutdown goes on and ends the process as it would have\n");
        return text.Finish(out);
    }

    // The line of a shutdown that did not end the process in [waitedMs] after such a fault.
    inline size_t DescribeStuck(char* out, size_t room, const char* thread, int64_t waitedMs)
    {
        detail::Text text{ out, out + room };
        text.Add("\n[E] ---- the shutdown did not end the process within ").Number(uint64_t(waitedMs), 10)
            .Add(" ms of the fault on thread ").Add(thread ? thread : "?")
            .Add(": that fault is reported in full below and ends the process ----\n");
        return text.Finish(out);
    }

    // The line of a fault on the thread that runs the shutdown.
    inline size_t DescribeInShutdown(char* out, size_t room, const char* why, int64_t msAfter)
    {
        detail::Text text{ out, out + room };
        text.Add("\n[E] ---- a fault in the shutdown itself, ").Number(uint64_t(msAfter < 0 ? 0 : msAfter), 10)
            .Add(" ms after the exit was chosen (").Add(why)
            .Add("): it is reported in full below and ends the process ----\n");
        return text.Finish(out);
    }

#ifndef _WIN32
    // What a fatal signal's handler asks before it reports (the rules are at
    // the top of this file). Returns when the fault is to be reported in
    // full; where the shutdown ends the process first, it does not return.
    inline void Hold(const char* what, const char* place, uint64_t address, const char* thread,
                     int fd = STDERR_FILENO, int64_t waitMs = kWaitMs)
    {
        const char* why = Why();
        if (!why) return;
        const int64_t faultNs = detail::NowNs();
        const int64_t msAfter = (faultNs - detail::g_chosenNs.load(std::memory_order_acquire)) / 1'000'000;
        char text[640];
        if (detail::t_runsShutdown)
        {
            (void)!::write(fd, text, DescribeInShutdown(text, sizeof text, why, msAfter));
            return;
        }
        (void)!::write(fd, text, Describe(text, sizeof text, what, place, address, thread, why, msAfter));
        // A signal that interrupts the sleep (the thread dump's) only shortens one slice.
        while ((detail::NowNs() - faultNs) / 1'000'000 < waitMs)
        {
            const timespec slice{ 0, 20'000'000 };
            nanosleep(&slice, nullptr);
        }
        (void)!::write(fd, text, DescribeStuck(text, sizeof text, thread, waitMs));
    }
#endif
}
