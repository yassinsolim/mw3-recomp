package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The GPU temperature the counter shows: a read zone, or nothing; never a figure made up. */
class GpuHeatTest {

    @Test
    fun graphicsZonesAreKnownByTheirKernelNames() {
        for (name in listOf("gpuss-0", "gpu-usr", "mtktsgpu", "GPU", "soc-gpu", "kgsl-3d0", "mali", "mali-thermal", "  gpuss-1\n")) {
            assertTrue(name, GpuHeat.isGpuZone(name))
        }
        for (name in listOf("", "  ", "cpu-0-0-usr", "battery", "skin-therm", "pm8150-tz", "xo-therm", "malice", "kgs")) {
            assertFalse(name, GpuHeat.isGpuZone(name))
        }
    }

    @Test
    fun aKernelTextBecomesDegreesCelsius() {
        assertEquals(54f, GpuHeat.celsius("54000\n")!!, 0f)
        assertEquals(54.5f, GpuHeat.celsius("54500")!!, 0f)
        assertEquals(54f, GpuHeat.celsius("54")!!, 0f)
        assertEquals(10f, GpuHeat.celsius("10")!!, 0f)
        assertEquals(120f, GpuHeat.celsius("120000")!!, 0f)
    }

    @Test
    fun aReadThatIsNoTemperatureGivesNone() {
        for (text in listOf("", "  ", "abc", "54.0", "0", "-274000", "-5", "9", "9999", "121000", "200", "999999999999")) {
            assertNull(text, GpuHeat.celsius(text))
        }
    }

    @Test
    fun theHottestGraphicsZoneWins() {
        val zones = listOf(
            GpuHeat.Zone("cpu-0-0-usr", "90000"),
            GpuHeat.Zone("gpuss-0", "48000"),
            GpuHeat.Zone("gpuss-1", "52000"),
            GpuHeat.Zone("battery", "70000"),
        )
        assertEquals(52f, GpuHeat.hottestGpu(zones)!!, 0f)
    }

    @Test
    fun withNoGraphicsZoneOrNoReadingThereIsNoNumber() {
        assertNull(GpuHeat.hottestGpu(emptyList()))
        assertNull(GpuHeat.hottestGpu(listOf(GpuHeat.Zone("cpu-0-0-usr", "60000"))))
        assertNull(GpuHeat.hottestGpu(listOf(GpuHeat.Zone("gpuss-0", ""))))
        assertNull(GpuHeat.hottestGpu(listOf(GpuHeat.Zone("gpuss-0", "-274000"))))
        // A zone that reads nothing does not hide one that does.
        assertEquals(41f, GpuHeat.hottestGpu(listOf(GpuHeat.Zone("gpuss-0", ""), GpuHeat.Zone("gpu-usr", "41000")))!!, 0f)
    }

    @Test
    fun theWholePhonesHeatStateIsAWordNotADegree() {
        assertNull(GpuHeat.statusLevel(-1))
        assertEquals(0, GpuHeat.statusLevel(0))
        assertEquals(1, GpuHeat.statusLevel(1))
        assertEquals(2, GpuHeat.statusLevel(2))
        assertEquals(3, GpuHeat.statusLevel(3))
        assertEquals(4, GpuHeat.statusLevel(4))
        // Emergency and shutdown read as critical.
        assertEquals(4, GpuHeat.statusLevel(5))
        assertEquals(4, GpuHeat.statusLevel(6))
    }
}
