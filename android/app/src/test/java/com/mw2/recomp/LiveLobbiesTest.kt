package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Test

/** What runtime/android/jni.cpp writes about the open lobbies, read back. */
class LiveLobbiesTest {
    @Test
    fun everyFieldIsRead() {
        val live = LiveLobbies.parse("2\t415608CB\ng\t415608CB\t21\t3\nl\tFFFFFFFFFFFFFFFF\t5\t12\t1\t1\tmp_terminal_cls\tГруппа · 2")
        assertEquals(LiveLobbies.LISTED, live.state)
        assertEquals("415608CB", live.title)
        assertEquals(listOf(LiveLobbies.Game("415608CB", 21, 3)), live.games)
        assertEquals(listOf(LiveLobbies.Lobby(-1, 5, 12, 1, true, "mp_terminal_cls", "Группа · 2")), live.lobbies)
        assertEquals("Terminal cls", live.lobbies[0].place)
    }

    @Test
    fun aLineThatIsNoneIsPassedOver() {
        val live = LiveLobbies.parse("2\tX\nl\t1\t5\t12\nl\tnot hex\t5\t12\t0\t0\t\t\ng\t1\tmany\t1\n\nl\t7\t1\t8\t0\t0\t\t")
        assertEquals(listOf(7L), live.lobbies.map { it.token })
        assertEquals(emptyList<LiveLobbies.Game>(), live.games)
        assertEquals("", live.lobbies[0].place)
        assertEquals(0, LiveLobbies.parse("").state)
    }
}
