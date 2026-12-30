package com.mw2.recomp

import android.content.Context
import android.widget.FrameLayout
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotSame
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/** The friends' pages over the game: what a player is offered in each state, and what is asked of the runtime for it. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class SocialPagesTest {
    private val context: Context = RuntimeEnvironment.getApplication()
    private val me = "0009aaaaaaaaaaaa"
    private val price = "0009bbbbbbbbbbbb"

    private inner class Game : SocialGame {
        var state = JSONObject(
            """{"link":"up","why":"","follow":true,"hosting":false,"me":{"xuid":"$me","name":"Soap","code":"AAAA-BBBB"},
               "friends":[],"incoming":[],"outgoing":[],"blocked":[],"party":null,"invitations":[]}""",
        )
        var changes = 1L
        var accepts = true
        var search = 0
        val news = ArrayDeque<String>()
        val acts = mutableListOf<Pair<String, String>>()
        val joined = mutableListOf<String>()
        var lobbies = "0\t415608CB"
        var enters = 0
        var browsed = 0
        val entered = mutableListOf<Long>()

        fun set(key: String, value: Any) {
            state.put(key, value)
            changes++
        }

        override fun snapshot() = JSONObject(state.toString())
        override fun version() = changes
        override fun notice() = news.removeFirstOrNull()
        override fun act(verb: String, argument: String): Boolean { acts += verb to argument; return accepts }
        override fun lobbyCode(renew: Boolean) = if (renew) "NEW-CODE" else "OLD-CODE"
        override fun joinLobby(code: String): Boolean { joined += code; return code == "GOOD" }
        override fun lobbySearch() = search
        override fun browseLobbies() { browsed++ }
        override fun liveLobbies() = lobbies
        override fun enterLobby(token: Long): Boolean { entered += token; enters = 1; return accepts }
        override fun enterState() = enters
    }

    private val game = Game()

    /** Open, as the menu is where a player finds these pages. */
    private val host = FrameLayout(context)
    private val menu = GameMenu(context, host) {}.apply { open(GameMenu.Page("", emptyList())) }
    private val said = mutableListOf<String>()
    private var typed = ""
    private val pages = SocialPages(context, menu, game, { _, _, then -> then(typed) }, { said += it })

    private fun text(id: Int, vararg with: Any) = context.getString(id, *with)
    private val rows get() = menu.current!!.rows
    private val labels get() = rows.map { it.label }
    private fun press(label: String) = rows.filterIsInstance<GameMenu.Entry>().first { it.label == label }.run()
    private fun press(id: Int, vararg with: Any) = press(text(id, *with))
    private fun value(label: String) = rows.filterIsInstance<GameMenu.Entry>().first { it.label == label }.value

    private fun friend(more: String = "") = JSONObject("""{"xuid":"$price","name":"Price","code":"CCCC-DDDD","online":true$more}""")
    private fun friends(vararg them: JSONObject) = game.set("friends", JSONArray(them.toList()))
    private fun party(leader: String, joinable: Boolean = false) = JSONObject(
        """{"leader":"$leader","most":8,"leading":${leader == me},"open":false,"joinable":$joinable,
            "members":[{"xuid":"$me","name":"Soap","code":"","online":true},${friend()}]}""",
    )

    @Test
    fun aFriendWhoComesOnlineAppearsWithoutBeingAskedFor() {
        friends(JSONObject("""{"xuid":"$price","name":"Price","code":"","online":false}"""))
        pages.open()
        assertEquals(text(R.string.social_offline), value("Price"))
        val before = menu.current
        pages.tick()
        assertSame("nothing new: the page, and the place in it, stay", before, menu.current)

        friends(friend(""","title":"415607e6","state":"in_match","where":"Crash""""))
        pages.tick()
        assertEquals(text(R.string.social_in_match, text(R.string.game_cod4)), value("Price"))
    }

    private fun views(of: android.view.View): List<android.view.View> =
        listOf(of) + ((of as? android.view.ViewGroup)?.let { group -> (0 until group.childCount).flatMap { views(group.getChildAt(it)) } } ?: emptyList())

    @Test
    fun aRowUnderAFingerIsNotTakenAway() {
        friends(friend())
        pages.open()
        val before = menu.current
        val name = views(host).first { (it as? android.widget.TextView)?.text == "Price" }
        val row = name.parent as android.view.View
        row.isPressed = true
        friends()
        pages.tick()
        assertSame(before, menu.current)
        row.isPressed = false
        pages.tick()
        assertNotSame(before, menu.current)
    }

    @Test
    fun oneButtonJoinsAFriendsLobby() {
        friends(friend(""","title":"41560817","state":"lobby","joinable":true"""))
        pages.open()
        press("Price")
        press(R.string.social_join)
        assertEquals(listOf("join" to price), game.acts)
        assertNull("the game needs the screen", menu.current)
        assertEquals(listOf(text(R.string.social_joining, "Price")), said)
    }

    private val twoLobbies = "2\t415608CB\ng\t41560817\t9\t2\ng\t415608CB\t4\t1\ng\t41560914\t0\t0" +
        "\nl\tF000000000000001\t3\t12\t2\t1\tmp_dome\tTeam Deathmatch\nl\t0000000000000002\t1\t18\t0\t0\t\t"

    @Test
    fun theOpenLobbiesAreListedAndOneButtonJoins() {
        pages.open()
        press(R.string.live_lobbies)
        assertEquals(1, game.browsed)
        game.lobbies = twoLobbies
        pages.tick()
        val first = text(R.string.social_in_match, "Team Deathmatch \u00b7 Dome")
        val second = text(R.string.social_in_lobby, text(R.string.game_mw3))
        assertEquals(listOf(first, second, text(R.string.game_mw3), text(R.string.game_mw2)), labels)
        assertEquals(text(R.string.live_lobbies_bots, "3/12", 2), value(first))
        assertEquals("1/18", value(second))

        press(first)
        assertEquals("the token as the relay gave it", listOf(0xF000000000000001uL.toLong()), game.entered)
        pages.tick()
        assertEquals(text(R.string.lobby_code_looking), labels.first())
        game.enters = 2
        pages.tick()
        assertNull("the game needs the screen", menu.current)
        assertEquals(listOf(text(R.string.lobby_code_found)), said)
    }

    @Test
    fun aLobbyThatFilledMeanwhileIsSaidToBeGone() {
        game.lobbies = twoLobbies
        pages.openLive()
        press(text(R.string.social_in_lobby, text(R.string.game_mw3)))
        game.enters = 3
        pages.tick()
        assertEquals(text(R.string.live_lobbies_gone), labels.first())
        assertTrue(said.isEmpty())
    }

    @Test
    fun theLobbiesAreAskedForAgainOnlyWhileTheyAreShown() {
        pages.openLive()
        repeat(10) { pages.tick() }
        assertEquals(3, game.browsed)
        menu.back()
        repeat(10) { pages.tick() }
        assertEquals(3, game.browsed)
    }

    @Test
    fun aServerWithoutTheListAndAnEmptyOneAreToldApart() {
        pages.openLive()
        for ((state, words) in listOf(1 to R.string.live_lobbies_asking, 2 to R.string.live_lobbies_none, 3 to R.string.live_lobbies_silent)) {
            game.lobbies = "$state\t415608CB"
            pages.tick()
            assertEquals(listOf(text(words)), labels)
        }
    }

    @Test
    fun aLobbyOfAnotherReleaseIsExplainedAndNotOffered() {
        friends(friend(""","title":"41560817","state":"lobby","joinable":false,"other_release":true"""))
        pages.open()
        press("Price")
        assertTrue(text(R.string.social_join) !in labels)
        assertEquals(text(R.string.social_other_release), menu.current!!.note)
    }

    @Test
    fun onlyAHostInvitesToHisGame() {
        friends(friend())
        pages.open()
        press("Price")
        assertTrue(text(R.string.social_invite_game) !in labels)
        game.set("hosting", true)
        pages.tick()
        press(R.string.social_invite_game)
        press(R.string.social_invite_party)
        assertEquals(listOf("game_invite" to price, "party_invite" to price), game.acts)
    }

    @Test
    fun aRequestIsAcceptedAndItsPageGoes() {
        game.set("incoming", JSONArray(listOf(friend())))
        pages.open()
        press(R.string.social_asks, "Price")
        press(R.string.social_accept)
        assertEquals(listOf("accept" to price), game.acts)
        game.set("incoming", JSONArray())
        friends(friend())
        pages.tick()
        assertEquals("back among the friends", text(R.string.social_title), menu.current!!.title)
    }

    @Test
    fun removingAFriendAsksFirst() {
        friends(friend())
        pages.open()
        press("Price")
        press(R.string.social_remove)
        assertEquals("nothing yet", emptyList<Pair<String, String>>(), game.acts)
        press(R.string.cancel)
        press(R.string.social_remove)
        press(R.string.social_remove)
        assertEquals(listOf("remove" to price), game.acts)
    }

    @Test
    fun addsAFriendByTheCodeTyped() {
        typed = "CCCC-DDDD"
        pages.open()
        press(R.string.social_add)
        assertEquals(listOf("add" to "CCCC-DDDD"), game.acts)
        assertEquals("it is on its way, no more", emptyList<String>(), said)
        game.news += "6\t\tnot_found"
        pages.tick()
        assertEquals("a wrong code was never sent", listOf(text(R.string.social_no_such_player)), said)
        said.clear()
        game.accepts = false
        press(R.string.social_add)
        assertEquals("and does not say it was sent when it was not", listOf(text(R.string.social_not_now)), said)
    }

    @Test
    fun whoLeadsThePartyDecidesWhoIsInIt() {
        game.set("party", party(leader = me))
        pages.open()
        press(R.string.social_party)
        assertTrue("a leader follows nobody", text(R.string.social_follow) !in labels)
        press("Price")
        press(R.string.social_promote)
        press(R.string.social_kick)
        press(R.string.social_kick)
        assertEquals(listOf("promote" to price, "kick" to price), game.acts)

        game.set("party", party(leader = price, joinable = true))
        pages.tick()
        assertTrue(text(R.string.social_kick) !in labels)
        menu.back()
        pages.tick()
        rows.filterIsInstance<GameMenu.Choice>().single { it.label == text(R.string.social_follow) }.let { row ->
            assertEquals(1, row.index)
            row.set(0)
        }
        press(R.string.social_join_leader)
        assertEquals(listOf("follow" to "0", "join_leader" to ""), game.acts.drop(2))
    }

    @Test
    fun aPartyIsStartedAndLeft() {
        pages.open()
        press(R.string.social_party)
        press(R.string.social_party_create)
        game.set("party", party(leader = me))
        pages.tick()
        press(R.string.social_party_leave)
        assertEquals(listOf("party_create" to "", "party_leave" to ""), game.acts)
    }

    @Test
    fun anInvitationToAnotherGameNamesIt() {
        val invitation = """{"id":"i1","party":false,"title":"415608cb","joinable":false,"xuid":"$price","name":"Price","code":""}"""
        game.set("invitations", JSONArray("[$invitation]"))
        pages.open()
        press(R.string.social_invites_game, "Price")
        assertTrue(text(R.string.social_accept) !in labels)
        assertEquals(text(R.string.social_needs_game, text(R.string.game_mw3)), menu.current!!.note)

        game.set("invitations", JSONArray("[${invitation.replace("\"joinable\":false", "\"joinable\":true")}]"))
        pages.tick()
        press(R.string.social_accept)
        assertEquals(listOf("invitation_accept" to "i1"), game.acts)
        assertNull(menu.current)
    }

    @Test
    fun withoutTheServerThePageSaysWhyAndTheLobbyCodeIsThere() {
        game.set("link", "connecting")
        game.set("why", "network")
        pages.open()
        val top = rows.first() as GameMenu.Info
        assertEquals(text(R.string.social_connecting), top.label)
        press(R.string.lobby_code)
        assertEquals("OLD-CODE", (rows.first() as GameMenu.Info).trailing)
        press(R.string.lobby_code_new)
        typed = "BAD"
        press(R.string.lobby_code_join)
        assertEquals(listOf(text(R.string.lobby_code_wrong)), said)
        typed = "GOOD"
        press(R.string.lobby_code_join)
        assertEquals(1, said.size)
        assertEquals(listOf("BAD", "GOOD"), game.joined)

        val before = menu.current
        game.search = 3
        pages.tick()
        assertNotSame(before, menu.current)
        assertEquals(text(R.string.lobby_code_not_found), labels.first())
    }

    @Test
    fun aLobbyFoundByItsCodeGetsTheScreen() {
        typed = "GOOD"
        game.search = 1
        pages.openLobby()
        press(R.string.lobby_code_join)
        pages.tick()
        assertEquals(text(R.string.lobby_code_looking), labels.first())
        game.search = 2
        pages.tick()
        assertNull("the game's own words are not hidden", menu.current)
        assertEquals(listOf(text(R.string.lobby_code_found)), said)

        menu.open(GameMenu.Page("", emptyList()))
        pages.openLobby()
        pages.tick()
        assertEquals("and it is over", text(R.string.lobby_code_yours), labels.first())
    }

    @Test
    fun everyKindOfNewsIsALine() {
        game.news += listOf("0\t\tPrice", "1\t\tPrice", "2\ti1\tPrice", "3\ti2\tPrice", "4\t\t", "5\t\tPrice", "6\t\tparty_full", "6\t\tsomething_new", "7\t\tPrice")
        pages.tick()
        assertEquals(
            listOf(
                text(R.string.social_asks, "Price"),
                text(R.string.social_now_friends, "Price"),
                text(R.string.social_invites_game, "Price"),
                text(R.string.social_invites_party, "Price"),
                text(R.string.social_kicked),
                text(R.string.social_following, "Price"),
                text(R.string.social_party_full),
                text(R.string.social_failed),
                text(R.string.social_asked),
            ),
            said,
        )
    }
}
