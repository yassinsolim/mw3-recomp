package com.mw2.recomp

import java.io.File
import java.math.BigInteger
import java.security.AlgorithmParameters
import java.security.KeyFactory
import java.security.Signature
import java.security.spec.ECGenParameterSpec
import java.security.spec.ECParameterSpec
import java.security.spec.ECPoint
import java.security.spec.ECPublicKeySpec
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import okhttp3.mockwebserver.Dispatcher
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.RecordedRequest
import okhttp3.mockwebserver.SocketPolicy
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

/** The connection to the friends server, against a server of the test's own that can refuse, forget and hang up. */
class SocialClientTest {
    @get:Rule
    val folder = TemporaryFolder()

    /** The runtime's client, as far as the connection can tell. */
    private class Core : SocialCore {
        val connecting = LinkedBlockingQueue<String>()
        val heard = LinkedBlockingQueue<String>()
        val answers = LinkedBlockingQueue<Triple<Int, Int, String>>()
        val asks = LinkedBlockingQueue<SocialRequest>()
        val nothing = SocialRequest(0, "", "", "")

        @Volatile var ended = false

        override fun connecting(why: String) { connecting += why }
        override fun off() { ended = true }
        override fun heard(message: String): Boolean { heard += message; return message != "nonsense" }
        override fun answered(id: Int, status: Int, body: String) { answers += Triple(id, status, body) }
        override fun take(waitMs: Int): SocialRequest? = asks.poll(waitMs.toLong(), TimeUnit.MILLISECONDS)?.takeIf { it !== nothing }
        override fun wake() { asks += nothing }
    }

    private val core = Core()
    private val server = MockWebServer()
    private val sockets = LinkedBlockingQueue<WebSocket>()
    private val said = LinkedBlockingQueue<String>()
    private val requests = CopyOnWriteArrayList<Pair<String, String?>>()
    private var verified: JSONObject? = null
    private var tokens = 0
    private var gamertag = "Player"
    private var isNew = false

    /** What the server says instead of its usual answer; a path's answers are used up in order. */
    private val instead = java.util.concurrent.ConcurrentHashMap<String, ArrayDeque<MockResponse>>()
    private var client: SocialClient? = null

    private fun instead(path: String, vararg answers: MockResponse) { instead[path] = ArrayDeque(answers.toList()) }

    private fun json(body: String) = MockResponse().setHeader("Content-Type", "application/json").setBody(body)

    private inner class Server : Dispatcher() {
        @Synchronized
        override fun dispatch(request: RecordedRequest): MockResponse {
            val path = request.path!!.removePrefix("/social/")
            requests += "${request.method} $path" to request.getHeader("Authorization")
            instead[path]?.removeFirstOrNull()?.let { return it }
            return when (path) {
                "v1/auth/challenge" -> json("""{"nonce":"n1","expires_in_s":60}""")
                "v1/auth/verify" -> {
                    verified = JSONObject(request.body.readUtf8())
                    json("""{"token":"t${++tokens}","expires_in_s":86400,"gamertag":"$gamertag","new":$isNew}""")
                }
                "ws" -> MockResponse().withWebSocketUpgrade(object : WebSocketListener() {
                    override fun onOpen(webSocket: WebSocket, response: Response) {
                        webSocket.send("""{"type":"hello"}""")
                        sockets += webSocket
                    }
                    override fun onMessage(webSocket: WebSocket, text: String) { said += text }
                    override fun onClosing(webSocket: WebSocket, code: Int, reason: String) { webSocket.close(code, null) }
                })
                "v1/friends/request" -> json("""{"asked":${request.body.readUtf8()}}""")
                "v1/me" -> json(request.body.readUtf8())
                else -> json("{}")
            }
        }
    }

    private val identity by lazy { SocialIdentity.load(File(folder.root, "key")) { null } }

    @Before
    fun aServer() {
        server.dispatcher = Server()
        server.start()
    }

    @After
    fun theEnd() {
        client?.run {
            stop()
            join(5_000)
        }
        server.shutdown()
    }

    private fun start(name: String = "Player", typed: Boolean = true, after: SocialClient? = null, key: () -> SocialIdentity = { identity }) {
        client = SocialClient(server.url("/social"), key, name, typed, core, firstWaitMs = 20, after = after).also { it.start() }
    }

    private fun <T> LinkedBlockingQueue<T>.next(): T = checkNotNull(poll(10, TimeUnit.SECONDS)) { "nothing came" }
    private fun count(what: String) = requests.count { it.first == what }

    private fun up() {
        assertEquals("", core.connecting.next())
        assertEquals("""{"type":"hello"}""", core.heard.next())
    }

    @Test
    fun signsInWithTheKeyAndBringsTheServersFirstMessage() {
        start()
        up()
        val answer = verified!!
        assertEquals("n1", answer.getString("nonce"))
        assertEquals(identity.publicKey, answer.getString("public_key"))
        val message = "mw2-social-auth-v1\n${server.hostName}\nn1\n${identity.xuid}"
        assertTrue(verifies(answer.getString("public_key"), message, answer.getString("signature")))
        assertFalse("bound to this server", verifies(answer.getString("public_key"), message.replace(server.hostName, "other"), answer.getString("signature")))
        assertEquals("Bearer t1", requests.last { it.first == "GET ws" }.second)
        assertEquals("a name the server has is not sent again", 0, count("PATCH v1/me"))
    }

    @Test
    fun carriesWhatThePlayerAsksAndItsAnswer() {
        start()
        up()
        core.asks += SocialRequest(7, "POST", "/v1/friends/request", """{"code":"ABCD-EFGH"}""")
        assertEquals(Triple(7, 200, """{"asked":{"code":"ABCD-EFGH"}}"""), core.answers.next())
        assertEquals("Bearer t1", requests.last().second)
        core.asks += SocialRequest(0, "WS", "", """{"type":"presence"}""")
        assertEquals("""{"type":"presence"}""", said.next())
    }

    @Test
    fun comesBackWithTheSameSignInWhenTheConnectionEnds() {
        start()
        up()
        sockets.next().close(1001, "restarting")
        assertEquals("network", core.connecting.next())
        assertEquals("""{"type":"hello"}""", core.heard.next())
        assertEquals("signed in once", 1, count("POST v1/auth/verify"))
        assertEquals(2, count("GET ws"))
    }

    @Test
    fun signsInAgainWhenTheServerHasForgottenIt() {
        instead("ws", MockResponse().setResponseCode(401))
        start()
        assertEquals("", core.connecting.next())
        assertEquals("refused", core.connecting.next())
        core.heard.next()
        assertEquals(2, count("POST v1/auth/verify"))
        assertEquals("Bearer t2", requests.last { it.first == "GET ws" }.second)
    }

    @Test
    fun aRequestWithAnOldSignInIsAskedOnceMoreAsNew() {
        start()
        up()
        instead("v1/friends", MockResponse().setResponseCode(401))
        core.asks += SocialRequest(1, "GET", "/v1/friends", "")
        assertEquals(Triple(1, 200, "{}"), core.answers.next())
        assertEquals("Bearer t2", requests.last().second)

        instead("v1/friends", MockResponse().setResponseCode(401), MockResponse().setResponseCode(401).setBody("no"))
        core.asks += SocialRequest(2, "GET", "/v1/friends", "")
        assertEquals("and no more than once", Triple(2, 401, "no"), core.answers.next())
    }

    @Test
    fun aBusyServerIsLeftAloneAsLongAsItAsks() {
        instead("v1/auth/challenge", MockResponse().setResponseCode(503).setHeader("Retry-After", "1"))
        start()
        assertEquals("", core.connecting.next())
        val before = System.nanoTime()
        assertEquals("busy", core.connecting.next())
        // One second from the answer; the answer itself came after `before` by next to nothing.
        assertTrue(System.nanoTime() - before > 800_000_000)
        core.heard.next()
    }

    @Test
    fun anotherSitesAnswerIsNoFriendsServer() {
        instead("v1/auth/challenge", MockResponse().setResponseCode(404), MockResponse().setBody("<html>Welcome</html>"))
        start()
        assertEquals("", core.connecting.next())
        assertEquals("nothing there is a server not there yet", "network", core.connecting.next())
        assertEquals("refused", core.connecting.next())
        core.heard.next()
    }

    @Test
    fun anotherSitesSocketIsNoFriendsServer() {
        start()
        up()
        sockets.next().send("nonsense")
        assertEquals("nonsense", core.heard.next())
        // It had been taken before: what follows is an ordinary new connection.
        assertEquals("network", core.connecting.next())
        assertEquals("""{"type":"hello"}""", core.heard.next())
    }

    @Test
    fun aRequestWhoseConnectionBreaksIsAnsweredAsUnanswered() {
        start()
        up()
        instead("v1/friends", MockResponse().setSocketPolicy(SocketPolicy.DISCONNECT_DURING_RESPONSE_BODY).setBody("x".repeat(100_000)))
        core.asks += SocialRequest(3, "GET", "/v1/friends", "")
        val (id, status, _) = core.answers.next()
        assertEquals(3 to 0, id to status)
    }

    @Test
    fun withNoServerItKeepsTryingAndStopsWhenTold() {
        server.shutdown()
        start()
        assertEquals("", core.connecting.next())
        assertEquals("network", core.connecting.next())
        assertEquals("network", core.connecting.next())
        client!!.stop()
        client!!.join(5_000)
        assertTrue(core.ended)
        core.connecting.clear()
        assertNull("the thread has ended", core.connecting.poll(300, TimeUnit.MILLISECONDS))
    }

    @Test
    fun aKeyThatCannotBeHadIsAskedForAgain() {
        var asked = 0
        start(key = { if (++asked < 3) throw SecurityException("the key store is busy") else identity })
        assertEquals("", core.connecting.next())
        assertEquals("network", core.connecting.next())
        assertEquals("network", core.connecting.next())
        assertEquals("""{"type":"hello"}""", core.heard.next())
    }

    @Test
    fun aServerThatHangsUpAtOnceIsAskedLessAndLess() {
        start()
        val begun = System.nanoTime()
        repeat(6) {
            core.heard.next()
            sockets.next().close(1001, "full")
        }
        core.heard.next()
        // 20 + 40 + 80 + 160 + 320 + 640, and not six times the first wait.
        assertTrue(System.nanoTime() - begun > 1_200_000_000)
    }

    @Test
    fun theNextClientWaitsForTheLast() {
        start()
        up()
        val first = client!!
        val held = java.util.concurrent.CountDownLatch(1)
        core.asks.clear()
        start(after = first) { held.countDown(); identity }
        assertFalse("while the first runs", held.await(300, TimeUnit.MILLISECONDS))
        first.stop()
        assertTrue(held.await(10, TimeUnit.SECONDS))
        assertEquals("", core.connecting.next())
        assertEquals("""{"type":"hello"}""", core.heard.next())
    }

    @Test
    fun tellsTheServerANameItCanHave() {
        start("Ghost Rider")
        up()
        assertEquals(1, count("PATCH v1/me"))
        assertEquals("Bearer t1", requests.first { it.first == "PATCH v1/me" }.second)
    }

    @Test
    fun aNameNobodyTypedIsOnlyANewPlayers() {
        start("Retroid Flip", typed = false)
        up()
        assertEquals("the name from another game stays", 0, count("PATCH v1/me"))
        client!!.stop()
        client!!.join(5_000)
        core.connecting.clear()
        core.asks.clear()
        isNew = true
        start("Retroid Flip", typed = false)
        up()
        assertEquals(1, count("PATCH v1/me"))
    }

    @Test
    fun aRefusedNameIsNoReasonToBeWithoutFriends() {
        instead("v1/me", MockResponse().setResponseCode(422))
        start("Ghost Rider")
        up()
    }

    @Test
    fun aNameTheServerWouldRefuseStaysHere() {
        start("[TAG] Ünal")
        up()
        assertEquals(0, count("PATCH v1/me"))
    }

    @Test
    fun theAddressAPlayerTypes() {
        assertEquals("https://mw3.yassin.app/social", SocialClient.address("  ").toString())
        assertEquals("https://friends.example.org/", SocialClient.address("friends.example.org").toString())
        assertEquals("https://friends.example.org:8443/a", SocialClient.address(" https://friends.example.org:8443/a ").toString())
        assertNotNull(SocialClient.address("192.168.1.5:3078"))
        assertNull("the sign-in could be stolen", SocialClient.address("http://friends.example.org"))
        assertNull(SocialClient.address("wss://friends.example.org"))
        assertNull(SocialClient.address("friends.example.org/?a=1"))
        assertNull(SocialClient.address("me:secret@friends.example.org"))
        assertNull(SocialClient.address("not an address"))
    }

    private fun verifies(publicKey: String, message: String, signature: String): Boolean {
        val point = bytes(publicKey)
        val curve = AlgorithmParameters.getInstance("EC").run {
            init(ECGenParameterSpec("secp256r1"))
            getParameterSpec(ECParameterSpec::class.java)
        }
        val key = ECPublicKeySpec(ECPoint(BigInteger(1, point.copyOfRange(1, 33)), BigInteger(1, point.copyOfRange(33, 65))), curve)
        return Signature.getInstance("SHA256withECDSA").run {
            initVerify(KeyFactory.getInstance("EC").generatePublic(key))
            update(message.toByteArray())
            verify(bytes(signature))
        }
    }

    private fun bytes(hex: String) = hex.chunked(2).map { it.toInt(16).toByte() }.toByteArray()
}
