// A private lobby's code (runtime/online/lobby_code.h) and joining by it
// between copies of the game (runtime/online/players.cpp) over a relay that is
// the test's memory: every packet of every copy is seen here, as a stranger on
// the relay may see what goes to everyone.
//
//   * a code reads back however it is typed, and what is no code is none;
//   * the one host who has the code answers, and only the asker is led there;
//   * a wrong code, a host with no lobby, a renewed code: nobody answers;
//   * the code never travels, and a question another player repeats from his
//     own id is not answered; an answer changed on the way leads nowhere;
//   * a copy of another release says so instead of joining;
//   * the friends server's friends stand first, are invited through it, and
//     the lobby they are joined in goes to the title as an invitation does.
#include "kernel/kernel.h"
#include "online/lobby_code.h"
#include "online/service.h"
#include "online/social_client.h"
#include "online/transport.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{
    constexpr uint32_t kTitle = 0x415608C3;
    uint32_t g_network = 0x00030001;
    std::string g_name = "Host";
}

// What players.cpp asks of the service and the kernel it is part of.
uint32_t online::TitleId() { return kTitle; }
uint32_t online::NetworkVersion() { return g_network; }
bool online::Trace() { return false; }
online::social::Client& online::social::Get()
{
    static Client client(kTitle, 0x00030001);
    return client;
}
const online::StartInputs& online::Inputs()
{
    static online::StartInputs inputs;
    inputs.name = g_name;
    inputs.account = 0x1000 + g_name[0];
    return inputs;
}
// The relay's id of the host, in his XNADDR (kernel/net.cpp): 20 bytes in.
bool kernel::XnAddrPeer(const void* addr36, uint64_t& peer)
{
    peer = 0;
    for (int i = 0; i < 8; i++) peer = peer << 8 | static_cast<const uint8_t*>(addr36)[20 + i];
    return peer != 0;
}
void kernel::ListedSession(const uint8_t* listed60, uint64_t host, uint8_t* session60)
{
    std::memcpy(session60, listed60, online::kSessionInfoSize);
    for (int i = 0; i < 8; i++) session60[28 + i] = uint8_t(host >> (56 - i * 8));
}

namespace
{
    using namespace std::chrono_literals;

    int g_failures = 0, g_checks = 0;
    void Check(bool ok, const std::string& what)
    {
        g_checks++;
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }

    struct Packet { uint64_t from; std::vector<uint8_t> bytes; };
    struct Relay
    {
        std::map<uint64_t, std::deque<Packet>> waiting;
        std::vector<Packet> toEveryone, toOne;
        bool broken = false;   // an answer's session is changed on the way
        uint64_t entered = 0;  // the token of the open lobby someone chose
        bool answered = false; // and whether the relay has said which it is:
        std::vector<online::SessionFound> found;
    };

    class Memory final : public online::Transport
    {
    public:
        Memory(Relay& relay, uint64_t id) : relay_(relay), id_(id) { relay_.waiting[id_]; }
        ~Memory() override { relay_.waiting.erase(id_); }
        bool Open() override { return true; }
        const char* Name() const override { return "memory"; }
        uint64_t LocalId() const override { return id_; }
        bool Public() const override { return true; }
        bool SendTo(uint64_t peer, const void* bytes, size_t size) override
        {
            const auto to = relay_.waiting.find(peer);
            if (to == relay_.waiting.end()) return false;
            const auto* at = static_cast<const uint8_t*>(bytes);
            Packet packet{ id_, { at, at + size } };
            relay_.toOne.push_back(packet);
            if (relay_.broken && size == 168) packet.bytes[80] ^= 1;
            to->second.push_back(std::move(packet));
            return true;
        }
        bool SendAll(const void* bytes, size_t size) override
        {
            const auto* at = static_cast<const uint8_t*>(bytes);
            const Packet packet{ id_, { at, at + size } };
            relay_.toEveryone.push_back(packet);
            for (auto& [id, queue] : relay_.waiting) queue.push_back(packet);   // back to the sender too
            return true;
        }
        long Next(void* bytes, size_t size, uint64_t& from) override
        {
            auto& queue = relay_.waiting[id_];
            if (queue.empty()) return -1;
            const Packet packet = std::move(queue.front());
            queue.pop_front();
            from = packet.from;
            const size_t got = std::min(size, packet.bytes.size());
            std::memcpy(bytes, packet.bytes.data(), got);
            return long(got);
        }
        uint32_t Enter(uint64_t token) override { relay_.entered = token; return 7; }
        bool SearchResults(uint32_t search, std::vector<online::SessionFound>& out) override
        {
            if (search != 7 || !relay_.answered) return false;
            out = relay_.found;
            return true;
        }
    private:
        Relay& relay_;
        uint64_t id_;
    };

    std::unique_ptr<online::Service> Copy(Relay& relay, uint64_t id, const char* name)
    {
        g_name = name;
        auto copy = online::MakePlayers(std::make_unique<Memory>(relay, id));
        Check(copy->Start(), std::string(name) + " starts");
        return copy;
    }

    online::Joinable Lobby(uint8_t fill, uint64_t host)
    {
        online::Joinable lobby;
        std::memset(lobby.session, fill, sizeof lobby.session);
        for (int i = 0; i < 8; i++) lobby.session[28 + i] = uint8_t(host >> (56 - i * 8));
        return lobby;
    }

    std::string Hex(const uint8_t* bytes, size_t size)
    {
        std::string text;
        char two[3];
        for (size_t i = 0; i < size; i++) { std::snprintf(two, sizeof two, "%02x", bytes[i]); text += two; }
        return text;
    }

    void Codes()
    {
        using namespace online::lobby;
        const std::string code = NewCode();
        Check(code.size() == 9 && code[4] == '-' && Read(code) == code, "a new code reads back as itself");
        Check(NewCode() != code, "and the next is another");
        Check(Read("abcd efgh") == "ABCD-EFGH" && Read("abcdefgh") == "ABCD-EFGH", "any case, any gap");
        Check(Read("oOiI-lL00") == "0011-1100", "letters that look like digits are the digits");
        // A code copied out of a message comes with what the message has around and inside it: a line's end,
        // a tab, a non-breaking space, a hyphen of another kind, a mark with no width.
        for (const char* pasted : { "abcd-efgh\n", "\tabcd-efgh\r\n", "ABCD\xc2\xa0" "EFGH", "ABCD\xe2\x80\x91" "EFGH",
                                    "ABCD\xe2\x80\x93" "EFGH", "ABCD\xe2\x88\x92" "EFGH", "\xef\xbb\xbf" "ABCD-EFGH",
                                    "ABCD\xe2\x80\x8b-EFGH", "ABCD\xe2\x80\xaf" "EFGH" })
            Check(Read(pasted) == "ABCD-EFGH", std::string("a pasted code is the code: ") + pasted);
        Check(Read("ABCD\xe2\x80\xa2" "EFGH").empty(), "a bullet is no gap");
        for (const char* bad : { "", "ABCD-EFG", "ABCD-EFGHJ", "ABCD-EFGU", "ABCD_EFGH!", "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9" })
            Check(Read(bad).empty(), std::string("no code: ") + bad);
        const Key key = KeyOf("ABCD-EFGH");
        Check(key == KeyOf("ABCD-EFGH") && key != KeyOf("ABCD-EFGJ"), "the key is the code's");
        // RFC 4231, test case 1.
        Key given{};
        std::memset(given.data(), 0x0b, 20);
        const Proof proof = Prove(given, { { "Hi ", 3 }, { "There", 5 } });
        Check(Hex(proof.data(), 32) == "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", "the proof is HMAC-SHA-256");
        Check(Same(proof, Prove(given, { { "Hi There", 8 } })) && !Same(proof, Prove(key, { { "Hi There", 8 } })), "told apart");
    }

    void Joining()
    {
        Relay relay;
        auto host = Copy(relay, 0xA1, "Host");
        auto other = Copy(relay, 0xB2, "Other");
        auto joiner = Copy(relay, 0xC3, "Joiner");
        online::Invite invite;
        const auto turn = [&] {
            bool joined = false;
            for (int i = 0; i < 3; i++)
            {
                Check(!host->NextInvite(invite) && !other->NextInvite(invite), "nobody else is led anywhere");
                joined |= joiner->NextInvite(invite);
            }
            return joined;
        };
        const std::string code = host->LobbyCode(false);
        Check(!code.empty() && host->LobbyCode(false) == code, "a lobby keeps its code");
        const online::Joinable others = Lobby(0x22, 0xB2);
        other->LobbyCode(false);
        other->SetJoinable(&others);
        Check(joiner->CodeState() == online::CodeSearch::Idle && !joiner->JoinCode("no code"), "what is no code is not looked for");
        Check(!host->JoinCode(code), "nor one's own");

        Check(joiner->JoinCode(code) && !turn() && joiner->CodeState() == online::CodeSearch::Looking, "no answer while there is no lobby");
        const online::Joinable lobby = Lobby(0x11, 0xA1);
        host->SetJoinable(&lobby);
        std::this_thread::sleep_for(1050ms);   // the next question
        relay.toEveryone.clear();
        relay.toOne.clear();
        Check(turn() && joiner->CodeState() == online::CodeSearch::Found, "the lobby is found when it is there");
        Check(std::memcmp(invite.session, lobby.session, sizeof lobby.session) == 0 && invite.inviter == 0x1000 + 'H' && !invite.fromInvite, "and it is the host's");
        Check(!turn(), "once");

        // What a stranger on the relay has seen.
        Packet question{};
        for (const Packet& packet : relay.toEveryone)
        {
            const std::string bytes(packet.bytes.begin(), packet.bytes.end());
            Check(bytes.find(code) == std::string::npos && bytes.find(code.substr(0, 4)) == std::string::npos, "the code does not travel");
            Check(bytes.find(std::string(16, '\x11')) == std::string::npos, "nor the lobby, to everyone");
            if (packet.from == 0xC3 && packet.bytes.size() == 56) question = packet;
        }
        Check(!question.bytes.empty(), "the question was seen");
        question.bytes[4] ^= 1;   // even as another instance's, proof and all
        relay.toOne.clear();
        relay.waiting[0xA1].push_back({ 0xB2, question.bytes });
        turn();
        question.bytes[4] ^= 1;
        relay.waiting[0xA1].push_back({ 0xB2, question.bytes });
        turn();
        for (const Packet& packet : relay.toOne) Check(packet.bytes.size() != 168, "a question repeated by another is not answered");

        // An answer that was changed.
        relay.broken = true;
        joiner->JoinCode(code);
        Check(!turn() && joiner->CodeState() == online::CodeSearch::Looking, "a changed answer leads nowhere");
        relay.broken = false;

        const std::string renewed = host->LobbyCode(true);
        Check(renewed != code, "a new code");
        joiner->JoinCode(code);
        Check(!turn(), "the old one is nobody's");
        joiner->JoinCode(renewed);
        Check(turn(), "the new one is the host's");

        host->SetJoinable(nullptr);
        joiner->JoinCode(renewed);
        Check(!turn(), "a lobby that closed is not answered for");
    }

    void OtherRelease()
    {
        Relay relay;
        auto host = Copy(relay, 0xA1, "Host");
        auto joiner = Copy(relay, 0xC3, "Joiner");
        const online::Joinable lobby = Lobby(0x11, 0xA1);
        host->SetJoinable(&lobby);
        joiner->JoinCode(host->LobbyCode(false));
        online::Invite invite;
        joiner->NextInvite(invite);
        g_network++;
        host->NextInvite(invite);   // answers as the newer release
        g_network--;
        Check(!joiner->NextInvite(invite) && joiner->CodeState() == online::CodeSearch::OtherRelease, "another release's lobby is said to be one");
    }

    // What a stranger or a friend shares is his word: the title only gets a session it can go to.
    void NoHostAddress()
    {
        Relay relay;
        auto host = Copy(relay, 0xA1, "Host");
        auto joiner = Copy(relay, 0xC3, "Joiner");
        const online::Joinable nowhere = Lobby(0x5C, 0);
        host->SetJoinable(&nowhere);
        joiner->JoinCode(host->LobbyCode(false));
        online::Invite invite;
        bool led = false;
        for (int i = 0; i < 3; i++) { led |= joiner->NextInvite(invite); host->NextInvite(invite); }
        Check(!led && joiner->CodeState() == online::CodeSearch::Found, "a lobby with no host's address is not joined");
    }

    void OpenLobby()
    {
        Relay relay;
        auto host = Copy(relay, 0xA1, "Host");
        auto joiner = Copy(relay, 0xC3, "Joiner");
        online::Invite invite;
        for (int i = 0; i < 2; i++) { host->NextInvite(invite); joiner->NextInvite(invite); }
        Check(joiner->EnterState() == online::CodeSearch::Idle, "no lobby chosen");
        Check(joiner->EnterLobby(0x77) && relay.entered == 0x77, "the chosen lobby's token goes to the relay");
        Check(!joiner->NextInvite(invite) && joiner->EnterState() == online::CodeSearch::Looking, "no answer yet");
        online::SessionFound one;
        one.host = 0xA1;
        std::memset(one.session, 0x66, sizeof one.session);
        relay.found = { one };
        relay.answered = true;
        Check(joiner->NextInvite(invite) && joiner->EnterState() == online::CodeSearch::Found, "it is joined as an invitation is");
        uint64_t led = 0;
        Check(invite.session[0] == 0x66 && kernel::XnAddrPeer(invite.session + 8, led) && led == 0xA1, "at the host the relay names");
        Check(invite.inviter == 0x1000 + 'H' && !invite.fromInvite && !joiner->NextInvite(invite), "by his own number, once");
        relay.found.clear();
        Check(joiner->EnterLobby(0x78) && !joiner->NextInvite(invite) && joiner->EnterState() == online::CodeSearch::NotFound,
              "one that is gone or full leads nowhere");
    }

    void SocialFriends()
    {
        Relay relay;
        auto me = Copy(relay, 0xA1, "Me");
        auto ada = Copy(relay, 0xB2, "Ada on the relay");
        auto stranger = Copy(relay, 0xC3, "Stranger");
        online::Invite invite;
        for (int i = 0; i < 2; i++) { me->NextInvite(invite); ada->NextInvite(invite); stranger->NextInvite(invite); }
        online::FriendList list;
        Check(me->Friends(list) && list.playing.size() == 2 && !list.playing[0].known, "without the server: whoever is here");

        auto& client = online::social::Get();
        const online::Joinable lobby = Lobby(0x33, 0xB2);
        client.Connecting();
        const std::string session = Hex(lobby.session, sizeof lobby.session);
        Check(client.Heard(R"({"type":"hello","me":{"xuid":"0009000000000001","gamertag":"Me","friend_code":"AAAA-AAAA"},"friends":[)"
                           R"({"xuid":"0009000000000002","gamertag":"Ada","friend_code":"BBBB-BBBB","online":true,"presence":{"title_id":"415608c3",)"
                           R"("network_version":196609,"state":"lobby","rich_presence":"","joinable":true,"xsession_info":")" + session +
                           R"("}}],"incoming":[],"outgoing":[],"blocked":[],"party":null,"invites":[]})"), "her friends server says hello");
        Check(me->Friends(list) && list.playing.size() == 2 && list.playing[0].name == "Ada" && list.playing[0].known &&
                  list.playing[1].name == "Stranger", "a friend stands first, and once");
        const uint64_t xuid = list.playing[0].id;
        Check(!me->InviteFriend(xuid), "nothing to invite her to");
        const online::Joinable mine = Lobby(0x44, 0xA1);
        me->SetJoinable(&mine);
        Check(me->InviteFriend(xuid), "a friend is invited");
        bool asked = false;
        while (const auto request = client.Take(0ms)) asked |= request->path == "/v1/invites";
        Check(asked, "through the friends server");

        Check(client.JoinFriend(xuid) && me->NextInvite(invite), "a friend's lobby is joined");
        Check(std::memcmp(invite.session, lobby.session, sizeof lobby.session) == 0 && invite.inviter == 0x1000 + 'A', "as the title joins any: by the host's own number");
        client.Off();
        Check(me->Friends(list) && list.playing.size() == 2 && !list.playing[0].known && !me->InviteFriend(xuid), "off: as it was");
    }
}

int main()
{
    Codes();
    Joining();
    OtherRelease();
    NoHostAddress();
    OpenLobby();
    SocialFriends();
    std::printf("lobby code: %d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
