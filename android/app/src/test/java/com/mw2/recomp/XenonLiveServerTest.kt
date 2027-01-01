package com.mw2.recomp

import java.io.File
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.OkHttpClient
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

private const val MW3 = 0x415608CBL

/**
 * The app's connection, gamer cards and achievements against a real friends
 * server with gamer cards. Runs where XENON_LIVE_SERVER names a xenon-live
 * executable (docs/building.md).
 */
class XenonLiveServerTest {
    @get:Rule
    val folder = TemporaryFolder()

    private lateinit var server: Process
    private var address = ""
    private val players = mutableListOf<Player>()
    private val http = SocialSession.client(OkHttpClient())

    private inner class Player(name: String, vararg earned: Pair<Int, Long>) : SocialCore {
        private val identity = SocialIdentity.load(File(folder.root, "$name.key")) { null }
        val xuid get() = identity.xuid
        val up = CountDownLatch(1)
        @Volatile var listing = listing(*earned)
        val client = SocialClient(address.toHttpUrl(), { identity }, name, typed = true, this, firstWaitMs = 50, connected = { cloud.connected() })
        val cloud: SocialCloud = SocialCloud({ client.session }, { listing }, MW3, firstWaitMs = 50)

        override fun connecting(why: String) {}
        override fun off() {}
        override fun heard(message: String): Boolean {
            if (JSONObject(message).getString("type") == "hello") up.countDown()
            return true
        }
        override fun answered(id: Int, status: Int, body: String) {}
        override fun wake() {}
        override fun take(waitMs: Int): SocialRequest? { Thread.sleep(10); return null }

        fun asks(method: String, path: String, body: String = ""): String {
            val answer = client.session.call(http, method, path, body)
            assertTrue("$method $path: ${answer.status} ${answer.body}", answer.good)
            return answer.body
        }
    }

    private fun listing(vararg earned: Pair<Int, Long>): Achievements.Listing {
        val at = earned.toMap()
        return Achievements.Listing((1..40).map { Achievements.Achievement(it, 10, false, "Name $it", "Did", "Do", File("$it.png"), at[it]) })
    }

    private fun player(name: String, vararg earned: Pair<Int, Long>) = Player(name, *earned).also {
        players += it
        it.client.start()
        assertTrue("$name is connected", it.up.await(10, TimeUnit.SECONDS))
    }

    private fun until(what: String, yes: () -> Boolean) {
        val end = System.nanoTime() + TimeUnit.SECONDS.toNanos(10)
        while (!yes()) {
            assertTrue(what, System.nanoTime() < end)
            Thread.sleep(10)
        }
    }

    @Before
    fun aServer() {
        val program = System.getenv("XENON_LIVE_SERVER").orEmpty()
        assumeTrue("no xenon-live given", program.isNotEmpty())
        server = ProcessBuilder(program).redirectErrorStream(true).apply {
            environment()["XENON_LIVE_LISTEN"] = "127.0.0.1:0"
            environment()["XENON_LIVE_AUDIENCE"] = "127.0.0.1"
            environment()["XENON_LIVE_DB"] = File(folder.root, "live.db").path
            // Only its own sign-in: the app has to find that out.
            environment()["XENON_LIVE_MW2_AUTH"] = "0"
        }.start()
        val line = server.inputStream.bufferedReader().readLine()
        address = "http://" + Regex("listening on ([0-9.:]+)").find(line)!!.groupValues[1]
    }

    @After
    fun theEnd() {
        players.forEach { it.cloud.stop(); it.client.stop(); it.client.join(5_000) }
        if (::server.isInitialized) {
            server.destroy()
            if (!server.waitFor(10, TimeUnit.SECONDS)) server.destroyForcibly().waitFor()
        }
    }

    @Test
    fun cardsAchievementsAndPlayersMetGoThereAndBack() {
        val soap = player("Soap", *(1..35).map { it to 1_798_600_000_000L + it * 1000 }.toTypedArray())
        val price = player("Price", 1 to 1_798_700_000_000L, 40 to 1_798_700_001_000L)
        until("both batches count") { soap.cloud.mine?.gamerscore == 350L }
        until("the other's too") { price.cloud.mine?.gamerscore == 20L }
        assertEquals("Soap", soap.cloud.mine!!.name)
        assertEquals("415608cb", soap.cloud.mine!!.games.single().title)

        soap.listing = listing(*(1..36).map { it to 1_798_600_000_000L + it * 1000 }.toTypedArray())
        soap.cloud.sync()
        until("the new one") { soap.cloud.mine?.gamerscore == 360L }

        price.cloud.change(motto = "Bravo\nSix \uD83D\uDE00", bio = "")
        until("the motto") { price.cloud.mine?.motto == "Bravo Six \uD83D\uDE00" }
        assertNull(price.cloud.failure())

        soap.asks("POST", "v1/friends/request", """{"xuid":"${price.xuid}"}""")
        price.asks("POST", "v1/friends/accept", """{"xuid":"${soap.xuid}"}""")
        soap.cloud.loadCard(price.xuid)
        until("the friend's card") { soap.cloud.card(price.xuid) != null }
        soap.cloud.card(price.xuid)!!.let {
            assertEquals(listOf("Price", "Bravo Six \uD83D\uDE00", 20L, true), listOf(it.name, it.motto, it.gamerscore, it.online))
        }

        soap.cloud.loadComparison(price.xuid)
        until("the comparison") { soap.cloud.comparison(price.xuid) != null }
        val both = soap.cloud.comparison(price.xuid)!!.value!!
        assertEquals(listOf(36, 2, 40), listOf(both.mine.unlocked, both.theirs.unlocked, both.total))
        assertEquals("every one of the game's, once", (1..40).toSet(), both.achievements.map { it.id }.toSet())
        assertEquals(40, both.achievements.size)
        val first = both.achievements.single { it.id == 1 }
        assertEquals(listOf("Name 1", 1_798_600_001_000L, 1_798_700_000_000L), listOf(first.name, first.mine, first.theirs))

        soap.asks("POST", "v1/recent-players", """{"title_id":"415608cb","xuids":["${price.xuid}"]}""")
        soap.cloud.loadRecent()
        until("the players met") { soap.cloud.recent?.value?.isNotEmpty() == true }
        val met = soap.cloud.recent!!.value!!.single()
        assertEquals(listOf("Price", true, "415608cb"), listOf(met.name, met.friend, met.title))
    }
}
