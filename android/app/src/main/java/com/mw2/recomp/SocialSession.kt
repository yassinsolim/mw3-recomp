package com.mw2.recomp

import android.content.Context
import java.io.IOException
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicReference
import okhttp3.HttpUrl
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONObject

/**
 * One sign-in to the friends server, and the requests made with it: those of
 * the game's friends (SocialClient) and those for the gamer cards and the
 * achievements (SocialCloud). Everything here waits for the server.
 *
 * [name] and [typed] are SocialClient's.
 */
class SocialSession(
    private val server: HttpUrl,
    private val identity: () -> SocialIdentity,
    private val name: String,
    private val typed: Boolean,
) {
    class Answer(val status: Int, val body: String, val retryAfter: String?) {
        val good: Boolean get() = status in 200..299
    }

    /** The server answered, but not with what was asked for. */
    class Refused(val answer: Answer) : IOException("the friends server answered ${answer.status}")

    // OkHttp's threads forget it when the server does.
    private val token = AtomicReference<String?>()

    /** What the server takes a signature for: mw2-social's text until one wants xenon-live's. */
    private var purpose = SocialIdentity.MW2_SOCIAL

    /** The token, signing in for it when there is none. */
    fun bearer(http: OkHttpClient): String =
        token.get() ?: synchronized(this) { token.get() ?: signIn(http).also(token::set) }

    /** The server no longer takes [bearer]. */
    fun forget(bearer: String) { token.compareAndSet(bearer, null) }

    /** One request, asked once more as new when the sign-in was too old. */
    fun call(http: OkHttpClient, method: String, path: String, body: String = ""): Answer {
        for (again in listOf(false, true)) {
            val bearer = bearer(http)
            val answer = ask(http, method, path, body, bearer)
            if (answer.status != 401) return answer
            forget(bearer)
            if (again) return answer
        }
        error("unreachable")
    }

    // The path may bring a query (v1/lookup?code=).
    fun at(path: String): HttpUrl =
        checkNotNull(server.newBuilder().addPathSegment("").build().resolve(path)) { path }

    private fun signIn(http: OkHttpClient): String {
        val me = identity()
        var answer = verify(http, me)
        // xenon-live takes mw2-social's text only where it was told to. Another
        // challenge either way: this one is used up.
        if (answer.status == 401) {
            val first = purpose
            purpose = if (first == SocialIdentity.MW2_SOCIAL) SocialIdentity.XENON_LIVE else SocialIdentity.MW2_SOCIAL
            val other = verify(http, me)
            if (other.good) answer = other else purpose = first
        }
        val session = read(answer)
        val bearer = session.getString("token")
        if (NAME.matches(name) && name != session.optString("gamertag") && (typed || session.optBoolean("new"))) {
            // Refused or unanswered, the player keeps the name the server knows: no reason to be without friends.
            try {
                ask(http, "PATCH", "v1/me", JSONObject().put("gamertag", name).toString(), bearer)
            } catch (_: IOException) {
            }
        }
        return bearer
    }

    private fun verify(http: OkHttpClient, me: SocialIdentity): Answer {
        val nonce = read(ask(http, "POST", "v1/auth/challenge", "{}", null)).getString("nonce")
        val body = JSONObject().put("nonce", nonce).put("public_key", me.publicKey)
            .put("signature", me.sign(server.host, nonce, purpose))
        return ask(http, "POST", "v1/auth/verify", body.toString(), null)
    }

    private fun read(answer: Answer): JSONObject {
        if (!answer.good) throw Refused(answer)
        return JSONObject(answer.body)
    }

    private fun ask(http: OkHttpClient, method: String, path: String, body: String, bearer: String?): Answer {
        val content = if (method == "GET" || (method == "DELETE" && body.isEmpty())) null else body.ifEmpty { "{}" }.toRequestBody(JSON)
        val request = Request.Builder().url(at(path)).method(method, content)
        if (bearer != null) request.header("Authorization", "Bearer $bearer")
        return http.newCall(request.build()).execute().use { answer ->
            val source = answer.body!!.source()
            // The longest list of friends there is does not come near this.
            if (source.request(LARGEST_ANSWER + 1)) throw IOException("the answer is too long")
            Answer(answer.code, source.buffer.readUtf8(), answer.header("Retry-After"))
        }
    }

    companion object {
        private const val LARGEST_ANSWER = 1L shl 20
        private val JSON = "application/json".toMediaType()
        private val NAME = Regex("(?=.{3,15}$)[A-Za-z][A-Za-z0-9_-]*(?: [A-Za-z0-9_-]+)*")

        /**
         * For where no SocialClient runs (a campaign, the Achievements screen):
         * the player's own sign-in, or null for one who has never been signed in
         * on this device. He is not made a player of the server behind his back.
         */
        fun ofPlayer(context: Context, prefs: Prefs): SocialSession? {
            if (!prefs.social || prefs.networkBackend != "server" || !SocialKeyProvider.keyFile(context).isFile) return null
            val server = SocialClient.address(prefs.socialAddress) ?: return null
            return SocialSession(server, SocialKeyProvider.identity(context), prefs.playerName, prefs.playerNameChosen)
        }

        /** [http] as the friends server is asked with. */
        fun client(http: OkHttpClient): OkHttpClient = http.newBuilder()
            .connectTimeout(10, TimeUnit.SECONDS)
            .callTimeout(20, TimeUnit.SECONDS)
            .pingInterval(30, TimeUnit.SECONDS)
            // The token is this server's alone.
            .followRedirects(false)
            .build()
    }
}
