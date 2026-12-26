package com.mw2.recomp

/**
 * What the answer of the server check does when the player turns performance
 * reports on in Settings (PerfReports.serverAnswers, up to 30 seconds with
 * the server away or slow).
 *
 * Each turn-on starts a check, [begin]. The answer is applied by [settle]:
 * [Verdict.ENABLE] where the server answers, [Verdict.REFUSE] where it does
 * not. The answer of a check the player has not left standing -- they turned
 * the switch off meanwhile ([cancel]) or on again (a newer [begin]) -- is
 * [Verdict.IGNORE]: it must not switch reports on after the player said no.
 *
 * Settings screens share one count, [process]: a check outlives the screen
 * that started it (rotated, or left and opened again), and the switch turned
 * off on the new screen must stop the old screen's answer too.
 */
class PerfOptIn {
    enum class Verdict { ENABLE, REFUSE, IGNORE }

    companion object {
        /** The one count of this process, used by every Settings screen (on the main thread). */
        val process = PerfOptIn()
    }

    private var standing = 0

    /** The player turned the switch on: the check this starts is the only one whose answer counts. */
    fun begin(): Int = ++standing

    /** The player turned the switch off: no check under way counts any more. */
    fun cancel() {
        standing++
    }

    /** What to do with the answer of the check [ticket] ([begin]'s) got: [answers] says whether the server answered. */
    fun settle(ticket: Int, answers: Boolean): Verdict = when {
        ticket != standing -> Verdict.IGNORE
        answers -> Verdict.ENABLE
        else -> Verdict.REFUSE
    }
}
