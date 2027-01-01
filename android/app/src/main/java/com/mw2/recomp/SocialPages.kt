package com.mw2.recomp

import android.content.Context
import java.util.IdentityHashMap
import org.json.JSONArray
import org.json.JSONObject

/** The friends client of the running game (runtime/online/social_client.h) and its lobby codes, as the pages use them. */
interface SocialGame {
    /** Client::Snapshot. */
    fun snapshot(): JSONObject
    fun version(): Long

    /** The next piece of news: "kind, an invitation's id, the player" with tabs between, or null. */
    fun notice(): String?

    /** Client::Do. */
    fun act(verb: String, argument: String = ""): Boolean

    /** The code of this player's lobby; "" where the network has none. */
    fun lobbyCode(renew: Boolean): String
    fun joinLobby(code: String): Boolean

    /** CodeSearch's place in runtime/online/service.h. */
    fun lobbySearch(): Int

    /** Asks the relay for this game's open lobbies; [liveLobbies] is its last answer, in LiveLobbies' lines. */
    fun browseLobbies()
    fun liveLobbies(): String
    fun enterLobby(token: Long): Boolean

    /** CodeSearch's place, for the open lobby being entered. */
    fun enterState(): Int
}

object NativeSocialGame : SocialGame {
    override fun snapshot() = JSONObject(String(NativeBridge.nativeSocialSnapshot()))
    override fun version(): Long = NativeBridge.nativeSocialVersion()
    override fun notice(): String? = NativeBridge.nativeSocialNotice()?.let { String(it) }
    override fun act(verb: String, argument: String): Boolean = NativeBridge.nativeSocialDo(verb, argument.toByteArray())
    override fun lobbyCode(renew: Boolean): String = NativeBridge.nativeLobbyCode(renew)
    override fun joinLobby(code: String): Boolean = NativeBridge.nativeJoinLobbyCode(code)
    override fun lobbySearch(): Int = NativeBridge.nativeLobbyCodeState()
    override fun browseLobbies() = NativeBridge.nativeBrowseLobbies()
    override fun liveLobbies(): String = String(NativeBridge.nativeLiveLobbies())
    override fun enterLobby(token: Long): Boolean = NativeBridge.nativeEnterLobby(token)
    override fun enterState(): Int = NativeBridge.nativeEnterState()
}

/**
 * "Friends and parties" in the menu over the game: friends and what they
 * play, requests, invitations, the party, the open lobbies anyone can join,
 * and the private lobby's code. The pages are made from what the runtime's
 * client knows and made again by [tick] when that changes, so that a friend
 * who comes online appears.
 *
 * [ask] has the player type a code; [say] shows him a line over the game.
 *
 * With a [cloud] whose server has them there are gamer cards too: the
 * player's own, whose texts he changes with [write], and his friends', with
 * the achievements beside his. Without, none of it is shown.
 */
class SocialPages(
    private val context: Context,
    private val menu: GameMenu,
    private val game: SocialGame,
    private val ask: (title: Int, message: Int, typed: (String) -> Unit) -> Unit,
    private val say: (String) -> Unit,
    private val cloud: SocialCloud? = null,
    private val write: (title: Int, now: String, most: Int, typed: (String) -> Unit) -> Unit = { _, _, _, _ -> },
) {
    /** How a page shown is made (null: what it was about is gone), what it was made from, and whether it lists open lobbies. */
    private class Made(val make: () -> GameMenu.Page?, val from: List<Any>, val live: Boolean)

    private companion object {
        // CodeSearch in runtime/online/service.h.
        const val LOOKING = 1
        const val FOUND = 2

        /** Ticks between two questions to the relay while its lobbies are shown. */
        const val BROWSE_TICKS = 5
    }

    private val made = IdentityHashMap<GameMenu.Page, Made>()

    /** A lobby is looked for by the code typed; found, the game needs the screen. */
    private var seeking = false

    /** An open lobby was taken and the relay is asked which it is; found, the game needs the screen. */
    private var entering = false
    /** The one taken last was full or closed by then. */
    private var gone = false
    private var sinceBrowse = 0

    fun open() {
        cloud?.loadMine()
        cloud?.loadRecent()
        push(how = ::friendsPage)
    }

    /** The private lobby's code alone, for a game that is not signed in to the friends server. */
    fun openLobby() = push(how = ::lobbyPage)

    /** The open lobbies alone, for the same game. */
    fun openLive() {
        game.browseLobbies()
        sinceBrowse = 0
        gone = false
        push(live = true, ::livePage)
    }

    /** Once a second while the game runs: the news, and the page shown when it is one of these and has changed. */
    fun tick() {
        while (true) sayNews(game.notice() ?: break)
        while (true) sayFailure(cloud?.failure() ?: break)
        if (seeking && game.lobbySearch() != LOOKING) {
            seeking = false
            if (game.lobbySearch() == FOUND) {
                menu.close()
                say(text(R.string.lobby_code_found))
            }
        }
        if (entering && game.enterState() != LOOKING) {
            entering = false
            gone = game.enterState() != FOUND
            if (!gone) {
                menu.close()
                say(text(R.string.lobby_code_found))
            }
        }
        val shown = menu.current
        if (shown == null) {
            made.clear()
            return
        }
        val old = made[shown] ?: return
        if (old.live && ++sinceBrowse >= BROWSE_TICKS) {
            sinceBrowse = 0
            game.browseLobbies()
        }
        // Not from under a finger: the row it is on would be gone before it is let go.
        if (old.from == now() || menu.isPressed) return
        val next = make(old.live, old.make)
        if (next == null) menu.back() else menu.replace(next)
        made.remove(shown)
    }

    private fun now(): List<Any> =
        listOf(game.version(), game.lobbySearch(), game.enterState(), game.liveLobbies(), cloud?.version ?: 0L)

    private fun make(live: Boolean = false, how: () -> GameMenu.Page?): GameMenu.Page? {
        // Before the page is made: what changes meanwhile makes it again.
        val from = now()
        return how()?.also { made[it] = Made(how, from, live) }
    }

    private fun push(live: Boolean = false, how: () -> GameMenu.Page?) {
        make(live, how)?.let(menu::push)
    }

    private fun text(id: Int, vararg with: Any): String = context.getString(id, *with)

    /** Asks the client; [then] is what the player is told when it could be asked. */
    private fun act(verb: String, argument: String = "", then: String = "") {
        if (!game.act(verb, argument)) say(text(R.string.social_not_now))
        else if (then.isNotEmpty()) say(then)
    }

    // ---- pages ----------------------------------------------------------------

    private fun friendsPage(): GameMenu.Page {
        val all = game.snapshot()
        val up = all.getString("link") == "up"
        val me = all.getJSONObject("me")
        val rows = mutableListOf<GameMenu.Row>()
        if (!up) rows += GameMenu.Info(text(R.string.social_connecting), why(all.getString("why")))
        if (me.getString("code").isNotEmpty())
            rows += GameMenu.Info(me.getString("name"), text(R.string.social_your_code), me.getString("code"))
        cloud?.mine?.let { card -> rows += GameMenu.Entry(text(R.string.card_title), score(card.gamerscore)) { openCard() } }
        for (one in all.getJSONArray("invitations").objects()) {
            val title = if (one.getBoolean("party")) R.string.social_invites_party else R.string.social_invites_game
            val id = one.getString("id")
            rows += GameMenu.Entry(text(title, one.getString("name"))) { push { invitationPage(id) } }
        }
        for (one in all.getJSONArray("incoming").objects()) {
            val xuid = one.getString("xuid")
            rows += GameMenu.Entry(text(R.string.social_asks, one.getString("name"))) { push { requestPage(xuid) } }
        }
        rows += GameMenu.Entry(text(R.string.social_party), all.optJSONObject("party")?.let { size(it) }.orEmpty()) { push(how = ::partyPage) }
        rows += GameMenu.Entry(text(R.string.live_lobbies)) { openLive() }
        rows += GameMenu.Entry(text(R.string.lobby_code)) { push(how = ::lobbyPage) }
        rows += GameMenu.Entry(text(R.string.social_add)) {
            ask(R.string.social_add, R.string.social_add_ask) { code -> act("add", code) }
        }
        if (!cloud?.recent?.value.isNullOrEmpty()) rows += GameMenu.Entry(text(R.string.recent_title)) { push(how = ::recentPage) }
        for (one in all.getJSONArray("friends").objects()) {
            val xuid = one.getString("xuid")
            rows += GameMenu.Entry(one.getString("name"), doing(one)) { openFriend(xuid) }
        }
        for (one in all.getJSONArray("outgoing").objects()) {
            val xuid = one.getString("xuid")
            rows += GameMenu.Entry(one.getString("name"), text(R.string.social_waiting)) { push { askedPage(xuid) } }
        }
        if (all.getJSONArray("blocked").length() > 0) rows += GameMenu.Entry(text(R.string.social_blocked)) { push(how = ::blockedPage) }
        val alone = up && all.getJSONArray("friends").length() == 0
        return GameMenu.Page(text(R.string.social_title), rows, if (alone) text(R.string.social_no_friends) else "")
    }

    private fun openFriend(xuid: String) {
        cloud?.loadCard(xuid)
        push { friendPage(xuid) }
    }

    private fun friendPage(xuid: String): GameMenu.Page? {
        val all = game.snapshot()
        val one = all.getJSONArray("friends").with(xuid) ?: return null
        val name = one.getString("name")
        val rows = mutableListOf<GameMenu.Row>(GameMenu.Info(doing(one), one.optString("where")))
        val card = cloud?.card(xuid)
        if (card != null) {
            rows += about(card)
            rows += GameMenu.Entry(text(R.string.compare_title)) {
                cloud?.loadComparison(xuid)
                push { comparePage(xuid) }
            }
        }
        if (one.optBoolean("joinable")) rows += join(R.string.social_join, "join", xuid, name)
        if (one.getBoolean("online")) {
            if (all.getBoolean("hosting")) rows += GameMenu.Entry(text(R.string.social_invite_game)) {
                act("game_invite", xuid, text(R.string.social_inviting, name))
            }
            if (all.optJSONObject("party")?.getJSONArray("members")?.with(xuid) == null)
                rows += GameMenu.Entry(text(R.string.social_invite_party)) {
                    act("party_invite", xuid, text(R.string.social_inviting, name))
                }
        }
        rows += GameMenu.Entry(text(R.string.social_remove)) { sure(R.string.social_remove, name) { act("remove", xuid) } }
        rows += GameMenu.Entry(text(R.string.social_block)) { sure(R.string.social_block, name) { act("block", xuid) } }
        if (card != null) rows += games(card)
        return GameMenu.Page(name, rows, if (one.optBoolean("other_release")) text(R.string.social_other_release) else "")
    }

    private fun openCard() {
        cloud?.loadMine()
        push(how = ::cardPage)
    }

    /** The player's own card. */
    private fun cardPage(): GameMenu.Page? {
        val card = cloud?.mine ?: return null
        val rows = mutableListOf<GameMenu.Row>(
            GameMenu.Info(doing(card.online, card.title, card.state)),
            GameMenu.Info(text(R.string.card_gamerscore), trailing = score(card.gamerscore)),
            GameMenu.Info(text(R.string.card_code), trailing = card.code),
            GameMenu.Entry(text(R.string.card_motto), card.motto) {
                write(R.string.card_motto, card.motto, SocialCloud.MOTTO_MOST) { cloud.change(motto = it) }
            },
            GameMenu.Entry(text(R.string.card_bio)) {
                write(R.string.card_bio, card.bio, SocialCloud.BIO_MOST) { cloud.change(bio = it) }
            },
        )
        if (card.bio.isNotEmpty()) rows += GameMenu.Info(card.bio)
        rows += games(card)
        return GameMenu.Page(card.name, rows)
    }

    /** What another's card says of him. */
    private fun about(card: GamerCard): List<GameMenu.Row> = buildList {
        add(GameMenu.Info(text(R.string.card_gamerscore), trailing = score(card.gamerscore)))
        add(GameMenu.Info(text(R.string.card_code), trailing = card.code))
        if (card.motto.isNotEmpty()) add(GameMenu.Info(card.motto, card.bio))
        else if (card.bio.isNotEmpty()) add(GameMenu.Info(card.bio))
    }

    private fun games(card: GamerCard): List<GameMenu.Row> {
        if (card.games.isEmpty()) return emptyList()
        return listOf(GameMenu.Info(text(R.string.card_games), dimmed = true)) + card.games.map {
            GameMenu.Info(title(it.title, it.name), text(R.string.card_unlocked, it.unlocked), score(it.gamerscore))
        }
    }

    /** This game's achievements, the player's beside a friend's. */
    private fun comparePage(xuid: String): GameMenu.Page? {
        val name = game.snapshot().getJSONArray("friends").with(xuid)?.getString("name") ?: return null
        val heading = text(R.string.compare_title)
        val asked = cloud?.comparison(xuid) ?: return GameMenu.Page(heading, listOf(GameMenu.Info(text(R.string.live_lobbies_asking))))
        val both = asked.value ?: return GameMenu.Page(heading, listOf(GameMenu.Info(text(R.string.social_unreachable))))
        val total = { who: String, side: Comparison.Side ->
            val count = if (both.total == null) text(R.string.card_unlocked, side.unlocked)
            else text(R.string.compare_count, side.unlocked, both.total)
            GameMenu.Info(who, count, score(side.gamerscore))
        }
        val you = text(R.string.compare_you)
        val rows = mutableListOf<GameMenu.Row>(total(you, both.mine), total(name, both.theirs))
        for (one in both.achievements) {
            val said = if (one.name == null) text(R.string.achievement_secret_hint) else one.description
            rows += GameMenu.Info(
                label = one.name ?: text(R.string.achievement_secret),
                detail = listOf(said, earned(you, one.mine), earned(name, one.theirs)).filter { it.isNotEmpty() }.joinToString("\n"),
                trailing = if (one.gamerscore > 0) score(one.gamerscore.toLong()) else "",
                hasIcon = true,
                icon = one.icon,
                dimmed = one.mine == null && one.theirs == null,
            )
        }
        return GameMenu.Page(heading, rows)
    }

    /** "✓ Price · 2 Dec 2026, 7:45 AM", or "– Price". */
    private fun earned(who: String, at: Long?): String =
        if (at == null) "\u2013 $who" else "\u2713 $who \u00b7 ${Achievements.dateText(at, locale)}"

    /** The players met last. Choosing one who is no friend asks him to be one. */
    private fun recentPage(): GameMenu.Page? {
        val met = cloud?.recent?.value?.takeIf { it.isNotEmpty() } ?: return null
        val all = game.snapshot()
        val rows = met.map { one ->
            val where = title(one.title, one.titleName)
            when {
                all.getJSONArray("friends").with(one.xuid) != null -> GameMenu.Entry(one.name, where) { openFriend(one.xuid) }
                all.getJSONArray("outgoing").with(one.xuid) != null ->
                    GameMenu.Entry(one.name, text(R.string.social_waiting)) { push { askedPage(one.xuid) } }
                else -> GameMenu.Entry(text(R.string.recent_add, one.name), where) { act("add", one.code) }
            }
        }
        return GameMenu.Page(text(R.string.recent_title), rows)
    }

    private fun requestPage(xuid: String): GameMenu.Page? {
        val name = game.snapshot().getJSONArray("incoming").with(xuid)?.getString("name") ?: return null
        return GameMenu.Page(
            text(R.string.social_asks, name),
            listOf(
                GameMenu.Entry(text(R.string.social_accept)) { act("accept", xuid) },
                GameMenu.Entry(text(R.string.social_decline)) { act("decline", xuid) },
                GameMenu.Entry(text(R.string.social_block)) { sure(R.string.social_block, name) { act("block", xuid) } },
            ),
        )
    }

    private fun askedPage(xuid: String): GameMenu.Page? {
        val name = game.snapshot().getJSONArray("outgoing").with(xuid)?.getString("name") ?: return null
        return GameMenu.Page(name, listOf(GameMenu.Entry(text(R.string.social_take_back)) { act("remove", xuid) }), text(R.string.social_waiting))
    }

    private fun blockedPage(): GameMenu.Page? {
        val blocked = game.snapshot().getJSONArray("blocked").objects()
        if (blocked.isEmpty()) return null
        return GameMenu.Page(
            text(R.string.social_blocked),
            blocked.map { one -> GameMenu.Entry(text(R.string.social_unblock, one.getString("name"))) { act("unblock", one.getString("xuid")) } },
        )
    }

    private fun invitationPage(id: String): GameMenu.Page? {
        val one = game.snapshot().getJSONArray("invitations").objects().firstOrNull { it.getString("id") == id } ?: return null
        val name = one.getString("name")
        val party = one.getBoolean("party")
        val rows = mutableListOf<GameMenu.Row>()
        // A party can be joined from any game; a lobby only from its own, in the same release.
        if (party) rows += GameMenu.Entry(text(R.string.social_accept)) { act("invitation_accept", id) }
        else if (one.getBoolean("joinable")) rows += join(R.string.social_accept, "invitation_accept", id, name)
        rows += GameMenu.Entry(text(R.string.social_decline)) { act("invitation_dismiss", id) }
        val note = when {
            party -> text(R.string.social_party_hint)
            one.getBoolean("joinable") -> ""
            else -> text(R.string.social_needs_game, title(one.getString("title")))
        }
        return GameMenu.Page(text(if (party) R.string.social_invites_party else R.string.social_invites_game, name), rows, note)
    }

    private fun partyPage(): GameMenu.Page {
        val all = game.snapshot()
        val party = all.optJSONObject("party")
            ?: return GameMenu.Page(
                text(R.string.social_party),
                listOf(GameMenu.Entry(text(R.string.social_party_create)) { act("party_create") }),
                text(R.string.social_party_hint),
            )
        val rows = mutableListOf<GameMenu.Row>()
        val leader = party.getString("leader")
        val leading = party.getBoolean("leading")
        val me = all.getJSONObject("me").getString("xuid")
        val members = party.getJSONArray("members")
        if (party.getBoolean("joinable"))
            rows += join(R.string.social_join_leader, "join_leader", "", members.with(leader)?.getString("name").orEmpty())
        for (one in members.objects()) {
            val xuid = one.getString("xuid")
            val name = one.getString("name")
            val what = if (xuid == leader) text(R.string.social_leader) else doing(one)
            rows += if (xuid == me) GameMenu.Info(name, trailing = what)
            else GameMenu.Entry(name, what) { push { memberPage(xuid) } }
        }
        rows += GameMenu.Entry(text(R.string.social_party_invite)) { push(how = ::partyInvitePage) }
        if (!leading) {
            val offOn = listOf(text(R.string.state_off), text(R.string.state_on))
            rows += GameMenu.Choice(text(R.string.social_follow), offOn, if (all.getBoolean("follow")) 1 else 0) {
                act("follow", it.toString())
            }
        }
        rows += GameMenu.Entry(text(R.string.social_party_leave)) { act("party_leave") }
        return GameMenu.Page(text(R.string.social_party) + " " + size(party), rows, text(R.string.social_party_hint))
    }

    private fun memberPage(xuid: String): GameMenu.Page? {
        val all = game.snapshot()
        val party = all.optJSONObject("party") ?: return null
        val one = party.getJSONArray("members").with(xuid) ?: return null
        val name = one.getString("name")
        val rows = mutableListOf<GameMenu.Row>(GameMenu.Info(doing(one), one.optString("where")))
        if (all.getJSONArray("friends").with(xuid) == null && all.getJSONArray("outgoing").with(xuid) == null)
            rows += GameMenu.Entry(text(R.string.social_add)) { act("add", one.getString("code")) }
        if (party.getBoolean("leading")) {
            rows += GameMenu.Entry(text(R.string.social_promote)) { act("promote", xuid) }
            rows += GameMenu.Entry(text(R.string.social_kick)) { sure(R.string.social_kick, name) { act("kick", xuid) } }
        }
        return GameMenu.Page(name, rows)
    }

    private fun partyInvitePage(): GameMenu.Page {
        val all = game.snapshot()
        val members = all.optJSONObject("party")?.getJSONArray("members") ?: JSONArray()
        val there = all.getJSONArray("friends").objects().filter { it.getBoolean("online") && members.with(it.getString("xuid")) == null }
        return GameMenu.Page(
            text(R.string.social_party_invite),
            there.map { one ->
                val name = one.getString("name")
                GameMenu.Entry(name, doing(one)) { act("party_invite", one.getString("xuid"), text(R.string.social_inviting, name)) }
            },
            if (there.isEmpty()) text(R.string.social_nobody_online) else "",
        )
    }

    private fun lobbyPage(): GameMenu.Page? {
        val code = game.lobbyCode(false)
        if (code.isEmpty()) return null
        val rows = mutableListOf<GameMenu.Row>(
            GameMenu.Info(text(R.string.lobby_code_yours), trailing = code),
            GameMenu.Entry(text(R.string.lobby_code_join)) {
                ask(R.string.lobby_code_join, R.string.lobby_code_ask) { typed ->
                    seeking = game.joinLobby(typed)
                    if (!seeking) say(text(R.string.lobby_code_wrong))
                }
            },
            GameMenu.Entry(text(R.string.lobby_code_new)) {
                game.lobbyCode(true)
                make(how = ::lobbyPage)?.let(menu::replace)
            },
        )
        val search = when (game.lobbySearch()) {
            LOOKING -> R.string.lobby_code_looking
            3 -> R.string.lobby_code_not_found
            4 -> R.string.social_other_release
            else -> 0
        }
        if (search != 0) rows.add(0, GameMenu.Info(text(search)))
        return GameMenu.Page(text(R.string.lobby_code), rows, text(R.string.lobby_code_hint))
    }

    private fun livePage(): GameMenu.Page {
        val live = LiveLobbies.parse(game.liveLobbies())
        val rows = mutableListOf<GameMenu.Row>()
        if (entering) rows += GameMenu.Info(text(R.string.lobby_code_looking))
        else if (gone) rows += GameMenu.Info(text(R.string.live_lobbies_gone))
        for (one in live.lobbies) {
            val name = listOf(one.mode.ifEmpty { title(live.title) }, one.place).filter { it.isNotEmpty() }.joinToString(" \u00b7 ")
            val places = "${one.people}/${one.slots}"
            rows += GameMenu.Entry(
                text(if (one.playing) R.string.social_in_match else R.string.social_in_lobby, name),
                if (one.bots > 0) text(R.string.live_lobbies_bots, places, one.bots) else places,
            ) {
                gone = false
                entering = game.enterLobby(one.token)
                if (!entering) say(text(R.string.social_not_now))
            }
        }
        if (live.lobbies.isEmpty()) rows += GameMenu.Info(
            text(
                when (live.state) {
                    LiveLobbies.LOOKING -> R.string.live_lobbies_asking
                    LiveLobbies.LISTED -> R.string.live_lobbies_none
                    else -> R.string.live_lobbies_silent
                },
            ),
        )
        // This game first, then the others by how many play them.
        for (one in live.games.filter { it.players > 0 }.sortedWith(compareBy({ it.title != live.title }, { -it.players })))
            rows += GameMenu.Info(title(one.title), trailing = text(R.string.live_lobbies_players, one.players))
        return GameMenu.Page(text(R.string.live_lobbies), rows, if (live.lobbies.isEmpty()) "" else text(R.string.live_lobbies_hint))
    }

    /** A row that puts the player into another's lobby: the game needs the screen for it. */
    private fun join(label: Int, verb: String, argument: String, name: String) = GameMenu.Entry(text(label)) {
        if (game.act(verb, argument)) {
            menu.close()
            say(text(R.string.social_joining, name))
        } else say(text(R.string.social_not_now))
    }

    private fun sure(what: Int, name: String, yes: () -> Unit) = menu.push(
        GameMenu.Page(
            name,
            listOf(
                GameMenu.Entry(text(R.string.cancel)) { menu.back() },
                GameMenu.Entry(text(what)) { menu.back(); yes() },
            ),
        ),
    )

    // ---- words ----------------------------------------------------------------

    private fun size(party: JSONObject) = "${party.getJSONArray("members").length()}/${party.getInt("most")}"

    /** What a player is doing: the game, and whether he is in a lobby or a match. */
    private fun doing(one: JSONObject): String = doing(one.getBoolean("online"), one.optString("title"), one.optString("state"))

    private fun doing(online: Boolean, title: String, state: String): String {
        if (!online) return text(R.string.social_offline)
        if (title.isEmpty()) return text(R.string.social_online)
        val game = title(title)
        return when (state) {
            "lobby" -> text(R.string.social_in_lobby, game)
            "in_match" -> text(R.string.social_in_match, game)
            else -> game
        }
    }

    private val locale: java.util.Locale get() = context.resources.configuration.locales[0]

    private fun score(gamerscore: Long): String = AchievementLines.score(gamerscore, locale)

    /** [otherwise] is the server's name for a game that is none of this project's. */
    private fun title(id: String, otherwise: String? = null): String {
        val known = when (id.uppercase(java.util.Locale.ROOT)) {
            "415607E6" -> R.string.game_cod4
            "4156081C" -> R.string.game_waw
            "41560817" -> R.string.game_mw2
            "41560855" -> R.string.game_bo1
            "415608CB" -> R.string.game_mw3
            "415608C3" -> R.string.game_bo2
            "415608FC" -> R.string.game_ghosts
            "41560914" -> R.string.game_aw
            "4156091D" -> R.string.game_bo3
            else -> return otherwise ?: text(R.string.social_another_game)
        }
        return text(known)
    }

    /** Why a change of the card was not taken. */
    private fun sayFailure(code: String) = say(
        text(
            when (code) {
                SocialCloud.NO_ANSWER -> R.string.social_unreachable
                "rate_limited" -> R.string.social_busy
                else -> R.string.social_failed
            },
        ),
    )

    private fun why(code: String): String = when (code) {
        "" -> ""
        SocialClient.BUSY -> text(R.string.social_busy)
        SocialClient.REFUSED -> text(R.string.social_refused)
        else -> text(R.string.social_unreachable)
    }

    private fun sayNews(news: String) {
        val (kind, _, who) = news.split('\t', limit = 3)
        say(
            when (kind.toInt()) {
                0 -> text(R.string.social_asks, who)
                1 -> text(R.string.social_now_friends, who)
                2 -> text(R.string.social_invites_game, who)
                3 -> text(R.string.social_invites_party, who)
                4 -> text(R.string.social_kicked)
                5 -> text(R.string.social_following, who)
                7 -> text(R.string.social_asked)
                else -> text(
                    when (who) {
                        "no_answer" -> R.string.social_unreachable
                        "not_found", "bad_code" -> R.string.social_no_such_player
                        "yourself" -> R.string.social_yourself
                        "party_full" -> R.string.social_party_full
                        "in_party" -> R.string.social_in_party
                        "friends_full", "requests_full" -> R.string.social_list_full
                        "rate_limited" -> R.string.social_busy
                        else -> R.string.social_failed
                    },
                )
            },
        )
    }

    private fun JSONArray.objects(): List<JSONObject> = List(length()) { getJSONObject(it) }
    private fun JSONArray.with(xuid: String): JSONObject? = objects().firstOrNull { it.getString("xuid") == xuid }
}
