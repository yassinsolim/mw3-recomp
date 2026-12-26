#pragma once
// Friends, parties and invitations across every title, as the friends server
// (mw2-social, docs/multiplayer.md "Friends and parties") keeps them.
//
// This is the client's state and rules and no network: a platform signs in,
// opens the server's WebSocket and carries what is here (Android's is
// SocialClient.kt). It hands in each message (Heard) and each answer
// (Answered), and takes out what is to be sent (Take). The same object is
// asked from the title's thread, the platform's and the screen's.
//
// Nothing waits for the server and nothing needs it. Until a platform calls
// Connecting, On() is false and every caller does exactly what it did without
// this; while the server is away the last known friends are shown offline.
//
// Nobody is put into a game unasked: an invitation is only shown until the
// player accepts it. A party is what a player joins to be taken along: its
// members follow the leader's new sessions, unless they turn that off.
#include "service.h"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace online::json { struct Value; }

namespace online::social
{
    using Clock = std::chrono::steady_clock;
    using Session = std::array<uint8_t, kSessionInfoSize>;

    struct User
    {
        uint64_t xuid = 0;        // 0x0009 over 48 bits of the player's key: never a peer's id (service.h)
        std::string name, code;   // the friend code, XXXX-YYYY
    };

    enum class PlayState : uint8_t { Menus, Lobby, InMatch };

    // What a player is doing, and the session to join him by.
    struct Doing
    {
        uint32_t title = 0, network = 0;   // TitleId(), NetworkVersion()
        PlayState state = PlayState::Menus;
        std::string rich;
        bool joinable = false;
        Session session{};
    };

    struct Player
    {
        User user;
        bool online = false;
        std::optional<Doing> doing;
    };

    struct Party
    {
        std::string id;
        uint64_t leader = 0;
        bool open = false;
        int64_t most = 0, revision = 0;
        std::vector<Player> members;
        std::optional<Doing> session;   // where the leader is: title, network and session alone
    };

    // To a game, or to a party when `party` is its id.
    struct Invitation
    {
        std::string id;
        User from;
        std::string party;
        Doing game;
        Clock::time_point until{};
    };

    enum class Link : uint8_t { Off, Connecting, Up };

    // What the platform is to carry: an HTTP request whose answer comes back
    // under its id, or a message for the WebSocket (method "WS", no answer).
    struct Request
    {
        uint32_t id = 0;
        std::string method, path, body;
    };

    // News for the player, once each.
    struct Notice
    {
        // The place of each is SocialPages.sayNews's.
        enum class Kind : uint8_t { FriendRequest, FriendAdded, GameInvite, PartyInvite, PartyKicked, Following, Failed, FriendAsked } kind;
        std::string who;    // the player it is about, or the server's error code
        std::string what;   // the invitation's id
    };

    class Client
    {
    public:
        // `title` and `network`: what this copy runs, which a session joined must share.
        Client(uint32_t title, uint32_t network) : title_(title), network_(network) {}

        // ---- the platform's side ----
        void Connecting(std::string why = {});   // signing in, or trying again after `why`
        void Off();                              // turned off: as if there had never been a server
        // A message from the WebSocket. False when it is not one of the
        // server's: the connection is then worth starting again.
        bool Heard(std::string_view message, Clock::time_point now = Clock::now());
        // status 0: no answer came.
        void Answered(uint32_t id, int status, std::string_view body);
        // Waits up to `wait` for something to send. A presence is held back
        // until kPresenceEvery after the one before; only the newest is sent.
        std::optional<Request> Take(std::chrono::milliseconds wait);
        void Wake();   // ends a Take that is waiting

        // ---- the player's side: false when it cannot be asked for now ----
        bool AddFriend(std::string_view code);
        bool AcceptFriend(uint64_t xuid);
        bool DeclineFriend(uint64_t xuid);
        bool RemoveFriend(uint64_t xuid);   // or takes back a request
        bool Block(uint64_t xuid);
        bool Unblock(uint64_t xuid);
        bool CreateParty();
        bool LeaveParty();
        bool OpenParty(bool open);
        bool Kick(uint64_t xuid);
        bool Promote(uint64_t xuid);
        bool InviteToParty(uint64_t xuid);     // makes the party first when there is none
        bool InviteToGame(uint64_t xuid);
        bool AcceptInvitation(std::string_view id);
        bool DismissInvitation(std::string_view id);
        bool JoinFriend(uint64_t xuid);        // the lobby his presence offers
        bool JoinLeader();
        void Follow(bool on);
        bool SetName(std::string_view gamertag);
        // Any of the above by its name, for a screen that is not C++ (Kotlin):
        // `argument` is a XUID in hex, a code, an invitation's id, a name, or
        // 1 or 0.
        bool Do(std::string_view verb, std::string_view argument);

        // ---- the title's side ----
        bool On() const;
        void SetJoinable(const Joinable* joinable);
        // Whether the player is in a game, and on which map (may be empty).
        void SetPlaying(bool playing, std::string_view map = {});
        // The join the player asked for or the leader led to, once each.
        bool NextJoin(Invite& out, Clock::time_point now = Clock::now());
        void Friends(std::vector<Player>& out) const;
        static bool IsXuid(uint64_t id) { return id >> 48 == 0x0009; }

        // ---- the screens' side ----
        bool NextNotice(Notice& out);
        uint64_t Version() const;       // grows with every change a screen shows
        std::string Snapshot(Clock::time_point now = Clock::now()) const;   // everything, as JSON

        static constexpr std::chrono::milliseconds kPresenceEvery{ 2000 };
        static constexpr std::chrono::milliseconds kPartyAgain{ 3000 };   // a session the server did not take
        static constexpr std::chrono::seconds kJoinWithin{ 20 };

    private:
        // What an answer changes, kept until it comes.
        struct Pending
        {
            enum class What : uint8_t { Other, Ask, Accept, Decline, Unblock, Block, Party, PartyThenInvite, Leave, Dismiss, Name } what = What::Other;
            uint64_t xuid = 0;
            std::string id;
        };

        bool Queue(Pending pending, const char* method, std::string path, std::string body = {});
        void Say(Notice::Kind kind, std::string who, std::string what = {});
        void Changed() { version_++; }
        void PresenceChanged();
        std::string PresenceText() const;
        enum class Tell : uint8_t { Mine, Heard, Hello };   // what this copy did, a party heard of, a new connection
        void TellParty(Tell why);
        void SetParty(Party party);
        void ForgetExpired(Clock::time_point now);
        bool Joins(const Doing& doing, uint64_t host, bool fromInvite);
        bool InviteToPartyNow(uint64_t xuid);
        const Player* FindFriend(uint64_t xuid) const;
        bool LeadsParty() const { return party_ && party_->leader == me_.xuid; }

        const uint32_t title_, network_;
        mutable std::mutex lock_;
        std::condition_variable wake_;
        bool woken_ = false;

        Link link_ = Link::Off;
        std::string why_;
        uint64_t version_ = 1;
        User me_;
        std::vector<Player> friends_;
        std::vector<User> incoming_, outgoing_, blocked_;
        std::optional<Party> party_;
        std::vector<Invitation> invitations_;
        bool follow_ = true;

        std::optional<Session> joinable_;
        bool playing_ = false;
        std::string map_;
        bool presenceDue_ = false;
        Clock::time_point presenceSent_{};
        // What the party was last told, until its answer: a session, or that there is none.
        std::optional<std::optional<Session>> partyTold_;
        std::optional<Session> partyOurs_;            // the last session this copy gave it
        std::optional<Clock::time_point> partyAgain_; // when to tell it again

        uint32_t lastId_ = 0;
        std::deque<Request> outbox_;
        std::map<uint32_t, Pending> pending_;
        std::optional<Invite> join_;
        Clock::time_point joinAsked_{};
        std::optional<Session> joined_;   // the last lobby he went to from here
        std::deque<Notice> notices_;
    };

    // The process's own, for the title it runs.
    Client& Get();
}
