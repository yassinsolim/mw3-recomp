// The relay server's transport (runtime/online/server.cpp) against a relay of
// the test's own on the loopback and a resolver the test controls: what its Open
// does when the name of the server answers at once, answers late, says no, or
// does not come back, and when the relay does not answer, refuses, or is far
// away; and what the title's start does with it (background_start.h).
//
//   * the name answers at once and the relay welcomes the copy: Open says yes,
//     the copy's id is the one the relay gave, and it says Bye when it goes;
//   * the name answers late: Open waits for it, on the thread it is called on
//     (the start's, service.cpp), and then goes on to the handshake;
//   * the name fails: Open says no, and Retry says the network may be what was
//     wrong; the relay is never spoken to;
//   * the name does not come back: Cancel ends Open at once, the lookup stays
//     where it is, and the relay is never spoken to;
//   * the relay refuses the copy: Open says no, and Retry says that no waiting
//     helps; the relay says nothing: Cancel ends the wait for it;
//   * a relay 400 ms away that loses the first Hello: the name is found inside
//     the first second, the handshake takes longer, and the title's wait
//     (WaitForStart) covers it, so the start is up when the title would start:
//     the normal path, not the late one;
//   * the name gives an address nobody answers at (a resolver that keeps an old
//     answer, C0424): the relay's last known address (MW2_SERVER_KNOWN here,
//     for the project's relay name) is tried next, for two seconds, and nobody
//     is asked anything; the relay there welcomes the copy, and the next try of
//     the run goes there at once. The last known address is the one tried: a
//     relay that is down costs the five seconds it always did. Neither
//     answers: five seconds and two;
//   * with MW2_SERVER_PUBLIC_DNS=1 only, the public resolvers (one of the
//     test's on the loopback, MW2_DEBUG_PUBLIC_DNS) are asked next: their
//     address welcomes the copy, and the next try goes there at once; they give
//     the same address: Open says no and the start tries again; they do not
//     answer: the same, after their two seconds; they say there is no such
//     name: no waiting after that; a relay given as an address is not asked
//     for;
//   * with `exit` as its argument: the process ends while the start waits for a
//     Welcome that does not come, the way a game that hands over to its launcher
//     or ends at a bug check does, with the start's owner a static. Run under
//     the address sanitizer it shows that the cancelling that ends the start
//     does not touch what the process has already destroyed.
//
// Synthetic only: the relay here speaks just enough of relay/protocol.h, the
// public resolver just enough of DNS; no case asks the internet.
#include "online/background_start.h"
#include "online/lookup.h"
#include "online/service.h"
#include "online/transport.h"
#include "online/udp.h"
#include "relay/protocol.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// What server.cpp asks of the service it is part of.
uint32_t online::TitleId() { return 0x415608CB; }
uint32_t online::NetworkVersion() { return 0x00010001; }
std::unique_ptr<online::Service> online::MakePlayers(std::unique_ptr<online::Transport>) { return nullptr; }
// What the start reads from the process (service.h): the server's name and how
// the relay is found when its address does not answer, nothing else here. Read
// each time, so that a case can name its own relay.
const online::StartInputs& online::Inputs()
{
    static thread_local online::StartInputs inputs;
    inputs = online::StartInputs{};
    if (const char* server = std::getenv("MW2_SERVER")) inputs.server = server;
    if (const char* known = std::getenv("MW2_SERVER_KNOWN")) inputs.serverKnown = known;
    if (const char* ask = std::getenv("MW2_SERVER_PUBLIC_DNS")) inputs.publicDns = std::strcmp(ask, "1") == 0;
    if (const char* resolvers = std::getenv("MW2_DEBUG_PUBLIC_DNS")) inputs.publicResolvers = resolvers;
    return inputs;
}

namespace
{
    using Clock = std::chrono::steady_clock;
    using std::chrono::milliseconds;

    int g_failures = 0;
    int g_checks = 0;

    void Check(bool ok, const std::string& what)
    {
        g_checks++;
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }

    double Since(Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); }

    bool Eventually(const std::function<bool()>& what, int limitMs = 5000)
    {
        for (int waited = 0; waited < limitMs; waited += 5)
        {
            if (what()) return true;
            std::this_thread::sleep_for(milliseconds(5));
        }
        return what();
    }

    // A relay on the loopback: Hello is challenged and then welcomed (or refused,
    // or not answered), files are none, pings are answered. `delayMs`: every
    // answer leaves that long after the question came, as from a relay far away.
    // `dropHellos`: that many Hellos are lost before one is answered.
    class Relay
    {
    public:
        enum class Mode { Welcomes, Refuses, Silent };

        explicit Relay(Mode mode, int delayMs = 0, int dropHellos = 0) : mode_(mode), delay_(delayMs), drop_(dropHellos)
        {
            socket_ = ::socket(AF_INET, SOCK_DGRAM, 0);
            sockaddr_in at{};
            at.sin_family = AF_INET;
            at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            at.sin_port = 0;
            ::bind(socket_, reinterpret_cast<sockaddr*>(&at), sizeof at);
            socklen_t size = sizeof at;
            ::getsockname(socket_, reinterpret_cast<sockaddr*>(&at), &size);
            port_ = ntohs(at.sin_port);
            udp::MakeNonBlocking(socket_);
            thread_ = std::thread([this] { Run(); });
        }
        ~Relay()
        {
            stop_ = true;
            thread_.join();
            udp::CloseSocket(socket_);
        }

        uint16_t port() const { return port_; }
        std::atomic<int> hellos{ 0 }, welcomes{ 0 }, byes{ 0 };
        static constexpr uint64_t kId = 0x00001234567890ABull;

    private:
        struct Pending
        {
            Clock::time_point at;
            sockaddr_in to;
            std::vector<uint8_t> bytes;
        };

        void Run()
        {
            std::vector<uint8_t> packet(2048);
            while (!stop_)
            {
                Flush();
                sockaddr_in from{};
                const long got = udp::ReceiveDatagram(socket_, packet.data(), packet.size(), from);
                if (got < long(sizeof(relay::Header)))
                {
                    std::this_thread::sleep_for(milliseconds(1));
                    continue;
                }
                relay::Header header;
                std::memcpy(&header, packet.data(), sizeof header);
                if (relay::Big32(header.magic) != relay::MAGIC) continue;
                switch (header.kind)
                {
                case relay::Kind_Hello:
                    hellos++;
                    if (mode_ == Mode::Silent) break;
                    if (dropped_ < drop_)
                    {
                        dropped_++;
                        break;
                    }
                    if (mode_ == Mode::Refuses)
                    {
                        Say(from, relay::Kind_Refused, 0, 0, "wrong password");
                        break;
                    }
                    if (relay::Big64(header.token) != kToken) Say(from, relay::Kind_Challenge, 0, kToken, nullptr);
                    else
                    {
                        welcomes++;
                        Say(from, relay::Kind_Welcome, kId, 0, nullptr);
                    }
                    break;
                case relay::Kind_FileAsk:
                    if (mode_ == Mode::Welcomes) SayFile(from);
                    break;
                case relay::Kind_Ping:
                    if (mode_ == Mode::Welcomes) Say(from, relay::Kind_Pong, relay::Big64(header.peer), 0, nullptr);
                    break;
                case relay::Kind_Bye:
                    byes++;
                    break;
                default:
                    break;
                }
            }
        }

        // What was said with a delay and is due.
        void Flush()
        {
            for (auto it = pending_.begin(); it != pending_.end();)
            {
                if (it->at <= Clock::now())
                {
                    udp::SendDatagram(socket_, it->bytes.data(), it->bytes.size(), it->to);
                    it = pending_.erase(it);
                }
                else
                    ++it;
            }
        }

        void Send(const sockaddr_in& to, std::vector<uint8_t> out)
        {
            if (delay_ <= 0)
                udp::SendDatagram(socket_, out.data(), out.size(), to);
            else
                pending_.push_back({ Clock::now() + milliseconds(delay_), to, std::move(out) });
        }

        void Say(const sockaddr_in& to, relay::Kind kind, uint64_t peer, uint64_t token, const char* text)
        {
            std::vector<uint8_t> out(sizeof(relay::Header) + (text ? std::strlen(text) : 0));
            const relay::Header header{ relay::Big32(relay::MAGIC), kind, {}, relay::Big64(peer), relay::Big64(token) };
            std::memcpy(out.data(), &header, sizeof header);
            if (text) std::memcpy(out.data() + sizeof header, text, std::strlen(text));
            Send(to, std::move(out));
        }

        // "No playlists": the copy then offers its release's own.
        void SayFile(const sockaddr_in& to)
        {
            std::vector<uint8_t> out(sizeof(relay::Header) + sizeof(relay::FileChunk));
            const relay::Header header{ relay::Big32(relay::MAGIC), relay::Kind_FileChunk, {}, 0, 0 };
            const relay::FileChunk chunk{ 0, 0 };
            std::memcpy(out.data(), &header, sizeof header);
            std::memcpy(out.data() + sizeof header, &chunk, sizeof chunk);
            Send(to, std::move(out));
        }

        static constexpr uint64_t kToken = 0x1122334455667788ull;
        const Mode mode_;
        const int delay_, drop_;
        int dropped_ = 0;
        std::vector<Pending> pending_;
        udp::Socket socket_ = udp::kNoSocket;
        uint16_t port_ = 0;
        std::atomic<bool> stop_{ false };
        std::thread thread_;
    };

    void SetEnv(const char* name, const std::string& value)
    {
#ifdef _WIN32
        _putenv_s(name, value.c_str());
#else
        setenv(name, value.c_str(), 1);
#endif
    }

    void SetServerAt(const std::string& host, uint16_t port) { SetEnv("MW2_SERVER", host + ":" + std::to_string(port)); }
    void SetServer(uint16_t port) { SetServerAt("relay.test", port); }

    // A public resolver of the test's on the loopback (MW2_DEBUG_PUBLIC_DNS):
    // every question is answered with one A record, `answer` (host order), or
    // with "no such name", or not at all.
    class PublicResolver
    {
    public:
        enum class Mode { Answers, NoSuchName, Silent };

        explicit PublicResolver(uint32_t answer, Mode mode = Mode::Answers) : answer_(answer), mode_(mode)
        {
            socket_ = ::socket(AF_INET, SOCK_DGRAM, 0);
            sockaddr_in at{};
            at.sin_family = AF_INET;
            at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            ::bind(socket_, reinterpret_cast<sockaddr*>(&at), sizeof at);
            socklen_t size = sizeof at;
            ::getsockname(socket_, reinterpret_cast<sockaddr*>(&at), &size);
            port_ = ntohs(at.sin_port);
            udp::MakeNonBlocking(socket_);
            thread_ = std::thread([this] { Run(); });
            SetEnv("MW2_DEBUG_PUBLIC_DNS", "127.0.0.1:" + std::to_string(port_));
        }
        ~PublicResolver()
        {
            stop_ = true;
            thread_.join();
            udp::CloseSocket(socket_);
        }

        std::atomic<int> questions{ 0 };

    private:
        void Run()
        {
            std::vector<uint8_t> packet(1500);
            while (!stop_)
            {
                sockaddr_in from{};
                const long got = udp::ReceiveDatagram(socket_, packet.data(), packet.size(), from);
                if (got < 12)
                {
                    if (got < 0) std::this_thread::sleep_for(milliseconds(2));
                    continue;
                }
                questions++;
                if (mode_ == Mode::Silent) continue;
                // The question made its answer: a response with recursion, and one record, a pointer to the name,
                // or none and "no such name" (rcode 3).
                std::vector<uint8_t> out(packet.begin(), packet.begin() + got);
                out[2] = 0x81;
                out[3] = mode_ == Mode::NoSuchName ? 0x83 : 0x80;
                if (mode_ == Mode::Answers)
                {
                    out[7] = 1;
                    const uint32_t address = htonl(answer_);
                    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&address);
                    out.insert(out.end(), { 0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, bytes[0], bytes[1], bytes[2], bytes[3] });
                }
                udp::SendDatagram(socket_, out.data(), out.size(), from);
            }
        }

        const uint32_t answer_;
        const Mode mode_;
        udp::Socket socket_ = udp::kNoSocket;
        uint16_t port_ = 0;
        std::atomic<bool> stop_{ false };
        std::thread thread_;
    };

    // The resolver: the name leads to the relay on the loopback (or `address`,
    // host order), after `delayMs`, or never (`hold`), or not at all (`fail`).
    struct Name
    {
        std::atomic<bool> hold{ false }, fail{ false };
        std::atomic<int> delayMs{ 0 }, calls{ 0 }, returned{ 0 };
        uint16_t port = 0;
        uint32_t address = INADDR_LOOPBACK;
    };
    void UseName(const std::shared_ptr<Name>& name)
    {
        online::ServerLookup().Replace([name](const std::string&, const std::string&, sockaddr_in& out) {
            name->calls++;
            while (name->hold) std::this_thread::sleep_for(milliseconds(2));
            if (name->delayMs) std::this_thread::sleep_for(milliseconds(name->delayMs.load()));
            const bool ok = !name->fail;
            if (ok)
            {
                out = {};
                out.sin_family = AF_INET;
                out.sin_addr.s_addr = htonl(name->address);
                out.sin_port = htons(name->port);
            }
            name->returned++;
            return ok;
        });
    }

    void WelcomedAtOnce()
    {
        Relay relay(Relay::Mode::Welcomes);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        UseName(name);
        SetServer(relay.port());
        auto transport = online::MakeServerTransport();
        const auto begun = Clock::now();
        const bool open = transport->Open();
        Check(open, "a name that answers and a relay that welcomes: Open says yes");
        Check(Since(begun) < 3000, "...at once (" + std::to_string(Since(begun)) + " ms)");
        Check(transport->LocalId() == Relay::kId, "...and the copy's id is the one the relay gave");
        Check(std::strcmp(transport->Name(), "server") == 0, "...it is the server transport");
        transport.reset();
        Check(Eventually([&] { return relay.byes == 1; }), "the copy says Bye when it goes");
    }

    void NameAnswersLate()
    {
        Relay relay(Relay::Mode::Welcomes);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        name->delayMs = 300;
        UseName(name);
        SetServer(relay.port());
        auto transport = online::MakeServerTransport();
        const auto begun = Clock::now();
        const bool open = transport->Open();
        const double took = Since(begun);
        Check(open, "a name that answers 300 ms late: Open waits for it, and says yes");
        Check(took >= 280 && took < 5000, "...after the lookup, not before it (" + std::to_string(took) + " ms)");
        Check(name->calls == 1, "...one lookup");
        Check(relay.welcomes == 1, "...and the relay welcomed the copy once");
    }

    void NameFails()
    {
        Relay relay(Relay::Mode::Welcomes);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        name->fail = true;
        UseName(name);
        SetServer(relay.port());
        auto transport = online::MakeServerTransport();
        Check(!transport->Open(), "a name that does not exist: Open says no");
        Check(transport->Retry(), "...and Retry says the network may be what was wrong");
        std::this_thread::sleep_for(milliseconds(100));
        Check(relay.hellos == 0, "...and the relay was never spoken to");
    }

    void NameDoesNotComeBackAndTheStartIsCancelled()
    {
        Relay relay(Relay::Mode::Welcomes);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        name->hold = true;
        UseName(name);
        SetServer(relay.port());
        auto transport = online::MakeServerTransport();
        std::atomic<bool> back{ false };
        std::atomic<bool> opened{ true };
        const auto begun = Clock::now();
        std::thread opening([&] {
            opened = transport->Open();
            back = true;
        });
        std::this_thread::sleep_for(milliseconds(200));
        Check(!back, "a name that does not come back: Open is waiting for it");
        Check(name->calls == 1, "...one lookup is out");
        Check(!online::ServerLookup().Found(), "...and no name has been found");
        transport->Cancel();
        Check(Eventually([&] { return back.load(); }, 3000), "Cancel ends Open at once");
        const double took = Since(begun);
        opening.join();
        Check(!opened, "...with no");
        Check(took < 3000, "...in a moment, not at the lookup's 15 s (" + std::to_string(took) + " ms)");
        Check(relay.hellos == 0, "...and the relay was never spoken to");
        Check(name->returned == 0, "the lookup itself is still out: nothing waits for a resolver");
        transport.reset();
        name->hold = false;
        Check(Eventually([&] { return name->returned == 1; }), "released, it comes back and ends");
    }

    void RelayRefuses()
    {
        Relay relay(Relay::Mode::Refuses);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        UseName(name);
        SetServer(relay.port());
        auto transport = online::MakeServerTransport();
        Check(!transport->Open(), "a relay that refuses the copy: Open says no");
        Check(!transport->Retry(), "...and Retry says that waiting does not help");
    }

    void RelayIsSilentAndTheStartIsCancelled()
    {
        Relay relay(Relay::Mode::Silent);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        UseName(name);
        SetServer(relay.port());
        auto transport = online::MakeServerTransport();
        std::atomic<bool> back{ false };
        std::atomic<bool> opened{ true };
        const auto begun = Clock::now();
        std::thread opening([&] {
            opened = transport->Open();
            back = true;
        });
        Check(Eventually([&] { return relay.hellos >= 1; }), "a relay that says nothing: the copy says Hello");
        Check(!back, "...and waits for an answer");
        transport->Cancel();
        Check(Eventually([&] { return back.load(); }, 3000), "Cancel ends the wait for the relay at once");
        opening.join();
        Check(!opened, "...with no");
        Check(Since(begun) < 4000, "...well inside the five seconds it waits for a relay (" + std::to_string(Since(begun)) + " ms)");
    }

    // What the start made of itself, kept by the test: the transport the try opened.
    struct Made
    {
        std::mutex lock;
        std::unique_ptr<online::Transport> transport;
    };

    online::BackgroundStart::Try OpenTheServer(std::shared_ptr<Made> made)
    {
        return [made](const std::atomic<bool>& stop, milliseconds) {
            auto transport = online::MakeServerTransport();
            if (!transport->Open()) return online::Attempt::Later;
            std::lock_guard guard(made->lock);
            if (!stop) made->transport = std::move(transport);
            return online::Attempt::Up;
        };
    }

    // A relay 400 ms away (every answer leaves 400 ms after its question) that
    // loses the first Hello: the second goes 500 ms later (kHelloEvery), the
    // Welcome comes 400 ms after the second, two round trips in all, and the
    // playlists' question one more: well past the first second, with the name
    // found long before it. The title's wait has to cover that, or a network
    // that works and is distant is a title that starts without it.
    void ADistantRelayEndsOnTheNormalPath()
    {
        Relay relay(Relay::Mode::Welcomes, 400, 1);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        UseName(name);
        SetServer(relay.port());
        auto made = std::make_shared<Made>();
        const auto begun = Clock::now();
        online::BackgroundStart start(OpenTheServer(made));
        const online::Wait waited = online::WaitForStart(start, [] { return online::ServerLookup().Found(); }, milliseconds(1000),
                                                         milliseconds(11000));
        const double took = Since(begun);
        Check(waited == online::Wait::InHandshake, "a name found at once and a handshake that outlasts the first second: the title waits for it");
        Check(start.state() == online::BackgroundStart::State::Up, "...and the start is up when the title would start: the normal path, not the late one");
        Check(took > 1000 && took < 6000, "...after the first second and well inside the handshake's limits (" + std::to_string(took) + " ms)");
        Check(relay.hellos >= 2 && relay.welcomes == 1, "...the lost Hello was said again, and the copy was welcomed once");
        std::lock_guard guard(made->lock);
        Check(made->transport && made->transport->LocalId() == Relay::kId, "...with the relay's id");
        made->transport.reset();   // here, and not on the start's thread when the test is over
    }

    // A name that is not found holds the title for the first second and no more,
    // and a start that is up in no time does not hold it at all: the same wait.
    void ADeadResolverHoldsTheTitleForTheFirstSecondOnly()
    {
        Relay relay(Relay::Mode::Welcomes);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        name->hold = true;
        UseName(name);
        SetServer(relay.port());
        auto made = std::make_shared<Made>();
        const auto begun = Clock::now();
        online::BackgroundStart start(OpenTheServer(made));
        const online::Wait waited = online::WaitForStart(start, [] { return online::ServerLookup().Found(); }, milliseconds(1000),
                                                         milliseconds(11000));
        const double took = Since(begun);
        Check(waited == online::Wait::NoAnswer, "a resolver that does not come back: the title is not made to wait for the handshake");
        Check(took >= 950 && took < 2500, "...the first second and no more (" + std::to_string(took) + " ms)");
        Check(start.state() == online::BackgroundStart::State::Starting, "...the start goes on beside the title");
        start.Stop();
        name->hold = false;
        Check(Eventually([&] { return name->returned == 1; }), "released, the lookup ends");
        // The try goes on once the name is back (nothing cancels it in this test),
        // is welcomed, finds the start stopped, and ends with Bye: nothing is left
        // behind when the test is over.
        Check(Eventually([&] { return relay.byes == 1; }), "...and the try that was out ends, leaving nothing behind");
    }

    // How a case's relay is found when its address does not answer: the
    // address the project's relay was last known at (MW2_SERVER_KNOWN, which
    // a case that names that relay always sets, so that no case reaches the
    // built-in address on the internet), and whether the public resolvers may
    // be asked (MW2_SERVER_PUBLIC_DNS).
    void FoundBy(const std::string& known, bool askPublic)
    {
        SetEnv("MW2_SERVER_KNOWN", known);
        SetEnv("MW2_SERVER_PUBLIC_DNS", askPublic ? "1" : "0");
    }

    // The relay's last known address is the one the system's resolver gave:
    // the relay is down, or not reached. Nothing else is tried, nobody is
    // asked anything, and it costs the five seconds it always did.
    void TheKnownAddressIsTheOneTried()
    {
        Relay relay(Relay::Mode::Silent);
        PublicResolver resolver(INADDR_LOOPBACK);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        UseName(name);
        SetServerAt("mw3.yassin.app", relay.port());
        FoundBy("127.0.0.1", false);
        auto transport = online::MakeServerTransport();
        const auto begun = Clock::now();
        const bool open = transport->Open();
        const double took = Since(begun);
        Check(!open, "a relay that says nothing at its last known address, which the system's resolver gave: Open says no");
        Check(transport->Retry(), "...and the start tries again later");
        Check(took >= 4500 && took < 6000, "...after the five seconds it always took (" + std::to_string(took) + " ms)");
        Check(resolver.questions == 0, "...and nobody was asked anything");
    }

    // Neither the address the system's resolver gave nor the last known one
    // answers (an old address while the relay is down): Open says no after the
    // five seconds and two, and the start tries again later.
    void NeitherTheOldNorTheKnownAddressAnswers()
    {
        Relay relay(Relay::Mode::Welcomes);   // at 127.0.0.1, where neither address is
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        name->address = INADDR_LOOPBACK + 1;
        UseName(name);
        SetServerAt("mw3.yassin.app", relay.port());
        FoundBy("127.0.0.3", false);
        auto transport = online::MakeServerTransport();
        const auto begun = Clock::now();
        const bool open = transport->Open();
        const double took = Since(begun);
        Check(!open, "an old address and a last known address nobody answers at: Open says no");
        Check(transport->Retry(), "...and the start tries again later");
        Check(took >= 6500 && took < 8500, "...after five seconds and two (" + std::to_string(took) + " ms)");
        Check(relay.hellos == 0, "...and the relay was never reached");
    }

    // The name gives an address the relay has left (127.0.0.2: nobody answers
    // there), as a router's cache did for a player (C0424). Open tries the
    // address the project's relay was last known at (the relay's here, as the
    // release notes would give it) when the old one has said nothing for its
    // five seconds, asks nobody anything, and is welcomed; the next try of the
    // run goes to it at once.
    void AStaleAddressIsPutRightByTheKnownAddress()
    {
        Relay relay(Relay::Mode::Welcomes);
        PublicResolver resolver(INADDR_LOOPBACK);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        name->address = INADDR_LOOPBACK + 1;
        UseName(name);
        SetServerAt("mw3.yassin.app", relay.port());
        FoundBy("127.0.0.1", false);
        auto transport = online::MakeServerTransport();
        const auto begun = Clock::now();
        const bool open = transport->Open();
        const double took = Since(begun);
        Check(open, "an address nobody answers at, and the relay at its last known address: Open says yes");
        Check(took >= 4500 && took < 6500, "...after the old address's five seconds, and in a moment more (" +
                                               std::to_string(took) + " ms)");
        Check(resolver.questions == 0, "...with nobody asked anything: the public resolvers are off unless switched on");
        Check(transport->LocalId() == Relay::kId, "...and the relay at the last known address welcomed the copy");
        transport.reset();
        Check(Eventually([&] { return relay.byes == 1; }), "the copy says Bye when it goes");
        auto again = online::MakeServerTransport();
        const auto second = Clock::now();
        const bool reopened = again->Open();
        Check(reopened && Since(second) < 3000,
              "the next try of the run goes to the address that answered, at once (" + std::to_string(Since(second)) + " ms)");
        Check(relay.welcomes == 2, "...and is welcomed there");
    }

    // With MW2_SERVER_PUBLIC_DNS=1: a relay with no last known address whose
    // name gives an address it has left; the public resolvers give the
    // relay's. Open asks them when the old one has said nothing for its five
    // seconds, and is welcomed; the next try of the run goes to it at once,
    // without asking them again.
    void AStaleAddressIsPutRightByThePublicResolvers()
    {
        Relay relay(Relay::Mode::Welcomes);
        PublicResolver resolver(INADDR_LOOPBACK);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        name->address = INADDR_LOOPBACK + 1;
        UseName(name);
        SetServerAt("stale.test", relay.port());
        FoundBy("", true);
        auto transport = online::MakeServerTransport();
        const auto begun = Clock::now();
        const bool open = transport->Open();
        const double took = Since(begun);
        Check(open, "an address nobody answers at, and public resolvers that give the relay's: Open says yes");
        Check(took >= 4500 && took < 7500, "...after the old address's five seconds (" + std::to_string(took) + " ms)");
        Check(resolver.questions == 1, "...the public resolver was asked once");
        Check(transport->LocalId() == Relay::kId, "...and the relay at their address welcomed the copy");
        transport.reset();
        Check(Eventually([&] { return relay.byes == 1; }), "the copy says Bye when it goes");
        auto again = online::MakeServerTransport();
        const auto second = Clock::now();
        const bool reopened = again->Open();
        Check(reopened && Since(second) < 3000,
              "the next try of the run goes to the address that answered, at once (" + std::to_string(Since(second)) + " ms)");
        Check(resolver.questions == 1, "...without asking the public resolvers again");
        Check(relay.welcomes == 2, "...and is welcomed there");
    }

    // With MW2_SERVER_PUBLIC_DNS=1: the public resolvers give the address that
    // was tried. The relay is down, or not reached, and no name puts that
    // right: Open says no, and the start tries again later.
    void TheSameAddressFromThePublicResolversIsARelayThatIsDown()
    {
        Relay relay(Relay::Mode::Silent);
        PublicResolver resolver(INADDR_LOOPBACK);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        UseName(name);
        SetServerAt("down.test", relay.port());
        FoundBy("", true);
        auto transport = online::MakeServerTransport();
        const auto begun = Clock::now();
        const bool open = transport->Open();
        const double took = Since(begun);
        Check(!open, "a relay that says nothing, at the address the public resolvers give too: Open says no");
        Check(transport->Retry(), "...and the start tries again later");
        Check(resolver.questions == 1, "...after asking the public resolver once");
        Check(took >= 4500 && took < 6500, "...the old address's five seconds and the answer (" + std::to_string(took) + " ms)");
    }

    // With MW2_SERVER_PUBLIC_DNS=1, public resolvers that do not answer (a
    // network that lets no DNS through but its own): Open says no after the
    // old address's five seconds and their two, and the start tries again.
    void PublicResolversThatDoNotAnswer()
    {
        Relay relay(Relay::Mode::Welcomes);
        PublicResolver resolver(INADDR_LOOPBACK, PublicResolver::Mode::Silent);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        name->address = INADDR_LOOPBACK + 1;
        UseName(name);
        SetServerAt("unasked.test", relay.port());
        FoundBy("", true);
        auto transport = online::MakeServerTransport();
        const auto begun = Clock::now();
        const bool open = transport->Open();
        const double took = Since(begun);
        Check(!open, "public resolvers that do not answer: Open says no");
        Check(transport->Retry(), "...and the start tries again later");
        Check(took >= 6500 && took < 8500, "...after five seconds and two (" + std::to_string(took) + " ms)");
        Check(resolver.questions == 1 && relay.hellos == 0, "...the resolver was asked, and the relay never reached");
    }

    // With MW2_SERVER_PUBLIC_DNS=1, public resolvers that say at once that
    // there is no such name (a relay of a player's own that the public do not
    // know): their answer ends the wait, and Open says no with the old
    // address's five seconds and nothing more.
    void NoSuchNameEndsTheWaitForThePublicResolvers()
    {
        Relay relay(Relay::Mode::Welcomes);
        PublicResolver resolver(INADDR_LOOPBACK, PublicResolver::Mode::NoSuchName);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        name->address = INADDR_LOOPBACK + 1;
        UseName(name);
        SetServerAt("private.test", relay.port());
        FoundBy("", true);
        auto transport = online::MakeServerTransport();
        const auto begun = Clock::now();
        const bool open = transport->Open();
        const double took = Since(begun);
        Check(!open, "public resolvers that know no such name: Open says no");
        Check(transport->Retry(), "...and the start tries again later");
        Check(took >= 4500 && took < 6000, "...after the five seconds, not their two more (" + std::to_string(took) + " ms)");
        Check(resolver.questions == 1 && relay.hellos == 0, "...the resolver was asked, and the relay never reached");
    }

    // With MW2_SERVER_PUBLIC_DNS=1, a relay given as an address (127.0.0.2,
    // where nobody answers): there is no name to ask anyone for, and Open says
    // no with its five seconds and nothing more.
    void ARelayGivenAsAnAddressIsNotAskedFor()
    {
        Relay relay(Relay::Mode::Welcomes);
        PublicResolver resolver(INADDR_LOOPBACK);
        auto name = std::make_shared<Name>();
        name->port = relay.port();
        name->address = INADDR_LOOPBACK + 1;
        UseName(name);
        SetServerAt("127.0.0.2", relay.port());
        FoundBy("", true);
        auto transport = online::MakeServerTransport();
        const auto begun = Clock::now();
        const bool open = transport->Open();
        const double took = Since(begun);
        Check(!open, "a relay given as an address that says nothing: Open says no");
        Check(transport->Retry(), "...and the start tries again later");
        Check(took >= 4500 && took < 6000, "...after its five seconds and nothing more (" + std::to_string(took) + " ms)");
        Check(resolver.questions == 0, "...and no resolver was asked for it");
    }

    // The start's owner is a static, as service.cpp's is; the relay never says
    // Welcome; the process ends.
    std::unique_ptr<online::BackgroundStart> g_beside;

    struct Trying
    {
        std::mutex lock;
        online::Transport* transport = nullptr;
        void Cancel()
        {
            std::lock_guard guard(lock);
            if (transport) transport->Cancel();
        }
    };

    int ExitWhileTheStartWaitsForWelcome()
    {
        Relay* relay = new Relay(Relay::Mode::Silent);   // never destroyed: the process ends under it
        auto name = std::make_shared<Name>();
        name->port = relay->port();
        UseName(name);
        SetServer(relay->port());
        auto trying = std::make_shared<Trying>();
        g_beside = std::make_unique<online::BackgroundStart>(
            [trying](const std::atomic<bool>& stop, milliseconds) {
                auto transport = online::MakeServerTransport();
                {
                    std::lock_guard guard(trying->lock);
                    if (stop) return online::Attempt::Later;
                    trying->transport = transport.get();
                }
                const bool up = transport->Open();
                {
                    std::lock_guard guard(trying->lock);
                    trying->transport = nullptr;
                }
                return up ? online::Attempt::Up : online::Attempt::Later;
            },
            online::Pace{}, [trying] { trying->Cancel(); });
        if (!Eventually([&] { return relay->hellos >= 1 && online::ServerLookup().Found(); }))
        {
            std::fprintf(stderr, "FAIL: the start never reached the wait for the Welcome\n");
            return 1;
        }
        std::printf("online server (exit): the start is waiting for a Welcome; the process ends now\n");
        std::fflush(stdout);
        std::exit(0);
    }
}

int main(int argc, char** argv)
{
    if (!udp::Startup()) return 2;
    // No case asks the internet: the public resolvers are a loopback port nobody answers at, unless a case has its own,
    // and they are asked only in the cases that switch them on; the project's relay is never named without its last
    // known address on the loopback.
    SetEnv("MW2_DEBUG_PUBLIC_DNS", "127.0.0.1:9");
    FoundBy("", false);
    if (argc > 1 && std::strcmp(argv[1], "exit") == 0) return ExitWhileTheStartWaitsForWelcome();
    WelcomedAtOnce();
    NameAnswersLate();
    NameFails();
    NameDoesNotComeBackAndTheStartIsCancelled();
    RelayRefuses();
    RelayIsSilentAndTheStartIsCancelled();
    ADistantRelayEndsOnTheNormalPath();
    ADeadResolverHoldsTheTitleForTheFirstSecondOnly();
    // These two before the one that is welcomed at the project's relay's last known address, which the run then
    // goes to first.
    TheKnownAddressIsTheOneTried();
    NeitherTheOldNorTheKnownAddressAnswers();
    AStaleAddressIsPutRightByTheKnownAddress();
    AStaleAddressIsPutRightByThePublicResolvers();
    TheSameAddressFromThePublicResolversIsARelayThatIsDown();
    PublicResolversThatDoNotAnswer();
    NoSuchNameEndsTheWaitForThePublicResolvers();
    ARelayGivenAsAnAddressIsNotAskedFor();
    std::printf("online server: %d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
