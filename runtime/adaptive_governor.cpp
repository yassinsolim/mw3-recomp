// The rule of adaptive.h alone: no clock, no device, no log, so that it can
// be checked on windows nobody measured (tests/adaptive_test.cpp).
#include "adaptive.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

void adaptive::Governor::Start(std::vector<uint32_t> steps, bool rate, bool shadows, uint32_t fastest)
{
    steps.erase(std::remove(steps.begin(), steps.end(), 0u), steps.end());
    std::sort(steps.begin(), steps.end(), [](uint32_t a, uint32_t b) { return a > b; });
    steps.erase(std::unique(steps.begin(), steps.end()), steps.end());
    m_steps = std::move(steps);
    m_step = 0;
    m_rate = rate && m_steps.size() > 1;
    m_shadows = shadows;
    // Off until a window has shown the room for them: a device that has it
    // gets them half a minute into play, one that has not never pays for them.
    m_shadowsOn = false;
    m_missed = m_missedFrames = m_shadowsCalm = m_upCalm = 0;
    m_shadowsWait = m_upWait = 0;
    m_shadowsRetry = m_upRetry = kRetry;
    m_sinceShadows = m_sinceUp = kMostRetry;
    m_fastest = std::max(fastest, m_steps.empty() ? 0u : m_steps.front());
    m_processorLate = false;
    m_choppy = 0;
    m_evenHeld = false;
    m_evenPlay = m_evenCalm = 0;
    m_evenSince = m_evenSinceUp = kMostRetry;
    m_evenBackoff = 1;
    m_evenCount = 0;
    m_why.clear();
}

bool adaptive::Governor::HasRoom(const Measured& window, double periodMs, double gpuShare, double rendererShare) const
{
    // A time the device does not give is no objection: the change is then
    // tried, and taken back if the frames say so.
    return (window.gpuMs < 0 || window.gpuMs <= gpuShare * periodMs) &&
           (window.rendererMs < 0 || window.rendererMs <= rendererShare * periodMs);
}

adaptive::Late adaptive::Governor::WhatWasLate(const Measured& window, uint32_t target)
{
    if (window.fps <= 0) return Late::Unknown;
    if (target && window.fps >= kMiss * double(target)) return Late::Nothing;
    if (window.gpuMs < 0) return Late::Unknown;
    return ChipLate(window, 1000.0 / (target ? double(target) : window.fps)) ? Late::Chip : Late::Processor;
}

void adaptive::Governor::StepTo(size_t step, std::string why)
{
    m_step = step;
    m_missed = m_missedFrames = m_shadowsCalm = m_upCalm = 0;
    m_why = std::move(why);
    m_evenHeld = false;
    m_evenCalm = 0;
    m_evenCount = 0;
}

bool adaptive::Governor::EvenStep(const Measured& window)
{
    const double seconds = window.seconds;
    m_evenPlay += seconds;
    m_evenSince = std::min(m_evenSince + seconds, kMostRetry);
    m_evenSinceUp = std::min(m_evenSinceUp + seconds, kMostRetry);

    // The last kEvenWindow seconds of windows, a window or two over.
    if (m_evenCount == kEvenSlices)
    {
        m_evenFirst = (m_evenFirst + 1) % kEvenSlices;
        m_evenCount--;
    }
    m_evenSlices[(m_evenFirst + m_evenCount++) % kEvenSlices] =
        { seconds, double(window.intervals), double(window.twoBlanks), double(window.threePlus) };
    double total = 0;
    for (size_t at = 0; at < m_evenCount; at++) total += m_evenSlices[(m_evenFirst + at) % kEvenSlices].seconds;
    while (m_evenCount > 1 && total - m_evenSlices[m_evenFirst].seconds >= kEvenWindow - 1e-6)
    {
        total -= m_evenSlices[m_evenFirst].seconds;
        m_evenFirst = (m_evenFirst + 1) % kEvenSlices;
        m_evenCount--;
    }
    // The ten seconds count only with the scene at its smallest (the rule's own words): a window drawn with the scene
    // larger, or still shrinking, starts them again.
    if (!window.sceneAtFloor)
    {
        m_evenCount = 0;
        total = 0;
    }

    // Under Auto only, and not in the first seconds of play after a level, a
    // menu or a pause, and not twice within a minute.
    if (!m_rate) return false;
    // The frame's own work, not the interval the hold sets, against the
    // faster rate's period. A time the device does not give is no
    // objection, as for the other step up.
    if (m_evenHeld)
    {
        const double work = std::max(window.gpuMs, window.rendererMs);
        m_evenCalm = work <= kEvenUpShare * 1000.0 / double(m_steps[m_evenFrom]) ? m_evenCalm + seconds : 0;
    }
    if (m_evenPlay < kEvenFrom || m_evenSince < kEvenEvery) return false;

    if (m_evenHeld)
    {
        if (m_evenCalm < kEvenUpCalm * m_evenBackoff) return false;
        m_evenSinceUp = 0;
        m_evenSince = 0;
        char why[96];
        std::snprintf(why, sizeof why, "even pacing: the frame's work under %.0f%% of %u's period for %.0f s",
                      kEvenUpShare * 100, m_steps[m_evenFrom], kEvenUpCalm * m_evenBackoff);
        StepTo(m_evenFrom, why);
        if (m_step == 0) m_processorLate = false;
        return true;
    }

    if (!(window.refreshHz > 0) || m_step + 1 >= m_steps.size() || !window.sceneAtFloor) return false;
    const double target = double(m_steps[m_step]);
    // Only a run held at the display's own rate shows two blanks as a frame late.
    if (target < 0.94 * window.refreshHz) return false;
    double intervals = 0, two = 0, three = 0;
    for (size_t at = 0; at < m_evenCount; at++)
    {
        const EvenSlice& slice = m_evenSlices[(m_evenFirst + at) % kEvenSlices];
        intervals += slice.intervals;
        two += slice.twoBlanks;
        three += slice.threePlus;
    }
    if (total < kEvenWindow - 1e-6 || intervals < kEvenIntervals) return false;
    if (two <= kEvenTwo * intervals || three >= kEvenThree * intervals) return false;
    // The step of half the display's rate, if the run may be held to one.
    size_t pick = m_step;
    for (size_t step = m_step + 1; step < m_steps.size(); step++)
        if (std::abs(double(m_steps[step]) - 0.5 * window.refreshHz) <= 0.06 * 0.5 * window.refreshHz) { pick = step; break; }
    if (pick == m_step) return false;
    // Down again soon after going back up: the room asked for next doubles.
    m_evenBackoff = m_evenSinceUp < kEvenSoon ? std::min(m_evenBackoff * 2, kEvenMostBackoff) : 1;
    if (!ChipLate(window, 1000.0 / target)) m_processorLate = true;
    char why[160];
    std::snprintf(why, sizeof why, "even pacing: %.0f%% of %.0f frames took two blanks, %.0f%% three or more",
                  100 * two / intervals, intervals, 100 * three / intervals);
    m_evenFrom = m_step;
    m_evenSince = 0;
    StepTo(pick, why);
    m_evenHeld = true;
    return true;
}

bool adaptive::Governor::Sound(double seconds, uint32_t underruns)
{
    // Once is enough: the display then keeps its fastest mode.
    if (m_soundBroke || seconds <= 0) return false;
    m_choppy = double(underruns) >= kChoppy * seconds ? m_choppy + seconds : 0;
    if (m_choppy < kChoppySeconds) return false;
    m_soundBroke = true;
    return true;
}

bool adaptive::Governor::GiveUpShadows()
{
    if (!m_shadows || !m_shadowsOn) return false;
    m_shadowsOn = false;
    m_shadowsWait = m_shadowsRetry;
    // Gone within a minute of coming on, they did not hold: the next wait is twice this one.
    if (m_sinceShadows < kRetry) m_shadowsRetry = std::min(m_shadowsRetry * 2, kMostRetry);
    m_shadowsCalm = 0;
    m_why = "the frames came late with them";
    return true;
}

bool adaptive::Governor::Feed(const Measured& window)
{
    const double target = double(Target());
    if (target <= 0 || window.seconds <= 0) return false;
    const double periodMs = 1000.0 / target;
    const double seconds = window.seconds;
    m_shadowsWait = std::max(0.0, m_shadowsWait - seconds);
    m_upWait = std::max(0.0, m_upWait - seconds);
    m_sinceShadows = std::min(m_sinceShadows + seconds, kMostRetry);
    m_sinceUp = std::min(m_sinceUp + seconds, kMostRetry);
    // Even pacing's own accounts, and its rule, before the miss rule: a
    // window that kept 45 under 60 is a miss that rule gives no step for.
    if (m_even && EvenStep(window)) return true;

    if (window.fps < kMiss * target)
    {
        if (CompilingAlone(window, target)) return false;
        m_missed += seconds;
        m_missedFrames += window.fps * seconds;
        m_shadowsCalm = m_upCalm = 0;
        if (m_shadowsOn && m_shadows && m_missed >= kShadowsOffSeconds)
        {
            GiveUpShadows();
            m_missed = m_missedFrames = 0;
            return true;
        }
        if (!m_rate || m_missed < kDownSeconds) return false;
        // Where the chip is what a frame waits for, the scene's pixels go
        // before the rate does; where it is not, they would buy nothing.
        const bool chipLate = ChipLate(window, periodMs);
        if (chipLate && !window.sceneAtFloor) return false;
        const double sustained = m_missedFrames / m_missed;
        size_t pick = m_step;
        for (size_t step = m_steps.size() - 1; step > m_step; step--)
            if (double(m_steps[step]) * kGivenUp >= sustained) { pick = step; break; }
        if (pick == m_step)
        {
            // Too far above the next step to give it up for an even pace.
            m_missed = m_missedFrames = 0;
            return false;
        }
        if (m_sinceUp < kRetry) m_upRetry = std::min(m_upRetry * 2, kMostRetry);
        m_upWait = m_upRetry;
        char why[96];
        std::snprintf(why, sizeof why, "%.0f s at %.0f frames a second under %u", kDownSeconds, sustained,
                      m_steps[m_step]);
        // The chip with time in hand, it is the processor that the frames
        // wait for: the display keeps its fastest mode (Display).
        if (!chipLate) m_processorLate = true;
        StepTo(pick, why);
        return true;
    }
    m_missed = m_missedFrames = 0;

    const bool calm = window.fps >= 0.97 * target && window.sceneWhole;
    if (m_rate && m_step > 0 && calm && !m_evenHeld &&
        HasRoom(window, 1000.0 / double(m_steps[m_step - 1]), kUpShare, kUpShare))
    {
        // The faster rate before the shadows, which would take the room for
        // it: frames are what was given up last. Also while the step up
        // still waits its turn.
        m_shadowsCalm = 0;
        if (m_upWait > 0) return false;
        m_upCalm += seconds;
        if (m_upCalm < kUpCalm) return false;
        m_sinceUp = 0;
        char why[96];
        std::snprintf(why, sizeof why, "%.0f s with room for it", kUpCalm);
        StepTo(m_step - 1, why);
        // Back at the first step the display is in its fastest mode either
        // way, and the next step down is judged afresh.
        if (m_step == 0) m_processorLate = false;
        return true;
    }
    m_upCalm = 0;
    if (m_shadows && !m_shadowsOn && m_shadowsWait <= 0 && calm &&
        HasRoom(window, periodMs, kShadowsGpu, kShadowsRenderer))
    {
        m_shadowsCalm += seconds;
        if (m_shadowsCalm < kShadowsCalm + (window.shadowsReady ? 0 : kShadowsBuilding)) return false;
        m_shadowsOn = true;
        m_sinceShadows = 0;
        m_shadowsCalm = 0;
        m_why = "the frames have room for them";
        return true;
    }
    m_shadowsCalm = 0;
    return false;
}

// ---- a run's play summed up (adaptive::Session) ------------------------------

void adaptive::Tally::Frame(double ms)
{
    if (!(ms > 0)) return;
    const size_t bin = std::min(size_t(ms / kBinMs), kBins - 1);
    m_bins[bin]++;
    if (bin == kBins - 1) m_longestMs += ms;
    m_frames++;
    m_ms += ms;
}

void adaptive::Tally::Window(const Measured& window)
{
    // The counter's rule, of the window's own frame time (no limit to fall short of).
    switch (Governor::WhatWasLate(window, 0)) {
    case Late::Chip: m_gpuSeconds += window.seconds; break;
    case Late::Processor: m_cpuSeconds += window.seconds; break;
    default: m_unknownSeconds += window.seconds; break;
    }
}

adaptive::Session adaptive::Tally::Result() const
{
    Session session;
    if (!m_frames || m_ms <= 0) return session;
    session.seconds = m_ms / 1000.0;
    session.fps = double(m_frames) / session.seconds;
    // The slowest hundredth of the frames, one at the least, from the
    // longest down; a bin's frames took its middle, the last bin's what they did.
    const uint64_t slowest = std::max<uint64_t>(1, m_frames / 100);
    uint64_t taken = 0;
    double ms = 0;
    for (size_t bin = kBins; bin-- > 0 && taken < slowest;)
    {
        const uint64_t frames = std::min<uint64_t>(m_bins[bin], slowest - taken);
        if (!frames) continue;
        const double each = bin == kBins - 1 ? m_longestMs / double(m_bins[bin]) : (double(bin) + 0.5) * kBinMs;
        ms += each * double(frames);
        taken += frames;
    }
    session.low1 = ms > 0 ? 1000.0 * double(taken) / ms : 0;
    if (m_gpuSeconds + m_cpuSeconds > m_unknownSeconds)
        session.limit = m_gpuSeconds >= m_cpuSeconds ? Session::kGpu : Session::kCpu;
    return session;
}
