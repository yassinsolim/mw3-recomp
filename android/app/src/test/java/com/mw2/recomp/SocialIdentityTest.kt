package com.mw2.recomp

import java.io.File
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

/** The key that is the player: losing it, or taking a broken one for it, loses his friends. */
class SocialIdentityTest {
    @get:Rule
    val folder = TemporaryFolder()

    private fun file(name: String) = File(folder.root, "$name/key")
    private fun new(name: String) = SocialIdentity.load(file(name)) { null }

    @Test
    fun aPlayerIsTheSameTheNextTime() {
        val first = new("mw2")
        val next = SocialIdentity.load(file("mw2")) { error("the game's own key comes first") }
        assertEquals(first.publicKey, next.publicKey)
        assertEquals(first.xuid, next.xuid)
        assertTrue(first.xuid, Regex("0009[0-9a-f]{12}").matches(first.xuid))
        assertTrue(first.publicKey, Regex("04[0-9a-f]{128}").matches(first.publicKey))
    }

    @Test
    fun anotherGameOnTheDeviceIsTheSamePlayer() {
        val first = new("mw2")
        val other = SocialIdentity.load(file("mw3")) { file("mw2").readBytes() }
        assertEquals(first.xuid, other.xuid)
        assertArrayEquals("kept, for when the first game is gone", file("mw2").readBytes(), file("mw3").readBytes())
    }

    @Test
    fun whatIsNoKeyIsNotTakenForOne() {
        for (garbage in listOf("", "\n", "AAAA\nAAAA\n", "not base64 at all")) {
            file("broken").parentFile!!.mkdirs()
            file("broken").writeText(garbage)
            val player = SocialIdentity.load(file("broken")) { garbage.toByteArray() }
            assertEquals("the new one is kept", player.xuid, new("broken").xuid)
            assertEquals("what was there is put aside", garbage, File(file("broken").path + ".unreadable").readText())
        }
    }

    @Test
    fun noKeyIsMadeWhileAnotherGameMayHaveOne() {
        val asked = runCatching { SocialIdentity.load(file("mw3")) { throw java.io.IOException("being updated") } }
        assertTrue(asked.isFailure)
        assertTrue("nothing is kept", !file("mw3").exists())
    }

    @Test
    fun twoPlayersAreTwo() = assertNotEquals(new("a").xuid, new("b").xuid)
}
