#include "social_client.h"
#include "json.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace
{
    using namespace online;
    using namespace online::social;

    constexpr const char* kStates[] = { "menus", "lobby", "in_match" };

    std::string Hex(uint64_t value, int digits)
    {
        char text[20];
        std::snprintf(text, sizeof text, "%0*llx", digits, static_cast<unsigned long long>(value));
        return text;
    }

    std::string Hex(const Session& session)
    {
        std::string text;
        for (const uint8_t byte : session) text += Hex(byte, 2);
        return text;
    }

    int Digit(char c)
    {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    }

    // Exactly as many digits as asked for: an id cut short is not another player.
    bool FromHex(std::string_view text, size_t digits, uint64_t& value)
    {
        value = 0;
        if (text.size() != digits) return false;
        for (const char c : text)
        {
            const int digit = Digit(c);
            if (digit < 0) return false;
            value = value << 4 | uint64_t(digit);
        }
        return true;
    }

    bool FromHex(std::string_view text, Session& session)
    {
        if (text.size() != session.size() * 2) return false;
        for (size_t i = 0; i < session.size(); i++)
        {
            const int high = Digit(text[i * 2]), low = Digit(text[i * 2 + 1]);
            if (high < 0 || low < 0) return false;
            session[i] = uint8_t(high << 4 | low);
        }
        return true;
    }

    bool Read(const json::Value& in, User& out)
    {
        if (!FromHex(in["xuid"].Text(), 16, out.xuid) || !Client::IsXuid(out.xuid)) return false;
        out.name = in["gamertag"].Text();
        out.code = in["friend_code"].Text();
        return true;
    }

    // The session of a presence, an invitation or a party.
    bool ReadSession(const json::Value& in, Doing& out)
    {
        uint64_t title = 0;
        if (!FromHex(in["title_id"].Text(), 8, title) || !FromHex(in["xsession_info"].Text(), out.session)) return false;
        out.title = uint32_t(title);
        out.network = uint32_t(in["network_version"].Number());
        out.joinable = true;
        return true;
    }

    bool Read(const json::Value& in, Player& out)
    {
        if (!Read(in, out.user)) return false;
        out.online = in["online"].Is();
        const json::Value& doing = in["presence"];
        uint64_t title = 0;
        if (!doing || !FromHex(doing["title_id"].Text(), 8, title)) return true;
        Doing& now = out.doing.emplace();
        now.title = uint32_t(title);
        now.network = uint32_t(doing["network_version"].Number());
        for (size_t i = 0; i < std::size(kStates); i++)
            if (doing["state"].Text() == kStates[i]) now.state = PlayState(i);
        now.rich = doing["rich_presence"].Text();
        now.joinable = doing["joinable"].Is() && FromHex(doing["xsession_info"].Text(), now.session);
        return true;
    }

    bool Read(const json::Value& in, Party& out)
    {
        out.id = in["id"].Text();
        if (out.id.empty() || !FromHex(in["leader"].Text(), 16, out.leader)) return false;
        out.open = in["open"].Is();
        out.most = in["max_members"].Number();
        out.revision = in["revision"].Number();
        for (const json::Value& one : in["members"].list)
            if (Player member; Read(one, member)) out.members.push_back(std::move(member));
        if (Doing session; in["session"] && ReadSession(in["session"], session)) out.session = std::move(session);
        return true;
    }

    bool Read(const json::Value& in, Invitation& out, Clock::time_point now)
    {
        out.id = in["id"].Text();
        if (out.id.empty() || !Read(in["from"], out.from)) return false;
        out.until = now + std::chrono::seconds(std::clamp<int64_t>(in["expires_in_s"].Number(), 0, 24 * 3600));
        if (in["kind"].Text() == "party")
        {
            out.party = in["party_id"].Text();
            return !out.party.empty();
        }
        return in["kind"].Text() == "game" && ReadSession(in, out.game);
    }

    template <class List>
    void ReadAll(const json::Value& in, List& out)
    {
        out.clear();
        for (const json::Value& one : in.list)
            if (typename List::value_type read; Read(one, read)) out.push_back(std::move(read));
    }

    bool ByName(const std::string& a, const std::string& b)
    {
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
            const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; };
            return low(x) < low(y);
        });
    }

    void Remove(std::vector<User>& users, uint64_t xuid)
    {
        std::erase_if(users, [&](const User& user) { return user.xuid == xuid; });
    }

    const User* Find(const std::vector<User>& users, uint64_t xuid)
    {
        const auto it = std::find_if(users.begin(), users.end(), [&](const User& user) { return user.xuid == xuid; });
        return it == users.end() ? nullptr : &*it;
    }

    // What goes into a URL's path: the server's ids are hexadecimal.
    bool IsId(std::string_view id)
    {
        return !id.empty() && id.size() <= 64 && std::all_of(id.begin(), id.end(), [](char c) { return Digit(c) >= 0; });
    }

    std::string XuidBody(uint64_t xuid) { return "{\"xuid\":\"" + Hex(xuid, 16) + "\"}"; }

    // Where a player is, by the name of the map's own file: mp_raid is "Raid",
    // zm_transit "Transit". No table: every title's maps, and the ones players add.
    std::string MapTitle(std::string_view map)
    {
        if (const size_t cut = map.find('_'); cut != std::string_view::npos && cut <= 3) map.remove_prefix(cut + 1);
        std::string title;
        bool start = true;
        for (const char c : map.substr(0, 48))
        {
            const bool letter = c >= 'a' && c <= 'z', digit = c >= '0' && c <= '9';
            if (!letter && !digit) { if (!start) title += ' '; start = true; continue; }
            title += letter && start ? char(c - 32) : c;
            start = false;
        }
        while (!title.empty() && title.back() == ' ') title.pop_back();
        return title;
    }

    // Written for the screens: a player and what he is doing.
    void Write(std::string& out, const User& user)
    {
        out += "\"xuid\":\"" + Hex(user.xuid, 16) + "\",\"name\":";
        json::Quote(out, user.name);
        out += ",\"code\":";
        json::Quote(out, user.code);
    }
}

// ---- the platform's side ----

void Client::Connecting(std::string why)
{
    std::lock_guard g(lock_);
    link_ = Link::Connecting;
    why_ = std::move(why);
    // Of what is waiting, nothing is asked later: the player asked it of the
    // friends he saw then, and the server says afresh how things are.
    outbox_.clear();
    pending_.clear();
    presenceDue_ = false;
    partyTold_.reset();
    partyAgain_.reset();
    for (Player& one : friends_) { one.online = false; one.doing.reset(); }
    party_.reset();
    invitations_.clear();
    Changed();
}

void Client::Off()
{
    Connecting();
    std::lock_guard g(lock_);
    link_ = Link::Off;
    friends_.clear();
    incoming_.clear();
    outgoing_.clear();
    blocked_.clear();
    join_.reset();
    notices_.clear();
    Changed();
}

bool Client::Heard(std::string_view message, Clock::time_point now)
{
    json::Value in;
    if (!json::Parser(message).Parse(in)) return false;
    const std::string_view type = in["type"].Text();
    std::lock_guard g(lock_);
    if (type == "hello")
    {
        User me;
        if (!Read(in["me"], me)) return false;
        me_ = std::move(me);
        link_ = Link::Up;
        why_.clear();
        ReadAll(in["friends"], friends_);
        ReadAll(in["incoming"], incoming_);
        ReadAll(in["outgoing"], outgoing_);
        ReadAll(in["blocked"], blocked_);
        party_.reset();
        partyTold_.reset();
        if (Party party; in["party"] && Read(in["party"], party)) SetParty(std::move(party));
        invitations_.clear();
        for (const json::Value& one : in["invites"].list)
            if (Invitation invitation; Read(one, invitation, now)) invitations_.push_back(std::move(invitation));
        // The server forgot what this copy was doing with the connection before.
        PresenceChanged();
        TellParty(Tell::Hello);
        Changed();
        return true;
    }
    if (link_ != Link::Up) return false;   // the hello comes first
    if (type == "presence")
    {
        Player player;
        if (!Read(in["player"], player)) return false;
        for (Player& one : friends_)
            if (one.user.xuid == player.user.xuid) one = player;
        if (party_)
            for (Player& one : party_->members)
                if (one.user.xuid == player.user.xuid) one = player;
        Changed();
        return true;
    }
    if (type == "friend_request")
    {
        User from;
        if (!Read(in["from"], from)) return false;
        Remove(incoming_, from.xuid);
        incoming_.push_back(from);
        Say(Notice::Kind::FriendRequest, from.name);
        return true;
    }
    if (type == "friend_added")
    {
        Player player;
        if (!Read(in["friend"], player)) return false;
        const uint64_t xuid = player.user.xuid;
        Remove(incoming_, xuid);
        Remove(outgoing_, xuid);
        std::erase_if(friends_, [&](const Player& one) { return one.user.xuid == xuid; });
        Say(Notice::Kind::FriendAdded, player.user.name);
        friends_.push_back(std::move(player));
        return true;
    }
    if (type == "friend_removed")
    {
        uint64_t xuid = 0;
        if (!FromHex(in["xuid"].Text(), 16, xuid)) return false;
        Remove(incoming_, xuid);
        Remove(outgoing_, xuid);
        std::erase_if(friends_, [&](const Player& one) { return one.user.xuid == xuid; });
        std::erase_if(invitations_, [&](const Invitation& one) { return one.from.xuid == xuid; });
        Changed();
        return true;
    }
    if (type == "invite")
    {
        Invitation invitation;
        if (!Read(in["invite"], invitation, now)) return false;
        // The server keeps one of a kind from each player: the newest.
        std::erase_if(invitations_, [&](const Invitation& one) {
            return one.from.xuid == invitation.from.xuid && one.party.empty() == invitation.party.empty();
        });
        Say(invitation.party.empty() ? Notice::Kind::GameInvite : Notice::Kind::PartyInvite, invitation.from.name, invitation.id);
        invitations_.push_back(std::move(invitation));
        return true;
    }
    if (type == "party")
    {
        Party party;
        if (!Read(in["party"], party)) return false;
        if (party_ && party_->id == party.id && party.revision < party_->revision) return true;
        const bool moved = in["event"].Text() == "session" && party.leader != me_.xuid && party.session;
        SetParty(std::move(party));
        // Not out of a match, and not back into the lobby he was led to before:
        // the leader's says it again when it comes back to the server.
        if (moved && follow_ && !playing_ && party_->session->session != joined_ && Joins(*party_->session, party_->leader, false))
        {
            const auto leader = std::find_if(party_->members.begin(), party_->members.end(),
                                             [&](const Player& one) { return one.user.xuid == party_->leader; });
            Say(Notice::Kind::Following, leader == party_->members.end() ? std::string() : leader->user.name);
        }
        return true;
    }
    if (type == "party_left")
    {
        if (party_ && party_->id == in["party_id"].Text())
        {
            party_.reset();
            partyTold_.reset();
            if (in["reason"].Text() == "kicked") Say(Notice::Kind::PartyKicked, {});
            Changed();
        }
        return true;
    }
    if (type == "error")
    {
        Say(Notice::Kind::Failed, std::string(in["code"].Text()));
        return true;
    }
    return true;   // a newer server's: not this client's to understand
}

void Client::Answered(uint32_t id, int status, std::string_view body)
{
    std::lock_guard g(lock_);
    const auto it = pending_.find(id);
    if (it == pending_.end()) return;   // asked on a connection before this one
    const Pending asked = std::move(it->second);
    pending_.erase(it);
    using What = Pending::What;

    json::Value in;
    const bool good = status >= 200 && status < 300;
    if (!body.empty() && !json::Parser(body).Parse(in)) in = {};
    // An invitation that leads nowhere any more is not shown again.
    if (asked.what == What::Party && !asked.id.empty() && (good || status == 404))
        std::erase_if(invitations_, [&](const Invitation& one) { return one.id == asked.id; });
    if (!good)
    {
        // Members are where the party was last told of: a server that was busy
        // or away hears it again. A refusal is an answer.
        if (asked.id == "-session" && (status == 0 || status == 429 || status >= 500))
        {
            partyTold_.reset();
            partyAgain_ = Clock::now() + kPartyAgain;
            wake_.notify_all();
        }
        if (asked.what == What::PartyThenInvite && in["error"]["code"].Text() == "in_party")
            return void(InviteToPartyNow(asked.xuid));   // another of the player's devices made one
        const std::string_view code = in["error"]["code"].Text();
        if (asked.what != What::Dismiss && !asked.id.starts_with('-'))
            Say(Notice::Kind::Failed, code.empty() ? "no_answer" : std::string(code));
        Changed();
        return;
    }
    switch (asked.what)
    {
    case What::Ask:
        // To a player who had asked too it says "friends", and friend_added comes.
        if (User other; in["status"].Text() == "sent" && Read(in["player"], other))
        {
            Say(Notice::Kind::FriendAsked, other.name);
            if (!Find(outgoing_, other.xuid)) outgoing_.push_back(std::move(other));
        }
        break;
    case What::Accept:   // friend_added comes to both
        break;
    case What::Decline:
        Remove(incoming_, asked.xuid);
        break;
    case What::Block:
    {
        User gone;
        gone.xuid = asked.xuid;
        if (const Player* one = FindFriend(asked.xuid)) gone = one->user;
        else if (const User* one = Find(incoming_, asked.xuid)) gone = *one;
        std::erase_if(friends_, [&](const Player& one) { return one.user.xuid == asked.xuid; });
        Remove(incoming_, asked.xuid);
        Remove(outgoing_, asked.xuid);
        Remove(blocked_, asked.xuid);
        blocked_.push_back(std::move(gone));
        break;
    }
    case What::Unblock:
        Remove(blocked_, asked.xuid);
        break;
    case What::Party:
    case What::PartyThenInvite:
    {
        Party party;
        if (!Read(in, party)) break;
        if (asked.id == "-session") partyTold_.reset();
        if (!party_ || party_->id != party.id || party.revision >= party_->revision) SetParty(std::move(party));
        if (asked.what == What::PartyThenInvite) InviteToPartyNow(asked.xuid);
        // Joining is asking to be where the leader is.
        else if (!asked.id.empty() && asked.id[0] != '-' && !LeadsParty() && party_->session && follow_)
            Joins(*party_->session, party_->leader, true);
        break;
    }
    case What::Leave:
        if (party_ && party_->id == asked.id) party_.reset();
        partyTold_.reset();
        break;
    case What::Name:
        if (User me; Read(in, me)) me_ = std::move(me);
        break;
    case What::Dismiss:
    case What::Other:
        break;
    }
    Changed();
}

std::optional<Request> Client::Take(std::chrono::milliseconds wait)
{
    std::unique_lock g(lock_);
    const auto end = Clock::now() + wait;
    for (;;)
    {
        const auto now = Clock::now();
        if (woken_) { woken_ = false; return std::nullopt; }
        if (link_ == Link::Up && !outbox_.empty())
        {
            Request request = std::move(outbox_.front());
            outbox_.pop_front();
            return request;
        }
        if (link_ == Link::Up && partyAgain_ && now >= *partyAgain_)
        {
            partyAgain_.reset();
            TellParty(Tell::Mine);
            continue;
        }
        auto until = end;
        if (link_ == Link::Up && partyAgain_) until = std::min(until, *partyAgain_);
        if (link_ == Link::Up && presenceDue_)
        {
            const auto due = presenceSent_ + kPresenceEvery;
            if (presenceSent_ == Clock::time_point{} || now >= due)
            {
                presenceDue_ = false;
                presenceSent_ = now;
                return Request{ 0, "WS", {}, PresenceText() };
            }
            until = std::min(until, due);
        }
        if (now >= end) return std::nullopt;
        wake_.wait_until(g, until);
    }
}

void Client::Wake()
{
    {
        std::lock_guard g(lock_);
        woken_ = true;
    }
    wake_.notify_all();
}

// ---- the player's side ----

bool Client::Queue(Pending pending, const char* method, std::string path, std::string body)
{
    // More than anyone taps before the first is answered.
    if (link_ != Link::Up || pending_.size() >= 32) return false;
    if (!++lastId_) ++lastId_;
    pending_.emplace(lastId_, std::move(pending));
    outbox_.push_back({ lastId_, method, std::move(path), std::move(body) });
    wake_.notify_all();
    return true;
}

bool Client::AddFriend(std::string_view code)
{
    // As it is written down or said: any case, with or without the hyphen.
    if (code.empty() || code.size() > 32) return false;
    std::string body = "{\"code\":";
    json::Quote(body, code);
    std::lock_guard g(lock_);
    return Queue({ Pending::What::Ask, 0, {} }, "POST", "/v1/friends/request", body + "}");
}

bool Client::AcceptFriend(uint64_t xuid)
{
    std::lock_guard g(lock_);
    return Find(incoming_, xuid) && Queue({ Pending::What::Accept, xuid, {} }, "POST", "/v1/friends/accept", XuidBody(xuid));
}

bool Client::DeclineFriend(uint64_t xuid)
{
    std::lock_guard g(lock_);
    return Find(incoming_, xuid) && Queue({ Pending::What::Decline, xuid, {} }, "POST", "/v1/friends/decline", XuidBody(xuid));
}

bool Client::RemoveFriend(uint64_t xuid)
{
    std::lock_guard g(lock_);
    if (!FindFriend(xuid) && !Find(outgoing_, xuid)) return false;
    return Queue({}, "DELETE", "/v1/friends/" + Hex(xuid, 16));
}

bool Client::Block(uint64_t xuid)
{
    std::lock_guard g(lock_);
    return IsXuid(xuid) && xuid != me_.xuid &&
           Queue({ Pending::What::Block, xuid, {} }, "POST", "/v1/friends/block", XuidBody(xuid));
}

bool Client::Unblock(uint64_t xuid)
{
    std::lock_guard g(lock_);
    return Find(blocked_, xuid) && Queue({ Pending::What::Unblock, xuid, {} }, "POST", "/v1/friends/unblock", XuidBody(xuid));
}

bool Client::CreateParty()
{
    std::lock_guard g(lock_);
    return !party_ && Queue({ Pending::What::Party, 0, {} }, "POST", "/v1/parties", "{\"open\":false}");
}

bool Client::LeaveParty()
{
    std::lock_guard g(lock_);
    return party_ && Queue({ Pending::What::Leave, 0, party_->id }, "POST", "/v1/parties/" + party_->id + "/leave");
}

bool Client::OpenParty(bool open)
{
    std::lock_guard g(lock_);
    return LeadsParty() && Queue({ Pending::What::Party, 0, {} }, "PATCH", "/v1/parties/" + party_->id,
                                 open ? "{\"open\":true}" : "{\"open\":false}");
}

bool Client::Kick(uint64_t xuid)
{
    std::lock_guard g(lock_);
    return LeadsParty() && xuid != me_.xuid &&
           Queue({ Pending::What::Party, 0, {} }, "POST", "/v1/parties/" + party_->id + "/kick", XuidBody(xuid));
}

bool Client::Promote(uint64_t xuid)
{
    std::lock_guard g(lock_);
    return LeadsParty() && xuid != me_.xuid &&
           Queue({ Pending::What::Party, 0, {} }, "POST", "/v1/parties/" + party_->id + "/promote", XuidBody(xuid));
}

bool Client::InviteToPartyNow(uint64_t xuid)
{
    return Queue({}, "POST", "/v1/invites", "{\"kind\":\"party\",\"to\":[\"" + Hex(xuid, 16) + "\"]}");
}

bool Client::InviteToParty(uint64_t xuid)
{
    std::lock_guard g(lock_);
    if (!FindFriend(xuid)) return false;
    if (party_) return InviteToPartyNow(xuid);
    return Queue({ Pending::What::PartyThenInvite, xuid, {} }, "POST", "/v1/parties", "{\"open\":false}");
}

bool Client::InviteToGame(uint64_t xuid)
{
    std::lock_guard g(lock_);
    if (!joinable_ || !IsXuid(xuid)) return false;
    return Queue({}, "POST", "/v1/invites",
                 "{\"kind\":\"game\",\"to\":[\"" + Hex(xuid, 16) + "\"],\"title_id\":\"" + Hex(title_, 8) +
                 "\",\"network_version\":" + std::to_string(network_) + ",\"xsession_info\":\"" + Hex(*joinable_) + "\"}");
}

bool Client::AcceptInvitation(std::string_view id)
{
    std::lock_guard g(lock_);
    ForgetExpired(Clock::now());
    const auto it = std::find_if(invitations_.begin(), invitations_.end(), [&](const Invitation& one) { return one.id == id; });
    if (it == invitations_.end()) return false;
    if (!it->party.empty())
        return IsId(it->party) && Queue({ Pending::What::Party, 0, it->id }, "POST", "/v1/parties/" + it->party + "/join");
    if (!Joins(it->game, it->from.xuid, true)) return false;
    if (IsId(it->id)) Queue({ Pending::What::Dismiss, 0, {} }, "DELETE", "/v1/invites/" + it->id);
    invitations_.erase(it);
    Changed();
    return true;
}

bool Client::DismissInvitation(std::string_view id)
{
    std::lock_guard g(lock_);
    const auto it = std::find_if(invitations_.begin(), invitations_.end(), [&](const Invitation& one) { return one.id == id; });
    if (it == invitations_.end()) return false;
    if (IsId(it->id)) Queue({ Pending::What::Dismiss, 0, {} }, "DELETE", "/v1/invites/" + it->id);
    invitations_.erase(it);
    Changed();
    return true;
}

bool Client::JoinFriend(uint64_t xuid)
{
    std::lock_guard g(lock_);
    const Player* one = FindFriend(xuid);
    return one && one->doing && Joins(*one->doing, xuid, false);
}

bool Client::JoinLeader()
{
    std::lock_guard g(lock_);
    return party_ && !LeadsParty() && party_->session && Joins(*party_->session, party_->leader, false);
}

void Client::Follow(bool on)
{
    std::lock_guard g(lock_);
    if (follow_ == on) return;
    follow_ = on;
    Changed();
}

bool Client::SetName(std::string_view gamertag)
{
    std::string body = "{\"gamertag\":";
    json::Quote(body, gamertag);
    std::lock_guard g(lock_);
    return gamertag != me_.name && Queue({ Pending::What::Name, 0, {} }, "PATCH", "/v1/me", body + "}");
}

bool Client::Do(std::string_view verb, std::string_view argument)
{
    static constexpr struct { std::string_view verb; bool (Client::*act)(uint64_t); } kToPlayer[] = {
        { "accept", &Client::AcceptFriend }, { "decline", &Client::DeclineFriend }, { "remove", &Client::RemoveFriend },
        { "block", &Client::Block }, { "unblock", &Client::Unblock }, { "kick", &Client::Kick },
        { "promote", &Client::Promote }, { "party_invite", &Client::InviteToParty },
        { "game_invite", &Client::InviteToGame }, { "join", &Client::JoinFriend } };
    for (const auto& one : kToPlayer)
        if (one.verb == verb)
        {
            uint64_t xuid = 0;
            return FromHex(argument, 16, xuid) && IsXuid(xuid) && (this->*one.act)(xuid);
        }
    if (verb == "add") return AddFriend(argument);
    if (verb == "name") return SetName(argument);
    if (verb == "invitation_accept") return AcceptInvitation(argument);
    if (verb == "invitation_dismiss") return DismissInvitation(argument);
    if (verb == "party_create") return CreateParty();
    if (verb == "party_leave") return LeaveParty();
    if (verb == "party_open") return OpenParty(argument == "1");
    if (verb == "join_leader") return JoinLeader();
    if (verb != "follow") return false;
    Follow(argument == "1");
    return true;
}

// ---- the title's side ----

bool Client::On() const
{
    std::lock_guard g(lock_);
    return link_ != Link::Off;
}

void Client::SetJoinable(const Joinable* joinable)
{
    std::lock_guard g(lock_);
    std::optional<Session> now;
    if (joinable) std::memcpy(now.emplace().data(), joinable->session, kSessionInfoSize);
    if (now == joinable_) return;
    joinable_ = now;
    PresenceChanged();
    if (joinable_) joined_.reset();   // in a lobby of his own now
    TellParty(Tell::Mine);
}

void Client::SetPlaying(bool playing, std::string_view map)
{
    std::lock_guard g(lock_);
    if (!playing) map = {};
    if (playing == playing_ && map == map_) return;
    playing_ = playing;
    map_ = map;
    PresenceChanged();
}

bool Client::NextJoin(Invite& out, Clock::time_point now)
{
    std::lock_guard g(lock_);
    if (!join_) return false;
    // Asked while there was no relay: by now the player is doing something else.
    const bool late = now - joinAsked_ > kJoinWithin;
    if (!late) out = *join_;
    join_.reset();
    return !late;
}

void Client::Friends(std::vector<Player>& out) const
{
    std::lock_guard g(lock_);
    out = friends_;
}

// ---- the screens' side ----

bool Client::NextNotice(Notice& out)
{
    std::lock_guard g(lock_);
    if (notices_.empty()) return false;
    out = std::move(notices_.front());
    notices_.pop_front();
    return true;
}

uint64_t Client::Version() const
{
    std::lock_guard g(lock_);
    return version_;
}

std::string Client::Snapshot(Clock::time_point now) const
{
    std::lock_guard g(lock_);
    const auto flag = [](const char* name, bool value) { return std::string(",\"") + name + (value ? "\":true" : "\":false"); };
    const auto fits = [&](const Doing& doing) { return doing.joinable && doing.title == title_ && doing.network == network_; };
    std::string out = "{\"link\":\"";
    out += link_ == Link::Up ? "up" : link_ == Link::Connecting ? "connecting" : "off";
    out += "\",\"why\":";
    json::Quote(out, why_);
    out += flag("follow", follow_) + flag("hosting", joinable_.has_value()) + ",\"me\":{";
    Write(out, me_);
    out += '}';

    const auto players = [&](const char* name, std::vector<Player> list, bool sorted) {
        // Who can be joined first, then who is there, then the rest.
        if (sorted)
            std::sort(list.begin(), list.end(), [&](const Player& a, const Player& b) {
                const auto rank = [&](const Player& one) { return one.doing && fits(*one.doing) ? 0 : one.online ? 1 : 2; };
                return rank(a) != rank(b) ? rank(a) < rank(b) : ByName(a.user.name, b.user.name);
            });
        out += std::string(",\"") + name + "\":[";
        for (size_t i = 0; i < list.size(); i++)
        {
            const Player& one = list[i];
            out += i ? ",{" : "{";
            Write(out, one.user);
            out += flag("online", one.online);
            if (one.doing)
            {
                out += ",\"title\":\"" + Hex(one.doing->title, 8) + "\",\"state\":\"" + kStates[size_t(one.doing->state)] + "\",\"where\":";
                json::Quote(out, one.doing->rich);
                out += flag("joinable", fits(*one.doing)) +
                       flag("other_release", one.doing->title == title_ && one.doing->network != network_);
            }
            out += '}';
        }
        out += ']';
    };
    const auto users = [&](const char* name, const std::vector<User>& list) {
        out += std::string(",\"") + name + "\":[";
        for (size_t i = 0; i < list.size(); i++)
        {
            out += i ? ",{" : "{";
            Write(out, list[i]);
            out += '}';
        }
        out += ']';
    };
    players("friends", friends_, true);
    users("incoming", incoming_);
    users("outgoing", outgoing_);
    users("blocked", blocked_);
    out += ",\"party\":";
    if (party_)
    {
        out += "{\"leader\":\"" + Hex(party_->leader, 16) + "\",\"most\":" + std::to_string(party_->most) +
               flag("leading", LeadsParty()) + flag("open", party_->open) +
               flag("joinable", !LeadsParty() && party_->session && fits(*party_->session));
        players("members", party_->members, false);
        out += '}';
    }
    else
        out += "null";
    out += ",\"invitations\":[";
    bool first = true;
    for (const Invitation& one : invitations_)
    {
        if (one.until <= now) continue;
        out += first ? "{\"id\":" : ",{\"id\":";
        first = false;
        json::Quote(out, one.id);
        out += flag("party", !one.party.empty());
        if (one.party.empty()) out += ",\"title\":\"" + Hex(one.game.title, 8) + '"' + flag("joinable", fits(one.game));
        out += ',';
        Write(out, one.from);
        out += '}';
    }
    return out + "]}";
}

// ---- within ----

void Client::Say(Notice::Kind kind, std::string who, std::string what)
{
    // A screen that is never opened does not gather them for ever.
    if (notices_.size() >= 16) notices_.pop_front();
    notices_.push_back({ kind, std::move(who), std::move(what) });
    Changed();
}

void Client::PresenceChanged()
{
    presenceDue_ = true;
    wake_.notify_all();
}

std::string Client::PresenceText() const
{
    const PlayState state = playing_ ? PlayState::InMatch : joinable_ ? PlayState::Lobby : PlayState::Menus;
    std::string out = "{\"type\":\"presence\",\"title_id\":\"" + Hex(title_, 8) + "\",\"network_version\":" +
                      std::to_string(network_) + ",\"state\":\"" + kStates[size_t(state)] + "\",\"rich_presence\":";
    json::Quote(out, MapTitle(map_));
    out += joinable_ ? ",\"joinable\":true,\"xsession_info\":\"" + Hex(*joinable_) + "\"}" : ",\"joinable\":false}";
    return out;
}

// The leader's session is the party's: told when it changes, null when it ends.
// The player may be connected twice, and another copy of his may be the one that
// hosts. So what the server says of the party is only added to when it knows of
// no session, and only this copy's own session is ended; else the two would
// take turns and send the members along each time. A new connection ends any:
// a copy that crashed left it, or the other copy says it again.
void Client::TellParty(Tell why)
{
    if (!LeadsParty() || link_ != Link::Up) return;
    std::optional<Session> known;
    if (partyTold_) known = *partyTold_;
    else if (party_->session) known = party_->session->session;
    if (known == joinable_) return;
    if (joinable_ ? why == Tell::Heard && known : why != Tell::Hello && known != partyOurs_) return;
    std::string body = "{\"session\":null}";
    if (joinable_)
        // Bit 0 of the session id's last byte is a Find Game session's (kernel/net.cpp).
        body = "{\"session\":{\"title_id\":\"" + Hex(title_, 8) + "\",\"network_version\":" + std::to_string(network_) +
               ",\"kind\":\"" + ((*joinable_)[7] & 1 ? "find_game" : "private_match") + "\",\"xsession_info\":\"" + Hex(*joinable_) + "\"}}";
    if (!Queue({ Pending::What::Party, 0, "-session" }, "POST", "/v1/parties/" + party_->id + "/session", std::move(body))) return;
    partyTold_ = joinable_;
    if (joinable_) partyOurs_ = joinable_;
}

void Client::SetParty(Party party)
{
    party_ = std::move(party);
    TellParty(Tell::Heard);
    Changed();
}

void Client::ForgetExpired(Clock::time_point now)
{
    std::erase_if(invitations_, [&](const Invitation& one) { return one.until <= now; });
}

bool Client::Joins(const Doing& doing, uint64_t host, bool fromInvite)
{
    if (!doing.joinable || doing.title != title_ || doing.network != network_) return false;
    Invite invite;
    invite.inviter = host & 0xFFFFFFFFFFFFull;   // an Account(); the relay's own word for the host replaces it (players.cpp)
    std::memcpy(invite.session, doing.session.data(), sizeof invite.session);
    invite.fromInvite = fromInvite;
    // The last one asked for: the title takes one at a time.
    join_ = invite;
    joinAsked_ = Clock::now();
    joined_ = doing.session;
    return true;
}

const Player* Client::FindFriend(uint64_t xuid) const
{
    const auto it = std::find_if(friends_.begin(), friends_.end(), [&](const Player& one) { return one.user.xuid == xuid; });
    return it == friends_.end() ? nullptr : &*it;
}
