package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The chip and graphics heat of the performance card: one scan of the thermal zones, the chip's zone kept after
 * it was found, and no more file reads than that. The phone's folder is faked; what the real one gives an app is
 * the phone's SELinux policy (see GpuHeat).
 */
class ThermalZonesTest {

    /** A phone's thermal folder: zone name to its type and temp text, with every read counted. */
    private class FakeSource(
        val types: MutableMap<String, String?>,
        val temps: MutableMap<String, String?>,
        var listable: Boolean = true,
    ) : ThermalZones.Source {
        var lists = 0
        val reads = mutableListOf<String>()

        override fun zoneNames(): List<String>? {
            lists++
            // Shuffled on purpose: the folder gives no order.
            return if (listable) (types.keys + temps.keys).distinct().sortedDescending() else null
        }

        override fun read(zone: String, file: String): String? {
            reads += "$zone/$file"
            return if (file == "type") types[zone] else temps[zone]
        }

        fun count(file: String) = reads.count { it.endsWith("/$file") }
    }

    private fun phone() = FakeSource(
        types = mutableMapOf(
            "thermal_zone0" to "battery\n",
            "thermal_zone1" to "cpu-0-0-usr\n",
            "thermal_zone2" to "gpuss-0\n",
            "thermal_zone3" to "gpuss-1\n",
            "thermal_zone4" to "xo-therm\n",
            "thermal_zone10" to "cpu-1-0-usr\n",
        ),
        temps = mutableMapOf(
            "thermal_zone0" to "31000\n",
            "thermal_zone1" to "52000\n",
            "thermal_zone2" to "47000\n",
            "thermal_zone3" to "49500\n",
            "thermal_zone4" to "30000\n",
            "thermal_zone10" to "60000\n",
        ),
    )

    @Test
    fun oneReadGivesTheChipAndTheHottestGraphicsZone() {
        val now = ThermalZones(phone()).read()
        assertEquals(52f, now.chip!!, 0f)
        assertEquals(49.5f, now.gpu!!, 0f)
    }

    @Test
    fun theFolderIsListedAndTheNamesReadOnceNotOnEveryRead() {
        val phone = phone()
        val zones = ThermalZones(phone)
        zones.read()
        val typesAfterFirst = phone.count("type")
        assertEquals(1, phone.lists)
        assertEquals(6, typesAfterFirst)
        repeat(20) { zones.read() }
        assertEquals(1, phone.lists)
        assertEquals(typesAfterFirst, phone.count("type"))
    }

    @Test
    fun afterTheFirstFindARepeatReadsTheChipZoneAndTheGraphicsZonesOnly() {
        val phone = phone()
        val zones = ThermalZones(phone)
        zones.read()
        phone.reads.clear()
        phone.temps["thermal_zone1"] = "55000"
        phone.temps["thermal_zone2"] = "50000"
        val now = zones.read()
        assertEquals(55f, now.chip!!, 0f)
        assertEquals(50f, now.gpu!!, 0f)
        // cpu-0-0-usr (the chip) and the two gpuss zones: three files, no more.
        assertEquals(listOf("thermal_zone1/temp", "thermal_zone2/temp", "thermal_zone3/temp"), phone.reads.sorted())
    }

    @Test
    fun theZonesRunInNumberOrderNotInTheFoldersOrder() {
        val phone = phone()
        // thermal_zone10 is a chip zone too, and hotter; zone 1 comes first as the numbers run.
        assertEquals(52f, ThermalZones(phone).read().chip!!, 0f)
        phone.temps["thermal_zone1"] = "-274000"
        phone.reads.clear()
        // The kept zone gave nothing plausible: looked for again, and zone 10 is the next chip zone.
        assertEquals(60f, ThermalZones(phone).read().chip!!, 0f)
    }

    @Test
    fun aChipZoneThatStopsReadingIsLookedForAgain() {
        val phone = phone()
        val zones = ThermalZones(phone)
        zones.read()
        phone.temps["thermal_zone1"] = null
        assertEquals(60f, zones.read().chip!!, 0f)
        // And the new one is kept: next time only it and the graphics zones are read.
        phone.reads.clear()
        zones.read()
        assertEquals(listOf("thermal_zone10/temp", "thermal_zone2/temp", "thermal_zone3/temp"), phone.reads.sorted())
    }

    @Test
    fun withoutAZoneNamedForTheChipTheFirstPlausibleZoneIsUsedAndNotKept() {
        val phone = FakeSource(
            types = mutableMapOf("thermal_zone0" to "pm8150-tz", "thermal_zone1" to "xo-therm", "thermal_zone2" to "gpu-usr"),
            temps = mutableMapOf("thermal_zone0" to "5000", "thermal_zone1" to "33000", "thermal_zone2" to "40000"),
        )
        val zones = ThermalZones(phone)
        // Zone 0 reads 5 degrees: not a plausible chip figure (20 to 105), zone 1 is the first that is.
        assertEquals(33f, zones.read().chip!!, 0f)
        // Not kept: a plain zone could give way to a named one that was too cold to read, so the next read looks again.
        phone.reads.clear()
        zones.read()
        assertTrue(phone.reads.containsAll(listOf("thermal_zone0/temp", "thermal_zone1/temp")))
        // And a zone named for the chip wins over the first plain one once it reads in range.
        phone.types["thermal_zone3"] = "cpu-0"
        phone.temps["thermal_zone3"] = "41000"
        assertEquals(41f, ThermalZones(phone).read().chip!!, 0f)
    }

    @Test
    fun theChipFigureIsWholeDegreesOrMillidegreesInTwentyToHundredFive() {
        for ((text, degrees) in listOf("45" to 45f, "45000" to 45f, "104000" to 104f, "20" to 20f)) {
            val phone = FakeSource(mutableMapOf("thermal_zone0" to "cpu"), mutableMapOf("thermal_zone0" to text))
            assertEquals(text, degrees, ThermalZones(phone).read().chip!!, 0f)
        }
        for (text in listOf("19", "19000", "106000", "0", "-274000", "abc", "")) {
            val phone = FakeSource(mutableMapOf("thermal_zone0" to "cpu"), mutableMapOf("thermal_zone0" to text))
            assertNull(text, ThermalZones(phone).read().chip)
        }
    }

    @Test
    fun zonesAfterTheTwentiethAreNotTheChipButStayGraphicsZones() {
        val phone = FakeSource(
            mutableMapOf("thermal_zone20" to "cpu-0", "thermal_zone21" to "gpuss-0", "thermal_zone19" to "battery"),
            mutableMapOf("thermal_zone20" to "50000", "thermal_zone21" to "44000", "thermal_zone19" to "30000"),
        )
        val now = ThermalZones(phone).read()
        assertEquals(30f, now.chip!!, 0f)
        assertEquals(44f, now.gpu!!, 0f)
    }

    @Test
    fun aFolderAnAppMayNotListGivesNothingAndIsNotListedAgain() {
        val phone = FakeSource(mutableMapOf(), mutableMapOf(), listable = false)
        val zones = ThermalZones(phone)
        repeat(3) {
            val now = zones.read()
            assertNull(now.chip)
            assertNull(now.gpu)
        }
        assertEquals(1, phone.lists)
        assertTrue(phone.reads.isEmpty())
    }

    @Test
    fun zonesTheAppCannotReadGiveNoGraphicsFigure() {
        val phone = phone()
        for (zone in listOf("thermal_zone2", "thermal_zone3")) phone.temps[zone] = null
        val now = ThermalZones(phone).read()
        assertNull(now.gpu)
        assertEquals(52f, now.chip!!, 0f)
    }

    @Test
    fun zonesWhoseFilesAreRefusedAreNotOpenedAgainOnceTheyHaveFailedThreeTimes() {
        // Listable folder, every temp file refused (SELinux): each open is a denial in the phone's log.
        val phone = phone()
        for (zone in phone.temps.keys.toList()) phone.temps[zone] = null
        val zones = ThermalZones(phone)
        repeat(3) {
            val now = zones.read()
            assertNull(now.chip)
            assertNull(now.gpu)
        }
        phone.reads.clear()
        repeat(10) { zones.read() }
        assertTrue(phone.reads.toString(), phone.reads.isEmpty())
    }

    @Test
    fun aZoneThatFailsAFewTimesAndThenReadsIsNotGivenUp() {
        val phone = FakeSource(mutableMapOf("thermal_zone0" to "cpu"), mutableMapOf("thermal_zone0" to "50000"))
        val zones = ThermalZones(phone)
        assertEquals(50f, zones.read().chip!!, 0f)
        // One missed read is two failed opens (the kept zone, then the search): not yet given up.
        phone.temps["thermal_zone0"] = null
        assertNull(zones.read().chip)
        phone.temps["thermal_zone0"] = "51000"
        assertEquals(51f, zones.read().chip!!, 0f)
        // The success counted the failures from zero again, so two more do not give it up either.
        phone.temps["thermal_zone0"] = null
        assertNull(zones.read().chip)
        phone.temps["thermal_zone0"] = "52000"
        assertEquals(52f, zones.read().chip!!, 0f)
    }

    @Test
    fun theNamesThatMeanTheProcessor() {
        for (name in listOf("cpu-0-0-usr", "soc_thermal", "ap-therm", "tsens_tz_sensor3", "mtktscpu")) {
            assertTrue(name, ThermalZones.isChipZone(name))
        }
        for (name in listOf("battery", "xo-therm", "skin-therm", "gpuss-0", "")) {
            assertTrue(name, !ThermalZones.isChipZone(name))
        }
    }
}
