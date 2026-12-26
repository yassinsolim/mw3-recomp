package com.mw2.recomp

import java.io.IOException
import java.util.concurrent.CountDownLatch
import java.util.concurrent.ThreadLocalRandom
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicReference
import okhttp3.HttpUrl
import okhttp3.HttpUrl.Companion.toHttpUrlOrNull
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import org.json.JSONException
import org.json.JSONObject

/** What the friends client in the runtime wants carried (Request in runtime/online/social_client.h). */
class SocialRequest(val id: Int, val method: String, val path: String, val body: String) {
    companion object {
        /** From "id, method, path, body" with tabs between. */
        fun read(line: String): SocialRequest {
            val (id, method, path, body) = line.split('\t', limit = 4)
            return SocialRequest(id.toInt(), method, path, body)
        }
    }
}

/** The friends, the party and the rules: runtime/online/social_client.h's Client, which this file only carries for. */
interface SocialCore {
    fun connecting(why: String)
    fun off()
    fun heard(message: String): Boolean
    fun answered(id: Int, status: Int, body: String)
    fun take(waitMs: Int): SocialRequest?
    fun wake()
}

/** The one in the game that is running. */
object NativeSocialCore : SocialCore {
    override fun connecting(why: String) = NativeBridge.nativeSocialConnecting(why.toByteArray())
    override fun off() = NativeBridge.nativeSocialOff()
    override fun heard(message: String): Boolean = NativeBridge.nativeSocialHeard(message.toByteArray())
    override fun answered(id: Int, status: Int, body: String) = NativeBridge.nativeSocialAnswered(id, status, body.toByteArray())
    override fun take(waitMs: Int): SocialRequest? = NativeBridge.nativeSocialTake(waitMs)?.let { SocialRequest.read(String(it)) }
    override fun wake() = NativeBridge.nativeSocialWake()
}

/**
 * The friends server's connection: signs in with the player's key, keeps the
 * WebSocket open and carries what the runtime's client gives it. One thread,
 * which the game never waits for. With no server it tries again after 1, 2, 4
 * and so on to 60 seconds, and the game plays as it does without this.
 *
 * [name] is the player's name in the games, which the server is told when it
 * takes it (3 to 15 plain characters) and does not have it yet. One he never
 * typed ([typed] is false) is only a new player's: he is one player in all his
 * games, and the game where he left the name alone must not take his away.
 *
 * [after] is the client this one follows in the same run: the runtime's client
 * is one, so this waits until that one has let go of it.
 */
class SocialClient(
    private val server: HttpUrl,
    private val identity: () -> SocialIdentity,
    private val name: String,
    private val typed: Boolean,
    private val core: SocialCore,
    http: OkHttpClient = OkHttpClient(),
    private val firstWaitMs: Long = 1_000,
    after: SocialClient? = null,
) {
    private val http = http.newBuilder()
        .connectTimeout(10, TimeUnit.SECONDS)
        .callTimeout(20, TimeUnit.SECONDS)
        .pingInterval(30, TimeUnit.SECONDS)
        // The token is this server's alone.
        .followRedirects(false)
        .build()
    private val stopping = CountDownLatch(1)
    private var before: Thread? = after?.thread
    private val thread = Thread({ run() }, "social")
    // OkHttp's threads forget it when the server does.
    @Volatile private var token: String? = null

    fun start() = thread.start()

    /** The runtime's client is as if it had never been from here on. Does not wait for the connection to close. */
    fun stop() {
        stopping.countDown()
        // A question the server has not answered yet would keep the thread.
        http.dispatcher.cancelAll()
        core.off()
        core.wake()
    }

    fun join(ms: Long) = thread.join(ms)

    /** Why a connection could not be made or did not last, as the menu says it (SocialPages), and how long the server wants to be left. */
    private class Lost(val why: String, val waitMs: Long = 0) : Exception(why)

    private val stopped: Boolean get() = stopping.count == 0L

    private fun run() {
        before?.join()
        before = null
        var failures = 0
        var why = ""
        try {
            while (!stopped) {
                core.connecting(why)
                // stop() may have come between the two.
                if (stopped) break
                var asked = 0L
                val since = System.nanoTime()
                try {
                    // A server that takes a player and drops him at once is one that fails.
                    if (connection() && System.nanoTime() - since >= TimeUnit.MILLISECONDS.toNanos(LASTED_MS)) failures = 0
                    why = NETWORK
                } catch (e: Lost) {
                    why = e.why
                    asked = e.waitMs
                } catch (_: JSONException) {
                    why = REFUSED
                } catch (_: Exception) {
                    // Whatever the phone's network, keys or storage threw: the game goes on without friends.
                    why = NETWORK
                }
                val own = (firstWaitMs shl failures.coerceAtMost(6)).coerceAtMost(LONGEST_WAIT_MS)
                failures++
                // Every player's connection ends at once when the server is
                // started again: they do not all come back in the same second.
                val wait = maxOf(asked, own) + ThreadLocalRandom.current().nextLong(maxOf(own / 4, firstWaitMs * 4) + 1)
                stopping.await(wait, TimeUnit.MILLISECONDS)
            }
        } finally {
            core.off()
            http.dispatcher.executorService.shutdown()
            http.connectionPool.evictAll()
        }
    }

    /** One connection, until it ends. True when the server had taken it. */
    private fun connection(): Boolean {
        val bearer = token ?: signIn().also { token = it }
        val ended = AtomicReference<Lost?>()
        val up = CountDownLatch(1)
        val end = { lost: Lost -> if (ended.compareAndSet(null, lost)) core.wake() }
        val socket = http.newWebSocket(
            Request.Builder().url(at("ws")).header("Authorization", "Bearer $bearer").build(),
            object : WebSocketListener() {
                override fun onMessage(webSocket: WebSocket, text: String) {
                    if (stopped || ended.get() != null) return
                    if (core.heard(text)) up.countDown() else end(Lost(REFUSED))
                }

                override fun onClosing(webSocket: WebSocket, code: Int, reason: String) = end(Lost(NETWORK))

                override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) {
                    if (response?.code == 401) token = null
                    end(response?.let(::lost) ?: Lost(NETWORK))
                }
            },
        )
        try {
            while (ended.get() == null && !stopped) {
                val request = core.take(TAKE_MS) ?: continue
                if (request.method == "WS") socket.send(request.body) else carry(request)
            }
        } finally {
            socket.close(1000, null)
            // The server may be gone without a word: nothing of this connection is worth waiting for.
            if (up.count != 0L || ended.get() != null) socket.cancel()
        }
        val lost = ended.get()
        if (up.count != 0L && lost != null) throw lost
        return true
    }

    /** One of the player's requests. An answer that never came is not asked for again: he has seen it fail. */
    private fun carry(request: SocialRequest) {
        var status = 0
        var body = ""
        try {
            for (again in listOf(false, true)) {
                val bearer = token ?: signIn().also { token = it }
                ask(request.method, request.path.removePrefix("/"), request.body, bearer) { answer, text ->
                    status = answer.code
                    body = text
                }
                if (status != 401) break
                // Signed in too long ago, or the server has forgotten it: once more, as new.
                token = null
                if (again) break
            }
        } catch (_: Exception) {
            status = 0
        }
        core.answered(request.id, status, body)
    }

    private fun signIn(): String {
        val me = identity()
        val nonce = post("v1/auth/challenge", "{}").getString("nonce")
        val signature = me.sign(server.host, nonce)
        val session = post(
            "v1/auth/verify",
            JSONObject().put("nonce", nonce).put("public_key", me.publicKey).put("signature", signature).toString(),
        )
        val bearer = session.getString("token")
        if (NAME.matches(name) && name != session.optString("gamertag") && (typed || session.optBoolean("new"))) {
            // Refused or unanswered, the player keeps the name the server knows: no reason to be without friends.
            try {
                ask("PATCH", "v1/me", JSONObject().put("gamertag", name).toString(), bearer) { _, _ -> }
            } catch (_: IOException) {
            }
        }
        return bearer
    }

    private fun post(path: String, body: String): JSONObject {
        var said = JSONObject()
        ask("POST", path, body, null) { answer, text ->
            if (!answer.isSuccessful) throw lost(answer)
            said = JSONObject(text)
        }
        return said
    }

    private fun ask(method: String, path: String, body: String, bearer: String?, answered: (Response, String) -> Unit) {
        val content = if (method == "GET" || (method == "DELETE" && body.isEmpty())) null else body.ifEmpty { "{}" }.toRequestBody(JSON)
        val request = Request.Builder().url(at(path)).method(method, content)
        if (bearer != null) request.header("Authorization", "Bearer $bearer")
        http.newCall(request.build()).execute().use { answer ->
            val source = answer.body!!.source()
            // The longest list of friends there is does not come near this.
            if (source.request(LARGEST_ANSWER + 1)) throw IOException("the answer is too long")
            answered(answer, source.buffer.readUtf8())
        }
    }

    private fun lost(answer: Response): Lost {
        val seconds = answer.header("Retry-After")?.toLongOrNull()?.coerceIn(0, 600) ?: 0
        return Lost(
            when (answer.code) {
                429, 503 -> BUSY
                // Nothing at the address: there is no friends server there (yet).
                404 -> NETWORK
                in 400..499 -> REFUSED
                else -> NETWORK
            },
            seconds * 1000,
        )
    }

    // The path may bring a query (v1/lookup?code=).
    private fun at(path: String): HttpUrl =
        checkNotNull(server.newBuilder().addPathSegment("").build().resolve(path)) { path }

    companion object {
        /** Why there is no connection: no answer, one that is not a friends server's or refuses this copy, or one that asks to wait. */
        const val NETWORK = "network"
        const val REFUSED = "refused"
        const val BUSY = "busy"

        private const val LONGEST_WAIT_MS = 60_000L
        /** How long a connection holds before the next failure counts as the first. */
        private const val LASTED_MS = 60_000L
        private const val TAKE_MS = 1_000
        private const val LARGEST_ANSWER = 1L shl 20
        private val JSON = "application/json".toMediaType()
        private val NAME = Regex("(?=.{3,15}$)[A-Za-z][A-Za-z0-9_-]*(?: [A-Za-z0-9_-]+)*")

        /**
         * The server's address as a player types it: https:// need not be
         * written, and nothing is the project's own. Null for no address, and
         * for one without TLS, over which the sign-in could be stolen.
         */
        fun address(typed: String): HttpUrl? {
            val text = typed.trim().ifEmpty { Prefs.DEFAULT_SOCIAL_ADDRESS }
            val url = (if ("://" in text) text else "https://$text").toHttpUrlOrNull() ?: return null
            return url.takeIf { it.isHttps && it.query == null && it.fragment == null && it.username.isEmpty() && it.password.isEmpty() }
        }
    }
}
