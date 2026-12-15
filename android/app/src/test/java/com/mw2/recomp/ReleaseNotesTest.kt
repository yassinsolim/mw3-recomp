package com.mw2.recomp

import com.mw2.recomp.ReleaseNotes.Kind
import com.mw2.recomp.ReleaseNotes.Line
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * ReleaseNotes.read on notes in the forms the releases have had (plain lines
 * with hyphen lists under plain titles) and in the Markdown a later one may
 * be written in.
 */
class ReleaseNotesTest {
    @Test
    fun aPlainListUnderATitle() {
        val notes = "How to get it\n- Your own disc.\n- A PC.\n\nNever share it. Really.\n"
        assertEquals(
            listOf(
                Line(Kind.HEADING, "How to get it"),
                Line(Kind.BULLET, "Your own disc."),
                Line(Kind.BULLET, "A PC."),
                Line(Kind.GAP, ""),
                Line(Kind.TEXT, "Never share it. Really."),
            ),
            ReleaseNotes.read(notes),
        )
    }

    @Test
    fun aSentenceBeforeAListIsNotItsTitle() {
        val lines = ReleaseNotes.read("This release mends two things.\n- One.\n- Two.")
        assertEquals(Kind.TEXT, lines[0].kind)
    }

    @Test
    fun markdownSignsAreTakenOut() {
        val notes = "## What's new\r\n\r\n* **Online**: uses `MW2_NAME` and [the relay](https://example.org/x).\r\n" +
            "  - nested, with *stress* and a file_name_kept and 2 * 3 * 4\r\n" +
            "---\r\n\r\n\r\nRun setup\\setup.cmd \\*once\\*.\r\nAPK versionCode: 106\r\n"
        assertEquals(
            listOf(
                Line(Kind.HEADING, "What's new"),
                Line(Kind.GAP, ""),
                Line(Kind.BULLET, "Online: uses MW2_NAME and the relay."),
                Line(Kind.BULLET, "nested, with stress and a file_name_kept and 2 * 3 * 4", 1),
                Line(Kind.GAP, ""),
                Line(Kind.TEXT, "Run setup\\setup.cmd *once*."),
            ),
            ReleaseNotes.read(notes),
        )
    }

    @Test
    fun theRelaysAddressIsReadAndNotShown() {
        val notes = "What's new\n- Faster.\n\nRelay address: 129.146.70.100\r\nAPK versionCode: 120\n"
        assertEquals("129.146.70.100", ReleaseNotes.relayAddress(notes))
        assertTrue(ReleaseNotes.read(notes).none { it.text.contains("Relay address") })
        assertEquals(null, ReleaseNotes.relayAddress("No address here.\n- Relay address: 129.146.70.100"))
        assertEquals(null, ReleaseNotes.relayAddress("Relay address: 300.1.1.1"))
        assertEquals(null, ReleaseNotes.relayAddress("Relay address: mw3.yassin.app"))
        assertEquals("203.0.113.7", ReleaseNotes.relayAddress("Relay address: 300.1.1.1\nRelay address: 203.0.113.7"))
    }

    @Test
    fun aRelayAddressThatNamesNoOneHostIsNotTaken() {
        // The review of #21: a broadcast or "this network" address would have been taken as where the relay is, and
        // a loopback would send a player's Hello to whatever on his own phone listens there.
        val noOneHost = listOf(
            "0.0.0.0", "0.1.2.3", "127.0.0.1", "127.0.0.2", "224.0.0.1", "239.255.255.250", "240.0.0.1", "255.255.255.255",
        )
        for (address in noOneHost) {
            assertEquals(address, null, ReleaseNotes.relayAddress("Relay address: $address"))
        }
        assertEquals("10.0.0.2", ReleaseNotes.relayAddress("Relay address: 10.0.0.2"))
        assertEquals("126.255.255.254", ReleaseNotes.relayAddress("Relay address: 126.255.255.254"))
        assertEquals("128.0.0.1", ReleaseNotes.relayAddress("Relay address: 128.0.0.1"))
        assertEquals("223.255.255.254", ReleaseNotes.relayAddress("Relay address: 223.255.255.254"))
        // A first line that names no host gives way to a later one that does.
        assertEquals("203.0.113.7", ReleaseNotes.relayAddress("Relay address: 255.255.255.255\nRelay address: 203.0.113.7"))
    }

    @Test
    fun longNotesEndAtAWholeLine() {
        val lines = ReleaseNotes.read((1..2000).joinToString("\n") { "- line number $it" })
        assertEquals("\u2026", lines.last().text)
        assertTrue(lines[lines.size - 2].text.matches(Regex("line number \\d+")))
        assertTrue(lines.sumOf { it.text.length } < ReleaseNotes.LONGEST)
    }
}
