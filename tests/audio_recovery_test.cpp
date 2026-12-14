// How the sound sink opens a stream again (runtime/audio_recovery.h): after a first stream that would
// not start (a Galaxy S23 Ultra on Android 17, C0475 and C0498), after one that is disconnected every
// 2.2 seconds and comes back each time (an Odin 3, C0382), after a route change that ends a stream that
// had played for a long time, and what a debug build's MW2_AUDIO_FAULT makes the sink meet.
#include "audio_recovery.h"

#include <cstdint>
#include <cstdio>
#include <string>

namespace
{
    int g_failures = 0;

    void Check(bool ok, const std::string& what)
    {
        if (ok) return;
        g_failures++;
        std::printf("FAILED: %s\n", what.c_str());
    }

    using namespace audio_recovery;
    constexpr int64_t kSecond = 1'000'000'000;

    // The sink's loop, as audio.cpp runs it: the next stream is tried when the rule says it is due, in the mode it
    // says. `works` decides what the try comes to; the stream then plays for `lives(mode)` and ends.
    struct Sink
    {
        Policy policy;
        int64_t now = 0;
        Mode last = Mode::LowLatency;
        int tries = 0;

        Sink() { policy.Reset(0); }

        // Advances to when the next try is due and makes it; returns its mode.
        Mode Try(bool opens)
        {
            if (!policy.Due(now)) now = policy.RetryAt();
            last = policy.NextMode();
            tries++;
            if (opens) policy.Started(now, last);
            else policy.Failed(now);
            return last;
        }

        void PlayFor(int64_t ns)
        {
            now += ns;
            policy.Ended(now);
        }
    };

    void FirstTryFailsThenWorks()
    {
        // The stream would not start the first time: the second try is a quarter of a second later, in the same mode.
        Sink sink;
        Check(sink.policy.Due(0), "a first stream is due at once");
        Check(sink.Try(false) == Mode::LowLatency, "the first try is the low-latency mode");
        Check(!sink.policy.Due(0), "a failed first try is not tried again at the same instant");
        Check(sink.policy.RetryAt() == kFirstDelayNs, "the next try is a quarter of a second later");
        Check(!sink.policy.Due(kFirstDelayNs - 1), "not one nanosecond earlier");
        Check(sink.Try(false) == Mode::LowLatency, "the second try is still the low-latency mode");
        Check(sink.policy.RetryAt() - sink.now == kFirstDelayNs, "two failures in a row wait a quarter of a second again");
        Check(sink.Try(true) == Mode::Ordinary, "the third try, after two low-latency ones failed, is the ordinary mode");
        Check(sink.policy.Running(), "and it is running");
        Check(sink.tries == 3, "three tries, not an endless loop");
    }

    void ALongStreamThatEndsIsReopenedAtOnceAsItWas()
    {
        // The headphones went after twenty minutes: the same mode, no wait, no failure on the books.
        Sink sink;
        sink.Try(true);
        sink.PlayFor(20 * 60 * kSecond);
        Check(sink.policy.Due(sink.now), "a stream that played for twenty minutes is replaced at once");
        Check(sink.policy.Failures() == 0, "with no failure counted");
        Check(sink.policy.NextMode() == Mode::LowLatency, "in the mode it played");
        // Exactly the stable time counts as stable, a nanosecond less does not.
        Sink edge;
        edge.Try(true);
        edge.PlayFor(kStableNs);
        Check(edge.policy.Failures() == 0, "a stream that played for kStableNs has worked");
        Sink under;
        under.Try(true);
        under.PlayFor(kStableNs - 1);
        Check(under.policy.Failures() == 1, "one that played a nanosecond less has not");
    }

    void TheOdin3LoopFallsBackToTheOrdinaryMode()
    {
        // C0382: low-latency streams disconnected after 2.2 s, over and over. The first end is reopened at once, the
        // second a quarter of a second later and in the ordinary mode; that one plays on.
        Sink sink;
        Check(sink.Try(true) == Mode::LowLatency, "first stream: low-latency");
        sink.PlayFor(2200 * kMs);
        Check(sink.policy.Due(sink.now), "the first disconnect is reopened at once");
        Check(sink.Try(true) == Mode::LowLatency, "second stream: low-latency again");
        sink.PlayFor(2200 * kMs);
        Check(!sink.policy.Due(sink.now), "the second disconnect waits");
        Check(sink.policy.RetryAt() - sink.now == kFirstDelayNs, "a quarter of a second");
        Check(sink.Try(true) == Mode::Ordinary, "third stream: the ordinary mode");
        // It plays for a minute and the phone then changes route: that stream was stable, so it is the mode to start from.
        sink.PlayFor(60 * kSecond);
        Check(sink.policy.Failures() == 0, "a minute of the ordinary mode clears the count");
        Check(sink.Try(true) == Mode::Ordinary, "and the next stream stays in the ordinary mode");
        // And a second failure after that goes back to the low-latency one, in its turn.
        sink.PlayFor(1 * kSecond);
        sink.Try(true);
        sink.PlayFor(1 * kSecond);
        Check(sink.policy.NextMode() == Mode::LowLatency, "two quick ends of the ordinary mode try the low-latency mode again");
    }

    void FailuresWaitLongerAndNeverGiveUp()
    {
        Sink sink;
        int64_t previous = -1;
        for (int i = 0; i < 30; i++)
        {
            sink.Try(false);
            const int64_t wait = sink.policy.RetryAt() - sink.now;
            Check(wait >= previous, "the wait never gets shorter");
            Check(wait <= kMaxDelayNs, "and never longer than the cap");
            previous = wait;
        }
        Check(previous == kMaxDelayNs, "it reaches the cap");
        Check(sink.policy.RetryAt() > sink.now, "and a try is still due later: it is not given up");
        // Doubling from a quarter of a second: 0.25, 0.25, 0.5, 1, 2, 4, 5, 5.
        Check(Policy::Delay(1, false) == 250 * kMs, "first failure of a stream that never started: 250 ms");
        Check(Policy::Delay(1, true) == 0, "first end of a stream that had started: none");
        Check(Policy::Delay(2, false) == 250 * kMs, "second: 250 ms");
        Check(Policy::Delay(3, false) == 500 * kMs, "third: 500 ms");
        Check(Policy::Delay(4, false) == 1000 * kMs, "fourth: 1 s");
        Check(Policy::Delay(5, false) == 2000 * kMs, "fifth: 2 s");
        Check(Policy::Delay(6, false) == 4000 * kMs, "sixth: 4 s");
        Check(Policy::Delay(7, false) == kMaxDelayNs, "seventh: capped at 5 s");
        Check(Policy::Delay(1000, false) == kMaxDelayNs, "and for ever after");
    }

    void TheModesTakeTurnsInPairs()
    {
        Sink sink;
        const Mode expected[] = {
            Mode::LowLatency, Mode::LowLatency, Mode::Ordinary, Mode::Ordinary,
            Mode::LowLatency, Mode::LowLatency, Mode::Ordinary, Mode::Ordinary,
        };
        for (int i = 0; i < 8; i++) Check(sink.Try(false) == expected[i], "try " + std::to_string(i) + " of a phone on which every stream fails");
        // A phone that played stably in the ordinary mode starts from it, and turns to the low-latency one second.
        Sink ordinary;
        ordinary.policy.Started(0, Mode::Ordinary);
        ordinary.now = 30 * kSecond;
        ordinary.policy.Ended(ordinary.now);
        Check(ordinary.policy.NextMode() == Mode::Ordinary, "a stable ordinary stream is where the next count starts");
        ordinary.Try(false);
        ordinary.Try(false);
        Check(ordinary.policy.NextMode() == Mode::LowLatency, "and after two failures the other mode is tried");
    }

    void AFailedTryAfterALongStreamStartsTheCount()
    {
        Sink sink;
        sink.Try(true);
        sink.PlayFor(60 * kSecond);
        sink.Try(false);
        Check(sink.policy.Failures() == 1, "the failed reopen is the first failure");
        Check(sink.policy.RetryAt() - sink.now == kFirstDelayNs, "and waits a quarter of a second, not for ever as it did");
    }

    void NothingIsDueWhileAStreamPlays()
    {
        Sink sink;
        sink.Try(true);
        Check(!sink.policy.Due(sink.now + 1000 * kSecond), "a running stream is never replaced");
        sink.policy.Reset(5 * kSecond);
        Check(!sink.policy.Due(4 * kSecond) && sink.policy.Due(5 * kSecond), "Reset makes a first stream due at the time given");
        Check(sink.policy.Failures() == 0 && !sink.policy.Running(), "and clears the count");
    }

    void TheFaultPlanReadsWhatItKnows()
    {
        FaultPlan none = FaultPlan::Parse(nullptr);
        Check(!none.Any(), "no text, no fault");
        Check(!FaultPlan::Parse("").Any(), "empty text, no fault");
        Check(!FaultPlan::Parse("fail:x,drop:-1,low:3,drop:0,fail").Any(), "what is not understood is left out");
        FaultPlan plan = FaultPlan::Parse("lowfail:2,drop:2200, fail:1");
        Check(plan.Any(), "a plan");
        Check(plan.lowFail() == 2 && plan.fail() == 1 && plan.dropAfterNs() == 2200 * kMs, "its three parts");
        // fail:1 fails the first try of any mode; lowfail:2 the first two low-latency tries.
        Check(plan.FailThisTry(Mode::LowLatency), "try 1 (low-latency) fails");
        Check(plan.FailThisTry(Mode::LowLatency), "try 2 (low-latency) fails: the second of lowfail:2");
        Check(!plan.FailThisTry(Mode::LowLatency), "try 3 (low-latency) does not");
        Check(!plan.FailThisTry(Mode::Ordinary), "an ordinary try after the first does not fail");
        Check(plan.DropNow(Mode::LowLatency, 2200 * kMs) && !plan.DropNow(Mode::LowLatency, 2199 * kMs), "a low-latency stream drops at 2.2 s");
        Check(!plan.DropNow(Mode::Ordinary, 100 * kSecond), "an ordinary stream does not");
        FaultPlan everything = FaultPlan::Parse("fail:3");
        Check(everything.FailThisTry(Mode::Ordinary) && everything.FailThisTry(Mode::LowLatency) && everything.FailThisTry(Mode::Ordinary) &&
                  !everything.FailThisTry(Mode::LowLatency),
              "fail:3 fails three tries in any mode");
    }

    // A whole run of the sink's rule against a plan, as audio.cpp makes it: the S23 Ultra's first stream refused to start
    // (lowfail:2 stands for a phone that refuses the low-latency mode), and the Odin 3's streams dropped at 2.2 s.
    void ThePlansAreMetByTheRule()
    {
        {
            FaultPlan plan = FaultPlan::Parse("lowfail:2");
            Sink sink;
            int tries = 0;
            while (!sink.policy.Running() && tries < 20)
            {
                const Mode mode = sink.policy.Due(sink.now) ? sink.policy.NextMode() : (sink.now = sink.policy.RetryAt(), sink.policy.NextMode());
                const bool fails = plan.FailThisTry(mode);
                if (fails) sink.policy.Failed(sink.now);
                else sink.policy.Started(sink.now, mode);
                tries++;
                if (!fails) Check(mode == Mode::Ordinary, "a phone that refuses the low-latency mode gets its stream in the ordinary one");
            }
            Check(sink.policy.Running() && tries == 3, "after two refusals the third try plays");
            Check(sink.now == 2 * kFirstDelayNs, "after half a second");
        }
        {
            FaultPlan plan = FaultPlan::Parse("drop:2200");
            Sink sink;
            int streams = 0;
            while (streams < 10)
            {
                const Mode mode = sink.policy.Due(sink.now) ? sink.policy.NextMode() : (sink.now = sink.policy.RetryAt(), sink.policy.NextMode());
                sink.policy.Started(sink.now, mode);
                streams++;
                if (!plan.DropNow(mode, 2200 * kMs)) break;
                sink.PlayFor(2200 * kMs);
            }
            Check(streams == 3, "a drop every 2.2 s is a third stream, in the ordinary mode, that is left to play");
            Check(sink.policy.NextMode() == Mode::Ordinary, "the count stands on the ordinary mode");
        }
    }

    // A stream that starts and is never asked for sound (silent:<n> makes one): the sink ends it after kNeverAskedNs, and the
    // rule counts that as a failure that ended soon, so the next try is at once, and the modes take their turns from there.
    void AStreamThatIsNeverAskedForSoundIsEnded()
    {
        Check(!NeverAsked(kNeverAskedNs - 1, 0), "a stream that has waited a nanosecond less than the time is still given it");
        Check(NeverAsked(kNeverAskedNs, 0), "one that has waited the time and has not been called once is not playing");
        Check(!NeverAsked(1000 * kSecond, 1), "one that was called once has been asked for sound, however long ago");
        Check(kNeverAskedNs == 3 * kSecond, "the time is three seconds");

        FaultPlan plan = FaultPlan::Parse("silent:2");
        Check(plan.Any() && plan.silent() == 2, "silent is a fault of its own");
        Check(plan.SilentThisStream() && plan.SilentThisStream() && !plan.SilentThisStream(), "the first two streams are silent, the third plays");
        Check(!FaultPlan::Parse("silent:x,silent:-1,silent").Any(), "a silent that is not a number is left out");
        Check(FaultPlan::Parse("slow:300").Any() && FaultPlan::Parse("slow:300").slowNs() == 300 * kMs, "slow:<ms> makes every try take that long");
        Check(!FaultPlan::Parse("slow:0,slow:x").Any() && FaultPlan::Parse("slow:99999").slowNs() == 5000 * kMs, "a slow of nothing is left out and a long one is cut at five seconds");

        // silent:1 on a phone that gives a stream every time: the first stream plays 3 s of nothing, is ended, and the second
        // (the same mode: one failure so far) is opened at once and plays.
        FaultPlan one = FaultPlan::Parse("silent:1");
        Sink sink;
        Mode mode = sink.Try(true);
        Check(one.SilentThisStream(), "the first stream is silent");
        Check(!sink.policy.Due(sink.now + kNeverAskedNs), "a running stream is not replaced before the sink ends it");
        sink.PlayFor(kNeverAskedNs);
        Check(sink.policy.Failures() == 1 && !sink.policy.Running(), "ended after three seconds it is a failure");
        Check(sink.policy.Due(sink.now), "and the next try is due at once");
        Check(sink.Try(true) == mode, "in the same mode, for the modes take turns in pairs");
        Check(!one.SilentThisStream(), "the second stream plays");
        // silent:2: the second stream is silent too and the third is the other mode's.
        FaultPlan two = FaultPlan::Parse("silent:2");
        Sink second;
        mode = second.Try(true);
        two.SilentThisStream();
        second.PlayFor(kNeverAskedNs);
        second.Try(true);
        two.SilentThisStream();
        second.PlayFor(kNeverAskedNs);
        Check(second.policy.Failures() == 2 && second.policy.NextMode() != mode, "two silent streams in a row: the third is tried in the other mode");
    }
}

int main()
{
    FirstTryFailsThenWorks();
    ALongStreamThatEndsIsReopenedAtOnceAsItWas();
    TheOdin3LoopFallsBackToTheOrdinaryMode();
    FailuresWaitLongerAndNeverGiveUp();
    TheModesTakeTurnsInPairs();
    AFailedTryAfterALongStreamStartsTheCount();
    NothingIsDueWhileAStreamPlays();
    TheFaultPlanReadsWhatItKnows();
    ThePlansAreMetByTheRule();
    AStreamThatIsNeverAskedForSoundIsEnded();
    if (g_failures) { std::printf("%d checks failed\n", g_failures); return 1; }
    std::printf("audio recovery: all checks passed\n");
    return 0;
}
