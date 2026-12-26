package com.mw2.recomp

import java.io.BufferedReader
import java.io.BufferedWriter
import java.io.File
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import okhttp3.HttpUrl.Companion.toHttpUrl
import org.json.JSONArray
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

/**
 * Two players' whole way to a real friends server and back: this app's
 * connection, the runtime's client (tests/social_host.cpp, a process for each
 * player) and the server's own executable. Runs where both are given
 * (docs/building.md): MW2_SOCIAL_SERVER is the mw2-social executable and
 * MW2_SOCIAL_HOST the social-host one.
 */
class SocialServerTest {
    @get:Rule
    val folder = TemporaryFolder()

    private class Player(host: String, title: String, network: Int, folder: File, server: String, val name: String) : SocialCore {
        private val process = ProcessBuilder(host, title, network.toString()).redirectError(ProcessBuilder.Redirect.INHERIT).start()
        private val out: BufferedWriter = process.outputStream.bufferedWriter()
        private val back: BufferedReader = process.inputStream.bufferedReader()
        private val woken = AtomicBoolean()
        private val identity = SocialIdentity.load(File(folder, "$name.key")) { null }
        val xuid get() = identity.xuid
        val client = SocialClient(server.toHttpUrl(), { identity }, name, typed = true, this, firstWaitMs = 50)

        @Synchronized
        fun say(vararg parts: String): String {
            out.write(parts.joinToString("\t"))
            out.write("\n")
            out.flush()
            return checkNotNull(back.readLine()) { "$name's client has died" }
        }

        override fun connecting(why: String) { say("connecting", why) }
        override fun off() { say("off") }
        override fun heard(message: String) = say("heard", message) == "yes"
        override fun answered(id: Int, status: Int, body: String) { say("answered", id.toString(), status.toString(), body) }
        override fun wake() = woken.set(true)

        // The process does one thing at a time: a long wait there would keep the test's own questions out.
        override fun take(waitMs: Int): SocialRequest? {
            val until = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(waitMs.toLong())
            while (System.nanoTime() < until && !woken.getAndSet(false)) {
                val line = say("take", "0")
                if (line != "none") return SocialRequest.read(line.removePrefix("request\t"))
                Thread.sleep(5)
            }
            return null
        }

        fun act(verb: String, argument: String = "") = assertEquals("$name: $verb", "yes", say("do", verb, argument))
        fun snapshot() = JSONObject(say("snapshot"))

        /** What [name] sees, once [until] is so. */
        fun sees(what: String, until: (JSONObject) -> Boolean): JSONObject {
            val end = System.nanoTime() + TimeUnit.SECONDS.toNanos(10)
            while (true) {
                val now = snapshot()
                if (until(now)) return now
                check(System.nanoTime() < end) { "$name never saw $what: $now" }
                Thread.sleep(20)
            }
        }

        fun join(): String {
            val end = System.nanoTime() + TimeUnit.SECONDS.toNanos(10)
            while (true) {
                val session = say("nextjoin")
                if (session != "none") return session
                check(System.nanoTime() < end) { "$name was never sent to a lobby" }
                Thread.sleep(20)
            }
        }

        fun end() {
            client.stop()
            client.join(5_000)
            out.close()
            process.waitFor(5, TimeUnit.SECONDS)
        }
    }

    private lateinit var server: Process
    private var address = ""
    private val players = mutableListOf<Player>()

    private fun given(name: String) = System.getenv(name).orEmpty()

    @Before
    fun aServer() {
        assumeTrue("no friends server given", given("MW2_SOCIAL_SERVER").isNotEmpty() && given("MW2_SOCIAL_HOST").isNotEmpty())
        serve(0)
    }

    private fun serve(port: Int) {
        server = ProcessBuilder(given("MW2_SOCIAL_SERVER")).redirectErrorStream(true).apply {
            environment()["MW2_SOCIAL_LISTEN"] = "127.0.0.1:$port"
            environment()["MW2_SOCIAL_AUDIENCE"] = "127.0.0.1"
            environment()["MW2_SOCIAL_DB"] = File(folder.root, "social.db").path
        }.start()
        val line = server.inputStream.bufferedReader().readLine()
        address = "http://" + Regex("listening on ([0-9.:]+)").find(line)!!.groupValues[1]
    }

    private fun hangUp() {
        server.destroy()
        assertTrue(server.waitFor(10, TimeUnit.SECONDS))
    }

    @After
    fun theEnd() {
        players.forEach { it.end() }
        if (::server.isInitialized) server.destroyForcibly()
    }

    private fun player(name: String, title: String = MW2, network: Int = 65537) =
        Player(given("MW2_SOCIAL_HOST"), title, network, folder.root, address, name).also {
            players += it
            it.client.start()
            it.sees("the server") { all -> all.getString("link") == "up" }
        }

    private fun JSONObject.with(list: String, who: Player): JSONObject? = getJSONArray(list).with(who)
    private fun JSONArray.with(who: Player) = (0 until length()).map(::getJSONObject).firstOrNull { it.getString("xuid") == who.xuid }
    private fun code(who: Player) = who.snapshot().getJSONObject("me").getString("code")

    private fun friends(one: Player, other: Player) {
        one.act("add", code(other))
        other.sees("the request") { it.with("incoming", one) != null }
        other.act("accept", one.xuid)
        one.sees("the friend") { it.with("friends", other)?.getBoolean("online") == true }
        other.sees("the friend") { it.with("friends", one)?.getBoolean("online") == true }
    }

    /** An MW2 lobby on the relay as the server takes one: the tag and the host's number there at their places in the session's 60 bytes. */
    private fun lobby(first: Int) = "80" + "%02x".format(first).repeat(23) + "4d57324f" + "0000" + "%02x".format(first).repeat(30)

    @Test
    fun aFriendIsAddedSeenPlayingJoinedAndRemoved() {
        val soap = player("Soap")
        val price = player("Price")
        assertEquals("the server has his name", "Soap", soap.snapshot().getJSONObject("me").getString("name"))
        friends(soap, price)

        price.say("map", "mp_crash")
        soap.sees("the match") { it.with("friends", price)?.optString("state") == "in_match" }
        price.say("map", "")
        price.say("joinable", lobby(0x11))
        val seen = soap.sees("the lobby") { it.with("friends", price)?.optBoolean("joinable") == true }.with("friends", price)!!
        assertEquals("lobby", seen.getString("state"))
        assertTrue(seen.getString("title").equals(MW2, ignoreCase = true))
        soap.act("join", price.xuid)
        assertEquals(lobby(0x11), soap.join())

        price.say("joinable", "")
        soap.sees("the lobby gone") { it.with("friends", price)?.optBoolean("joinable") == false }
        soap.act("remove", price.xuid)
        price.sees("the friend gone") { it.with("friends", soap) == null }
    }

    @Test
    fun aLobbyOfAnotherReleaseIsNotOffered() {
        val soap = player("Soap")
        val price = player("Price", network = 65538)
        friends(soap, price)
        price.say("joinable", lobby(0x12))
        soap.sees("another release") { it.with("friends", price)?.optBoolean("other_release") == true }
        assertEquals("no", soap.say("do", "join", price.xuid))
    }

    @Test
    fun aPartyFollowsItsLeaderFromLobbyToLobby() {
        val soap = player("Soap")
        val price = player("Price")
        friends(soap, price)
        soap.act("party_create")
        soap.sees("his party") { !it.isNull("party") }
        soap.act("party_invite", price.xuid)
        val invitation = price.sees("the invitation") { it.getJSONArray("invitations").length() == 1 }.getJSONArray("invitations").getJSONObject(0)
        assertTrue(invitation.getBoolean("party"))
        price.act("invitation_accept", invitation.getString("id"))
        for (one in players) one.sees("both in the party") { it.optJSONObject("party")?.getJSONArray("members")?.length() == 2 }

        soap.say("joinable", lobby(0x21))
        assertEquals("nobody had to press anything", lobby(0x21), price.join())
        soap.say("joinable", "")
        soap.say("joinable", lobby(0x22))
        assertEquals(lobby(0x22), price.join())

        soap.act("promote", price.xuid)
        price.sees("that he leads") { it.optJSONObject("party")?.getBoolean("leading") == true }
        price.act("kick", soap.xuid)
        soap.sees("that he is out") { it.isNull("party") }
        price.act("party_leave")
        price.sees("that he has left") { it.isNull("party") }
    }

    @Test
    fun anInvitationToALobbyBringsTheFriendThere() {
        val soap = player("Soap")
        val price = player("Price")
        friends(soap, price)
        soap.say("joinable", lobby(0x31))
        soap.sees("his own lobby") { it.getBoolean("hosting") }
        soap.act("game_invite", price.xuid)
        val invitation = price.sees("the invitation") { it.getJSONArray("invitations").length() == 1 }.getJSONArray("invitations").getJSONObject(0)
        assertTrue("he can come at once", invitation.getBoolean("joinable"))
        price.act("invitation_accept", invitation.getString("id"))
        assertEquals(lobby(0x31), price.join())
    }

    @Test
    fun theServerStartedAgainFindsItsPlayersAgain() {
        val soap = player("Soap")
        val price = player("Price")
        friends(soap, price)
        price.say("joinable", lobby(0x41))
        soap.sees("the lobby") { it.with("friends", price)?.optBoolean("joinable") == true }

        val port = address.substringAfterLast(':').toInt()
        hangUp()
        for (one in players) one.sees("that the server is gone") { it.getString("link") == "connecting" }
        assertEquals("nothing is asked of a server that is not there", "no", soap.say("do", "join", price.xuid))
        serve(port)
        // Its sign-ins are forgotten, the friends are not, and Price says again where he is.
        for (one in players) one.sees("the server") { it.getString("link") == "up" }
        soap.sees("the lobby again") { it.with("friends", price)?.optBoolean("joinable") == true }
    }

    @Test
    fun aPlayerWhoStopsIsOffline() {
        val soap = player("Soap")
        val price = player("Price")
        friends(soap, price)
        price.client.stop()
        soap.sees("him go") { it.with("friends", price)?.getBoolean("online") == false }
        assertEquals("off", price.snapshot().getString("link"))
    }

    private companion object {
        const val MW2 = "41560817"
    }
}
