// Players on a relay server (relay/): everyone who connects to the same one,
// wherever they are. MW2_SERVER is its address, host or host:port (3074 when no
// port is given), and MW2_SERVER_PASSWORD the password it asks for, if any; a
// public relay asks for none.
// The relay hands every packet on, so nobody's address reaches the others, and
// only the relay's owner opens a port: every copy connects out to it.
//
// The relay challenges a copy's first Hello with a token, and gives it its id
// when it says Hello again with it (relay/protocol.h); a copy that cannot get
// one in kAnswerWithin does not start, and is tried again a few seconds later,
// the title staying offline until one does. None of this is the title's to wait
// for: Open runs on the start's own thread (service.cpp), and the name of the
// server is looked up on one of its own (lookup.h), so a resolver that takes
// as long as the system's does with no network (40 to 57 seconds on a phone)
// holds back neither the title nor the shutdown. The Hello
// says which game the copy is and its protocol number (online::TitleId,
// NetworkVersion): the relay keeps copies that differ in either apart, so
// "everyone" is everyone this copy could play with. A thread says Alive once
// a second, so a copy the title is not
// polling -- while a map loads -- stays known. What goes to the relay leaves
// from a port the system picks.
//
// The relay also keeps what copies list for matchmaking (relay/src/directory.rs).
// A listing is said again every few seconds, so one lost on the way, or a relay
// that restarted, costs nothing, and a withdrawal is said a few times. The way
// to the relay is measured once in a while: every packet of a match goes through
// it, so the round trip between two players is the sum of their two ways. The
// playlists are fetched once, before the title can ask for them.
//
// A player can also look through the open lobbies (relay/src/lobbies.rs): the
// relay gives pages of what is played where, with a token for each lobby and
// nobody's id or address, and turns the token of the one chosen into its
// session. What this copy's own lobby is doing goes with its listing.
#include "transport.h"
#include "service.h"
#include "lookup.h"
#include "dns_query.h"
#include "known_address.h"
#include "udp.h"
#include "../diagnostics.h"
#include "../env.h"
#include "../log.h"
#include "../../relay/protocol.h"
#include "playlists_data.h"   // generated: the playlists this release was built with

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using udp::Socket;
    using udp::kNoSocket;
    using Clock = std::chrono::steady_clock;

    constexpr auto kAnswerWithin = std::chrono::seconds(5);
    // How long each other address the relay may be at is tried, when it has
    // said nothing for kAnswerWithin at the first (TryElsewhere). A relay that
    // is there answers in a fraction of a second (0.14 s from a Flip 2 on
    // Wi-Fi, two round trips); this bounds what a relay that is down costs the
    // title's start on top of the first address's wait.
    constexpr auto kElsewhereWithin = std::chrono::seconds(2);
    constexpr auto kHelloEvery = std::chrono::milliseconds(500);
    constexpr auto kPingEvery = std::chrono::seconds(2);
    constexpr auto kAskAgainAfter = std::chrono::milliseconds(250);
    constexpr auto kSearchAgainAfter = std::chrono::seconds(1);
    constexpr auto kSearchWithin = std::chrono::seconds(3);
    constexpr int kWithdrawals = 3;
    // How long a start waits for the name lookup before it says so and tries
    // again; the lookup itself goes on, and the try joins it. A lookup that is
    // merely slow (a congested link) is waited for, one that hangs is not
    // waited for beyond this.
    constexpr auto kLookupWithin = std::chrono::seconds(15);

    // MW2_SERVER's host and port as the system's resolver has them: the first
    // IPv4 address of the host.
    bool SystemResolver(const std::string& host, const std::string& port, sockaddr_in& out)
    {
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo* found = nullptr;
        if (getaddrinfo(host.c_str(), port.c_str(), &hints, &found) != 0 || !found) return false;
        std::memcpy(&out, found->ai_addr, sizeof out);
        freeaddrinfo(found);
        return true;
    }

    // MW2_DEBUG_DNS=fail:<seconds> | late:<seconds> | hang | stale:<address>
    // (diagnostics builds): a resolver that behaves as a phone's does when its
    // Wi-Fi is up and carries nothing, or as one that keeps an old answer.
    // fail blocks that long and then says no, as Android's did after 40 to 57
    // seconds; late blocks and then looks the name up for real; hang never
    // comes back; stale answers at once with the address given, as a
    // router's cache that still had the relay's address of weeks before did
    // (C0424). For seeing the title start with a lookup that does not answer,
    // or answers wrong, on a machine whose network works and which nobody
    // changes the settings of.
    online::Resolver MakeResolver()
    {
        const std::string& dns = online::Inputs().dns;
        if (dns.empty()) return SystemResolver;
        const char* mode = dns.c_str();
        const char* colon = std::strchr(mode, ':');
        LOGW("online: MW2_DEBUG_DNS=%s: the lookup of the server's name does not behave", mode);
        if (std::strncmp(mode, "stale", 5) == 0)
        {
            const std::string address = colon ? colon + 1 : "";
            return [address](const std::string&, const std::string& port, sockaddr_in& out) {
                out = {};
                out.sin_family = AF_INET;
                out.sin_port = htons(uint16_t(std::strtoul(port.c_str(), nullptr, 10)));
                return inet_pton(AF_INET, address.c_str(), &out.sin_addr) == 1;
            };
        }
        const double seconds = colon ? std::strtod(colon + 1, nullptr) : 0.0;
        const bool hang = std::strncmp(mode, "hang", 4) == 0, fail = std::strncmp(mode, "fail", 4) == 0;
        return [hang, fail, seconds](const std::string& host, const std::string& port, sockaddr_in& out) {
            if (hang)
                for (;;) std::this_thread::sleep_for(std::chrono::hours(1));
            std::this_thread::sleep_for(std::chrono::milliseconds(int64_t(seconds * 1000)));
            return !fail && SystemResolver(host, port, out);
        };
    }

    // The public resolvers: Cloudflare's, Google's and Quad9's, asked straight
    // over UDP for the relay's name when neither the address the system's
    // resolver gave it nor the one it was last known at answers, and only with
    // MW2_SERVER_PUBLIC_DNS=1. Off unless set: they are an outside contact the
    // app does not otherwise make (PRIVACY.md), each of them seeing the relay's
    // name and the player's address, and the question goes past the phone's
    // own DNS settings. A resolver that keeps an old answer -- a router's or a
    // provider's cache, weeks after the relay moved (C0424: 85.38.29.147 for
    // mw3.yassin.app, which had moved) -- gives it again at every try, and
    // these are not asked through it. MW2_DEBUG_PUBLIC_DNS (diagnostics
    // builds) names others, `<address>[:<port>]` separated by commas: a test's
    // resolver on the loopback, or one that does not answer.
    constexpr const char* kPublicResolvers = "1.1.1.1,8.8.8.8,9.9.9.9";
    constexpr auto kPublicWithin = std::chrono::seconds(2);

    std::vector<sockaddr_in> PublicResolvers()
    {
        const std::string& named = online::Inputs().publicResolvers;
        const std::string list = named.empty() ? kPublicResolvers : named;
        std::vector<sockaddr_in> resolvers;
        for (size_t start = 0; start < list.size();)
        {
            size_t end = list.find(',', start);
            if (end == std::string::npos) end = list.size();
            std::string address = list.substr(start, end - start), port = "53";
            if (const size_t colon = address.find(':'); colon != std::string::npos)
            {
                port = address.substr(colon + 1);
                address.resize(colon);
            }
            sockaddr_in to{};
            to.sin_family = AF_INET;
            to.sin_port = htons(uint16_t(std::strtoul(port.c_str(), nullptr, 10)));
            if (inet_pton(AF_INET, address.c_str(), &to.sin_addr) == 1 && to.sin_port) resolvers.push_back(to);
            start = end + 1;
        }
        return resolvers;
    }

    // `host`'s IPv4 addresses (network order) from the first public resolver
    // that gives any within kPublicWithin; empty when none does: every one has
    // answered without an address ("no such name"), not all have answered in
    // time, or no question could be sent.
    std::vector<uint32_t> PublicAddresses(const std::string& host, const std::atomic<bool>& cancelled)
    {
        const std::vector<sockaddr_in> resolvers = PublicResolvers();
        const Socket s = udp::OpenSocket(0, false);
        if (s == kNoSocket) return {};
        const uint16_t first = uint16_t(std::random_device{}());
        std::vector<bool> waiting(resolvers.size(), false);
        for (size_t i = 0; i < resolvers.size(); i++)
        {
            const std::vector<uint8_t> query = dns::Query(uint16_t(first + i), host);
            waiting[i] = !query.empty() && udp::SendDatagram(s, query.data(), query.size(), resolvers[i]);
        }
        std::vector<uint32_t> found;
        std::vector<uint8_t> answer(1500);
        const auto deadline = Clock::now() + kPublicWithin;
        while (found.empty() && std::find(waiting.begin(), waiting.end(), true) != waiting.end() &&
               Clock::now() < deadline && !cancelled)
        {
            sockaddr_in from{};
            const long got = udp::ReceiveDatagram(s, answer.data(), answer.size(), from);
            if (got < 0)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }
            for (size_t i = 0; i < resolvers.size(); i++)
            {
                const uint16_t id = uint16_t(first + i);
                if (!waiting[i] || from.sin_port != resolvers[i].sin_port ||
                    from.sin_addr.s_addr != resolvers[i].sin_addr.s_addr ||
                    !dns::Replies(answer.data(), size_t(got), id))
                    continue;
                waiting[i] = false;
                found = dns::Addresses(answer.data(), size_t(got), id);
                break;
            }
        }
        udp::CloseSocket(s);
        return found;
    }

    // The address that answered for a host when the one tried first did not:
    // the later tries of the run go there at once, and do not wait on the dead
    // one first. Never destroyed: a start still out beside the title
    // (service.cpp) can come to it after the process has begun to exit.
    struct Answered
    {
        std::mutex lock;
        std::string host;
        uint32_t address = 0;   // 0: none
    };

    Answered& TheAnswered()
    {
        static Answered& answered = *new Answered;
        return answered;
    }

    uint32_t AnsweredAt(const std::string& host)
    {
        Answered& answered = TheAnswered();
        std::lock_guard lock(answered.lock);
        return host == answered.host ? answered.address : 0;
    }

    void Remember(const std::string& host, uint32_t address)
    {
        Answered& answered = TheAnswered();
        std::lock_guard lock(answered.lock);
        answered.host = host;
        answered.address = address;
    }

    std::string Text(uint32_t address)
    {
        in_addr in{};
        in.s_addr = address;
        char text[INET_ADDRSTRLEN] = "?";
        inet_ntop(AF_INET, &in, text, sizeof text);
        return text;
    }

    struct PendingSearch
    {
        relay::Kind kind = relay::Kind_Search;   // or Kind_Enter: both are answered with Results
        std::vector<uint8_t> packet;
        Clock::time_point started{}, sent{};
        int total = -1;   // -1 until the first page
        std::map<uint32_t, online::SessionFound> found;   // by place in the answer
    };

    // The answer to one Browse, as its pages come.
    struct Pages
    {
        uint32_t number = 0;
        Clock::time_point started{}, sent{};
        int total = -1;   // -1 until the first page
        std::map<uint32_t, online::OpenLobby> lobbies;   // by place in the answer
        std::vector<online::GamePlayers> games;
    };

    // A field of a row: text up to its first NUL, with nothing a menu could not show.
    template <size_t N>
    std::string Field(const uint8_t (&bytes)[N])
    {
        std::string text;
        for (size_t i = 0; i < N && bytes[i]; i++) text += bytes[i] < ' ' || bytes[i] > '~' ? '?' : char(bytes[i]);
        return text;
    }

    class Server final : public online::Transport
    {
    public:
        ~Server() override
        {
            if (alive_.joinable())
            {
                { std::lock_guard g(stopLock_); stopping_ = true; }
                stop_.notify_all();
                alive_.join();
            }
            if (own_ != kNoSocket)
            {
                if (id_) Say(relay::Kind_Bye, id_, nullptr, 0);
                udp::CloseSocket(own_);
            }
        }

        bool Open() override
        {
            retry_ = false;
            if (cancelled_) return false;
            if (!udp::Startup()) { LOGE("online: no Winsock"); return false; }
            const online::StartInputs& inputs = online::Inputs();
            if (inputs.server.empty()) { LOGE("online: server chosen, but no server set (MW2_SERVER)"); return false; }
            where_ = inputs.server;
            password_ = inputs.password;
            if (password_.size() >= sizeof(relay::Hello::password))
            {
                LOGE("online: the server password is longer than %zu characters", sizeof(relay::Hello::password) - 1);
                return false;
            }
            if (!Resolve()) return false;
            // Not a port every copy has: two machines behind one router then
            // come to the relay from one port. A router that keeps a copy's
            // port (most do) has to give the second machine another, and one
            // that does not manage to leaves it unanswered: "did not answer
            // within 5 seconds" for whoever in the household started second
            // (seen from a PC with an AYN Thor in a match on the same
            // network, while every other port was answered).
            own_ = udp::OpenSocket(0, false);
            if (own_ == kNoSocket) { LOGE("online: server could not open a socket"); retry_ = true; return false; }

            // The address the system's resolver gave; a run in which another
            // has answered since goes there first.
            const uint32_t system = relay_.sin_addr.s_addr;
            if (const uint32_t answered = AnsweredAt(host_)) relay_.sin_addr.s_addr = answered;
            LOGI("online: server %s (%s:%u), asking to join", where_.c_str(), Text(relay_.sin_addr.s_addr).c_str(),
                 ntohs(relay_.sin_port));
            Shake shake = Handshake(kAnswerWithin);
            if (shake == Shake::Silent && !cancelled_) shake = TryElsewhere(system);
            if (cancelled_ || shake == Shake::Refused) return false;
            if (shake == Shake::Silent)
            {
                LOGE("online: server %s did not answer within %lld seconds", where_.c_str(),
                     static_cast<long long>(std::chrono::duration_cast<std::chrono::seconds>(kAnswerWithin).count()));
                retry_ = true;
                return false;
            }
            LOGI("online: server %s welcomes this copy as %012llx", where_.c_str(), static_cast<unsigned long long>(id_));
            FetchPlaylists();
            alive_ = std::thread([this] { KeepAlive(); });
            return true;
        }

        enum class Shake { Welcomed, Refused, Silent };

        // The handshake with the relay at relay_: Hello, its Challenge, Hello
        // with the Challenge's token, its Welcome, all within `within`.
        Shake Handshake(std::chrono::milliseconds within)
        {
            token_.store(0, std::memory_order_relaxed);
            const auto deadline = Clock::now() + within;
            auto hello = Clock::time_point{};
            std::vector<uint8_t> packet(relay::LARGEST);
            while (Clock::now() < deadline && !cancelled_)
            {
                if (Clock::now() - hello >= kHelloEvery)
                {
                    SayHello(0);
                    hello = Clock::now();
                }
                relay::Header header;
                const long got = FromRelay(packet, header);
                if (got >= 0 && header.kind == relay::Kind_Challenge)
                {
                    token_.store(relay::Big64(header.token), std::memory_order_relaxed);
                    SayHello(0);
                    hello = Clock::now();
                    continue;
                }
                if (got >= 0 && header.kind == relay::Kind_Refused)
                {
                    LOGE("online: server %s refused this copy: %s", where_.c_str(), Reason(packet, got).c_str());
                    return Shake::Refused;
                }
                if (got >= 0 && header.kind == relay::Kind_Welcome)
                {
                    id_ = relay::Big64(header.peer) & relay::ID_MASK;
                    return Shake::Welcomed;
                }
                if (got < 0) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            return Shake::Silent;
        }

        // The relay did not answer at the address tried first: the one the
        // system's resolver gave, or one that answered earlier in the run. The
        // other addresses it may be at are tried once each, for
        // kElsewhereWithin:
        //   the system's resolver's, when it was not the first;
        //   the address the project's relay was last known at (known_address.h),
        //   which asks nobody anything;
        //   with MW2_SERVER_PUBLIC_DNS=1, the public resolvers' -- not for a
        //   relay given as an address, which no resolver is asked for.
        // One that answers is where the run's later tries go at once
        // (Remember). An address tried once is not tried again: the same
        // address from everywhere is a relay that is down, or a network that
        // does not reach it, and no other address puts that right.
        Shake TryElsewhere(uint32_t system)
        {
            const uint32_t first = relay_.sin_addr.s_addr;
            std::vector<uint32_t> tried{ first };
            const auto at = [&](uint32_t address, const char* whose) {
                if (address == 0 || cancelled_) return Shake::Silent;
                if (std::find(tried.begin(), tried.end(), address) != tried.end())
                {
                    LOGI("online: server %s: %s is %s, which has been tried", where_.c_str(), whose, Text(address).c_str());
                    return Shake::Silent;
                }
                tried.push_back(address);
                LOGW("online: server %s did not answer at %s; %s, %s, is tried for %lld s", where_.c_str(),
                     Text(first).c_str(), whose, Text(address).c_str(),
                     static_cast<long long>(std::chrono::duration_cast<std::chrono::seconds>(kElsewhereWithin).count()));
                relay_.sin_addr.s_addr = address;
                const Shake shake = Handshake(kElsewhereWithin);
                if (shake != Shake::Welcomed) return shake;
                Remember(host_, address);
                if (address == system)
                    LOGI("online: server %s answers at %s, the address this system's resolver gives", where_.c_str(),
                         Text(address).c_str());
                else
                    LOGW("online: server %s answers at %s: this network's resolver (the router's, or the provider's) "
                         "keeps an old address for it. That address is used for the rest of the run; restarting the "
                         "router, or Android's Private DNS setting, puts the resolver right",
                         where_.c_str(), Text(address).c_str());
                return shake;
            };
            const online::StartInputs& inputs = online::Inputs();
            Shake shake = system == first ? Shake::Silent : at(system, "the address this system's resolver gives");
            if (shake == Shake::Silent) shake = at(online::KnownAddress(host_, inputs.serverKnown), "its last known address");
            if (shake != Shake::Silent || cancelled_ || !inputs.publicDns || online::Ipv4(host_)) return shake;
            const std::vector<uint32_t> found = PublicAddresses(host_, cancelled_);
            if (found.empty() && !cancelled_)
                LOGW("online: server %s: the public resolvers were asked for %s and gave no address", where_.c_str(),
                     host_.c_str());
            for (const uint32_t address : found)
            {
                shake = at(address, "the public resolvers' address");
                if (shake != Shake::Silent) break;
            }
            return shake;
        }

        // A start that is going away (service.cpp, Stop): the handshake and the
        // playlists' fetch end at their next look, and the lookup is no longer
        // waited for.
        void Cancel() override
        {
            cancelled_ = true;
            online::ServerLookup().Cancel();
        }

        bool Retry() const override { return retry_; }

        const char* Name() const override { return "server"; }
        uint64_t LocalId() const override { return id_; }
        bool Public() const override { return true; }

        bool SendTo(uint64_t peer, const void* bytes, size_t size) override
        {
            return Say(relay::Kind_To, peer, bytes, size);
        }

        bool SendAll(const void* bytes, size_t size) override
        {
            return Say(relay::Kind_All, 0, bytes, size);
        }

        bool Matchmaking() override { return true; }

        void List(const online::SessionListing* listing) override
        {
            std::lock_guard g(matchLock_);
            if (listing)
            {
                relay::Advert advert{};
                advert.open = 1;
                std::memcpy(advert.session, listing->session, sizeof advert.session);
                advert.open_public = relay::Big32(listing->openPublic);
                advert.open_private = relay::Big32(listing->openPrivate);
                advert.filled_public = relay::Big32(listing->filledPublic);
                advert.filled_private = relay::Big32(listing->filledPrivate);
                const size_t count = std::min(listing->numbers.size(), relay::MOST_ATTRIBUTES);
                advert.attributes = uint8_t(count);
                std::vector<uint8_t> bytes(sizeof advert + count * sizeof(relay::Attribute));
                std::memcpy(bytes.data(), &advert, sizeof advert);
                for (size_t i = 0; i < count; i++)
                {
                    const relay::Attribute attribute{ relay::Big32(listing->numbers[i].id),
                                                      relay::Big32(listing->numbers[i].value) };
                    std::memcpy(bytes.data() + sizeof advert + i * sizeof attribute, &attribute, sizeof attribute);
                }
                if (bytes == listing_) return;
                if (listing_.empty()) LOGI("online: listing a session for matchmaking");
                listing_ = std::move(bytes);
                withdrawals_ = 0;
            }
            else
            {
                if (listing_.empty()) return;
                LOGI("online: no longer listing a session");
                listing_.clear();
                withdrawals_ = kWithdrawals;
            }
            SayListingLocked();
        }

        uint32_t Search(const online::SessionSearch& search) override
        {
            std::lock_guard g(matchLock_);
            const uint32_t id = NextSearchLocked();
            const size_t count = std::min(search.wants.size(), relay::MOST_ATTRIBUTES);
            const relay::Search head{ relay::Big32(id), relay::Big32(search.room),
                                      relay::Big16(uint16_t(std::min<size_t>(search.most, relay::MOST_RESULTS))),
                                      relay::Big16(uint16_t(count)) };
            PendingSearch pending;
            pending.packet.resize(sizeof head + count * sizeof(relay::Want));
            std::memcpy(pending.packet.data(), &head, sizeof head);
            for (size_t i = 0; i < count; i++)
            {
                const online::SessionWant& want = search.wants[i];
                const relay::Want wire{ relay::Big32(want.id), relay::Big32(want.value), uint8_t(want.atLeast), {} };
                std::memcpy(pending.packet.data() + sizeof head + i * sizeof wire, &wire, sizeof wire);
            }
            AskLocked(id, std::move(pending));
            return id;
        }

        bool SearchResults(uint32_t search, std::vector<online::SessionFound>& out) override
        {
            std::lock_guard g(matchLock_);
            const auto it = searches_.find(search);
            if (it == searches_.end()) return true;
            PendingSearch& pending = it->second;
            const auto now = Clock::now();
            const bool complete = pending.total >= 0 && pending.found.size() == size_t(pending.total);
            if (!complete && now - pending.started < kSearchWithin)
            {
                if (now - pending.sent >= kSearchAgainAfter)
                {
                    pending.sent = now;
                    Say(pending.kind, 0, pending.packet.data(), pending.packet.size());
                }
                return false;
            }
            if (!complete) LOGW("online: server %s did not finish answering a search", where_.c_str());
            out.clear();
            const uint32_t way = WayToRelayLocked();
            for (const auto& [place, found] : pending.found)
            {
                out.push_back(found);
                out.back().lag += way;
            }
            searches_.erase(it);
            return true;
        }

        void Describe(const online::LobbyNow& now) override
        {
            std::vector<relay::Attribute> said;
            const auto put = [&](uint32_t id, uint32_t value) { said.push_back({ relay::Big32(id), relay::Big32(value) }); };
            if (now.slots)
            {
                put(relay::HUMANS, now.people);
                put(relay::SLOTS, now.slots);
            }
            if (now.bots) put(relay::BOTS, now.bots);
            if (now.playing) put(relay::PLAYING, 1);
            // The name's bytes, four to a number, in the order they are read in.
            uint8_t name[4 * relay::MAP_WORDS]{};
            std::memcpy(name, now.map.data(), std::min(now.map.size(), sizeof name));
            for (uint32_t i = 0; i < relay::MAP_WORDS && name[4 * i]; i++)
            {
                uint32_t word;
                std::memcpy(&word, name + 4 * i, sizeof word);
                said.push_back({ relay::Big32(relay::MAP_NAME + i), word });
            }
            std::lock_guard g(matchLock_);
            // The listing takes it along when it is next said, within
            // ADVERTISE_EVERY_SECONDS.
            described_ = std::move(said);
        }

        void BrowseLobbies() override
        {
            std::lock_guard g(matchLock_);
            const auto now = Clock::now();
            if (browsing_ && now - pages_.started < kSearchWithin) return;
            pages_ = {};
            pages_.number = ++browse_;
            pages_.started = now;
            browsing_ = true;
            if (open_.state == online::OpenLobbies::State::None) open_.state = online::OpenLobbies::State::Looking;
            SayBrowseLocked(now);
        }

        online::OpenLobbies LobbiesOpen() override
        {
            std::lock_guard g(matchLock_);
            const auto now = Clock::now();
            if (browsing_ && now - pages_.started >= kSearchWithin)
            {
                LOGW("online: server %s did not say which lobbies are open", where_.c_str());
                browsing_ = false;
                open_ = {};
                open_.state = online::OpenLobbies::State::Silent;
            }
            else if (browsing_ && now - pages_.sent >= kSearchAgainAfter)
                SayBrowseLocked(now);
            return open_;
        }

        uint32_t Enter(uint64_t token) override
        {
            std::lock_guard g(matchLock_);
            const uint32_t id = NextSearchLocked();
            const relay::Enter enter{ relay::Big64(token), relay::Big32(id), {} };
            PendingSearch pending;
            pending.kind = relay::Kind_Enter;
            pending.packet.resize(sizeof enter);
            std::memcpy(pending.packet.data(), &enter, sizeof enter);
            AskLocked(id, std::move(pending));
            return id;
        }

        bool TitleFile(const std::string& name, std::vector<uint8_t>& out) override
        {
            // playlists.info on the disc, playlists.patch2 after the title update.
            if (name.rfind("playlists.", 0) != 0 || playlists_.empty()) return false;
            out = playlists_;
            return true;
        }

        long Next(void* bytes, size_t size, uint64_t& from) override
        {
            thread_local std::vector<uint8_t> packet(relay::LARGEST);
            for (;;)
            {
                relay::Header header;
                const long got = FromRelay(packet, header);
                if (got < 0) return -1;
                switch (header.kind)
                {
                case relay::Kind_From:
                {
                    const size_t carried = std::min(size_t(got), size);
                    std::memcpy(bytes, packet.data(), carried);
                    from = relay::Big64(header.peer);
                    return long(carried);
                }
                case relay::Kind_Results:
                    HeardResults(packet, size_t(got));
                    break;
                case relay::Kind_Lobbies:
                    HeardLobbies(packet, size_t(got));
                    break;
                case relay::Kind_Pong:
                    HeardPong(relay::Big64(header.peer));
                    break;
                case relay::Kind_Unknown:
                    // The relay restarted, or forgot this copy.
                    LOGW("online: server %s no longer knows this copy; joining again", where_.c_str());
                    SayHello(id_);
                    break;
                case relay::Kind_Challenge:
                    token_.store(relay::Big64(header.token), std::memory_order_relaxed);
                    SayHello(id_);
                    break;
                case relay::Kind_Welcome:
                    if ((relay::Big64(header.peer) & relay::ID_MASK) != id_)
                        LOGE("online: server %s took this copy back under another id: the players it knew no "
                             "longer reach it", where_.c_str());
                    break;
                case relay::Kind_Refused:
                    LOGE("online: server %s refused this copy: %s", where_.c_str(), Reason(packet, got).c_str());
                    break;
                default:
                    break;
                }
            }
        }

    private:
        // MW2_SERVER's host and port, the first IPv4 address of the host: found
        // by a lookup that runs on a thread of its own (lookup.h), so that a
        // resolver which does not answer holds this start for kLookupWithin and
        // nothing else for longer, and the process not at all.
        bool Resolve()
        {
            host_ = where_;
            std::string port = std::to_string(relay::DEFAULT_PORT);
            if (const size_t colon = where_.rfind(':'); colon != std::string::npos)
            {
                host_ = where_.substr(0, colon);
                port = where_.substr(colon + 1);
            }
            online::Lookup& lookup = online::ServerLookup();
            switch (lookup.Ask(host_, port, kLookupWithin, relay_))
            {
            case online::Lookup::Answer::Found:
                return true;
            case online::Lookup::Answer::Failed:
                LOGE("online: server %s: no such address (the lookup took %.1f s)", where_.c_str(),
                     std::chrono::duration<double>(lookup.Took()).count());
                retry_ = true;
                return false;
            case online::Lookup::Answer::Pending:
                if (!cancelled_)
                    LOGW("online: server %s: the name lookup has not answered in %lld s, and goes on beside the title",
                         where_.c_str(), static_cast<long long>(std::chrono::duration_cast<std::chrono::seconds>(lookup.Running()).count()));
                retry_ = true;
                return false;
            }
            return false;
        }

        bool Say(relay::Kind kind, uint64_t peer, const void* bytes, size_t size)
        {
            // The relay drops what is larger; the title's datagrams are not.
            if (size > relay::LARGEST_PAYLOAD)
            {
                if (!tooLarge_.exchange(true, std::memory_order_relaxed))
                    LOGW("online: a packet of %zu bytes is larger than the server takes (%zu); not sent", size,
                         size_t(relay::LARGEST_PAYLOAD));
                return false;
            }
            thread_local std::vector<uint8_t> packet;
            packet.resize(sizeof(relay::Header) + size);
            const relay::Header header{ relay::Big32(relay::MAGIC), kind, {}, relay::Big64(peer),
                                        relay::Big64(token_.load(std::memory_order_relaxed)) };
            std::memcpy(packet.data(), &header, sizeof header);
            if (size) std::memcpy(packet.data() + sizeof header, bytes, size);
            said_.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
            return udp::SendDatagram(own_, packet.data(), packet.size(), relay_);
        }

        void SayHello(uint64_t had)
        {
            relay::Hello hello{};
            hello.protocol = relay::Big16(relay::PROTOCOL);
            hello.title = relay::Big32(online::TitleId());
            hello.version = relay::Big32(online::NetworkVersion());
            std::memcpy(hello.password, password_.data(), password_.size());
            Say(relay::Kind_Hello, had, &hello, sizeof hello);
        }

        // The next packet from the relay, its header taken off: the size of
        // what follows it, or -1 when nothing is waiting. Anything that is not
        // the relay's is dropped.
        long FromRelay(std::vector<uint8_t>& packet, relay::Header& header)
        {
            thread_local std::vector<uint8_t> raw(relay::LARGEST);
            for (;;)
            {
                sockaddr_in from{};
                const long got = udp::ReceiveDatagram(own_, raw.data(), raw.size(), from);
                if (got < 0) return -1;
                if (from.sin_addr.s_addr != relay_.sin_addr.s_addr || from.sin_port != relay_.sin_port) continue;
                if (size_t(got) < sizeof header) continue;
                std::memcpy(&header, raw.data(), sizeof header);
                if (relay::Big32(header.magic) != relay::MAGIC) continue;
                const size_t carried = size_t(got) - sizeof header;
                std::memcpy(packet.data(), raw.data() + sizeof header, carried);
                return long(carried);
            }
        }

        static std::string Reason(const std::vector<uint8_t>& packet, long size)
        {
            std::string text(reinterpret_cast<const char*>(packet.data()), size_t(size));
            for (char& c : text)
                if (c < ' ' || c > '~') c = '?';
            return text;
        }

        // Every copy on a relay must have the same playlists: the title
        // compares their version when it joins a party. A relay that says it
        // has none for the title leaves each copy the list its release was
        // built with: the copies it lets meet are of one release (the Hello's
        // protocol number), so those are the same bytes too. One that stops
        // answering leaves the title with an empty file, and Find Game with
        // nothing to offer, since what the others were given is not known.
        void FetchPlaylists()
        {
            const auto deadline = Clock::now() + kAnswerWithin;
            auto asked = Clock::time_point{};
            size_t total = 0;
            std::vector<uint8_t> file;
            std::vector<uint8_t> packet(relay::LARGEST);
            while (Clock::now() < deadline && !cancelled_)
            {
                if (Clock::now() - asked >= kAskAgainAfter)
                {
                    const relay::FileAsk ask{ relay::Big32(uint32_t(file.size())) };
                    Say(relay::Kind_FileAsk, 0, &ask, sizeof ask);
                    asked = Clock::now();
                }
                relay::Header header;
                const long got = FromRelay(packet, header);
                if (got < 0) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); continue; }
                relay::FileChunk chunk;
                if (header.kind != relay::Kind_FileChunk || size_t(got) < sizeof chunk) continue;
                std::memcpy(&chunk, packet.data(), sizeof chunk);
                total = relay::Big32(chunk.total);
                if (!total)
                {
                    LOGI("online: server %s has no playlists; Find Game offers this release's own", where_.c_str());
                    playlists_.assign(kPlaylists, kPlaylists + kPlaylistsSize);
                    return;
                }
                if (total > relay::LARGEST_FILE || relay::Big32(chunk.offset) != file.size()) continue;
                file.insert(file.end(), packet.begin() + sizeof chunk, packet.begin() + got);
                if (file.size() > total) break;
                if (file.size() == total)
                {
                    LOGI("online: server %s gave its playlists, %zu bytes", where_.c_str(), total);
                    playlists_ = std::move(file);
                    return;
                }
                asked = Clock::time_point{};
            }
            LOGW("online: server %s did not give its playlists (%zu of %zu bytes)", where_.c_str(), file.size(), total);
        }

        // The shortest of the last few, which is the way itself and not what
        // happened to be queueing on it.
        uint32_t WayToRelayLocked() const
        {
            uint32_t way = 0;
            for (const uint16_t sample : ways_)
                if (sample && (!way || sample < way)) way = sample;
            return way;
        }

        void HeardPong(uint64_t sent)
        {
            const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch());
            const uint64_t took = uint64_t(now.count()) - sent;
            if (took > 60000) return;
            std::lock_guard g(matchLock_);
            ways_[wayNext_++ % ways_.size()] = uint16_t(std::max<uint64_t>(took, 1));
        }

        void HeardResults(const std::vector<uint8_t>& packet, size_t size)
        {
            relay::ResultsPage page;
            if (size < sizeof page) return;
            std::memcpy(&page, packet.data(), sizeof page);
            const size_t total = relay::Big16(page.total), first = relay::Big16(page.first), count = relay::Big16(page.count);
            if (count > relay::FOUND_PER_PAGE || total > relay::MOST_RESULTS || first + count > total ||
                size != sizeof page + count * sizeof(relay::Found))
                return;
            std::lock_guard g(matchLock_);
            const auto it = searches_.find(relay::Big32(page.search));
            if (it == searches_.end()) return;
            it->second.total = int(total);
            for (size_t i = 0; i < count; i++)
            {
                relay::Found wire;
                std::memcpy(&wire, packet.data() + sizeof page + i * sizeof wire, sizeof wire);
                online::SessionFound found;
                found.host = relay::Big64(wire.host) & relay::ID_MASK;
                std::memcpy(found.session, wire.session, sizeof found.session);
                found.openPublic = relay::Big32(wire.open_public);
                found.openPrivate = relay::Big32(wire.open_private);
                found.filledPublic = relay::Big32(wire.filled_public);
                found.filledPrivate = relay::Big32(wire.filled_private);
                found.lag = relay::Big16(wire.rtt);
                it->second.found[uint32_t(first + i)] = found;
            }
        }

        // A search's number. One the title cancelled is never asked for again,
        // and is forgotten here.
        uint32_t NextSearchLocked()
        {
            const auto now = Clock::now();
            for (auto it = searches_.begin(); it != searches_.end();)
                it = now - it->second.started >= 2 * kSearchWithin ? searches_.erase(it) : std::next(it);
            return ++searchId_;
        }

        void AskLocked(uint32_t id, PendingSearch pending)
        {
            pending.started = pending.sent = Clock::now();
            Say(pending.kind, 0, pending.packet.data(), pending.packet.size());
            searches_[id] = std::move(pending);
        }

        void SayBrowseLocked(Clock::time_point now)
        {
            pages_.sent = now;
            const relay::Browse browse{ relay::Big32(pages_.number) };
            Say(relay::Kind_Browse, 0, &browse, sizeof browse);
        }

        void HeardLobbies(const std::vector<uint8_t>& packet, size_t size)
        {
            relay::LobbiesPage page;
            if (size < sizeof page) return;
            std::memcpy(&page, packet.data(), sizeof page);
            const size_t total = relay::Big16(page.total), first = relay::Big16(page.first), count = relay::Big16(page.count);
            if (count > relay::LOBBIES_PER_PAGE || total > relay::MOST_LOBBIES || first + count > total ||
                size != sizeof page + page.games * sizeof(relay::GameCount) + count * sizeof(relay::LobbyRow))
                return;
            std::lock_guard g(matchLock_);
            if (!browsing_ || relay::Big32(page.browse) != pages_.number) return;
            // Asked twice, the second answer may be of another moment, and the
            // places of the first are another list's.
            if (pages_.total != int(total)) pages_.lobbies.clear();
            pages_.total = int(total);
            const uint8_t* at = packet.data() + sizeof page;
            if (page.games) pages_.games.clear();
            for (size_t i = 0; i < page.games; i++, at += sizeof(relay::GameCount))
            {
                relay::GameCount wire;
                std::memcpy(&wire, at, sizeof wire);
                pages_.games.push_back({ relay::Big32(wire.title), relay::Big16(wire.players), relay::Big16(wire.lobbies) });
            }
            for (size_t i = 0; i < count; i++, at += sizeof(relay::LobbyRow))
            {
                relay::LobbyRow wire;
                std::memcpy(&wire, at, sizeof wire);
                online::OpenLobby& lobby = pages_.lobbies[uint32_t(first + i)];
                lobby.token = relay::Big64(wire.token);
                lobby.now.map = Field(wire.map);
                lobby.now.people = wire.humans;
                lobby.now.slots = wire.slots;
                lobby.now.bots = wire.bots;
                lobby.now.playing = wire.playing != 0;
                lobby.mode = Field(wire.mode);
            }
            if (pages_.lobbies.size() < total) return;
            browsing_ = false;
            open_.state = online::OpenLobbies::State::Listed;
            open_.games = std::move(pages_.games);
            open_.lobbies.clear();
            for (auto& [place, lobby] : pages_.lobbies) open_.lobbies.push_back(std::move(lobby));
        }

        // The listing as it stands, under a new number; or, after a withdrawal,
        // that again.
        void SayListingLocked()
        {
            listed_ = Clock::now();
            if (listing_.empty())
            {
                if (!withdrawals_) return;
                withdrawals_--;
                relay::Advert closed{};
                closed.sequence = relay::Big32(++sequence_);
                Say(relay::Kind_Advertise, 0, &closed, sizeof closed);
                return;
            }
            relay::Advert advert;
            std::memcpy(&advert, listing_.data(), sizeof advert);
            const size_t numbers = advert.attributes;
            const size_t more = std::min(described_.size(), size_t(relay::MOST_ATTRIBUTES) - numbers);
            advert.sequence = relay::Big32(++sequence_);
            advert.rtt = relay::Big16(uint16_t(WayToRelayLocked()));
            advert.attributes = uint8_t(numbers + more);
            std::vector<uint8_t> packet = listing_;
            packet.resize(listing_.size() + more * sizeof(relay::Attribute));
            std::memcpy(packet.data(), &advert, sizeof advert);
            if (more) std::memcpy(packet.data() + listing_.size(), described_.data(), more * sizeof(relay::Attribute));
            Say(relay::Kind_Advertise, 0, packet.data(), packet.size());
        }

        // Alive whenever a second went by with nothing said, and what must be
        // said again whether or not the title is polling.
        void KeepAlive()
        {
            std::unique_lock g(stopLock_);
            // In milliseconds: a quarter of one whole second is no seconds
            // at all, and a wait of none returned at once, so this thread
            // never slept. It ran a whole core for as long as the
            // multiplayer was up, at the title's priority and on its cores:
            // the fastest one, usually, which the ring consumer was held to,
            // and the consumer had half of it at best and for seconds at a
            // time nearly none (an AYN Thor: frames of 1.5 to 4 s).
            const std::chrono::milliseconds every = std::chrono::seconds(relay::ALIVE_EVERY_SECONDS);
            auto pinged = Clock::time_point{};
            while (!stop_.wait_for(g, every / 4, [this] { return stopping_; }))
            {
                const auto now = Clock::now();
                const Clock::time_point said{ Clock::duration(said_.load(std::memory_order_relaxed)) };
                if (now - said >= every) Say(relay::Kind_Alive, id_, nullptr, 0);
                if (now - pinged >= kPingEvery)
                {
                    pinged = now;
                    const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch());
                    Say(relay::Kind_Ping, uint64_t(stamp.count()), nullptr, 0);
                }
                std::lock_guard match(matchLock_);
                if (now - listed_ >= std::chrono::seconds(relay::ADVERTISE_EVERY_SECONDS)) SayListingLocked();
            }
        }

        std::string where_, password_;
        std::string host_;                       // where_ without its port
        sockaddr_in relay_{};
        Socket own_ = kNoSocket;                 // to the relay and back
        uint64_t id_ = 0;
        std::atomic<Clock::rep> said_{ 0 };   // when this copy last sent the relay anything
        std::atomic<uint64_t> token_{ 0 };    // the relay's Challenge, on everything sent after it
        std::atomic<bool> tooLarge_{ false }; // said once that a packet was too large for the relay
        std::thread alive_;
        std::mutex stopLock_;
        std::condition_variable stop_;
        bool stopping_ = false;
        std::atomic<bool> cancelled_{ false };   // Cancel: the start is going away
        bool retry_ = false;                     // after an Open that said no: the network may be what was wrong

        std::vector<uint8_t> playlists_;         // set before the title can ask

        std::mutex matchLock_;                   // everything below
        std::vector<uint8_t> listing_;           // the Advert and its Attributes; empty when nothing is listed
        std::vector<relay::Attribute> described_;   // what the listed session is doing, said with it
        int withdrawals_ = 0;                    // times left to say it was withdrawn
        uint32_t sequence_ = 0;
        Clock::time_point listed_{};             // when it was last said
        uint32_t searchId_ = 0;
        std::map<uint32_t, PendingSearch> searches_;
        uint32_t browse_ = 0;
        bool browsing_ = false;                  // pages_ is still coming
        Pages pages_;
        online::OpenLobbies open_;               // the last whole answer
        std::array<uint16_t, 8> ways_{};         // the last round trips to the relay, in ms
        size_t wayNext_ = 0;
    };
}

online::Lookup& online::ServerLookup()
{
    // Never destroyed: a start that is waiting on the relay while the process
    // exits (the launcher's hand-over, HalReturnToFirmware, KeBugCheck) is
    // stopped by the static destructor of its owner, which cancels through this
    // object, and the destructors of the statics run in the reverse of the order
    // they were made in -- this one was made later.
    static Lookup& lookup = *new Lookup(MakeResolver());
    return lookup;
}

std::unique_ptr<online::Transport> online::MakeServerTransport() { return std::make_unique<Server>(); }
std::unique_ptr<online::Service> online::MakeServer() { return MakePlayers(MakeServerTransport()); }
