package com.mw2.recomp

/**
 * Which of the five default classes multiplayer bots may pick from
 * (`MW2_BOT_CLASS`, `runtime/bot_class.h`).
 *
 * Modern Warfare 2's fifth default class (`class4`) is Riot Control; two
 * independent player reports (C0717, C0730) noted that riot-shield bots slow
 * local matches down, so Modern Warfare 2 defaults to excluding it (`!5`)
 * while letting players switch back to all five classes or pin a single class
 * (for example Class 4, Scout Sniper, for a quickscoping lobby).
 */
object BotClassPool {
    const val ALL = ""
    const val NO_RIOT_SHIELD = "!5"

    private val COMMON_STOPS = listOf(ALL, "1", "2", "3", "4", "5")
    private val MW2_STOPS = listOf(NO_RIOT_SHIELD, ALL, "1", "2", "3", "4", "5")

    fun defaultFor(isMw2: Boolean): String = if (isMw2) NO_RIOT_SHIELD else ALL

    fun stops(isMw2: Boolean): List<String> = if (isMw2) MW2_STOPS else COMMON_STOPS

    fun normalize(saved: String?, isMw2: Boolean): String {
        val allowed = stops(isMw2)
        if (saved == null) return defaultFor(isMw2)
        return if (saved in allowed) saved else defaultFor(isMw2)
    }

    fun place(saved: String?, isMw2: Boolean): Int {
        val allowed = stops(isMw2)
        val value = normalize(saved, isMw2)
        return allowed.indexOf(value).coerceAtLeast(0)
    }

    fun forRun(saved: String?, isMw2: Boolean): String = normalize(saved, isMw2)
}
