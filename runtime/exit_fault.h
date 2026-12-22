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
//   * an exit chosen, the fault on another thread than the one that ends the
//     process: three lines at [w], with none of the markers the app reads a
//     crash from (LogSummary.kt, DriverRescue.kt). The first keeps what a
//     bug report needs of the fault: the signal and its si_code, the
//     address, the pc and the link register, the thread's name and id. The
//     other registers, the stack and the backtrace of the full report are
//     not written. The second says why the exit was chosen and how long
//     before. The thread stops there; the shutdown goes on and ends the
//     process with its own status. A second thread that faults does the same.
//   * the shutdown does not end the process within kWaitMs of the fault (it
//     waits for the thread that faulted, or hangs for a reason of its own):
//     a line that says so, and Hold returns: the fault is reported in full
//     and ends the process as a fault does. A hang is not hidden.
//   * the fault is on the thread that ends the process (the shutdown's, or
//     the app's own in nativeRequestStop): nothing else would end it, so a
//     line and the full report at once.
// A fault taken before the exit was chosen is not affected: its handler
// asked before, and goes on with its report. The exit chosen first is the
// one whose reason and time are said, when a second one follows it.
//
// Hold runs in a signal handler: atomic reads, the clock, the thread's id,
// write() and nanosleep(), into a buffer on the stack. No allocation and no
// lock.
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#ifndef _WIN32
#include <csignal>
#include <ctime>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#include <ucontext.h>
#endif
#endif

namespace exit_fault
{
    // How long a thread that faulted after the exit was chosen waits for the
    // shutdown to end the process. A shutdown takes a second or two (it
    // joins the ring consumer and writes the end-of-run reports); the
    // desktop's own guard on it is 15 s from the choice (main.cpp).
    constexpr int64_t kWaitMs = 10'000;

    // What a handler knows of the fault it was called for.
    struct Fault
    {
        const char* what = "?";         // the signal's name, or what else ends the thread
        const char* place = nullptr;    // what [address] is: "at host", "to guest"; null when there is none
        uint64_t address = 0;
        const char* thread = nullptr;   // the thread's name in the log; null when it has none
        bool hasCode = false;           // si_code
        int code = 0;
        bool hasPc = false;
        uint64_t pc = 0;
        bool hasLink = false;           // the link register: x30 on arm64
        uint64_t link = 0;
    };

    namespace detail
    {
        inline std::atomic<const char*> g_why{ nullptr };
        inline std::atomic<int64_t> g_chosenNs{ 0 };
        inline thread_local bool t_endsProcess = false;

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
            Text& Signed(int64_t value)
            {
                if (value >= 0) return Number(uint64_t(value), 10);
                return Add("-").Number(uint64_t(-(value + 1)) + 1, 10);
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

    // Said by a thread that ends the process: the one that runs the shutdown,
    // and the app's own when it asks the run to end and then kills it. A fault
    // on such a thread is reported in full at once.
    inline void ThisThreadRunsShutdown() { detail::t_endsProcess = true; }

    // The system's id of the calling thread (the one a tombstone and logcat name); 0 where there is none to ask.
    inline long ThreadId()
    {
#ifdef __linux__
        return long(syscall(SYS_gettid));
#else
        return 0;
#endif
    }

    // The lines of a fault on a thread that does not end the process, [tid]
    // its id (0: not known). Returns the length written.
    inline size_t Describe(char* out, size_t room, const Fault& fault, long tid, const char* why, int64_t msAfter)
    {
        detail::Text text{ out, out + room };
        text.Add("\n[w] ---- a fault after the exit was chosen: ").Add(fault.what);
        if (fault.hasCode) text.Add(" (si_code ").Signed(fault.code).Add(")");
        if (fault.place) text.Add(" ").Add(fault.place).Add(" 0x").Number(fault.address, 16);
        if (fault.hasPc) text.Add(", pc 0x").Number(fault.pc, 16);
        if (fault.hasLink) text.Add(", x30 0x").Number(fault.link, 16);
        text.Add(" on thread ").Add(fault.thread ? fault.thread : "?");
        if (tid > 0) text.Add(" (tid ").Number(uint64_t(tid), 10).Add(")");
        text.Add(" ----\n");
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

    // The line of a fault on a thread that ends the process.
    inline size_t DescribeInShutdown(char* out, size_t room, const char* why, int64_t msAfter)
    {
        detail::Text text{ out, out + room };
        text.Add("\n[E] ---- a fault in the shutdown itself, ").Number(uint64_t(msAfter < 0 ? 0 : msAfter), 10)
            .Add(" ms after the exit was chosen (").Add(why)
            .Add("): it is reported in full below and ends the process ----\n");
        return text.Finish(out);
    }

#ifndef _WIN32
    // A signal's fault, from what its handler was given: reads only.
    // [place] null is a signal with no address (SIGABRT, SIGSYS).
    inline Fault OfSignal(const char* what, const char* place, const siginfo_t* info, void* uctx, const char* thread)
    {
        Fault fault;
        fault.what = what;
        fault.place = place;
        fault.thread = thread;
        if (info)
        {
            fault.hasCode = true;
            fault.code = info->si_code;
            if (place) fault.address = uint64_t(uintptr_t(info->si_addr));
        }
#if defined(__linux__) && defined(__aarch64__)
        if (const ucontext_t* context = static_cast<const ucontext_t*>(uctx))
        {
            fault.hasPc = true;
            fault.pc = context->uc_mcontext.pc;
            fault.hasLink = true;
            fault.link = context->uc_mcontext.regs[30];
        }
#elif defined(__linux__) && defined(__x86_64__)
        if (const ucontext_t* context = static_cast<const ucontext_t*>(uctx))
        {
            fault.hasPc = true;
            fault.pc = uint64_t(context->uc_mcontext.gregs[REG_RIP]);
        }
#else
        (void)uctx;
#endif
        return fault;
    }

    // What a fatal signal's handler asks before it reports (the rules are at
    // the top of this file), on the thread that faulted. Returns when the
    // fault is to be reported in full; where the shutdown ends the process
    // first, it does not return.
    inline void Hold(const Fault& fault, int fd = STDERR_FILENO, int64_t waitMs = kWaitMs)
    {
        const char* why = Why();
        if (!why) return;
        const int64_t faultNs = detail::NowNs();
        const int64_t msAfter = (faultNs - detail::g_chosenNs.load(std::memory_order_acquire)) / 1'000'000;
        char text[800];
        if (detail::t_endsProcess)
        {
            (void)!::write(fd, text, DescribeInShutdown(text, sizeof text, why, msAfter));
            return;
        }
        (void)!::write(fd, text, Describe(text, sizeof text, fault, ThreadId(), why, msAfter));
        // A signal that interrupts the sleep (the thread dump's) only shortens one slice.
        while ((detail::NowNs() - faultNs) / 1'000'000 < waitMs)
        {
            const timespec slice{ 0, 20'000'000 };
            nanosleep(&slice, nullptr);
        }
        (void)!::write(fd, text, DescribeStuck(text, sizeof text, fault.thread, waitMs));
    }
#endif
}
