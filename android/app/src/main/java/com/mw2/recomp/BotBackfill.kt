package com.mw2.recomp

/**
 * "Fill empty online lobbies with bots": what a run is given for it
 * (runtime/bot_backfill.cpp). On and six players are the runtime's own
 * defaults and are left to it, so that a `.env` still decides there.
 */
object BotBackfill {
    const val FEWEST = 2
    const val USUAL = 6

    /** The most people and bots together: the slots of this app's servers. */
    val MOST: Int get() = Prefs.MAX_BOTS + 1

    fun forRun(on: Boolean, players: Int): List<Pair<String, String>> = listOf(
        "MW2_BACKFILL" to if (on) "" else "0",
        "MW2_BACKFILL_PLAYERS" to if (players == USUAL) "" else players.toString(),
    )
}
