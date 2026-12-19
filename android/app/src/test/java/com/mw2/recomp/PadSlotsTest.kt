package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class PadSlotsTest {

    private fun pad(id: Int, descriptor: String, builtIn: Boolean = false) =
        PadSlots.Device(id, descriptor, descriptor, builtIn)

    @Test
    fun builtInPadIsTheFirstControllerWithTheTouchControls() {
        val slots = PadSlots()
        assertEquals(0 to true, slots.take(pad(5, "thor-pad", builtIn = true)))
        // The Thor shows its pad as two devices; both are the first controller.
        assertEquals(0 to false, slots.take(pad(9, "thor-keys", builtIn = true)))
    }

    @Test
    fun oneBluetoothPadIsTheFirstController() {
        val slots = PadSlots()
        assertEquals(0 to true, slots.take(pad(12, "8bitdo")))
        assertEquals(0, slots.slotOf(12))
    }

    @Test
    fun aBuiltInPadAndOneBluetoothPadAreBothTheFirstController() {
        val slots = PadSlots()
        assertEquals(0 to true, slots.take(pad(5, "thor-pad", builtIn = true)))
        assertEquals(0 to false, slots.take(pad(12, "8bitdo")))
    }

    @Test
    fun bluetoothPadBackUnderANewIdKeepsItsSlot() {
        val slots = PadSlots()
        slots.take(pad(12, "8bitdo"))
        val gone = slots.remove(12)!!
        assertEquals(0, gone.slot)
        assertTrue(gone.slotEmpty)
        assertEquals(0 to true, slots.take(pad(31, "8bitdo")))
    }

    @Test
    fun aRemovalMissedIsFoundWhenTheNewIdPresses() {
        val slots = PadSlots()
        slots.take(pad(12, "8bitdo"))
        // GamepadInput.slotFor drops what is no longer listed before giving a slot.
        val gone = slots.keepOnly(setOf(31))
        assertEquals(listOf(12), gone.map { it.device.id })
        assertEquals(0 to true, slots.take(pad(31, "8bitdo")))
    }

    @Test
    fun theSecondPlayerOfSplitScreenKeepsTheSecondSlotOnReconnecting() {
        val slots = PadSlots()
        assertEquals(0 to true, slots.take(pad(12, "first")))
        assertEquals(1 to true, slots.take(pad(13, "second")))
        slots.remove(13)
        assertEquals(1 to true, slots.take(pad(40, "second")))
        assertEquals(0, slots.slotOf(12))
    }

    @Test
    fun twoPadsAreTwoPlayers() {
        val slots = PadSlots()
        assertEquals(0 to true, slots.take(pad(12, "first")))
        assertEquals(1 to true, slots.take(pad(13, "second")))
        // The first goes: its slot is free for the next pad pressed, the second stays where it is.
        assertTrue(slots.remove(12)!!.slotEmpty)
        assertEquals(1, slots.slotOf(13))
        assertEquals(0 to true, slots.take(pad(14, "third")))
    }

    @Test
    fun twoPadsBesideABuiltInOne() {
        val slots = PadSlots()
        slots.take(pad(5, "thor-pad", builtIn = true))
        assertEquals(0 to false, slots.take(pad(12, "first")))
        assertEquals(1 to true, slots.take(pad(13, "second")))
        // The external pad on slot 0 goes; the built-in one is still there.
        assertFalse(slots.remove(12)!!.slotEmpty)
    }

    @Test
    fun fivePadsLeaveTheFifthWithoutASlot() {
        val slots = PadSlots()
        for (i in 0 until 4) assertEquals(i, slots.take(pad(i, "pad$i"))!!.first)
        assertNull(slots.take(pad(4, "pad4")))
    }

    @Test
    fun aDeviceThatIsNotAPadTakesNoSlot() {
        val keyboard = 0x00000101
        val mouse = 0x00002002
        val stylus = 0x00004002
        val touchscreen = 0x00001002
        assertFalse(PadSlots.isPad(false, keyboard, hasButtonA = false, hasStick = false))
        assertFalse(PadSlots.isPad(false, mouse, hasButtonA = false, hasStick = false))
        assertFalse(PadSlots.isPad(false, stylus or touchscreen, hasButtonA = false, hasStick = false))
        // A keyboard that Android marks as having gamepad keys, with no A button or stick.
        assertFalse(PadSlots.isPad(false, keyboard or PadSlots.SOURCE_GAMEPAD, hasButtonA = false, hasStick = false))
        // The system's virtual devices (adb's `input`) are not a player's pad.
        assertFalse(PadSlots.isPad(true, PadSlots.SOURCE_GAMEPAD, hasButtonA = true, hasStick = false))

        assertTrue(PadSlots.isPad(false, PadSlots.SOURCE_GAMEPAD or PadSlots.SOURCE_JOYSTICK, hasButtonA = true, hasStick = true))
        assertTrue(PadSlots.isPad(false, PadSlots.SOURCE_JOYSTICK, hasButtonA = false, hasStick = true))
    }

    @Test
    fun aReportSaysWhyADeviceIsNotTakenAsAController() {
        val keyboard = 0x00000101
        val dpad = 0x00000201
        // A pad in a keyboard mode: its arrows reach the app's menu as D-pad keys and the game takes nothing.
        // Android does not call it a pad, so its name stays out of the report, as a keyboard's or a headset's does.
        assertEquals(
            "3537:1041 external, sources dpad+keyboard (0x301): " +
                "not taken as a controller (Android reports no gamepad or joystick)",
            PadSlots.reportLine("X5 Lite", 0x3537, 0x1041, true, false, keyboard or dpad, hasButtonA = false, joystickAxes = emptyList()),
        )
        // A pad's name cannot break the line: no quote, no line break, and no more than 48 characters of it.
        assertEquals(
            "\"A B  C\" 0001:0002 external, sources gamepad (0x401): taken as a controller, no joystick axes",
            PadSlots.reportLine(" A\"B\r\nC ", 1, 2, true, false, PadSlots.SOURCE_GAMEPAD, hasButtonA = true, joystickAxes = emptyList()),
        )
        assertEquals(
            "\"" + "n".repeat(48) + "\" 0001:0002 external, sources gamepad (0x401): taken as a controller, no joystick axes",
            PadSlots.reportLine("n".repeat(80), 1, 2, true, false, PadSlots.SOURCE_GAMEPAD, hasButtonA = true, joystickAxes = emptyList()),
        )
        assertEquals(
            "\"Pad\" 045e:02e0 external, sources gamepad+joystick+dpad+keyboard (0x1000711): taken as a controller, " +
                "joystick axes X Y Z RZ HAT_X HAT_Y",
            PadSlots.reportLine(
                "Pad", 0x045e, 0x02e0, true, false,
                PadSlots.SOURCE_GAMEPAD or PadSlots.SOURCE_JOYSTICK or keyboard or dpad, hasButtonA = true,
                joystickAxes = listOf("X", "Y", "Z", "RZ", "HAT_X", "HAT_Y"),
            ),
        )
        // Buttons and no stick the game could read: taken for its A button, and the line shows the sticks are missing.
        assertEquals(
            "\"Pad\" 045e:02e0 external, sources gamepad (0x401): taken as a controller, no joystick axes",
            PadSlots.reportLine("Pad", 0x045e, 0x02e0, true, false, PadSlots.SOURCE_GAMEPAD, hasButtonA = true, joystickAxes = emptyList()),
        )
        // A joystick with a hat alone is not a stick: X is what makes one.
        assertEquals(
            "\"Hat\" 0001:0002 external, sources joystick (0x1000010): not taken as a controller (no A button and no stick), " +
                "joystick axes HAT_X HAT_Y",
            PadSlots.reportLine("Hat", 1, 2, true, false, PadSlots.SOURCE_JOYSTICK, hasButtonA = false, joystickAxes = listOf("HAT_X", "HAT_Y")),
        )
        assertEquals(
            "\"uinput\" 0000:0000 internal, sources gamepad (0x401): not taken as a controller (a virtual device), no joystick axes",
            PadSlots.reportLine("uinput", 0, 0, false, true, PadSlots.SOURCE_GAMEPAD, hasButtonA = true, joystickAxes = emptyList()),
        )
        assertEquals("no A button and no stick", PadSlots.whyNotPad(false, PadSlots.SOURCE_GAMEPAD, false, false))
    }

    @Test
    fun aReportLeavesOutThePhonesOwnDevicesThatAreNotPads() {
        assertFalse(PadSlots.reported(external = false, sources = 0x00001002))            // the touchscreen
        assertFalse(PadSlots.reported(external = false, sources = 0x00000101))            // the volume keys
        assertTrue(PadSlots.reported(external = true, sources = 0x00000101))              // a pad in a keyboard mode
        assertTrue(PadSlots.reported(external = false, sources = PadSlots.SOURCE_GAMEPAD)) // a handheld's own pad
    }

    @Test
    fun aReportNamesOnlyTheAccessibilityServicesThatAskForInput() {
        assertEquals("no accessibility service is on", PadSlots.accessibilityLine(emptyList(), 0, false))
        assertEquals("1 on, none asks for key presses or motion events", PadSlots.accessibilityLine(emptyList(), 1, false))
        assertNull(PadSlots.accessibilityAsks("a/.Reader", keys = false, motionSources = 0))
        val keys = PadSlots.accessibilityAsks("a/.Keys", keys = true, motionSources = 0)
        val sticks = PadSlots.accessibilityAsks("b/.Mapper", keys = true, motionSources = PadSlots.SOURCE_JOYSTICK)
        assertEquals(
            "3 on, asking for input before the app: a/.Keys (key presses), " +
                "b/.Mapper (key presses, motion events of sources 0x1000010); touch exploration is on",
            PadSlots.accessibilityLine(listOfNotNull(keys, sticks), 1, true),
        )
    }

    @Test
    fun removingADeviceWithoutASlotChangesNothing() {
        val slots = PadSlots()
        slots.take(pad(12, "first"))
        assertNull(slots.remove(99))
        assertEquals(0, slots.slotOf(12))
    }
}
