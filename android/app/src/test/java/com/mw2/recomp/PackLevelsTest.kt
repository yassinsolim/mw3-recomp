package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Test

/** Which files at a package's root the launcher lists as levels (Dlc.levels). */
class PackLevelsTest {
    private fun list(levels: List<Dlc.Level>) = levels.map { it.level to it.name }

    @Test
    fun worldAtWarsZombiesAreListedInTheOrderTheyCameOut() {
        val files = listOf("mappack3.id", "nazi_zombie_factory.ff", "mp_drum.ff", "NAZI_ZOMBIE_ASYLUM.FF", "nazi_zombie_sumpf.ff", "nazi_zombie_sumpf.ff")
        assertEquals(
            listOf("nazi_zombie_asylum" to "Verrückt", "nazi_zombie_sumpf" to "Shi No Numa", "nazi_zombie_factory" to "Der Riese"),
            list(Dlc.zombies(files)),
        )
    }

    @Test
    fun aLevelsCompanionsAreNoLevels() {
        val files = listOf("nazi_zombie_asylum_patch.ff", "localized_nazi_zombie_sumpf.ff", "nazi_zombie_factory_load.bik", "nazi_zombie_prototype.ff")
        assertEquals(emptyList<Pair<String, String>>(), list(Dlc.zombies(files)))
    }

    @Test
    fun modernWarfare3sSpecialOpsKeepTheirNames() {
        val files = listOf("so_survival_mp_italy.ff", "so_escape_hamburg.ff", "so_escape_hamburg.ff", "so_unknown.ff", "so_notes.txt", "mp_italy.ff")
        assertEquals(
            listOf("so_escape_hamburg" to "Mission: Iron Clad", "so_unknown" to "Mission: so_unknown", "so_survival_mp_italy" to "Survival: Piazza"),
            list(Dlc.specialOps(files)),
        )
    }
}
