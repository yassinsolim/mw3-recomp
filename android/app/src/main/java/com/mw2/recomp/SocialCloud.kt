package com.mw2.recomp

import java.io.File
import java.io.IOException
import java.util.ArrayDeque
import java.util.Locale
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.Executors
import java.util.concurrent.RejectedExecutionException
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicLong
import okhttp3.OkHttpClient
import org.json.JSONArray
import org.json.JSONObject

// The objects of xenon-live's PROTOCOL.md that the app shows. XUIDs and titles
// are the protocol's hexadecimal digits, times are Unix milliseconds.

/** A game on a gamer card. [name] is null where the server has no list of the title's achievements. */
class RecentGame(val title: String, val name: String?, val unlocked: Int, val gamerscore: Long)

class GamerCard(
    val xuid: String,
    val name: String,
    val code: String,
    val online: Boolean,
    /** What the player plays, "" for nothing known, and "menus", "lobby" or "in_match" there. */
    val title: String,
    val state: String,
    val motto: String,
    val bio: String,
    /** In all games. */
    val gamerscore: Long,
    val games: List<RecentGame>,
) {
    companion object {
        /** ProfileCard. */
        fun read(json: JSONObject): GamerCard {
            val presence = json.optJSONObject("presence")
            return GamerCard(
                json.getString("xuid"), json.getString("gamertag"), json.getString("friend_code"), json.getBoolean("online"),
                presence?.text("title_id").orEmpty(), presence?.text("state").orEmpty(),
                json.getString("motto"), json.getString("bio"), json.getLong("gamerscore"),
                json.getJSONArray("recent_games").objects().map {
                    RecentGame(it.getString("title_id"), it.text("title_name"), it.getInt("unlocked_count"), it.getLong("gamerscore"))
                },
            )
        }
    }
}

class RecentPlayer(val xuid: String, val name: String, val code: String, val friend: Boolean, val title: String, val titleName: String?) {
    companion object {
        /** The answer of GET /v1/recent-players. */
        fun readAll(json: JSONObject): List<RecentPlayer> = json.getJSONArray("players").objects().map {
            RecentPlayer(
                it.getString("xuid"), it.getString("gamertag"), it.getString("friend_code"), it.getBoolean("is_friend"),
                it.getString("title_id"), it.text("title_name"),
            )
        }
    }
}

/** One title's achievements, this player's beside a friend's. */
class Comparison(val mine: Side, val theirs: Side, val total: Int?, val achievements: List<Compared>) {
    class Side(val unlocked: Int, val gamerscore: Long)

    /** [name] is null for a secret one this player has not earned, and for one nobody here knows. [mine] and [theirs] are when each earned it, or null. */
    class Compared(
        val id: Int, val name: String?, val description: String, val gamerscore: Int, val icon: File?, val mine: Long?, val theirs: Long?,
    )

    companion object {
        /**
         * The answer of GET /v1/achievements/{title}/compare/{who}, with the
         * texts and pictures of [listing], the game's own in the player's
         * language. The server lists only what either has earned of a title it
         * has no list of: the rest is then [listing]'s as well. What either has
         * comes first, the newest first.
         */
        fun read(json: JSONObject, listing: Achievements.Listing?): Comparison {
            val known = listing?.achievements.orEmpty().associateBy { it.id }
            val said = json.getJSONArray("achievements").objects().map { one ->
                val id = one.getInt("id")
                val mine = one.time("me")
                val own = known[id]
                val hidden = mine == null && (own?.secret ?: one.optBoolean("secret"))
                Compared(
                    id,
                    if (hidden) null else own?.name?.takeIf { it.isNotEmpty() } ?: one.text("name"),
                    if (hidden) "" else own?.let { if (mine == null) it.locked.ifEmpty { it.description } else it.description }
                        ?: one.text("description").orEmpty(),
                    one.getInt("gamerscore"),
                    if (hidden) null else own?.icon,
                    mine,
                    one.time("other"),
                )
            }
            val there = said.mapTo(HashSet()) { it.id }
            val rest = known.values.filter { it.id !in there }.map {
                if (it.secret && !it.earned) Compared(it.id, null, "", it.gamerscore, null, null, null)
                else Compared(it.id, it.name, it.locked.ifEmpty { it.description }, it.gamerscore, it.icon, null, null)
            }
            val side = { who: String -> json.getJSONObject(who).let { Side(it.getInt("unlocked_count"), it.getLong("gamerscore")) } }
            return Comparison(
                side("me"), side("other"),
                if (json.isNull("total_count")) known.size.takeIf { it > 0 } else json.getInt("total_count"),
                (said + rest).sortedByDescending { maxOf(it.mine ?: -1, it.theirs ?: -1) },
            )
        }

        private fun JSONObject.time(name: String): Long? = if (isNull(name)) null else getLong(name) * 1000
    }
}

/** What was asked of the server and has been answered: [value], or null for an answer that did not come or was a refusal. */
class Asked<T : Any>(val value: T?)

/**
 * What a friends server that is xenon-live (protocol 0.2) has beyond the
 * friends: gamer cards, achievements across games and the players met. The
 * project's first server, mw2-social, has none of it and answers 404: [mine]
 * is then null, nothing else is asked, and the app is as it was. It is asked
 * again at the next connection ([connected]), so a server that is replaced is
 * noticed without an update or a setting.
 *
 * Every call returns at once. One thread asks the server, and [version]
 * changes, and [changed] is called on that thread, when there is something new.
 *
 * What the player has earned is not kept a second time: [earned] reads what
 * the game itself records (Achievements), and what the server does not have of
 * it is sent. So an achievement earned offline, or in a run that was killed,
 * is sent the next time there is a connection.
 *
 * [session] is the sign-in to use, or null while there is none.
 */
class SocialCloud(
    private val session: () -> SocialSession?,
    private val earned: () -> Achievements.Listing?,
    titleId: Long = Title.titleId,
    http: OkHttpClient = OkHttpClient(),
    private val firstWaitMs: Long = 5_000,
    private val changed: () -> Unit = {},
) {
    private val title = String.format(Locale.ROOT, "%08x", titleId)
    private val http = SocialSession.client(http)
    private val worker = Executors.newSingleThreadScheduledExecutor { Thread(it, "social-cloud").apply { isDaemon = true } }
    private val changes = AtomicLong()

    val version: Long get() = changes.get()

    /** This player's card; null until the server has said that it has cards. */
    @Volatile
    var mine: GamerCard? = null
        private set

    /** The players met last; null until asked for. */
    @Volatile
    var recent: Asked<List<RecentPlayer>>? = null
        private set

    private val cards = ConcurrentHashMap<String, GamerCard>()
    private val comparisons = ConcurrentHashMap<String, Asked<Comparison>>()
    private val failures = ArrayDeque<String>()

    // Of the worker.
    private var without = false
    /** The achievements of this title that the server has, or will not take; null until it was asked. */
    private var there: MutableSet<Int>? = null
    private var tries = 0
    private var waiting = false

    fun card(xuid: String): GamerCard? = cards[xuid]
    fun comparison(xuid: String): Asked<Comparison>? = comparisons[xuid]

    /** Why a change the player made was not taken, as the server calls it, once. */
    fun failure(): String? = synchronized(failures) { failures.poll() }

    /** There is a new connection, perhaps to another server than before. */
    fun connected() {
        work {
            without = false
            there = null
            tries = 0
            session()?.let(::loadMine)
        }
        sync()
    }

    fun loadMine() = ask { loadMine(it) }

    fun loadCard(xuid: String) = ask { session ->
        try {
            cards[xuid] = GamerCard.read(get(session, "v1/profiles/$xuid"))
        } finally {
            tell()
        }
    }

    fun loadRecent() = ask { session ->
        val read = attempt { RecentPlayer.readAll(get(session, "v1/recent-players")) }
        // An old list is better than none.
        if (read != null || recent?.value == null) recent = Asked(read)
        tell()
    }

    fun loadComparison(xuid: String) = ask { session ->
        attempt { send(session) }
        val read = attempt { Comparison.read(get(session, "v1/achievements/$title/compare/$xuid"), earned()) }
        if (read != null || comparisons[xuid]?.value == null) comparisons[xuid] = Asked(read)
        tell()
    }

    /** Changes the texts of this player's card: one left null stays. */
    fun change(motto: String? = null, bio: String? = null) = work {
        val body = JSONObject()
        if (motto != null) body.put("motto", clean(motto, MOTTO_MOST))
        if (bio != null) body.put("bio", clean(bio, BIO_MOST))
        val refusal = try {
            val answer = session()?.call(http, "PATCH", "v1/profile", body.toString())
            if (answer?.good == true) {
                mine = GamerCard.read(JSONObject(answer.body))
                null
            } else answer?.let { code(it.body) } ?: NO_ANSWER
        } catch (_: Exception) {
            NO_ANSWER
        }
        if (refusal != null) synchronized(failures) { failures.add(refusal) }
        tell()
    }

    /** Sends what the player has earned and the server does not have yet. */
    fun sync() = work {
        try {
            val session = session() ?: return@work
            if ((earned()?.earned ?: 0) == 0) return@work
            if (supported(session)) send(session)
            tries = 0
        } catch (_: Exception) {
            again()
        }
    }

    /** Nothing is asked from here on. Does not wait. */
    fun stop() {
        worker.shutdownNow()
        // A question the server has not answered yet would keep the thread.
        http.dispatcher.cancelAll()
        http.dispatcher.executorService.shutdown()
    }

    // ---- on the worker ----------------------------------------------------------

    private fun send(session: SocialSession) {
        val listing = earned() ?: return
        val has = there ?: get(session, "v1/achievements/$title").getJSONArray("achievements").objects()
            .filter { it.getBoolean("unlocked") }.mapTo(HashSet()) { it.getInt("id") }.also { there = it }
        val fresh = listing.achievements.filter { it.earned && it.id !in has }
        if (fresh.isEmpty()) return
        for (batch in fresh.chunked(BATCH)) {
            val answer = session.call(http, "POST", "v1/achievements/unlock", unlocks(title, batch))
            // Not the achievements' fault: later. One that is refused by itself is so each time.
            if (!answer.good && (answer.status !in 400..499 || answer.status in LATER)) throw SocialSession.Refused(answer)
            batch.mapTo(has) { it.id }
        }
        loadMine(session)
    }

    /** A few times, each twice as long after the one before; then the next connection, or the next one earned. */
    private fun again() {
        if (waiting || tries >= MOST_TRIES) return
        waiting = true
        try {
            worker.schedule({ waiting = false; sync() }, firstWaitMs shl tries++, TimeUnit.MILLISECONDS)
        } catch (_: RejectedExecutionException) { // stopped
        }
    }

    /** Whether the server has cards at all. */
    private fun supported(session: SocialSession): Boolean {
        if (without) return false
        if (mine == null) loadMine(session)
        return mine != null
    }

    private fun loadMine(session: SocialSession) {
        val answer = session.call(http, "GET", "v1/profile")
        if (answer.status in NOT_THERE) {
            without = true
            mine = null
            recent = null
            cards.clear()
            comparisons.clear()
        } else {
            if (!answer.good) throw SocialSession.Refused(answer)
            mine = GamerCard.read(JSONObject(answer.body))
        }
        tell()
    }

    private fun get(session: SocialSession, path: String): JSONObject {
        val answer = session.call(http, "GET", path)
        if (!answer.good) throw SocialSession.Refused(answer)
        return JSONObject(answer.body)
    }

    /** Null for an answer that did not come, was a refusal or is not the protocol's. */
    private fun <T> attempt(what: () -> T): T? = try {
        what()
    } catch (_: Exception) {
        null
    }

    private fun tell() {
        changes.incrementAndGet()
        changed()
    }

    private fun ask(what: (SocialSession) -> Unit) = work {
        val session = session() ?: return@work
        if (supported(session)) what(session)
    }

    private fun work(what: () -> Unit) {
        try {
            // Whatever the phone's network, keys or storage threw: the game goes on without.
            worker.execute { attempt(what) }
        } catch (_: RejectedExecutionException) { // stopped
        }
    }

    companion object {
        /** The server's own limits. */
        const val MOTTO_MOST = 64
        const val BIO_MOST = 256
        private const val BATCH = 32
        private const val SCORE_MOST = 200

        const val NO_ANSWER = "no_answer"
        private const val MOST_TRIES = 5
        /** How a server says that it does not have a path. */
        private val NOT_THERE = setOf(404, 405, 501)
        private val LATER = setOf(401, 403, 408, 429)

        /** The body of POST /v1/achievements/unlock. */
        fun unlocks(title: String, earned: List<Achievements.Achievement>): String = JSONArray(
            earned.map {
                val one = JSONObject().put("title_id", title).put("id", it.id).put("gamerscore", it.gamerscore.coerceIn(0, SCORE_MOST))
                // One whose time is not known counts as earned now.
                val at = it.earnedAt ?: 0
                if (at > 0) one.put("unlocked_at", at / 1000) else one
            },
        ).toString()

        /** [text] as the server takes it: one line, nothing that turns the writing around, at most [most] characters. */
        fun clean(text: String, most: Int): String {
            val plain = text.map { if (it.isISOControl()) ' ' else it }.filter { it !in '\u202A'..'\u202E' && it !in '\u2066'..'\u2069' }
                .joinToString("").trim()
            return if (plain.codePointCount(0, plain.length) <= most) plain else plain.substring(0, plain.offsetByCodePoints(0, most))
        }

        private fun code(body: String): String? = try {
            JSONObject(body).getJSONObject("error").getString("code")
        } catch (_: Exception) {
            null
        }
    }
}

/** Android's optString makes "null" of null. */
private fun JSONObject.text(name: String): String? = if (isNull(name)) null else getString(name)

private fun JSONArray.objects(): List<JSONObject> = List(length()) { getJSONObject(it) }
