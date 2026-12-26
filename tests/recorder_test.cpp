// The recorder's queue (gpu/vulkan/recorder.cpp), its thread run for real and
// no device in it: every call is made once and in order whatever the recorder
// was doing when it was queued, and a recorder that went to sleep is woken by
// the calls that are due. A wake that is lost leaves WaitFor waiting for ever,
// which the watchdog below makes a failure.
//
//   * small calls, waited for after every few of them: the recorder is asleep
//     or going to sleep at nearly every one, which is where a wake could be
//     lost between its last look and its sleep;
//   * a pause before a call, so the recorder has long been asleep;
//   * calls of many sizes, several times the ring's length, none waited for:
//     the wrap and the wait for room;
//   * a recorder stopped while it sleeps, and started again.
#include "crash.h"
#include "platform.h"
#include "recorder.h"
#include "report.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

// What recorder.cpp asks of the rest of the runtime.
void platform::SetThreadAffinity(ThreadAffinityRole, uint32_t) {}
void crash::RegisterThread(const char*) {}
bool report::TimesKept() { return false; }
report::Timed::Timed(Time what) : time(what) {}
report::Timed::~Timed() {}

namespace
{
    uint64_t g_next = 0;        // the recorder's: the number the next call has
    uint64_t g_outOfOrder = 0;
    uint64_t g_queued = 0;
    std::atomic<uint64_t> g_progress{ 0 };

    void Made(uint64_t number)
    {
        g_outOfOrder += number != g_next;
        g_next = number + 1;
        g_progress.store(g_next, std::memory_order_relaxed);
    }

    template <uint32_t Words> void Queue(bool now = false)
    {
        std::array<uint64_t, Words> with{};
        with.back() = with.front() = g_queued++;
        vk::record::Command([with](VkCommandBuffer) { Made(with.front() == with.back() ? with.front() : ~0ull); }, now);
    }

    int Failed(const char* what)
    {
        std::printf("FAILED: %s: %llu queued, %llu made, %llu out of order\n", what, (unsigned long long)g_queued,
                    (unsigned long long)g_next, (unsigned long long)g_outOfOrder);
        return 1;
    }
}

int main()
{
    std::thread([] {
        for (uint64_t seen = ~0ull, still = 0; still < 60;)
        {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            const uint64_t at = g_progress.load(std::memory_order_relaxed);
            still = at == seen ? still + 1 : 0;
            seen = at;
        }
        std::printf("FAILED: nothing was made for a minute: a wake was lost\n");
        std::fflush(stdout);
        std::_Exit(1);
    }).detach();

    for (int run = 0; run < 3; run++)
    {
        vk::record::Start();
        if (!vk::record::Threaded()) return Failed("the recorder has no thread");

        for (uint32_t i = 0; i < 40000; i++)
        {
            for (uint32_t call = 0; call <= i % 3; call++) Queue<1>();
            // Some tens of steps' difference in when the wait comes, to meet
            // the recorder at each point of its way to sleep.
            for (uint32_t spin = 0; spin < i % 97; spin++) std::atomic_signal_fence(std::memory_order_seq_cst);
            vk::record::Drain();
            if (g_next != g_queued) return Failed("waited for, not made");
        }
        for (uint32_t i = 0; i < 100; i++)
        {
            std::this_thread::sleep_for(std::chrono::microseconds(500));
            Queue<2>(true);
            vk::record::Drain();
            if (g_next != g_queued) return Failed("after a pause, not made");
        }
        for (uint32_t i = 0; i < 300000; i++)
        {
            Queue<1>();
            Queue<9>();
            Queue<40>();
        }
        vk::record::Drain();
        if (g_next != g_queued) return Failed("past the ring's end, not made");

        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        vk::record::Stop();
        if (vk::record::Threaded()) return Failed("stopped, and still threaded");
    }
    if (g_outOfOrder) return Failed("order");
    std::printf("recorder: ok, %llu calls\n", (unsigned long long)g_next);
    std::fflush(stdout);
    std::_Exit(0);   // the watchdog is still asleep
}
