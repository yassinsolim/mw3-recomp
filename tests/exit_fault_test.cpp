// runtime/exit_fault.h: a fault after the app chose to end the run is said in
// a few lines and the shutdown ends the process with its own status; a fault
// in play, a fault on the thread that ends the process and a shutdown that
// does not finish keep the full report and the fault's status.
//
// Processes have to fault and end for this, so the check runs itself as a
// child, as exit_guard_test does:
//   exit-fault-test                          every case below, each a child
//   exit-fault-test child <case> <file>      one case
// The child's SIGSEGV handler does what crash.cpp's does: it asks
// exit_fault::Hold, and when that returns writes "FULL REPORT" to <file> and
// ends the process with status 3 (the report and the death of a real fault).
// The child's shutdown writes "SHUTDOWN DONE" and ends with status 0.
//
//   * play: no exit chosen, a thread faults: status 3, and the file is the
//     full report and nothing else.
//   * after: the exit is chosen, 120 ms later it is chosen again for another
//     reason and a thread jumps to address 0 (the fault of issue 93), the
//     shutdown ends 300 ms after that: status 0, the three lines with the
//     signal, its si_code, the address, the pc (0), the thread and its id,
//     the first reason and the milliseconds since the first choice, no full
//     report, no [E] line and none of the markers the app reads a crash from.
//   * two: the same with two threads writing to address 0: both are said,
//     each with a pc that is not 0 and its own thread id, status 0.
//   * stuck: the exit is chosen and nothing ends the process: after the wait
//     (200 ms here) the line that says so, then the full report, status 3.
//   * shutdown: the thread that runs the shutdown faults: its line and the
//     full report at once, status 3, though the wait is 5 s.
//   * stop: the thread that chose the exit is the one that ends the process
//     and has said so (as the app's own in nativeRequestStop). Another thread
//     faults and is held; then that thread faults: its line and the full
//     report at once, status 3, though the wait is 5 s.
//   * before: a thread faults, and the exit is chosen while its report is
//     being written: the report is whole, status 3, no line of the other kind.
#include "exit_fault.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{
    constexpr char kFull[] = "FULL REPORT\n";
    constexpr char kDone[] = "SHUTDOWN DONE\n";
    constexpr char kWhy[] = "the title left for the dashboard";

    int g_fd = -1;
    int64_t g_waitMs = 5000;
    // The "before" case: how long the full report takes to write, and that it has begun.
    int g_reportMs = 0;
    std::atomic<bool> g_inReport{ false };
    thread_local const char* t_name = nullptr;

    void Sleep(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

    void Handler(int, siginfo_t* info, void* uctx)
    {
        exit_fault::Hold(exit_fault::OfSignal("SIGSEGV", "at host", info, uctx, t_name), g_fd, g_waitMs);
        g_inReport.store(true);
        if (g_reportMs) usleep(useconds_t(g_reportMs) * 1000);
        (void)!::write(g_fd, kFull, sizeof kFull - 1);
        _exit(3);
    }

    // A write to address 0. The empty asm is so that the compiler does not
    // know the pointer is null: it drops a store it can see is one.
    void FaultOnWrite(const char* name)
    {
        t_name = name;
        int* nothing = nullptr;
        asm volatile("" : "+r"(nothing));
        *static_cast<volatile int*>(nothing) = 1;
    }

    // A jump to address 0: the pc of the fault is 0 too.
    void FaultOnJump(const char* name)
    {
        t_name = name;
        void (*nowhere)() = nullptr;
        asm volatile("" : "+r"(nowhere));
        nowhere();
    }

    void Shutdown(int afterMs)
    {
        exit_fault::ThisThreadRunsShutdown();
        Sleep(afterMs);
        (void)!::write(g_fd, kDone, sizeof kDone - 1);
        _exit(0);
    }

    int Child(const std::string& which, const char* file)
    {
        g_fd = ::open(file, O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (g_fd < 0) return 101;
        struct sigaction action{};
        action.sa_sigaction = Handler;
        action.sa_flags = SA_SIGINFO;
        sigemptyset(&action.sa_mask);
        sigaction(SIGSEGV, &action, nullptr);
        // A case that ends neither way is killed, and fails on its status.
        alarm(30);

        if (which == "play")
        {
            std::thread(FaultOnWrite, "worker").detach();
        }
        else if (which == "after" || which == "two")
        {
            exit_fault::Chosen(kWhy);
            Sleep(120);
            // A second choice changes neither the reason nor the time.
            exit_fault::Chosen("a later reason");
            std::thread(Shutdown, 300).detach();
            if (which == "after")
            {
                std::thread(FaultOnJump, "worker").detach();
            }
            else
            {
                std::thread(FaultOnWrite, "worker").detach();
                std::thread(FaultOnWrite, "second").detach();
            }
        }
        else if (which == "stuck")
        {
            g_waitMs = 200;
            exit_fault::Chosen(kWhy);
            std::thread(FaultOnWrite, "worker").detach();
        }
        else if (which == "shutdown")
        {
            exit_fault::Chosen(kWhy);
            std::thread([] {
                exit_fault::ThisThreadRunsShutdown();
                FaultOnWrite("shutdown");
            }).detach();
        }
        else if (which == "stop")
        {
            exit_fault::Chosen(kWhy);
            exit_fault::ThisThreadRunsShutdown();
            std::thread(FaultOnWrite, "worker").detach();
            Sleep(150);
            FaultOnWrite("main");
        }
        else if (which == "before")
        {
            g_reportMs = 300;
            std::thread(FaultOnWrite, "worker").detach();
            while (!g_inReport.load()) Sleep(1);
            exit_fault::Chosen(kWhy);
            std::thread(Shutdown, 3000).detach();
        }
        else
        {
            return 100;
        }
        for (;;) pause();
    }

    int g_failures = 0;

    void Check(bool ok, const std::string& what)
    {
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }

    struct Ran
    {
        int status = -1;
        std::string text;
        double seconds = 0;

        bool Has(const std::string& part) const { return text.find(part) != std::string::npos; }
        size_t At(const std::string& part) const { return text.find(part); }
    };

    Ran Run(const std::string& self, const std::string& which)
    {
        const std::filesystem::path file =
            std::filesystem::temp_directory_path() / ("exit_fault_test_" + which + ".txt");
        std::filesystem::remove(file);
        const std::string command = "\"" + self + "\" child " + which + " \"" + file.string() + "\"";
        Ran ran;
        const auto from = std::chrono::steady_clock::now();
        const int result = std::system(command.c_str());
        ran.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
        ran.status = WIFEXITED(result) ? WEXITSTATUS(result) : -1;
        std::ifstream in(file, std::ios::binary);
        std::ostringstream all;
        all << in.rdbuf();
        ran.text = all.str();
        in.close();
        std::filesystem::remove(file);
        return ran;
    }

    // The first lines of a fault's report as the app knows them: what
    // LogSummary.kt (kFaultMarkers) shows as "The last run stopped" and
    // DriverRescue.kt (faultMarkers) counts as a run that crashed.
    const char* const kAppMarkers[] = { "---- guest fault", "---- the process is ending", "---- indirect call" };

    bool HasAppMarker(const std::string& text)
    {
        for (const char* marker : kAppMarkers)
            if (text.find(marker) != std::string::npos) return true;
        return false;
    }

    const char kLead[] = "[w] ---- a fault after the exit was chosen: SIGSEGV (si_code ";
    const char kStops[] = "[w] this thread stops here; the shutdown goes on and ends the process as it would have\n";

    // The first line of a held fault of the thread named [thread], as a child wrote it:
    //   [w] ---- a fault after the exit was chosen: SIGSEGV (si_code 1) at host 0x0, pc 0x55D0C1A2[, x30 0x...]
    //   on thread worker (tid 4321) ----
    struct Said
    {
        size_t at = std::string::npos;   // where the line is in the text; npos: not there, or not of this form
        int code = 0;
        unsigned long long address = 1, pc = 1;
        long tid = 0;
    };

    Said SaidOf(const std::string& text, const std::string& thread)
    {
        Said said;
        const std::string tail = " on thread " + thread + " (tid ";
        const size_t end = text.find(tail);
        if (end == std::string::npos) return said;
        const size_t from = text.rfind(kLead, end);
        const size_t close = text.find('\n', end);
        if (from == std::string::npos || close == std::string::npos || text.find('\n', from) != close) return said;
        const std::string line = text.substr(from, close - from);
        if (std::sscanf(line.c_str() + sizeof kLead - 1, "%d) at host 0x%llx, pc 0x%llx",
                        &said.code, &said.address, &said.pc) != 3) return said;
        char* rest = nullptr;
        said.tid = std::strtol(text.c_str() + end + tail.size(), &rest, 10);
        if (std::strncmp(rest, ") ----\n", 7) != 0) return said;
        said.at = from;
        return said;
    }

    void Texts()
    {
        char text[800];
        exit_fault::Fault fault{ "SIGBUS", "at host", 0xDEADBEEF12ull, nullptr, true, 2, true, 0x7A00001234ull,
                                 true, 0x7B2C4D1E90ull };
        std::string all(text, exit_fault::Describe(text, sizeof text, fault, 4321, "the player quit from the guide", 37));
        Check(all == "\n[w] ---- a fault after the exit was chosen: SIGBUS (si_code 2) at host 0xDEADBEEF12,"
                     " pc 0x7A00001234, x30 0x7B2C4D1E90 on thread ? (tid 4321) ----\n"
                     "[w] the exit was chosen 37 ms before it (the player quit from the guide): the game was"
                     " already closing, so this is not a crash in play\n" + std::string(kStops),
              "the lines of a fault with every part and no thread name: " + all);
        Check(!HasAppMarker(all), "the lines hold none of the app's crash markers");

        // A signal that was sent: no address, a code below 0, no link register (not arm64).
        fault = { "SIGABRT", nullptr, 99, "Render", true, -6, true, 0x10 };
        all.assign(text, exit_fault::Describe(text, sizeof text, fault, 7, "x", -5));
        Check(all.find("chosen: SIGABRT (si_code -6), pc 0x10 on thread Render (tid 7) ----\n") != std::string::npos,
              "a signal with no address names none: " + all);
        Check(all.find("chosen 0 ms before it (x)") != std::string::npos, "a time before the choice is 0 ms: " + all);

        // Not a signal: no code, no pc; and a thread id that is not known is not written.
        fault = { "an indirect call", "to guest", 0x82001234u, "guest thread 3" };
        all.assign(text, exit_fault::Describe(text, sizeof text, fault, 0, "x", 1));
        Check(all.find("chosen: an indirect call to guest 0x82001234 on thread guest thread 3 ----\n") != std::string::npos,
              "an indirect call's line: " + all);
        Check(!HasAppMarker(all), "an indirect call's lines hold none of the app's crash markers: " + all);

        all.assign(text, exit_fault::DescribeStuck(text, sizeof text, "worker", 10000));
        Check(all == "\n[E] ---- the shutdown did not end the process within 10000 ms of the fault on thread worker:"
                     " that fault is reported in full below and ends the process ----\n",
              "the line of a shutdown that did not finish: " + all);
        all.assign(text, exit_fault::DescribeInShutdown(text, sizeof text, "the window was closed", 1500));
        Check(all == "\n[E] ---- a fault in the shutdown itself, 1500 ms after the exit was chosen (the window was closed):"
                     " it is reported in full below and ends the process ----\n",
              "the line of a fault in the shutdown: " + all);

        // A buffer too small: cut, never overrun, and still a whole line.
        char small[40];
        std::memset(small, '#', sizeof small);
        const size_t length = exit_fault::Describe(small, 24, fault, 1, kWhy, 1);
        Check(length == 24 && small[23] == '\n', "a cut text fills its room and ends its line");
        bool untouched = true;
        for (size_t i = 24; i < sizeof small; i++) untouched = untouched && small[i] == '#';
        Check(untouched, "a cut text writes nothing past its room");
    }
}

int main(int argc, char** argv)
{
    if (argc == 4 && std::strcmp(argv[1], "child") == 0) return Child(argv[2], argv[3]);
    const std::string self = std::filesystem::absolute(argv[0]).string();

    Texts();

    const Ran play = Run(self, "play");
    Check(play.status == 3, "play: status " + std::to_string(play.status) + ", not 3");
    Check(play.text == kFull, "play: the full report and not one line more: " + play.text);

    const Ran after = Run(self, "after");
    Check(after.status == 0, "after: status " + std::to_string(after.status) + ", not the shutdown's 0");
    {
        const Said said = SaidOf(after.text, "worker");
        Check(said.at != std::string::npos, "after: the first line, with the signal, the code, the address, the pc and the thread: " + after.text);
        Check(said.code == SEGV_MAPERR, "after: the si_code of nothing mapped there, said as " + std::to_string(said.code));
        Check(said.address == 0 && said.pc == 0, "after: a jump to address 0 has the address 0 and the pc 0: " + after.text);
        Check(said.tid > 0, "after: the thread's id, said as " + std::to_string(said.tid));
    }
    Check(after.Has(kStops), "after: the thread is said to stop");
    Check(after.Has(kDone), "after: the shutdown finished");
    Check(!after.Has(kFull), "after: no full report");
    Check(!after.Has("[E]"), "after: no error line");
    Check(!HasAppMarker(after.text), "after: none of the app's crash markers");
    {
        const std::string lead = "[w] the exit was chosen ";
        const size_t at = after.At(lead);
        const long ms = at == std::string::npos ? -1 : std::atol(after.text.c_str() + at + lead.size());
        Check(ms >= 100 && ms < 3000, "after: the fault came 120 ms after the first choice, said as " + std::to_string(ms));
        Check(after.Has(std::string(" ms before it (") + kWhy + "): the game was already closing"),
              "after: the reason is the first one given: " + after.text);
    }

    const Ran two = Run(self, "two");
    Check(two.status == 0, "two: status " + std::to_string(two.status) + ", not the shutdown's 0");
    {
        const Said worker = SaidOf(two.text, "worker"), second = SaidOf(two.text, "second");
        Check(worker.at != std::string::npos && second.at != std::string::npos, "two: both threads are said: " + two.text);
        Check(worker.address == 0 && second.address == 0 && worker.pc != 0 && second.pc != 0,
              "two: a write to address 0 has the address 0 and a pc that is not: " + two.text);
        Check(worker.tid > 0 && second.tid > 0 && worker.tid != second.tid, "two: each thread has its own id: " + two.text);
    }
    Check(two.Has(kDone) && !two.Has(kFull) && !HasAppMarker(two.text), "two: the shutdown finished, no full report");

    const Ran stuck = Run(self, "stuck");
    Check(stuck.status == 3, "stuck: status " + std::to_string(stuck.status) + ", not the fault's 3");
    {
        const size_t said = SaidOf(stuck.text, "worker").at;
        const size_t late = stuck.At("[E] ---- the shutdown did not end the process within 200 ms of the fault on thread worker");
        const size_t full = stuck.At(kFull);
        Check(said != std::string::npos && late != std::string::npos && full != std::string::npos && said < late && late < full,
              "stuck: the fault, then the shutdown that did not finish, then the full report: " + stuck.text);
    }

    const Ran shutdown = Run(self, "shutdown");
    Check(shutdown.status == 3, "shutdown: status " + std::to_string(shutdown.status) + ", not the fault's 3");
    {
        const size_t said = shutdown.At("[E] ---- a fault in the shutdown itself, ");
        const size_t full = shutdown.At(kFull);
        Check(said != std::string::npos && full != std::string::npos && said < full,
              "shutdown: its line, then the full report: " + shutdown.text);
        Check(!shutdown.Has(kStops) && !shutdown.Has("a fault after the exit was chosen"), "shutdown: it is not held");
        Check(shutdown.seconds < 3.0, "shutdown: reported at once, not after the 5 s wait");
    }

    const Ran stop = Run(self, "stop");
    Check(stop.status == 3, "stop: status " + std::to_string(stop.status) + ", not the fault's 3");
    {
        const size_t held = SaidOf(stop.text, "worker").at;
        const size_t said = stop.At("[E] ---- a fault in the shutdown itself, ");
        const size_t full = stop.At(kFull);
        Check(held != std::string::npos && said != std::string::npos && full != std::string::npos && held < said && said < full,
              "stop: the other thread is held, then the line of the thread that ends the process, then the full report: " + stop.text);
        Check(SaidOf(stop.text, "main").at == std::string::npos && !stop.Has(" on thread main"),
              "stop: the thread that ends the process is not held");
        Check(stop.seconds < 3.0, "stop: reported at once, not after the 5 s wait");
    }

    const Ran before = Run(self, "before");
    Check(before.status == 3, "before: status " + std::to_string(before.status) + ", not the fault's 3");
    Check(before.text == kFull, "before: the full report and not one line more: " + before.text);

    if (g_failures)
    {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("exit fault: all checks passed\n");
    return 0;
}
