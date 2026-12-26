// The friends server's client (runtime/online/social_client.h) against messages
// and answers the test writes, as the server's DESIGN.md has them: what each
// changes, what is asked of the server and with what bytes, and what is refused.
//
//   * nothing is sent before the hello, and a hello replaces everything;
//   * friends: asking, accepting, declining, taking back, removing, blocking;
//   * parties: made, joined, opened, led, left, kicked from; the leader's
//     session goes to the party once, and only then is a member led to it;
//   * joins: only this title's and this release's sessions, once each;
//   * a connection that drops takes the presences, the party and the questions
//     with it, keeps the friends, and answers to old questions change nothing;
//   * presence: the newest only, and no two within two seconds;
//   * bytes that are not the protocol end the connection and change nothing.
#include "online/json.h"
#include "online/service.h"
#include "online/social_client.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

namespace
{
    using namespace online::social;
    using std::chrono::milliseconds;
    using std::chrono::seconds;
    namespace json = online::json;

    int g_failures = 0, g_checks = 0;
    void Check(bool ok, const std::string& what)
    {
        g_checks++;
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }

    constexpr uint32_t kTitle = 0x415608C3, kNetwork = 0x00030001;
    constexpr uint64_t kMe = 0x0009000000000001, kAda = 0x0009000000000002, kBob = 0x0009000000000003;

    std::string Hex(uint64_t value, int digits)
    {
        char text[20];
        std::snprintf(text, sizeof text, "%0*llx", digits, static_cast<unsigned long long>(value));
        return text;
    }
    std::string User(uint64_t xuid, const char* name)
    {
        return "\"xuid\":\"" + Hex(xuid, 16) + "\",\"gamertag\":\"" + name + "\",\"friend_code\":\"ABCD-EFG" + Hex(xuid & 15, 1) + "\"";
    }
    std::string SessionHex(uint8_t fill) { std::string text; for (int i = 0; i < 60; i++) text += Hex(fill, 2); return text; }
    std::string SessionJson(uint8_t fill, uint32_t title = kTitle, uint32_t network = kNetwork)
    {
        return "\"title_id\":\"" + Hex(title, 8) + "\",\"network_version\":" + std::to_string(network) +
               ",\"xsession_info\":\"" + SessionHex(fill) + "\"";
    }
    // A friend, in the menus of nothing or in a lobby others can join.
    std::string Player(uint64_t xuid, const char* name, const std::string& session = {})
    {
        return "{" + User(xuid, name) + (session.empty() ? ",\"online\":false,\"presence\":null}"
            : ",\"online\":true,\"presence\":{\"state\":\"lobby\",\"rich_presence\":\"Raid\",\"joinable\":true," + session + "}}");
    }
    std::string PartyJson(uint64_t leader, int revision, const std::string& session = "null", const char* id = "abc123")
    {
        return std::string("{\"id\":\"") + id + "\",\"leader\":\"" + Hex(leader, 16) + "\",\"open\":false,\"max_members\":8,\"revision\":" +
               std::to_string(revision) + ",\"members\":[" + Player(kMe, "Me") + "," + Player(kAda, "Ada") + "],\"session\":" + session + "}";
    }
    std::string Hello(const std::string& friends = {}, const std::string& more = {})
    {
        return "{\"type\":\"hello\",\"me\":{" + User(kMe, "Me") + "},\"friends\":[" + friends + "]" +
               (more.empty() ? ",\"incoming\":[],\"outgoing\":[],\"blocked\":[],\"party\":null,\"invites\":[]" : more) + "}";
    }

    // What the client shows, read back as a screen reads it.
    struct Shown
    {
        json::Value value;
        explicit Shown(const Client& client, Clock::time_point now = Clock::now())
        {
            Check(json::Parser(text = client.Snapshot(now)).Parse(value), "a snapshot is JSON");
        }
        const json::Value& operator[](const char* name) const { return value[name]; }
        size_t Count(const char* name) const { return value[name].list.size(); }
        std::string text;
    };

    // The next HTTP request; the presences between are not what is asked about.
    std::optional<Request> Asked(Client& client)
    {
        while (auto request = client.Take(milliseconds(0)))
            if (request->method != "WS") return request;
        return std::nullopt;
    }
    bool Is(const std::optional<Request>& request, const char* method, const std::string& path)
    {
        if (request && request->method == method && request->path == path) return true;
        std::fprintf(stderr, "  asked: %s\n", request ? (request->method + " " + request->path + " " + request->body).c_str() : "nothing");
        return false;
    }
    std::string LastNotice(Client& client, Notice::Kind kind)
    {
        std::string who = "(none)";
        for (Notice notice; client.NextNotice(notice);)
            if (notice.kind == kind) who = notice.who;
        return who;
    }
    online::Joinable Lobby(uint8_t fill)
    {
        online::Joinable joinable;
        std::memset(joinable.session, fill, sizeof joinable.session);
        return joinable;
    }
    bool Joined(Client& client, uint8_t fill)
    {
        online::Invite invite, again;
        return client.NextJoin(invite) && invite.session[0] == fill && invite.session[59] == fill && !client.NextJoin(again);
    }

    void Json()
    {
        const auto parses = [](std::string_view text) { json::Value value; return json::Parser(text).Parse(value); };
        json::Value value;
        Check(json::Parser(R"({"a":"\u00e9\ud83d\ude00\n","b":[1,-2,true,null]})").Parse(value), "json: an object");
        Check(value["a"].Text() == "\xc3\xa9\xf0\x9f\x98\x80\n", "json: escapes come out as UTF-8");
        Check(value["b"].list.size() == 4 && value["b"].list[1].Number() == -2 && value["b"].list[2].Is(), "json: a list");
        Check(!value["none"] && value["none"]["deeper"].Text().empty(), "json: what is not there is empty");
        for (const char* bad : { "", "{", "{\"a\":}", "[1,]", "{\"a\":1}x", "\"\\u12\"", "\"\\ud83d\"", "\"open", "nul", "{1:2}" })
            Check(!parses(bad), std::string("json: refused: ") + bad);
        Check(!parses(std::string(100000, '[')), "json: depth is bounded");
        std::string quoted;
        json::Quote(quoted, "a\"\\\n\x01");
        json::Value back;
        Check(json::Parser(quoted).Parse(back) && back.Text() == "a\"\\\n\x01", "json: what is quoted reads back");
    }

    void Linking()
    {
        Client client(kTitle, kNetwork);
        Check(!client.On() && Shown(client)["link"].Text() == "off", "a client starts off");
        Check(!client.AddFriend("ABCD-EFGH") && !client.CreateParty() && !client.JoinFriend(kAda), "off: nothing can be asked");
        const online::Joinable lobby = Lobby(1);
        client.SetJoinable(&lobby);
        Check(!client.Take(milliseconds(0)), "off: nothing is sent");
        client.Connecting("no_network");
        Check(client.On() && Shown(client)["link"].Text() == "connecting" && Shown(client)["why"].Text() == "no_network", "why it is not up is shown");
        Check(!client.Heard(R"({"type":"presence"})"), "a message before the hello is not the server's");
        Check(!client.Take(milliseconds(0)), "connecting: nothing is sent");
        Check(client.Heard(Hello(Player(kAda, "Ada", SessionJson(7)))), "the hello");
        const Shown shown(client);
        Check(shown["link"].Text() == "up" && shown["me"]["name"].Text() == "Me" && shown["me"]["code"].Text() == "ABCD-EFG1", "who this player is");
        Check(shown.Count("friends") == 1 && shown["friends"].list[0]["joinable"].Is() && shown["friends"].list[0]["where"].Text() == "Raid", "a friend's lobby");
        const auto presence = client.Take(milliseconds(0));
        Check(presence && presence->method == "WS" && presence->body.find("\"state\":\"lobby\"") != std::string::npos &&
                  presence->body.find(SessionHex(1)) != std::string::npos, "the lobby made before the connection is told after it");

        for (const char* bad : { "", "{}", "not json", R"({"type":"presence"})", R"({"type":"friend_request","from":{"xuid":"zz"}})",
                                 R"({"type":"hello","me":{"xuid":"1111000000000001"}})", R"({"type":"party","party":{}})" })
        {
            const std::string before = client.Snapshot();
            const bool taken = client.Heard(bad);
            Check((!taken || std::strcmp(bad, "{}") == 0) && client.Snapshot() == before, std::string("changes nothing: ") + bad);
        }
        Check(client.Heard(R"({"type":"something_new","x":1})"), "a newer server's message is passed over");
        client.Heard(R"({"type":"error","code":"bad_presence","message":""})");
        Check(LastNotice(client, Notice::Kind::Failed) == "bad_presence", "the server's error is said");

        client.Off();
        Check(!client.On() && Shown(client).Count("friends") == 0 && !client.Take(milliseconds(0)), "off again: as if there were no server");
    }

    void Friendship()
    {
        Client client(kTitle, kNetwork);
        client.Connecting();
        client.Heard(Hello());
        Check(!client.AddFriend(""), "no code is no request");
        Check(client.AddFriend("abcd efg2"), "a code as it is typed");
        auto asked = Asked(client);
        Check(Is(asked, "POST", "/v1/friends/request") && asked->body == R"({"code":"abcd efg2"})", "a friend is asked by code");
        Notice early;
        Check(!client.NextNotice(early), "nothing is said to be sent before the server has it");
        client.Answered(asked->id, 200, "{\"status\":\"sent\",\"player\":{" + User(kAda, "Ada") + "}}");
        Check(Shown(client).Count("outgoing") == 1 && LastNotice(client, Notice::Kind::FriendAsked) == "Ada", "the request waits, and is said to be sent");
        Check(client.Heard("{\"type\":\"friend_added\",\"friend\":" + Player(kAda, "Ada") + "}"), "she accepts");
        Check(Shown(client).Count("outgoing") == 0 && Shown(client).Count("friends") == 1, "a friend, and no request");
        Check(LastNotice(client, Notice::Kind::FriendAdded) == "Ada", "the player is told");

        client.AddFriend("XXXX-XXXX");
        client.Answered(Asked(client)->id, 404, R"({"error":{"code":"not_found","message":""}})");
        Check(LastNotice(client, Notice::Kind::Failed) == "not_found", "a wrong code is said");
        client.AddFriend("XXXX-XXXX");
        client.Answered(Asked(client)->id, 0, "");
        Check(LastNotice(client, Notice::Kind::Failed) == "no_answer", "no answer is said");

        Check(!client.AcceptFriend(kBob) && !client.DeclineFriend(kBob), "nobody asked");
        client.Heard("{\"type\":\"friend_request\",\"from\":{" + User(kBob, "Bob") + "}}");
        client.Heard("{\"type\":\"friend_request\",\"from\":{" + User(kBob, "Bob") + "}}");
        Check(Shown(client).Count("incoming") == 1 && LastNotice(client, Notice::Kind::FriendRequest) == "Bob", "one request however often it is heard");
        Check(client.AcceptFriend(kBob), "accepting");
        asked = Asked(client);
        Check(Is(asked, "POST", "/v1/friends/accept") && asked->body == "{\"xuid\":\"" + Hex(kBob, 16) + "\"}", "accepted by XUID");
        client.Answered(asked->id, 200, "{}");
        client.Heard("{\"type\":\"friend_added\",\"friend\":" + Player(kBob, "Bob") + "}");
        Check(Shown(client).Count("incoming") == 0 && Shown(client).Count("friends") == 2, "accepted");

        client.Heard("{\"type\":\"friend_removed\",\"xuid\":\"" + Hex(kBob, 16) + "\"}");
        Check(Shown(client).Count("friends") == 1, "he removed this player");
        client.Heard("{\"type\":\"friend_request\",\"from\":{" + User(kBob, "Bob") + "}}");
        client.DeclineFriend(kBob);
        asked = Asked(client);
        Check(Is(asked, "POST", "/v1/friends/decline"), "declining");
        client.Answered(asked->id, 200, "{}");
        Check(Shown(client).Count("incoming") == 0, "declined");

        Check(client.RemoveFriend(kAda) && Is(Asked(client), "DELETE", "/v1/friends/" + Hex(kAda, 16)), "removing");
        Check(!client.RemoveFriend(kBob), "not a friend");
        Check(!client.Block(kMe) && client.Block(kAda), "blocking anyone but oneself");
        asked = Asked(client);
        Check(Is(asked, "POST", "/v1/friends/block"), "blocked at the server");
        client.Answered(asked->id, 200, "{}");
        Check(Shown(client).Count("friends") == 0 && Shown(client)["blocked"].list[0]["name"].Text() == "Ada", "blocked, by name, and no friend");
        client.Unblock(kAda);
        client.Answered(Asked(client)->id, 200, "{}");
        Check(Shown(client).Count("blocked") == 0, "unblocked");

        client.SetName("New_Name");
        asked = Asked(client);
        Check(Is(asked, "PATCH", "/v1/me") && asked->body == R"({"gamertag":"New_Name"})", "another name");
        client.Answered(asked->id, 200, "{" + User(kMe, "New_Name") + "}");
        Check(Shown(client)["me"]["name"].Text() == "New_Name" && !client.SetName("New_Name"), "the name is the server's answer");
    }

    void Parties()
    {
        Client client(kTitle, kNetwork);
        client.Connecting();
        client.Heard(Hello(Player(kAda, "Ada")));
        Check(!client.LeaveParty() && !client.OpenParty(true) && !client.Kick(kAda) && !client.JoinLeader(), "no party");
        Check(client.InviteToParty(kAda), "inviting makes the party");
        auto asked = Asked(client);
        Check(Is(asked, "POST", "/v1/parties"), "the party first");
        client.Answered(asked->id, 200, PartyJson(kMe, 1));
        asked = Asked(client);
        Check(Is(asked, "POST", "/v1/invites") && asked->body == "{\"kind\":\"party\",\"to\":[\"" + Hex(kAda, 16) + "\"]}", "then the invitation");
        client.Answered(asked->id, 200, "{}");
        Check(Shown(client)["party"]["leading"].Is() && Shown(client)["party"]["members"].list.size() == 2, "leading it");
        Check(!client.CreateParty() && !client.JoinLeader() && !client.Kick(kMe) && !client.Promote(kMe), "one party, and not against oneself");

        // The leader's lobby is the party's.
        online::Joinable lobby = Lobby(4);
        client.SetJoinable(&lobby);
        asked = Asked(client);
        Check(Is(asked, "POST", "/v1/parties/abc123/session") && asked->body.find("private_match") != std::string::npos &&
                  asked->body.find(SessionHex(4)) != std::string::npos, "the leader's session goes to the party");
        client.Answered(asked->id, 200, PartyJson(kMe, 2, "{\"kind\":\"private_match\"," + SessionJson(4) + "}"));
        Check(!Asked(client), "once");
        lobby = Lobby(5);
        client.SetJoinable(&lobby);
        asked = Asked(client);
        Check(asked && asked->body.find("find_game") != std::string::npos, "a Find Game session is said to be one");
        client.Answered(asked->id, 200, PartyJson(kMe, 3, "{\"kind\":\"find_game\"," + SessionJson(5) + "}"));
        client.SetJoinable(nullptr);
        asked = Asked(client);
        Check(asked && asked->body == R"({"session":null})", "and its end");
        client.Answered(asked->id, 200, PartyJson(kMe, 4));

        client.OpenParty(true);
        asked = Asked(client);
        Check(Is(asked, "PATCH", "/v1/parties/abc123") && asked->body == R"({"open":true})", "opening it to friends");
        client.Kick(kAda);
        Check(Is(Asked(client), "POST", "/v1/parties/abc123/kick"), "kicking");
        client.Promote(kAda);
        asked = Asked(client);
        Check(Is(asked, "POST", "/v1/parties/abc123/promote"), "another leader");
        client.Answered(asked->id, 200, PartyJson(kAda, 6));
        Check(!Shown(client)["party"]["leading"].Is() && !client.Kick(kAda), "no longer leading");
        client.Heard("{\"type\":\"party\",\"event\":\"promoted\",\"xuid\":\"" + Hex(kMe, 16) + "\",\"party\":" + PartyJson(kMe, 5) + "}");
        Check(!Shown(client)["party"]["leading"].Is(), "an older revision that comes late is passed over");

        // Led to a session.
        const auto session = [&](int revision, const std::string& at) {
            return "{\"type\":\"party\",\"event\":\"session\",\"xuid\":\"" + Hex(kAda, 16) + "\",\"party\":" + PartyJson(kAda, revision, at) + "}";
        };
        client.Heard(session(7, "{\"kind\":\"private_match\"," + SessionJson(8) + "}"));
        Check(Joined(client, 8) && LastNotice(client, Notice::Kind::Following) == "Ada", "a member follows the leader");
        client.Heard("{\"type\":\"party\",\"event\":\"joined\",\"xuid\":\"" + Hex(kBob, 16) + "\",\"party\":" + PartyJson(kAda, 8, "{\"kind\":\"private_match\"," + SessionJson(8) + "}") + "}");
        online::Invite none;
        Check(!client.NextJoin(none), "another member's coming leads nowhere again");
        client.Heard(session(9, "{\"kind\":\"private_match\"," + SessionJson(9, 0x415608CB) + "}"));
        Check(!client.NextJoin(none) && !Shown(client)["party"]["joinable"].Is(), "another title's session cannot be joined");
        client.Heard(session(10, "{\"kind\":\"private_match\"," + SessionJson(9, kTitle, kNetwork + 1) + "}"));
        Check(!client.NextJoin(none), "nor another release's");
        client.Follow(false);
        client.Heard(session(11, "{\"kind\":\"private_match\"," + SessionJson(9) + "}"));
        Check(!client.NextJoin(none) && Shown(client)["party"]["joinable"].Is(), "not followed when the player said not to");
        Check(client.JoinLeader() && Joined(client, 9), "but joined when he asks");
        client.Follow(true);
        client.SetPlaying(true, "mp_raid");
        client.Heard(session(12, "{\"kind\":\"private_match\"," + SessionJson(11) + "}"));
        Check(!client.NextJoin(none) && Shown(client)["party"]["joinable"].Is(), "nobody is taken out of a match");
        client.SetPlaying(false);
        client.Heard(session(13, "{\"kind\":\"private_match\"," + SessionJson(12) + "}"));
        Check(!client.NextJoin(none, Clock::now() + seconds(21)) && !client.NextJoin(none), "a join nobody took is not made much later");
        client.Heard(session(14, "null"));
        client.Heard(session(15, "{\"kind\":\"private_match\"," + SessionJson(12) + "}"));
        Check(!client.NextJoin(none), "the same lobby said again leads nowhere again");

        client.LeaveParty();
        asked = Asked(client);
        Check(Is(asked, "POST", "/v1/parties/abc123/leave"), "leaving");
        client.Answered(asked->id, 200, "{}");
        Check(!Shown(client)["party"], "left");

        // Invited to one whose leader is already playing.
        client.Heard("{\"type\":\"invite\",\"invite\":{\"id\":\"f00d\",\"from\":{" + User(kAda, "Ada") + "},\"kind\":\"party\",\"party_id\":\"abc123\",\"expires_in_s\":600}}");
        Check(LastNotice(client, Notice::Kind::PartyInvite) == "Ada" && !client.NextJoin(none), "an invitation never joins by itself");
        Check(client.AcceptInvitation("f00d"), "accepted");
        asked = Asked(client);
        Check(Is(asked, "POST", "/v1/parties/abc123/join"), "joined at the server");
        client.Answered(asked->id, 200, PartyJson(kAda, 16, "{\"kind\":\"private_match\"," + SessionJson(10) + "}"));
        Check(Joined(client, 10) && Shown(client).Count("invitations") == 0, "and on to where the leader is");
        client.Heard("{\"type\":\"party_left\",\"party_id\":\"other\",\"reason\":\"kicked\"}");
        Check(bool(Shown(client)["party"]), "another party's end is not this one's");
        client.Heard("{\"type\":\"party_left\",\"party_id\":\"abc123\",\"reason\":\"kicked\"}");
        Check(!Shown(client)["party"], "kicked");
        Notice notice;
        bool told = false;
        while (client.NextNotice(notice)) told |= notice.kind == Notice::Kind::PartyKicked;
        Check(told, "and told so");

        client.Heard("{\"type\":\"invite\",\"invite\":{\"id\":\"f00e\",\"from\":{" + User(kAda, "Ada") + "},\"kind\":\"party\",\"party_id\":\"../me\",\"expires_in_s\":600}}");
        Check(!client.AcceptInvitation("f00e") && !Asked(client), "an id that is no id never gets into a path");
    }

    void Games()
    {
        Client client(kTitle, kNetwork);
        client.Connecting();
        client.Heard(Hello(Player(kAda, "Ada", SessionJson(3)) + "," + Player(kBob, "Bob", SessionJson(3, kTitle, 1))));
        Check(client.JoinFriend(kAda) && Joined(client, 3), "one tap joins a friend's lobby");
        Check(!client.JoinFriend(kBob) && Shown(client)["friends"].list[1]["other_release"].Is(), "not one of another release");
        Check(!client.JoinFriend(kMe), "not a stranger's");
        Check(!client.InviteToGame(kAda), "nothing to invite to");
        const online::Joinable lobby = Lobby(2);
        client.SetJoinable(&lobby);
        Check(client.InviteToGame(kAda), "a friend is invited to the lobby");
        auto asked = Asked(client);
        Check(Is(asked, "POST", "/v1/invites") && asked->body.find("\"kind\":\"game\"") != std::string::npos &&
                  asked->body.find(SessionHex(2)) != std::string::npos, "with its session");

        const auto invite = [](const char* id, const std::string& session, int expires) {
            return std::string("{\"type\":\"invite\",\"invite\":{\"id\":\"") + id + "\",\"from\":{" + User(kAda, "Ada") +
                   "},\"kind\":\"game\"," + session + ",\"expires_in_s\":" + std::to_string(expires) + "}}";
        };
        client.Heard(invite("a1", SessionJson(6), 600));
        client.Heard(invite("a2", SessionJson(7), 600));
        Check(Shown(client).Count("invitations") == 1 && !client.AcceptInvitation("a1"), "the newest of a kind from a player");
        Check(Shown(client, Clock::now() + seconds(601)).Count("invitations") == 0, "gone when it runs out");
        Check(client.AcceptInvitation("a2"), "accepted");
        online::Invite got;
        Check(client.NextJoin(got) && got.session[0] == 7 && got.fromInvite, "joined as an invitation");
        Check(Is(Asked(client), "DELETE", "/v1/invites/a2") && !client.AcceptInvitation("a2"), "once");
        client.Heard(invite("a3", SessionJson(6), 600), Clock::now() - seconds(700));
        Check(!client.AcceptInvitation("a3"), "not after its time");
        client.Heard(invite("a4", SessionJson(6), 600));
        Check(client.DismissInvitation("a4") && Is(Asked(client), "DELETE", "/v1/invites/a4") && Shown(client).Count("invitations") == 0, "dismissed");
    }

    void Reconnect()
    {
        Client client(kTitle, kNetwork);
        client.Connecting();
        const std::string friends = Player(kAda, "Ada", SessionJson(3));
        client.Heard(Hello(friends, ",\"incoming\":[],\"outgoing\":[],\"blocked\":[],\"party\":" + PartyJson(kAda, 3, "{\"kind\":\"private_match\"," + SessionJson(3) + "}") + ",\"invites\":[]"));
        online::Invite none;
        Check(!client.NextJoin(none) && Shown(client)["party"]["joinable"].Is(), "a hello offers the leader's lobby and joins nothing");
        client.AddFriend("ABCD-EFGH");
        const uint32_t old = Asked(client)->id;
        client.AddFriend("ABCD-EFGJ");   // never taken
        client.Connecting("closed");
        const Shown down(client);
        Check(down.Count("friends") == 1 && !down["friends"].list[0]["online"].Is() && !down["friends"].list[0]["joinable"].Is() && !down["party"], "dropped: friends stay, what they do does not");
        Check(!client.JoinFriend(kAda), "a lobby known from before cannot be joined");
        client.Heard(Hello(Player(kBob, "Bob")));
        Check(Shown(client)["friends"].list[0]["name"].Text() == "Bob" && Shown(client).Count("friends") == 1, "the new hello is all there is");
        Check(!Asked(client), "nothing from before is asked again");
        client.Answered(old, 200, "{\"status\":\"sent\",\"player\":{" + User(kAda, "Ada") + "}}");
        Check(Shown(client).Count("outgoing") == 0, "nor answered");

        // A leader who comes back with his lobby still open says so again.
        const online::Joinable lobby = Lobby(4);
        client.SetJoinable(&lobby);
        client.Connecting("closed");
        client.Heard(Hello({}, ",\"incoming\":[],\"outgoing\":[],\"blocked\":[],\"party\":" + PartyJson(kMe, 5) + ",\"invites\":[]"));
        Check(Is(Asked(client), "POST", "/v1/parties/abc123/session"), "a leader's lobby is told again");
    }

    // Two copies of the leader, one hosting: they do not take turns with the
    // party's session (each change of it sends the members along).
    void Leader()
    {
        const auto with = [](const std::string& party) { return Hello({}, ",\"incoming\":[],\"outgoing\":[],\"blocked\":[],\"party\":" + party + ",\"invites\":[]"); };
        const auto pushed = [](int revision, const std::string& at) {
            return "{\"type\":\"party\",\"event\":\"session\",\"xuid\":\"" + Hex(kMe, 16) + "\",\"party\":" + PartyJson(kMe, revision, at) + "}";
        };
        const std::string at4 = "{\"kind\":\"private_match\"," + SessionJson(4) + "}", at6 = "{\"kind\":\"private_match\"," + SessionJson(6) + "}";
        const online::Joinable lobby = Lobby(4);
        Client host(kTitle, kNetwork), other(kTitle, kNetwork);
        host.Connecting();
        other.Connecting();
        host.Heard(with(PartyJson(kMe, 1)));
        other.Heard(with(PartyJson(kMe, 1)));
        host.SetJoinable(&lobby);
        auto asked = Asked(host);
        Check(asked && asked->body.find(SessionHex(4)) != std::string::npos, "the copy that hosts tells the party");
        host.Answered(asked->id, 200, PartyJson(kMe, 2, at4));
        other.Heard(pushed(2, at4));
        Check(!Asked(other), "the copy that does not leaves it alone");
        host.Heard(pushed(3, at6));
        Check(!Asked(host), "nor is the other copy's newer lobby taken back");

        // What a copy that crashed left is ended by a new connection; one that still hosts says it once more.
        other.Connecting("closed");
        other.Heard(with(PartyJson(kMe, 3, at4)));
        asked = Asked(other);
        Check(asked && asked->body == R"({"session":null})", "a session nobody here has is ended on a new connection");
        host.Heard(pushed(4, "null"));
        asked = Asked(host);
        Check(asked && asked->body.find(SessionHex(4)) != std::string::npos, "and said again by the copy that has it");

        // A server too busy hears it again, one that refuses does not.
        host.Answered(asked->id, 429, {});
        Check(!Asked(host), "not at once");
        const auto start = Clock::now();
        std::optional<Request> again;
        while (!again && Clock::now() - start < seconds(6))
            if ((again = host.Take(milliseconds(500))) && again->method == "WS") again.reset();
        Check(again && again->body.find(SessionHex(4)) != std::string::npos && Clock::now() - start >= milliseconds(2900), "but three seconds later");
        if (again) host.Answered(again->id, 403, "{\"error\":{\"code\":\"not_leader\"}}");
        const auto quiet = host.Take(milliseconds(3500));
        Check(!quiet || quiet->method == "WS", "a refusal is an answer");
    }

    void Presence()
    {
        Client client(kTitle, kNetwork);
        client.Connecting();
        client.Heard(Hello());
        const auto start = Clock::now();
        auto first = client.Take(milliseconds(0));
        Check(first && first->body.find("\"state\":\"menus\"") != std::string::npos && first->body.find("\"joinable\":false") != std::string::npos, "in the menus");
        client.SetPlaying(true, "mp_raid");
        client.SetPlaying(true, "mp_studio");
        Check(!client.Take(milliseconds(0)), "not within two seconds of the last");
        const auto second = client.Take(milliseconds(5000));
        const auto waited = Clock::now() - start;
        Check(second && second->body.find("\"state\":\"in_match\"") != std::string::npos && second->body.find("\"Studio\"") != std::string::npos &&
                  second->body.find("Raid") == std::string::npos, "the newest map only");
        Check(waited >= milliseconds(1990) && waited < milliseconds(4000), "after two seconds");
        client.SetPlaying(true, "mp_studio");
        Check(!client.Take(milliseconds(2100)), "nothing new, nothing sent");
        client.SetPlaying(false, "mp_studio");
        const auto after = client.Take(milliseconds(0));
        Check(after && after->body.find("\"state\":\"menus\"") != std::string::npos && after->body.find("Studio") == std::string::npos,
              "back in the menus, the last map is not where he is");
        // The thread that carries the requests is let go at once.
        std::thread waker([&] { std::this_thread::sleep_for(milliseconds(50)); client.Wake(); });
        const auto before = Clock::now();
        Check(!client.Take(milliseconds(5000)) && Clock::now() - before < milliseconds(2000), "Wake ends a wait");
        waker.join();
    }

    void Verbs()
    {
        Client client(kTitle, kNetwork);
        client.Connecting();
        client.Heard(Hello(Player(kAda, "Ada", SessionJson(3))));
        Check(client.Do("join", Hex(kAda, 16)) && Joined(client, 3), "a screen's word is the same act");
        Check(client.Do("follow", "0") && !Shown(client)["follow"].Is(), "following off");
        for (const char* bad : { "", "9", "0009", "000900000000000g", "1111000000000002" })
            Check(!client.Do("join", bad), std::string("no XUID: ") + bad);
        Check(!client.Do("format_disk", "1"), "a word that is none");
    }
}

int main()
{
    Json();
    Linking();
    Friendship();
    Parties();
    Games();
    Reconnect();
    Leader();
    Presence();
    Verbs();
    std::printf("social client: %d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
