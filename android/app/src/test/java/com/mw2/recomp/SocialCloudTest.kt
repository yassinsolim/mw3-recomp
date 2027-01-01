package com.mw2.recomp

import android.content.Context
import android.widget.FrameLayout
import java.io.File
import java.util.Locale
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.atomic.AtomicInteger
import okhttp3.mockwebserver.Dispatcher
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.RecordedRequest
import org.json.JSONArray
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * Gamer cards, the achievements sent and compared, and the players met,
 * against a server that answers as xenon-live's PROTOCOL.md says, and against
 * one that is mw2-social and knows none of it. The real server is
 * XenonLiveServerTest's.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class SocialCloudTest {
    @get:Rule
    val folder = TemporaryFolder()

    private val context: Context = RuntimeEnvironment.getApplication()
    private val me = "0009aaaaaaaaaaaa"
    private val price = "0009bbbbbbbbbbbb"
    private val server = MockWebServer()
    private val requests = CopyOnWriteArrayList<Pair<String, String>>()

    /** False: mw2-social, which answers every path it does not know like this. */
    @Volatile private var modern = true
    @Volatile private var missing = 404
    private val failing = AtomicInteger()
    private var motto = "Stay frosty"
    private val stored = sortedMapOf<Int, Long>()
    private var met = JSONArray()

    private fun json(body: Any) = MockResponse().setHeader("Content-Type", "application/json").setBody(body.toString())

    private fun card(xuid: String, name: String, motto: String, gamerscore: Int) = JSONObject(
        """{"xuid":"$xuid","gamertag":"$name","friend_code":"CCCC-DDDD","online":true,"status":"online","avatar_id":7,
            "presence":{"title_id":"41560817","network_version":1,"state":"lobby","rich_presence":"","joinable":false,"xsession_info":null},
            "motto":"$motto","bio":"","zone":"recreation","created_at":null,"gamerscore":$gamerscore,"is_friend":true,
            "recent_games":[{"title_id":"415608cb","title_name":null,"last_played_at":1798600500,"unlocked_count":2,"gamerscore":30},
                            {"title_id":"58455042","title_name":"Example Racer","last_played_at":1798600400,"unlocked_count":1,"gamerscore":1220}]}""",
    )

    private inner class Server : Dispatcher() {
        @Synchronized
        override fun dispatch(request: RecordedRequest): MockResponse {
            val what = "${request.method} ${request.path!!.removePrefix("/social/v1/")}"
            val body = request.body.readUtf8()
            requests += what to body
            if (what == "POST auth/challenge") return json("""{"nonce":"n1","expires_in_s":60}""")
            if (what == "POST auth/verify") return json("""{"token":"t1","expires_in_s":86400,"gamertag":"Soap","new":false}""")
            if (!modern) return MockResponse().setResponseCode(missing)
            if (failing.getAndUpdate { maxOf(0, it - 1) } > 0) return MockResponse().setResponseCode(503)
            return when (what) {
                "GET profile" -> json(card(me, "Soap", motto, 1250))
                "PATCH profile" -> {
                    val said = JSONObject(body).getString("motto")
                    if (said == "refused") return json("""{"error":{"code":"bad_text","message":""}}""").setResponseCode(400)
                    motto = said
                    json(card(me, "Soap", motto, 1250))
                }
                "GET profiles/$price" -> json(card(price, "Price", "Bravo Six", 990))
                "GET recent-players" -> json(JSONObject().put("players", met))
                "GET achievements/415608cb" -> json(
                    JSONObject().put("achievements", JSONArray(stored.map { JSONObject().put("id", it.key).put("unlocked", true) })),
                )
                "POST achievements/unlock" -> {
                    for (i in 0 until JSONArray(body).length()) JSONArray(body).getJSONObject(i).let { stored[it.getInt("id")] = it.optLong("unlocked_at", 99) }
                    json("""{"results":[],"gamerscore":1250}""")
                }
                "GET achievements/415608cb/compare/$price" -> json(COMPARED)
                else -> MockResponse().setResponseCode(404)
            }
        }
    }

    private fun achievement(id: Int, earnedAt: Long?, secret: Boolean = false, gamerscore: Int = 10) =
        Achievements.Achievement(id, gamerscore, secret, "Name $id", "Did $id", "Do $id", File("$id.png"), earnedAt)

    /** 1 and 2 are earned, 2 at a time nobody knows; 3 is a secret, and 5 one the server has not heard of. */
    private var listing: Achievements.Listing? = Achievements.Listing(
        listOf(achievement(1, 1_798_600_000_500), achievement(2, 0, gamerscore = 20), achievement(3, null, secret = true), achievement(4, null), achievement(5, null)),
    )

    private val clouds = mutableListOf<SocialCloud>()
    private var changes = 0

    private fun cloud(): SocialCloud {
        val identity = SocialIdentity.load(File(folder.root, "key")) { null }
        val session = SocialSession(server.url("/social"), { identity }, "Soap", typed = true)
        return SocialCloud({ session }, { listing }, 0x415608CB, firstWaitMs = 20).also { clouds += it }
    }

    @Before
    fun aServer() {
        server.dispatcher = Server()
        server.start()
    }

    @After
    fun theEnd() {
        clouds.forEach { it.stop() }
        server.shutdown()
    }

    private fun until(what: String, yes: () -> Boolean) {
        val end = System.nanoTime() + 10_000_000_000
        while (!yes()) {
            assertTrue(what, System.nanoTime() < end)
            Thread.sleep(5)
        }
    }

    private fun count(what: String) = requests.count { it.first == what }
    private val sent get() = requests.filter { it.first == "POST achievements/unlock" }.map { JSONArray(it.second) }
    private fun JSONArray.ids() = List(length()) { getJSONObject(it).getInt("id") }

    // ---- achievements -------------------------------------------------------

    @Test
    fun whatWasEarnedIsSentOnceAndWithItsTime() {
        val cloud = cloud()
        cloud.connected()
        until("they are sent") { stored.size == 2 }
        val first = sent.single().getJSONObject(0)
        assertEquals("415608cb", first.getString("title_id"))
        assertEquals("seconds", 1_798_600_000L, first.getLong("unlocked_at"))
        assertEquals(20, sent.single().getJSONObject(1).getInt("gamerscore"))
        assertTrue("no time is not 1970", sent.single().getJSONObject(1).isNull("unlocked_at"))

        listing = Achievements.Listing(listing!!.achievements.map { if (it.id == 4) achievement(4, 1_798_600_100_000) else it })
        cloud.sync()
        until("the new one is sent") { stored.size == 3 }
        cloud.sync()
        cloud.connected()
        val asked = count("GET achievements/415608cb")
        until("and the server asked again") { count("GET achievements/415608cb") > asked || count("GET achievements/415608cb") == 2 }
        cloud.loadRecent()
        until("all of it is done") { cloud.recent != null }
        assertEquals(listOf(listOf(1, 2), listOf(4)), sent.map { it.ids() })
    }

    @Test
    fun whatTheServerHasIsNotSent() {
        stored[1] = 5
        cloud().connected()
        until("the other is sent") { stored.size == 2 }
        assertEquals(listOf(2), sent.single().ids())
    }

    @Test
    fun aHundredAreSentInTheServersBatches() {
        listing = Achievements.Listing((1..70).map { achievement(it, 1_798_600_000_000) })
        cloud().connected()
        until("all are there") { stored.size == 70 }
        assertEquals(listOf(32, 32, 6), sent.map { it.length() })
    }

    @Test
    fun aServerThatIsBusyGetsThemLater() {
        failing.set(3)
        cloud().sync()
        until("they arrive") { stored.size == 2 }
    }

    // ---- a server without any of it --------------------------------------------

    @Test
    fun theFirstServerIsAskedOnceAndNothingIsSaid() {
        for (answer in listOf(404, 501)) {
            requests.clear()
            modern = false
            missing = answer
            val cloud = cloud()
            val said = mutableListOf<String>()
            val pages = pages(cloud, said)
            cloud.connected()
            until("it was asked") { count("GET profile") == 1 && cloud.version > 0 }
            pages.open()
            press("Price")
            cloud.sync()
            cloud.loadComparison(price)
            Thread.sleep(200)
            pages.tick()

            assertEquals("$answer", listOf("POST auth/challenge", "POST auth/verify", "GET profile"), requests.map { it.first })
            assertNull(cloud.mine)
            assertEquals(emptyList<String>(), said)
            val before = labels
            menu.close()
            menu.open(GameMenu.Page("", emptyList()))
            pages(null, said).open()
            press("Price")
            assertEquals("the page is the one without any of this", labels, before)
            menu.close()
            menu.open(GameMenu.Page("", emptyList()))

            modern = true
            stored.clear()
            cloud.connected()
            until("the server was replaced, and the next connection finds it") { stored.size == 2 && cloud.mine != null }
        }
    }

    // ---- the pages ---------------------------------------------------------------

    private inner class Game : SocialGame {
        val acts = mutableListOf<Pair<String, String>>()
        override fun snapshot() = JSONObject(
            """{"link":"up","why":"","follow":true,"hosting":false,"me":{"xuid":"$me","name":"Soap","code":"AAAA-BBBB"},
               "friends":[{"xuid":"$price","name":"Price","code":"CCCC-DDDD","online":true}],"incoming":[],"outgoing":[],"blocked":[],
               "party":null,"invitations":[]}""",
        )
        override fun version() = 1L
        override fun notice(): String? = null
        override fun act(verb: String, argument: String): Boolean { acts += verb to argument; return true }
        override fun lobbyCode(renew: Boolean) = ""
        override fun joinLobby(code: String) = false
        override fun lobbySearch() = 0
        override fun browseLobbies() {}
        override fun liveLobbies() = ""
        override fun enterLobby(token: Long) = false
        override fun enterState() = 0
    }

    private val game = Game()
    private val menu = GameMenu(context, FrameLayout(context)) {}.apply { open(GameMenu.Page("", emptyList())) }
    private var typed = ""
    private fun pages(cloud: SocialCloud?, said: MutableList<String> = mutableListOf()) =
        SocialPages(context, menu, game, { _, _, _ -> }, { said += it }, cloud) { _, _, _, then -> then(typed) }

    private fun text(id: Int, vararg with: Any) = context.getString(id, *with)
    private val rows get() = menu.current!!.rows
    private val labels get() = rows.map { it.label }
    private fun press(label: String) = rows.filterIsInstance<GameMenu.Entry>().first { it.label == label }.run()
    private fun info(label: String) = rows.filterIsInstance<GameMenu.Info>().first { it.label == label }

    @Test
    fun theOwnCardIsReadAndItsMottoChanged() {
        val cloud = cloud()
        val said = mutableListOf<String>()
        val pages = pages(cloud, said)
        pages.open()
        until("the card's row appears") { pages.tick(); text(R.string.card_title) in labels }
        press(text(R.string.card_title))
        assertEquals("Soap", menu.current!!.title)
        assertEquals(text(R.string.social_in_lobby, text(R.string.game_mw2)), labels.first())
        assertEquals("1,250G", info(text(R.string.card_gamerscore)).trailing)
        assertEquals("the games by this app's names", "30G", info(text(R.string.game_mw3)).trailing)
        assertEquals("and the server's for others", text(R.string.card_unlocked, 1), info("Example Racer").detail)

        typed = "Ramirez,\ndo \u202Eeverything"
        press(text(R.string.card_motto))
        until("it is changed") { pages.tick(); rows.filterIsInstance<GameMenu.Entry>().first().value == "Ramirez, do everything" }
        assertEquals("only what was changed", setOf("motto"), JSONObject(requests.last { it.first == "PATCH profile" }.second).keys().asSequence().toSet())

        typed = "refused"
        press(text(R.string.card_motto))
        until("the player is told") { pages.tick(); said.isNotEmpty() }
        assertEquals(listOf(text(R.string.social_failed)), said)
        assertEquals("Ramirez, do everything", cloud.mine!!.motto)
    }

    @Test
    fun aFriendsCardComparesTheAchievements() {
        val pages = pages(cloud())
        pages.open()
        press("Price")
        until("his card appears") { pages.tick(); "Bravo Six" in labels }
        assertEquals("990G", info(text(R.string.card_gamerscore)).trailing)
        press(text(R.string.compare_title))
        until("they are compared") { pages.tick(); text(R.string.compare_you) in labels }

        assertEquals(text(R.string.compare_count, 2, 5), info(text(R.string.compare_you)).detail)
        assertEquals("30G", info(text(R.string.compare_you)).trailing)
        assertEquals("25G", info("Price").trailing)
        val secret = text(R.string.achievement_secret)
        assertEquals("the newest first, then what neither has", listOf(text(R.string.compare_you), "Price", "Name 1", secret, "Name 2", "Name 4", "Name 5"), labels)
        val date = { s: Long -> Achievements.dateText(s * 1000, Locale.US) }
        assertEquals("Did 1\n\u2713 ${text(R.string.compare_you)} \u00b7 ${date(300)}\n\u2713 Price \u00b7 ${date(100)}", info("Name 1").detail)
        assertEquals("his does not tell the secret", "${text(R.string.achievement_secret_hint)}\n\u2013 ${text(R.string.compare_you)}\n\u2713 Price \u00b7 ${date(250)}", info(secret).detail)
        assertNull(info(secret).icon)
        assertNotNull(info("Name 1").icon)
        assertTrue(info("Name 4").dimmed && !info("Name 2").dimmed)
    }

    @Test
    fun aPlayerMetIsAskedWithOnePress() {
        met = JSONArray(
            """[{"xuid":"0009cccccccccccc","gamertag":"Ghost","friend_code":"EEEE-FFFF","online":false,"avatar_id":0,"presence":null,
                 "gamerscore":5,"is_friend":false,"title_id":"415608cb","title_name":null,"met_at":1798600000},
                {"xuid":"$price","gamertag":"Price","friend_code":"CCCC-DDDD","online":true,"avatar_id":0,"presence":null,
                 "gamerscore":5,"is_friend":true,"title_id":"41560817","title_name":null,"met_at":1798500000}]""",
        )
        val pages = pages(cloud())
        pages.open()
        until("the list is offered") { pages.tick(); text(R.string.recent_title) in labels }
        press(text(R.string.recent_title))
        assertEquals("a friend is not asked again", listOf(text(R.string.recent_add, "Ghost"), "Price"), labels)
        press(text(R.string.recent_add, "Ghost"))
        assertEquals(listOf("add" to "EEEE-FFFF"), game.acts)
    }

    @Test
    fun noListIsOfferedWhereNobodyWasMet() {
        val cloud = cloud()
        val pages = pages(cloud)
        pages.open()
        until("asked") { cloud.recent != null }
        pages.tick()
        assertTrue(text(R.string.card_title) in labels)
        assertTrue(text(R.string.recent_title) !in labels)
    }

    @Test
    fun aTextIsCutWhereTheServerCountsItsCharacters() {
        assertEquals("\uD83D\uDE00".repeat(64), SocialCloud.clean("\uD83D\uDE00".repeat(70), 64))
    }

    private companion object {
        /** Of a title the server has no list of: only what either has earned, and no names. */
        const val COMPARED = """{"title_id":"415608cb","title_name":null,"total_count":null,"total_gamerscore":null,
            "me":{"unlocked_count":2,"gamerscore":30},"other":{"unlocked_count":2,"gamerscore":25},
            "achievements":[{"id":1,"name":null,"description":null,"gamerscore":10,"me":300,"other":100},
                            {"id":2,"name":null,"description":null,"gamerscore":20,"me":200,"other":null},
                            {"id":3,"name":null,"description":null,"gamerscore":15,"me":null,"other":250}]}"""
    }
}
