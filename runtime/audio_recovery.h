#pragma once
// How the sound sink opens a stream again when the one it had is gone or never came
// (runtime/android/audio.cpp), and the faults a test can make it meet.
//
// What the field sent: a Call of Duty 4 on a Galaxy S23 Ultra with Android 17 whose first
// stream "would not start (AAUDIO_ERROR_DISCONNECTED)", after which the sink had no stream and
// the run had no sound for good (C0475, C0498); and a World at War on an Odin 3 whose stream was
// "disconnected (AAUDIO_ERROR_TIMEOUT)" every 2.2 seconds, opened again at once each time and
// disconnected again, seventeen times and more (C0382). The sink opened once, asked for the one mode
// (the low-latency one, which on those phones is the stream the system keeps failing), and never
// tried again after a reopen that failed.
//
// The rule, with no clock and no AAudio in it so a host can run it (tests/audio_recovery_test.cpp):
//
//  * A stream that played for kStableNs has worked, whatever ended it (the headphones went, the
//    route changed): the next is opened at once, in the mode that played, as before.
//  * A stream that would not open or start, or that ended sooner, is a failure. Failures in a row
//    wait longer before the next try (none after the first end of a stream that had started,
//    kFirstDelayNs after the first that never started, doubling, up to kMaxDelayNs; never given up,
//    for a stream that comes back later is worth a try every few seconds).
//  * The low-latency mode is tried twice, then the ordinary one twice, and so on round, for a
//    phone on which the one fails and the other does not, or the other way. The mode that last
//    played stably is the one the count of failures starts from, so a phone that needs the
//    ordinary mode does not go through the low-latency failures again at every route change.
//  * A stream that was started and has not asked for sound once in kNeverAskedNs is not playing
//    (a system that starts a stream, reports nothing and plays nothing): the sink ends it itself,
//    and it is a failure like any that ended soon (NeverAsked).
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace audio_recovery
{
    constexpr int64_t kMs = 1'000'000;
    constexpr int64_t kStableNs = 10'000 * kMs;
    constexpr int64_t kFirstDelayNs = 250 * kMs;
    constexpr int64_t kMaxDelayNs = 5'000 * kMs;
    constexpr int64_t kNeverAskedNs = 3'000 * kMs;

    enum class Mode { LowLatency, Ordinary };

    inline const char* Name(Mode mode) { return mode == Mode::LowLatency ? "low-latency" : "ordinary"; }

    // A stream that was started `sinceNs` ago, with the app in front all that time, and whose callback has been called `calls`
    // times: whether it has never asked for sound and is not going to.
    inline bool NeverAsked(int64_t sinceNs, uint64_t calls) { return calls == 0 && sinceNs >= kNeverAskedNs; }

    class Policy
    {
    public:
        // The app wants sound from `now` on: a first stream is due at once.
        void Reset(int64_t now)
        {
            failures_ = 0;
            preferred_ = Mode::LowLatency;
            running_ = false;
            retryAt_ = now;
        }

        // A stream opened and started, in `mode`.
        void Started(int64_t now, Mode mode)
        {
            running_ = true;
            startedAt_ = now;
            mode_ = mode;
        }

        // The stream that was running is gone: disconnected, or ended by whatever reported it.
        void Ended(int64_t now)
        {
            if (!running_) return;
            running_ = false;
            if (now - startedAt_ >= kStableNs)
            {
                failures_ = 0;
                preferred_ = mode_;
                retryAt_ = now;
                return;
            }
            failures_++;
            retryAt_ = now + Delay(failures_, true);
        }

        // A stream that was tried would not open, or would not start.
        void Failed(int64_t now)
        {
            running_ = false;
            failures_++;
            retryAt_ = now + Delay(failures_, false);
        }

        bool Running() const { return running_; }
        bool Due(int64_t now) const { return !running_ && now >= retryAt_; }
        int64_t RetryAt() const { return retryAt_; }
        uint32_t Failures() const { return failures_; }

        // The mode of the next try: two of the one the count started from, two of the other, and so on.
        Mode NextMode() const
        {
            const bool other = (failures_ / 2) % 2 == 1;
            return other ? (preferred_ == Mode::LowLatency ? Mode::Ordinary : Mode::LowLatency) : preferred_;
        }

        // How long the failure number `failures` (1 for the first) waits before the next try.
        static int64_t Delay(uint32_t failures, bool streamHadStarted)
        {
            if (failures <= 1) return streamHadStarted ? 0 : kFirstDelayNs;
            const uint32_t doublings = std::min(failures - 2, 8u);
            return std::min(kFirstDelayNs << doublings, kMaxDelayNs);
        }

    private:
        uint32_t failures_ = 0;
        Mode preferred_ = Mode::LowLatency;
        Mode mode_ = Mode::LowLatency;
        bool running_ = false;
        int64_t startedAt_ = 0;
        int64_t retryAt_ = 0;
    };

    // MW2_AUDIO_FAULT, for a debug build: what the sink is made to meet so that the rule above can be
    // watched at work on a phone that has no such fault (the audio server is not to be made to fail).
    //   fail:<n>      the first n tries, in either mode, fail as a start that was refused
    //   lowfail:<n>   the first n tries in the low-latency mode fail
    //   drop:<ms>     every stream in the low-latency mode is reported disconnected that long after it started
    //   silent:<n>    the first n streams that start are made to look as if the system never asks them for sound
    //   slow:<ms>     every try takes that long before the system is asked, as one does on a phone whose audio server struggles
    // Items are separated by commas: "lowfail:2,drop:2200". What it does not know is left out.
    class FaultPlan
    {
    public:
        static FaultPlan Parse(const char* text)
        {
            FaultPlan plan;
            if (!text) return plan;
            while (*text)
            {
                while (*text == ',' || *text == ' ') text++;
                const char* end = std::strchr(text, ',');
                const size_t length = end ? size_t(end - text) : std::strlen(text);
                plan.Item(text, length);
                text += length;
            }
            return plan;
        }

        bool Any() const { return fail_ || lowFail_ || dropAfterNs_ || silent_ || slowNs_; }

        // A try is made in `mode`: whether it is to fail.
        bool FailThisTry(Mode mode)
        {
            tries_++;
            if (mode == Mode::LowLatency) lowTries_++;
            return tries_ <= fail_ || (mode == Mode::LowLatency && lowTries_ <= lowFail_);
        }

        // A stream in `mode` has played for `aliveNs`: whether it is to be reported disconnected now.
        bool DropNow(Mode mode, int64_t aliveNs) const
        {
            return dropAfterNs_ > 0 && mode == Mode::LowLatency && aliveNs >= dropAfterNs_;
        }

        // A stream has started: whether it is to be made silent, its callback not counted (it plays silence and looks as if
        // the system never asked it for sound).
        bool SilentThisStream()
        {
            streams_++;
            return streams_ <= silent_;
        }

        uint32_t fail() const { return fail_; }
        uint32_t lowFail() const { return lowFail_; }
        int64_t dropAfterNs() const { return dropAfterNs_; }
        uint32_t silent() const { return silent_; }
        int64_t slowNs() const { return slowNs_; }

    private:
        void Item(const char* text, size_t length)
        {
            auto number = [&](const char* name) -> long long
            {
                const size_t n = std::strlen(name);
                if (length <= n + 1 || std::strncmp(text, name, n) != 0 || text[n] != ':') return -1;
                char digits[24];
                const size_t count = std::min(length - n - 1, sizeof digits - 1);
                std::memcpy(digits, text + n + 1, count);
                digits[count] = 0;
                char* tail = nullptr;
                const long long value = std::strtoll(digits, &tail, 10);
                return (tail == digits || *tail || value < 0) ? -1 : value;
            };
            if (const long long n = number("fail"); n >= 0) fail_ = uint32_t(std::min<long long>(n, 1000));
            else if (const long long n2 = number("lowfail"); n2 >= 0) lowFail_ = uint32_t(std::min<long long>(n2, 1000));
            else if (const long long ms = number("drop"); ms > 0) dropAfterNs_ = std::min<long long>(ms, 600'000) * kMs;
            else if (const long long n3 = number("silent"); n3 >= 0) silent_ = uint32_t(std::min<long long>(n3, 1000));
            else if (const long long slowMs = number("slow"); slowMs > 0) slowNs_ = std::min<long long>(slowMs, 5000) * kMs;
        }

        uint32_t fail_ = 0, lowFail_ = 0, silent_ = 0;
        int64_t dropAfterNs_ = 0, slowNs_ = 0;
        uint32_t tries_ = 0, lowTries_ = 0, streams_ = 0;
    };
}
