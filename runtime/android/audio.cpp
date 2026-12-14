// The audio sink, where the desktop build has SDL: an AAudio stream in
// callback mode.
//
// The mixer in apu/audio.cpp runs the title's 5.333 ms cadence and hands over
// 256 samples of six channels at 48 kHz. That producer and AAudio's callback
// are two threads that must never block each other, so between them sits a
// single-producer single-consumer ring of whole mixer frames: the mixer writes
// one and moves on, the callback takes what it needs and outputs silence if
// there is nothing (an underrun is a click; a lock is a dropout).
//
// The device gets stereo: no phone has six speakers, and AAudio would resample
// and downmix in its own mixer thread anyway. The downmix is the usual ITU
// one, with the centre and surrounds at -3 dB.
#ifdef MW2_ANDROID

#include "android.h"
#include "../audio_cushion.h"
#include "../audio_recovery.h"
#include "../crash.h"
#include "../diagnostics.h"
#include "../exit_guard.h"
#include "../log.h"
#include "../platform.h"

#include <aaudio/AAudio.h>
#include <dlfcn.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <mutex>
#include <thread>
#include <vector>

namespace
{
    constexpr uint32_t kGuestRate = 48000;
    constexpr uint32_t kGuestChannels = 6;
    constexpr uint32_t kFrameSamples = 256;            // per channel, one mixer frame
    constexpr uint32_t kRingFrames = 48;               // 256 ms at most
    constexpr uint32_t kOutChannels = 2;

    // The ring holds stereo samples already downmixed, so the callback does
    // nothing but copy (and resample, if the device insisted on another rate).
    struct Ring
    {
        std::vector<float> samples;                    // kRingFrames * kFrameSamples * 2
        std::atomic<uint32_t> write{ 0 };              // in samples-per-channel
        std::atomic<uint32_t> read{ 0 };
        uint32_t capacity = 0;                         // samples per channel

        void Reset(uint32_t frames)
        {
            capacity = frames * kFrameSamples;
            samples.assign(size_t(capacity) * kOutChannels, 0.0f);
            write.store(0, std::memory_order_relaxed);
            read.store(0, std::memory_order_relaxed);
        }

        uint32_t Held() const
        {
            const uint32_t w = write.load(std::memory_order_acquire);
            const uint32_t r = read.load(std::memory_order_acquire);
            return w - r;                              // unsigned wrap is the difference
        }

        uint32_t Free() const { return capacity - std::min(Held(), capacity); }

        void Push(const float* stereo, uint32_t count)
        {
            if (!capacity) return;
            const uint32_t w = write.load(std::memory_order_relaxed);
            for (uint32_t i = 0; i < count; i++)
            {
                const uint32_t at = ((w + i) % capacity) * kOutChannels;
                samples[at] = stereo[i * 2];
                samples[at + 1] = stereo[i * 2 + 1];
            }
            write.store(w + count, std::memory_order_release);
        }

        // Takes up to `count`, returns how many it had.
        uint32_t Pop(float* out, uint32_t count)
        {
            if (!capacity) return 0;
            const uint32_t held = std::min(Held(), capacity);
            const uint32_t take = std::min(held, count);
            const uint32_t r = read.load(std::memory_order_relaxed);
            for (uint32_t i = 0; i < take; i++)
            {
                const uint32_t at = ((r + i) % capacity) * kOutChannels;
                out[i * 2] = samples[at];
                out[i * 2 + 1] = samples[at + 1];
            }
            read.store(r + take, std::memory_order_release);
            return take;
        }
    };

    std::mutex g_streamLock;          // opening and closing only
    // Written under the lock; read without it only by OnError, which must
    // not take it (closing a stream waits for its callbacks to return).
    std::atomic<AAudioStream*> g_stream{ nullptr };
    Ring g_ring;
    std::atomic<bool> g_open{ false };
    std::atomic<bool> g_muted{ false };
    // The app is not in front: the stream is paused (SetPaused), and one
    // opened meanwhile is paused as it starts.
    std::atomic<bool> g_paused{ false };
    // What the ring held when the stream was paused is from before the
    // player left the game: the first callback after it starts again drops it.
    std::atomic<bool> g_dropHeld{ false };
    std::atomic<bool> g_needRestart{ false };
    // The sink should have a stream: Open() was called and Close() was not. What keeps a stream the app closed
    // closed, and what the retries below are for. Written under g_streamLock.
    bool g_wanted = false;
    // When the next try at a stream is due (MonotonicNs), 0 for none: the mixer's thread reads it to see whether
    // to start a recovery; the rule itself (audio_recovery.h) is kept under g_streamLock.
    std::atomic<int64_t> g_retryAt{ 0 };
    std::atomic<bool> g_recovering{ false };           // a recovery thread is running
    audio_recovery::Policy g_recovery;
    audio_recovery::FaultPlan g_faults;                // MW2_AUDIO_FAULT, a debug build's
    // The stream open now: its mode and when it started (MonotonicNs), for the faults that drop it.
    std::atomic<int> g_streamMode{ int(audio_recovery::Mode::LowLatency) };
    std::atomic<int64_t> g_streamStartedAt{ 0 };
    std::atomic<bool> g_faultDropped{ false };
    // Whether the stream open now has ever been asked for sound: the calls its callback has had, and when it was started with the
    // app in front (0 for a stream opened while the app is away: SetPaused starts the count when it comes back), which
    // audio_recovery::NeverAsked reads in Write. MW2_AUDIO_FAULT's silent makes a stream play silence and not count.
    std::atomic<uint64_t> g_dataCalls{ 0 };
    std::atomic<int64_t> g_watchSince{ 0 };
    std::atomic<bool> g_streamSilent{ false };
    // Whether the stream open now has been paused (SetPaused, or opened while the app is away). With g_streamLock held.
    bool g_streamPaused = false;
    std::atomic<uint64_t> g_underruns{ 0 };
    uint32_t g_deviceRate = kGuestRate;
    // What the sink holds when the mixer is on time: what the device takes
    // at once and a frame more.
    std::atomic<uint32_t> g_deviceFrames{ 2 };

    // How late the mixer has been finishing its frames, and whether the
    // device has played silence, set how much the sink holds beyond what the
    // device takes at once (audio_cushion.h has the reasons). The mixer's
    // thread keeps the count; the sink's other threads read the result.
    audio_cushion::Cushion g_cushion;                  // the mixer's thread
    uint32_t g_cushionHeard = 0;                       // what silences had added when last said
    std::atomic<bool> g_cushionReset{ false };         // the stream started again
    std::atomic<uint32_t> g_lateFrames{ 0 };

    // Where the resampler is between two ring samples, when the device does
    // not run at 48 kHz. Touched only by the callback.
    double g_resamplePosition = 0.0;
    float g_lastSample[kOutChannels] = { 0, 0 };

    aaudio_data_callback_result_t OnData(AAudioStream*, void* /*user*/, void* audioData,
                                         int32_t numFrames)
    {
        auto* out = static_cast<float*>(audioData);
        const uint32_t wanted = uint32_t(std::max(numFrames, 0));
        if (!wanted) return AAUDIO_CALLBACK_RESULT_CONTINUE;

        // MW2_AUDIO_FAULT's silent: a stream the system seems never to ask for sound. It plays silence and is not counted.
        if (g_streamSilent.load(std::memory_order_relaxed))
        {
            std::memset(out, 0, size_t(wanted) * kOutChannels * sizeof(float));
            return AAUDIO_CALLBACK_RESULT_CONTINUE;
        }
        g_dataCalls.fetch_add(1, std::memory_order_relaxed);

        float discard[64 * kOutChannels];
        if (g_dropHeld.exchange(false, std::memory_order_acq_rel))
            while (g_ring.Pop(discard, 64) != 0) {}

        if (g_muted.load(std::memory_order_relaxed))
        {
            std::memset(out, 0, size_t(wanted) * kOutChannels * sizeof(float));
            // The ring is still drained, so unpausing does not play a stale
            // second of audio from before the player left the game.
            uint32_t remaining = wanted;
            while (remaining > 0)
            {
                const uint32_t chunk = std::min(remaining, 64u);
                if (g_ring.Pop(discard, chunk) == 0) break;
                remaining -= chunk;
            }
            return AAUDIO_CALLBACK_RESULT_CONTINUE;
        }

        if (g_deviceRate == kGuestRate)
        {
            const uint32_t got = g_ring.Pop(out, wanted);
            if (got < wanted)
            {
                std::memset(out + size_t(got) * kOutChannels, 0,
                            size_t(wanted - got) * kOutChannels * sizeof(float));
                g_underruns.fetch_add(1, std::memory_order_relaxed);
            }
            return AAUDIO_CALLBACK_RESULT_CONTINUE;
        }

        // True linear interpolation resampling, for a device AAudio opened at another rate.
        const double step = double(kGuestRate) / double(g_deviceRate);
        static float nextSample[2] = { 0.0f, 0.0f };
        for (uint32_t i = 0; i < wanted; i++)
        {
            while (g_resamplePosition >= 1.0)
            {
                g_lastSample[0] = nextSample[0];
                g_lastSample[1] = nextSample[1];
                float pair[2];
                if (g_ring.Pop(pair, 1) == 1)
                {
                    nextSample[0] = pair[0];
                    nextSample[1] = pair[1];
                }
                else
                {
                    g_underruns.fetch_add(1, std::memory_order_relaxed);
                    nextSample[0] = nextSample[1] = 0.0f;
                }
                g_resamplePosition -= 1.0;
            }
            const float frac = float(g_resamplePosition);
            out[i * 2]     = g_lastSample[0] + frac * (nextSample[0] - g_lastSample[0]);
            out[i * 2 + 1] = g_lastSample[1] + frac * (nextSample[1] - g_lastSample[1]);
            g_resamplePosition += step;
        }
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }

    void OnError(AAudioStream* stream, void* /*user*/, aaudio_result_t error)
    {
        // A stream already closed, or being closed, reports nothing that
        // needs doing: reopening for it would replace the stream that works
        // (a reopen whose old stream's error came late), or bring back one
        // the app closed on purpose.
        if (stream != g_stream.load(std::memory_order_acquire)) return;
        // Headphones unplugged, or the device went away. Closing a stream from
        // its own error callback is not allowed: the mixer thread does it when
        // it next writes.
        LOGW("audio: the stream was disconnected (%s)", AAudio_convertResultToText(error));
        g_needRestart.store(true, std::memory_order_release);
    }

    // What the stream is for. The system routes and ducks by it: a game keeps
    // playing under a notification where music would be quietened.
    //
    // Both calls arrived in Android 9 and the NDK's headers say so, which on
    // a build whose minimum is Android 8 makes the declaration *unavailable*
    // rather than merely new -- and an unavailable declaration cannot be
    // reached at all, not even inside __builtin_available, because the error
    // is about naming it. So they are not named: the symbols are looked up
    // by name in what is already loaded, and skipped on the phones that do
    // not have them. There the stream is treated as media, which changes how
    // the system ducks it and nothing a player would notice.
    void DescribeStream(AAudioStreamBuilder* builder)
    {
        using SetUsage = void (*)(AAudioStreamBuilder*, aaudio_usage_t);
        using SetContentType = void (*)(AAudioStreamBuilder*, aaudio_content_type_t);

        // libaaudio is a dependency of this library, so it is in the global
        // namespace already; this is a lookup, not a load.
        static SetUsage setUsage =
            reinterpret_cast<SetUsage>(dlsym(RTLD_DEFAULT, "AAudioStreamBuilder_setUsage"));
        static SetContentType setContentType =
            reinterpret_cast<SetContentType>(dlsym(RTLD_DEFAULT, "AAudioStreamBuilder_setContentType"));

        if (setUsage) setUsage(builder, AAUDIO_USAGE_GAME);
        if (setContentType) setContentType(builder, AAUDIO_CONTENT_TYPE_MUSIC);
    }

    // exit() from anywhere in the process (exit_guard.h). The audio client's
    // conversion tables are statics made the first time it reads what the
    // audio server tells it about its outputs, which it is told on a binder
    // thread when a stream first opens; exit() destroys them and that thread
    // goes on reading them at the next change of an output (C0057: SIGSEGV in
    // libaudioclient_aidl_conversion.so, on a Retroid Pocket 4 Pro with its
    // Mali driver's compiler giving up). So the guard is registered after
    // every stream that opens, and again a second later, by when the
    // server's notices about the outputs have long arrived.
    constexpr int kExitStatus = 6;
    constexpr int64_t kRearmAfterNs = 1'000'000'000;
    std::atomic<int64_t> g_rearmAt{ 0 };               // 0: nothing to do

    int64_t MonotonicNs()
    {
        timespec time{};
        clock_gettime(CLOCK_MONOTONIC, &time);
        return int64_t(time.tv_sec) * 1'000'000'000 + time.tv_nsec;
    }

    void ReportExit()
    {
        LOGE("exit() was called: the process ends here (exit code %d), without the destructors the "
             "audio client's thread would go on using; the backtrace below names the caller", kExitStatus);
        platform::PrintBacktrace("exit() was called from here");
        crash::OnFault();
        android::SettleStandardStreams();
    }

    void ArmExitGuard()
    {
        exit_guard::Arm(ReportExit, kExitStatus);
    }

    // Whether the try now made is said in the log when it fails: the first eight and then every tenth, as the
    // count after it is (TryOpenLocked). A phone with no sound output at all is tried every five seconds for as
    // long as the game runs, and the log is not to be filled with it. With g_streamLock held.
    bool SayThisTry()
    {
        const uint32_t n = g_recovery.Failures() + 1;
        return n <= 8 || n % 10 == 0;
    }

    bool OpenLocked(audio_recovery::Mode mode)
    {
        using audio_recovery::Mode;
        // A try made slow on purpose (slow:<ms>), as one is on a phone whose audio server struggles: the lock is held all the while.
        if (g_faults.slowNs() > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(g_faults.slowNs()));
        // A fault made on purpose (MW2_AUDIO_FAULT, a debug build's), before anything is asked of the system.
        if (g_faults.FailThisTry(mode))
        {
            if (SayThisTry())
                LOGW("audio: AAudio would not start (AAUDIO_ERROR_DISCONNECTED, made by MW2_AUDIO_FAULT in the %s mode)",
                     audio_recovery::Name(mode));
            return false;
        }
        AAudioStreamBuilder* builder = nullptr;
        aaudio_result_t result = AAudio_createStreamBuilder(&builder);
        if (result != AAUDIO_OK || !builder)
        {
            if (SayThisTry()) LOGW("audio: no AAudio stream builder (%s)", AAudio_convertResultToText(result));
            return false;
        }

        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setChannelCount(builder, int32_t(kOutChannels));
        AAudioStreamBuilder_setSampleRate(builder, int32_t(kGuestRate));
        // The ordinary mode is the plainest stream the system offers: not the low-latency path (the one that is
        // disconnected or times out on the phones that need this mode) and no usage or content type either.
        AAudioStreamBuilder_setPerformanceMode(builder, mode == Mode::LowLatency ? AAUDIO_PERFORMANCE_MODE_LOW_LATENCY
                                                                                : AAUDIO_PERFORMANCE_MODE_NONE);
        if (mode == Mode::LowLatency) DescribeStream(builder);
        AAudioStreamBuilder_setDataCallback(builder, OnData, nullptr);
        AAudioStreamBuilder_setErrorCallback(builder, OnError, nullptr);

        AAudioStream* stream = nullptr;
        result = AAudioStreamBuilder_openStream(builder, &stream);
        AAudioStreamBuilder_delete(builder);
        if (result != AAUDIO_OK || !stream)
        {
            if (SayThisTry())
                LOGW("audio: AAudio would not open in the %s mode (%s)", audio_recovery::Name(mode),
                     AAudio_convertResultToText(result));
            return false;
        }

        g_deviceRate = uint32_t(std::max(AAudioStream_getSampleRate(stream), 8000));
        const int32_t burst = std::max(AAudioStream_getFramesPerBurst(stream), 32);
        // Three bursts of slack: enough that a late mixer frame is not a click,
        // short enough that a gunshot is not behind its muzzle flash.
        AAudioStream_setBufferSizeInFrames(stream, burst * 3);
        // What the device takes at a time, in the mixer's frames and rounded
        // up, and one more for the mixer's own lateness.
        const uint32_t taken = uint32_t(uint64_t(burst) * kGuestRate / g_deviceRate);
        g_deviceFrames.store((taken + kFrameSamples - 1) / kFrameSamples + 1, std::memory_order_relaxed);
        g_resamplePosition = 1.0;
        g_lastSample[0] = g_lastSample[1] = 0;

        // The stream is the sink's from here, before it starts: an error it reports in its first moment is one to
        // recover from (OnError ignores a stream that is not g_stream), where one stored after the start would be a
        // dead stream kept as if it played.
        g_streamMode.store(int(mode), std::memory_order_relaxed);
        g_streamStartedAt.store(MonotonicNs(), std::memory_order_relaxed);
        g_faultDropped.store(false, std::memory_order_relaxed);
        g_dataCalls.store(0, std::memory_order_relaxed);
        g_watchSince.store(0, std::memory_order_relaxed);
        g_streamSilent.store(g_faults.SilentThisStream(), std::memory_order_relaxed);
        g_streamPaused = false;
        g_stream.store(stream, std::memory_order_release);
        result = AAudioStream_requestStart(stream);
        if (result != AAUDIO_OK)
        {
            g_stream.store(nullptr, std::memory_order_release);
            if (SayThisTry())
                LOGW("audio: AAudio would not start in the %s mode (%s)", audio_recovery::Name(mode),
                     AAudio_convertResultToText(result));
            AAudioStream_close(stream);
            return false;
        }

        g_cushionReset.store(true, std::memory_order_release);
        if (g_paused.load(std::memory_order_relaxed))
        {
            AAudioStream_requestPause(stream);
            g_streamPaused = true;
        }
        else
        {
            g_watchSince.store(MonotonicNs(), std::memory_order_relaxed);
        }
        ArmExitGuard();
        g_rearmAt.store(MonotonicNs() + kRearmAfterNs, std::memory_order_relaxed);
        const bool low = AAudioStream_getPerformanceMode(stream) == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY;
        LOGI("audio: AAudio %d Hz, %d channels, burst %d, a buffer of %d of %d, %s latency, asked for in the %s mode; "
             "5.1 is downmixed to stereo",
             int(g_deviceRate), int(AAudioStream_getChannelCount(stream)), int(burst),
             int(AAudioStream_getBufferSizeInFrames(stream)),
             int(AAudioStream_getBufferCapacityInFrames(stream)), low ? "low" : "normal", audio_recovery::Name(mode));
        // The system keeps a stream off its fast output when an effect that
        // works on everything played is on (an equaliser application), and
        // nothing asked for here changes that; an output with no fast path
        // (Bluetooth) does the same. The sound is then a tenth of a second
        // and more behind the picture, which a cutscene's speech shows: a
        // movie's sound came 124 ms after its picture on the AYN Thor with
        // JamesDSP on, and 36 ms after with it off.
        if (!low && mode == Mode::LowLatency)
            LOGW("audio: the device gave its ordinary output, not its low-latency one: the sound will be "
                 "behind the picture. A system-wide equaliser or sound effect does this, and so do "
                 "Bluetooth headphones");
        if (mode == Mode::Ordinary)
            LOGW("audio: this stream is the ordinary one, tried after the low-latency one failed: the sound will be "
                 "behind the picture by what the system buffers");
        return true;
    }

    void CloseLocked()
    {
        // Out of g_stream first, so an error the closing reports is ignored.
        AAudioStream* stream = g_stream.exchange(nullptr, std::memory_order_acq_rel);
        if (!stream) return;
        AAudioStream_requestStop(stream);
        AAudioStream_close(stream);
    }

    // The stream there is is paused or running as g_paused says, as a pause or a return asked for. With g_streamLock held.
    void ApplyPausedLocked()
    {
        AAudioStream* stream = g_stream.load(std::memory_order_relaxed);
        const bool paused = g_paused.load(std::memory_order_relaxed);
        if (!stream || g_streamPaused == paused) return;
        g_streamPaused = paused;
        if (!paused)
        {
            g_dropHeld.store(true, std::memory_order_release);
            g_cushionReset.store(true, std::memory_order_release);
            // A stream that has never been asked for sound is watched from the return, not from its start.
            g_watchSince.store(MonotonicNs(), std::memory_order_relaxed);
        }
        // A stream left running in the background keeps its callback and the
        // device's output awake for silence. One that will not pause or start
        // is said and left: a disconnected one is reopened by the mixer anyway.
        const aaudio_result_t result = paused ? AAudioStream_requestPause(stream) : AAudioStream_requestStart(stream);
        if (result != AAUDIO_OK)
            LOGW("audio: the stream would not %s (%s)", paused ? "pause" : "start again",
                 AAudio_convertResultToText(result));
    }

    // One try at a stream, in the mode the rule says; the rule is told how it went. With g_streamLock held.
    // A stream opened again needs no new ring: the first callback drops what the ring held (g_dropHeld), and the
    // mixer's thread, which writes to the ring, never waits for this one.
    bool TryOpenLocked()
    {
        const audio_recovery::Mode mode = g_recovery.NextMode();
        g_dropHeld.store(true, std::memory_order_release);
        const bool ok = OpenLocked(mode);
        const int64_t now = MonotonicNs();
        if (ok)
        {
            g_recovery.Started(now, mode);
            g_retryAt.store(0, std::memory_order_relaxed);
            if (g_recovery.Failures() > 0)
                LOGI("audio: a stream plays again in the %s mode after %u failures", audio_recovery::Name(mode),
                     g_recovery.Failures());
        }
        else
        {
            g_recovery.Failed(now);
            g_retryAt.store(g_recovery.RetryAt(), std::memory_order_relaxed);
            const uint32_t failures = g_recovery.Failures();
            // Said at first and then now and again: a phone with no sound output at all would otherwise fill its log.
            if (failures <= 8 || failures % 10 == 0)
                LOGW("audio: no stream (%u failures in a row); the next try is in %lld ms, in the %s mode", failures,
                     (long long)((g_recovery.RetryAt() - now) / 1'000'000), audio_recovery::Name(g_recovery.NextMode()));
        }
        g_open.store(ok, std::memory_order_release);
        return ok;
    }

    // The mixer's thread starts this when a stream is gone or a try is due, and goes on: closing and opening a
    // stream can take a long time on a phone whose audio server is struggling, and that thread is the title's sound.
    void Recover()
    {
        std::lock_guard lock(g_streamLock);
        if (!g_wanted)
        {
            g_needRestart.store(false, std::memory_order_relaxed);
            g_retryAt.store(0, std::memory_order_relaxed);
            return;
        }
        // The stream that was running is gone. One the app closed in the meantime stays closed (g_wanted).
        if (g_needRestart.exchange(false, std::memory_order_acq_rel) && g_stream.load(std::memory_order_relaxed))
        {
            CloseLocked();
            g_open.store(false, std::memory_order_release);
            g_recovery.Ended(MonotonicNs());
            g_retryAt.store(g_recovery.RetryAt(), std::memory_order_relaxed);
        }
        if (!g_stream.load(std::memory_order_relaxed) && g_recovery.Due(MonotonicNs())) TryOpenLocked();
    }

    void StartRecovery()
    {
        if (g_recovering.exchange(true, std::memory_order_acq_rel)) return;
        std::thread([]
        {
            Recover();
            g_recovering.store(false, std::memory_order_release);
        }).detach();
    }
}

bool android::audio::Open()
{
    std::lock_guard lock(g_streamLock);
    if (g_stream) return true;
    g_ring.Reset(kRingFrames);
    g_faults = audio_recovery::FaultPlan::Parse(diag::Text("MW2_AUDIO_FAULT"));
    if (g_faults.Any())
        LOGW("audio: MW2_AUDIO_FAULT: the first %u tries fail, the first %u in the low-latency mode, its streams are dropped "
             "after %lld ms, the first %u streams play silence, and every try takes %lld ms more", g_faults.fail(),
             g_faults.lowFail(), (long long)(g_faults.dropAfterNs() / 1'000'000), g_faults.silent(),
             (long long)(g_faults.slowNs() / 1'000'000));
    g_wanted = true;
    g_recovery.Reset(MonotonicNs());
    // A first try that fails is tried again from the mixer's thread (Write), so the sound comes when the system lets
    // it; the caller is told only whether there is a stream now.
    return TryOpenLocked();
}

void android::audio::Close()
{
    std::lock_guard lock(g_streamLock);
    g_wanted = false;
    g_retryAt.store(0, std::memory_order_relaxed);
    g_open.store(false, std::memory_order_release);
    CloseLocked();
    LOGI("audio: stopped after %llu underruns", (unsigned long long)g_underruns.load());
}

bool android::audio::IsOpen() { return g_open.load(std::memory_order_acquire); }

void android::audio::SetMuted(bool muted) { g_muted.store(muted, std::memory_order_relaxed); }

void android::audio::SetPaused(bool paused)
{
    if (g_paused.exchange(paused, std::memory_order_acq_rel) == paused) return;
    // The caller is the app's thread, which goes on with what it is doing when this returns. A stream being opened or
    // closed holds the lock for as long as the system takes (0.3 s and more has been seen on a retry), so then the
    // stream is told behind that, off this thread, to what g_paused is by then: a pause and a return that come
    // close together are one call each, and the last word is the one that counts.
    if (std::unique_lock lock(g_streamLock, std::try_to_lock); lock.owns_lock())
    {
        ApplyPausedLocked();
        return;
    }
    const int64_t asked = MonotonicNs();
    LOGI("audio: a stream is being opened or closed: the sink is told to %s behind that", paused ? "pause" : "play again");
    std::thread([asked]
    {
        std::lock_guard lock(g_streamLock);
        const bool had = g_stream.load(std::memory_order_relaxed) != nullptr;
        ApplyPausedLocked();
        LOGI("audio: the sink is %s now, %lld ms after it was asked (%s)", g_paused.load(std::memory_order_relaxed) ? "paused" : "playing",
             (long long)((MonotonicNs() - asked) / 1'000'000), had ? "the stream was told" : "there was no stream to tell: the next one starts so");
    }).detach();
}

uint32_t android::audio::QueuedFrames()
{
    if (!IsOpen()) return 0;
    return g_ring.Held() / kFrameSamples;
}

uint32_t android::audio::DeviceFrames() { return g_deviceFrames.load(std::memory_order_relaxed); }

uint32_t android::audio::CushionFrames()
{
    return g_deviceFrames.load(std::memory_order_relaxed) + g_lateFrames.load(std::memory_order_relaxed);
}

void android::audio::MixedLate(int64_t nanoseconds)
{
    timespec time{};
    clock_gettime(CLOCK_MONOTONIC, &time);
    const int64_t now = int64_t(time.tv_sec) * 1'000'000'000 + time.tv_nsec;
    const uint64_t silences = g_underruns.load(std::memory_order_relaxed);
    if (g_cushionReset.exchange(false, std::memory_order_acq_rel)) g_cushion.Reset(now, silences);
    g_cushion.Late(nanoseconds, now);
    g_cushion.Underruns(silences, now);
    const uint32_t wanted = g_cushion.Frames();
    const uint32_t had = g_lateFrames.exchange(wanted, std::memory_order_relaxed);
    const uint32_t device = g_deviceFrames.load(std::memory_order_relaxed);
    if (wanted != had && (wanted == 0 || had == 0))
        LOGI("audio: the mixer %s; the sink holds %u ms when it is on time", wanted
             ? "is finishing its frames late (the processor is busy)" : "is on time again",
             unsigned((device + wanted) * audio_cushion::kFrameNs / 1'000'000));
    // What the device's silences have added: said each time, which is at most
    // every 150 ms and ten times over the 160 ms there is to add.
    const uint32_t heard = g_cushion.Heard();
    if (heard != g_cushionHeard)
    {
        LOGI("audio: the device played silence (%llu so far); the sink holds %u ms when the mixer is on time"
             " (%u ms was added by silences %s)",
             (unsigned long long)silences, unsigned((device + wanted) * audio_cushion::kFrameNs / 1'000'000),
             unsigned(heard * audio_cushion::kFrameNs / 1'000'000), heard > g_cushionHeard ? "heard" : "given back");
        g_cushionHeard = heard;
    }
}

bool android::audio::Latency(double& ringMs, double& deviceMs)
{
    // Asked on the mixer's thread, which must not wait for an opening or a
    // closing stream.
    std::unique_lock lock(g_streamLock, std::try_to_lock);
    if (!lock.owns_lock() || !g_stream) return false;
    int64_t position = 0, shownAt = 0;
    if (AAudioStream_getTimestamp(g_stream, CLOCK_MONOTONIC, &position, &shownAt) != AAUDIO_OK) return false;
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    const int64_t nowNs = int64_t(now.tv_sec) * 1000000000 + now.tv_nsec;
    // The frame at `position` reached the speaker at `shownAt`; the one the
    // callback writes next follows it by what lies between them.
    const int64_t ahead = AAudioStream_getFramesWritten(g_stream) - position;
    deviceMs = double(ahead) * 1000.0 / double(g_deviceRate) - double(nowNs - shownAt) / 1e6;
    ringMs = double(g_ring.Held()) * 1000.0 / double(kGuestRate);
    return true;
}

uint64_t android::audio::Underruns() { return g_underruns.load(std::memory_order_relaxed); }

void android::audio::Write(const float* samples, uint32_t frames)
{
    if (!samples || !frames) return;

    // A stream that was disconnected, or one that never came or came and went again at once, is made again off
    // this thread (Recover), in the mode the rule in audio_recovery.h says and when it says; one the app closed
    // in the meantime stays closed. Until then the frames below are dropped, as they are while a stream opens.
    if (g_needRestart.load(std::memory_order_relaxed)) StartRecovery();
    else if (const int64_t at = g_retryAt.load(std::memory_order_relaxed); at && MonotonicNs() >= at) StartRecovery();
    // MW2_AUDIO_FAULT's drop: the stream is reported disconnected once, that long after it started.
    if (g_faults.dropAfterNs() > 0 && IsOpen() && !g_faultDropped.load(std::memory_order_relaxed))
    {
        const auto mode = audio_recovery::Mode(g_streamMode.load(std::memory_order_relaxed));
        const int64_t alive = MonotonicNs() - g_streamStartedAt.load(std::memory_order_relaxed);
        if (g_faults.DropNow(mode, alive) && !g_faultDropped.exchange(true, std::memory_order_relaxed))
        {
            LOGW("audio: the stream was disconnected (AAUDIO_ERROR_TIMEOUT, made by MW2_AUDIO_FAULT after %lld ms)",
                 (long long)(alive / 1'000'000));
            g_needRestart.store(true, std::memory_order_release);
        }
    }
    // A stream that was started and has not asked for sound once, with the app in front, is not playing (a system that
    // starts a stream and plays nothing): it is ended here, as one reported disconnected is, and the rule counts it as a
    // failure that ended soon (audio_recovery::NeverAsked).
    if (IsOpen() && !g_paused.load(std::memory_order_relaxed) && !g_needRestart.load(std::memory_order_relaxed))
    {
        const int64_t since = g_watchSince.load(std::memory_order_relaxed);
        const int64_t waited = MonotonicNs() - since;
        if (since && audio_recovery::NeverAsked(waited, g_dataCalls.load(std::memory_order_relaxed)) &&
            !g_needRestart.exchange(true, std::memory_order_acq_rel))
        {
            LOGW("audio: the stream was started %lld ms ago and has not asked for sound once; it is closed and tried again",
                 (long long)(waited / 1'000'000));
        }
    }
    if (int64_t at = g_rearmAt.load(std::memory_order_relaxed);
        at && MonotonicNs() >= at && g_rearmAt.compare_exchange_strong(at, 0, std::memory_order_relaxed))
    {
        ArmExitGuard();
    }
    if (!IsOpen()) return;

    // Anything the ring cannot take is dropped rather than waited for: the
    // mixer must keep the title's cadence, and the sink being full means the
    // device has stalled.
    const uint32_t room = g_ring.Free();
    if (room < frames) return;

    // 5.1 in the console's order (L, R, C, LFE, Ls, Rs) down to stereo.
    constexpr float kCentre = 0.7071f, kSurround = 0.7071f, kLfe = 0.5f;
    static thread_local std::vector<float> stereo;
    stereo.resize(size_t(frames) * kOutChannels);
    for (uint32_t i = 0; i < frames; i++)
    {
        const float* in = samples + size_t(i) * kGuestChannels;
        float left  = in[0] + kCentre * in[2] + kLfe * in[3] + kSurround * in[4];
        float right = in[1] + kCentre * in[2] + kLfe * in[3] + kSurround * in[5];
        // The downmix can sum past full scale; clipping there is quieter than
        // letting it wrap in the device's converter.
        stereo[i * 2]     = std::clamp(left, -1.0f, 1.0f);
        stereo[i * 2 + 1] = std::clamp(right, -1.0f, 1.0f);
    }
    g_ring.Push(stereo.data(), frames);
}

#endif  // MW2_ANDROID
