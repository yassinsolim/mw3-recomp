// runtime/exit_fault.h: a fault after the app chose to end the run is said in
// a few lines and the shutdown ends the process with its own status; a fault
// in play, a fault in the shutdown itself and a shutdown that does not finish
// keep the full report and the fault's status.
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
//   * after: the exit is chosen, 120 ms later a thread faults, the shutdown
//     ends 300 ms after that: status 0, the three lines with the signal, the
//     address, the thread, the reason and the milliseconds, no full report,
//     no [E] line and none of the markers the app reads a crash from.
//   * two: the same with two threads faulting: both are said, status 0.
//   * stuck: the exit is chosen and nothing ends the process: after the wait
//     (200 ms here) the line that says so, then the full report, status 3.
//   * shutdown: the thread that runs the shutdown faults: its line and the
//     full report at once, status 3, though the wait is 5 s.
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

    void Handler(int, siginfo_t* info, void*)
    {
        exit_fault::Hold("SIGSEGV", "at host", uint64_t(uintptr_t(info->si_addr)), t_name, g_fd, g_waitMs);
        g_inReport.store(true);
        if (g_reportMs) usleep(useconds_t(g_reportMs) * 1000);
        (void)!::write(g_fd, kFull, sizeof kFull - 1);
        _exit(3);
    }

    void Fault(const char* name)
    {
        t_name = name;
        // A write to address 0. The empty asm is so that the compiler does
        // not know the pointer is null: it drops a store it can see is one.
        int* nothing = nullptr;
        asm volatile("" : "+r"(nothing));
        *static_cast<volatile int*>(nothing) = 1;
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
            std::thread(Fault, "worker").detach();
        }
        else if (which == "after" || which == "two")
        {
            exit_fault::Chosen(kWhy);
            Sleep(120);
            std::thread(Shutdown, 300).detach();
            std::thread(Fault, "worker").detach();
            if (which == "two") std::thread(Fault, "second").detach();
        }
        else if (which == "stuck")
        {
            g_waitMs = 200;
            exit_fault::Chosen(kWhy);
            std::thread(Fault, "worker").detach();
        }
        else if (which == "shutdown")
        {
            exit_fault::Chosen(kWhy);
            std::thread([] {
                exit_fault::ThisThreadRunsShutdown();
                Fault("shutdown");
            }).detach();
        }
        else if (which == "before")
        {
            g_reportMs = 300;
            std::thread(Fault, "worker").detach();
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

    const char kHeader[] = "[w] ---- a fault after the exit was chosen: SIGSEGV at host 0x0 on thread ";
    const char kStops[] = "[w] this thread stops here; the shutdown goes on and ends the process as it would have\n";

    void Texts()
    {
        char text[640];
        std::string all(text, exit_fault::Describe(text, sizeof text, "SIGBUS", "at host", 0xDEADBEEF12ull,
                                                    nullptr, "the player quit from the guide", 37));
        Check(all == "\n[w] ---- a fault after the exit was chosen: SIGBUS at host 0xDEADBEEF12 on thread ? ----\n"
                     "[w] the exit was chosen 37 ms before it (the player quit from the guide): the game was"
                     " already closing, so this is not a crash in play\n" + std::string(kStops),
              "the lines of a fault with an address and no thread name: " + all);
        Check(!HasAppMarker(all), "the lines hold none of the app's crash markers");

        all.assign(text, exit_fault::Describe(text, sizeof text, "SIGABRT", nullptr, 99, "Render", "x", -5));
        Check(all.find("chosen: SIGABRT on thread Render ----\n") != std::string::npos && all.find("0x") == std::string::npos,
              "a signal with no address names none: " + all);
        Check(all.find("chosen 0 ms before it (x)") != std::string::npos, "a time before the choice is 0 ms: " + all);

        all.assign(text, exit_fault::Describe(text, sizeof text, "an indirect call", "to guest", 0, "guest thread 3", "x", 1));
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
        const size_t length = exit_fault::Describe(small, 24, "SIGSEGV", "at host", 0, "worker", kWhy, 1);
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
    Check(after.Has(std::string(kHeader) + "worker ----\n"), "after: the signal, the address and the thread: " + after.text);
    Check(after.Has(kStops), "after: the thread is said to stop");
    Check(after.Has(kDone), "after: the shutdown finished");
    Check(!after.Has(kFull), "after: no full report");
    Check(!after.Has("[E]"), "after: no error line");
    Check(!HasAppMarker(after.text), "after: none of the app's crash markers");
    {
        const std::string lead = "[w] the exit was chosen ";
        const size_t at = after.At(lead);
        const long ms = at == std::string::npos ? -1 : std::atol(after.text.c_str() + at + lead.size());
        Check(ms >= 100 && ms < 3000, "after: the fault came 120 ms after the choice, said as " + std::to_string(ms));
        Check(after.Has(std::string(" ms before it (") + kWhy + "): the game was already closing"),
              "after: why the exit was chosen: " + after.text);
    }

    const Ran two = Run(self, "two");
    Check(two.status == 0, "two: status " + std::to_string(two.status) + ", not the shutdown's 0");
    Check(two.Has(std::string(kHeader) + "worker ----\n") && two.Has(std::string(kHeader) + "second ----\n"),
          "two: both threads are said: " + two.text);
    Check(two.Has(kDone) && !two.Has(kFull) && !HasAppMarker(two.text), "two: the shutdown finished, no full report");

    const Ran stuck = Run(self, "stuck");
    Check(stuck.status == 3, "stuck: status " + std::to_string(stuck.status) + ", not the fault's 3");
    {
        const size_t said = stuck.At(std::string(kHeader) + "worker ----\n");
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
