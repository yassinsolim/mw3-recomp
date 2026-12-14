package com.mw2.recomp

import android.app.Activity
import androidx.appcompat.app.AlertDialog

/**
 * The map of a bots match, for the games whose menus have no match with bots.
 *
 * Black Ops' and Black Ops II's bots are Combat Training's, which their menus
 * reach through Xbox LIVE only, so the runtime starts Team Deathmatch against
 * them itself as the multiplayer starts (runtime/bo1_bots.cpp), before its
 * menus can be used: on the map the run names (MW2_CONTENT_LEVEL), else on
 * Nuketown or Raid. With bots on, every way into the multiplayer asks for the
 * map first, and Cancel starts nothing (bo1-recomp#7): the launcher's
 * Multiplayer entry and the app's own start of the game when it opens
 * (MainActivity.startGame), and the campaign's own main menu
 * (HandOffActivity).
 */
object BotsMap {

    /** Black Ops' fourteen, by their names in the game, Nuketown first: the runtime's when the run names none. */
    val BLACK_OPS = listOf(
        "Nuketown" to "mp_nuked", "Array" to "mp_array", "Cracked" to "mp_cracked", "Crisis" to "mp_crisis",
        "Firing Range" to "mp_firingrange", "Grid" to "mp_duga", "Hanoi" to "mp_hanoi", "Havana" to "mp_cairo",
        "Jungle" to "mp_havoc", "Launch" to "mp_cosmodrome", "Radiation" to "mp_radiation",
        "Summit" to "mp_mountain", "Villa" to "mp_villa", "WMD" to "mp_russianbase",
    )

    /** Black Ops II's fourteen (the disc's mp_*.ff), Raid first: the runtime's when the run names none. */
    val BLACK_OPS_II = listOf(
        "Raid" to "mp_raid", "Aftermath" to "mp_la", "Cargo" to "mp_dockside", "Carrier" to "mp_carrier",
        "Drone" to "mp_drone", "Express" to "mp_express", "Hijacked" to "mp_hijacked", "Meltdown" to "mp_meltdown",
        "Overflow" to "mp_overflow", "Plaza" to "mp_nightclub", "Slums" to "mp_slums", "Standoff" to "mp_village",
        "Turbine" to "mp_turbine", "Yemen" to "mp_socotra",
    )

    /** This app's maps; none for a game whose bots join the matches its own menus make. */
    val maps: List<Pair<String, String>> = when {
        Title.isBo2 -> BLACK_OPS_II
        Title.isBo1 -> BLACK_OPS
        else -> emptyList()
    }

    /**
     * Whether a run of [request] would start a bots match on a map nobody
     * chose: the multiplayer, with [botCount] bots, in a game of [maps], and
     * no level named. Black Ops II's Zombies ([bo2]) are the multiplayer's
     * program too, and no match (GameActivity.hasBots).
     */
    fun asks(request: RunRequest, botCount: Int, maps: List<Pair<String, String>> = this.maps,
             bo2: Boolean = Title.isBo2): Boolean {
        if (maps.isEmpty() || botCount <= 0 || request.title != Title.MULTIPLAYER || request.level.isNotEmpty()) return false
        if (Title.isZombiesLaunch(request.launchData, bo2)) return false
        return true
    }

    /** The list over [activity]: [start] with the map picked, [cancel] on Cancel or Back. */
    fun pick(activity: Activity, start: (String) -> Unit, cancel: () -> Unit = {}) {
        AlertDialog.Builder(activity)
            .setTitle(R.string.bots_title)
            .setItems(maps.map { it.first }.toTypedArray()) { _, which -> start(maps[which].second) }
            .setNegativeButton(R.string.cancel) { _, _ -> cancel() }
            .setOnCancelListener { cancel() }
            .show()
    }
}
