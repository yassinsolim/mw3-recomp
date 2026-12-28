// What the DemonWare lobby stand-in (runtime/online/demonware.cpp) promises the
// title, and what it promises about bytes that are not the title's.
//
//   * The stream: the eight opening bytes, the logon answered with the
//     connection id, a keep-alive answered in kind, and the same answers
//     however the bytes are cut into sends.
//   * The player's files: a file that is not there is "no such file" (1000), which
//     is what makes the title start a new rank; an upload is read back whole,
//     from the folder of the player logged on and no other.
//   * The publisher's files: social.cfg, and the playlists as the aggregate the
//     title inflates -- checked by inflating it here, by the format and not by
//     the code under test -- under the names the executable asks for: Advanced
//     Warfare's title update 17 (AW_TITLE_TU17, demonware-aw17-test) asks for
//     social_tu20.cfg and playlists_tu20.aggr and gets nothing for the disc's,
//     and its aggregate counts its recipes, of which there must be one: the
//     title copies from the first to the last without asking.
//   * Bytes that are not the protocol: a stream that does not open as one, a
//     length no message has and an encrypted message end the connection; a
//     task whose parameters are cut short or name a path is refused, and
//     neither reads past what was sent nor writes outside the folder.
//   * Black Ops' (T_DW_WAD): the one archive its online menu waits for, by the
//     format the title reads it in, with the files each executable wants.
//   * Matchmaking of a title that has it in the lobby (T_DW_SESSIONS): the
//     session a host creates is listed with the numbers a search compares,
//     and a search gives it back as the host sent it.
//   * The playlists this release ships (relay/playlists_<title>.info), named
//     on the command line: each reaches the title whole, in the file and the
//     format this executable asks for. One that outgrew the title's room
//     would be refused, and Find Match would have nothing to offer.
//
// Synthetic data only; it writes under a temporary directory of its own.
#include "online/demonware.h"
#include "online/service.h"
#include "playlists_data.h"
#include "title.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

#if defined(BO3_TITLE)
constexpr char kSocialFile[] = "social.cfg", kPlaylistsFile[] = "playlists.aggr";
constexpr char kOtherSocialFile[] = "social_tu20.cfg", kOtherPlaylistsFile[] = "playlists_tu20.aggr";
constexpr size_t kAggregateVersion = 1;
#elif defined(AW_TITLE_TU17)
constexpr char kSocialFile[] = "social_tu20.cfg", kPlaylistsFile[] = "playlists_tu20.aggr";
constexpr char kOtherSocialFile[] = "social.cfg", kOtherPlaylistsFile[] = "playlists.aggr";
constexpr size_t kAggregateVersion = 2;   // the first word of its playlists_tu20.aggr
#elif defined(T_DW_WAD)
constexpr char kSocialFile[] = "online_mp_english.wad";   // the one file of the publisher's it asks for
#else
constexpr char kSocialFile[] = "social.cfg", kPlaylistsFile[] = "playlists.aggr";
constexpr char kOtherSocialFile[] = "social_tu20.cfg", kOtherPlaylistsFile[] = "playlists_tu20.aggr";
constexpr size_t kAggregateVersion = 1;
#endif

namespace
{
    int g_failures = 0;
    int g_checks = 0;

    void Check(bool ok, const std::string& what)
    {
        g_checks++;
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }

    // The online service the stand-in asks for the playlists: none, or one
    // that has them.
    class Relay final : public online::Service
    {
    public:
        bool Start() override { return true; }
        uint64_t LocalId() override { return 1; }
        uint64_t Account() override { return 1; }
        std::string LocalName() override { return {}; }
        bool Send(uint64_t, uint16_t, uint16_t, const void*, size_t) override { return false; }
        bool Broadcast(uint16_t, uint16_t, const void*, size_t) override { return false; }
        bool Receive(uint16_t, online::Datagram&) override { return false; }
        bool TitleFile(const std::string& name, Bytes& out) override
        {
            if (name != "playlists.info") return false;
            out.assign(playlists.begin(), playlists.end());
            return true;
        }
        bool Matchmaking() override { return true; }
        void List(const online::SessionListing* listing) override
        {
            listed = listing != nullptr;
            if (listing) lobby = *listing;
        }
        uint32_t Search(const online::SessionSearch& search) override
        {
            sought = search;
            return 1;
        }
        bool SearchResults(uint32_t, std::vector<online::SessionFound>& out) override
        {
            if (!answered) return false;
            out.assign(listed ? 1 : 0, {});
            if (!listed) return true;
            out[0].host = 2;
            std::memcpy(out[0].session, lobby.session, sizeof lobby.session);
            out[0].openPublic = lobby.openPublic;
            out[0].filledPublic = lobby.filledPublic;
            return true;
        }
        bool listed = false, answered = true;
        online::SessionListing lobby;
        online::SessionSearch sought;
        std::string playlists;
    };
    Relay* g_relay = nullptr;
}

online::Service* online::Get() { return g_relay; }
bool online::Live() { return true; }
#if defined(AW_TITLE_MP) || defined(BO3_TITLE) || defined(T_DW_SESSIONS)
#include "kernel/kernel.h"
// Advanced Warfare's matchmaking asks the kernel for the console's address,
// marks a found host's with the peer it came from and keeps the sessions'
// lag; none of it is under test here.
void kernel::TitleXnAddr(void* out36) { std::memset(out36, 0, 36); }
void kernel::SetXnAddrPeer(void*, uint64_t) {}
void kernel::NoteSessionLag(const void*, uint32_t, const uint8_t*, size_t) {}
void kernel::ForgetSessionLags() {}
#endif
#if defined(T_DW_SESSIONS)
std::vector<uint8_t> kernel::SessionOffer() { return {}; }
#endif
#if defined(BO3_TITLE)
#include "kernel/volume.h"
// Black Ops III's also lists what a session offers, and reads the fast file
// of the day from the game's folder or its disc: there is neither here.
std::vector<uint8_t> kernel::SessionOffer() { return {}; }
const std::filesystem::path& kernel::GameRoot() { static const std::filesystem::path none; return none; }
const std::shared_ptr<kernel::ReadVolume>& kernel::Disc() { static const std::shared_ptr<ReadVolume> none; return none; }
const kernel::ReadVolume::Entry* kernel::ReadVolume::Find(const std::string&) const { return nullptr; }
int kernel::ReadVolume::Acquire() const { return -1; }
void kernel::ReadVolume::Release(int) const {}
size_t kernel::ReadVolume::Read(int, const Entry&, uint64_t, void*, size_t) const { return 0; }
#endif

namespace
{
    constexpr uint64_t kPlayer = 0x0009000012345678ull;

    void Little(Bytes& to, uint64_t value, int size)
    {
        for (int i = 0; i < size; i++) to.push_back(uint8_t(value >> (8 * i)));
    }
    uint32_t Little32(const uint8_t* p)
    {
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
    }

    // A task as the title frames it: length, "not encrypted", service, the
    // task number as a typed byte, the parameters and the spare byte the title
    // ends every task with.
    Bytes Task(uint8_t service, uint8_t task, const Bytes& parameters, bool spare)
    {
        Bytes frame;
        Little(frame, 4 + parameters.size() + spare, 4);
        frame.insert(frame.end(), { 0, service, 3, task });
        frame.insert(frame.end(), parameters.begin(), parameters.end());
        if (spare) frame.push_back(0);
        return frame;
    }
    void String(Bytes& to, const std::string& text)
    {
        to.push_back(16);
        to.insert(to.end(), text.begin(), text.end());
        to.push_back(0);
    }
    void UInt64(Bytes& to, uint64_t value) { to.push_back(10); Little(to, value, 8); }
    void Blob(Bytes& to, const Bytes& bytes)
    {
        to.push_back(19);
        to.push_back(8);
        Little(to, bytes.size(), 4);
        to.insert(to.end(), bytes.begin(), bytes.end());
    }

    const Bytes kHello = { 200, 0, 0, 0, 0xFF, 0xFF, 0, 0 };
    Bytes Logon()
    {
        Bytes frame;
        Little(frame, 2 + 4, 4);
        frame.insert(frame.end(), { 0, 7, 0x11, 0xF1, 0x11, 0 });
        return frame;
    }

    // Everything the lobby has to say now.
    Bytes Drain(online::demonware::Lobby& lobby)
    {
        Bytes all;
        uint8_t part[1000];
        while (const size_t got = lobby.Receive(part, sizeof part)) all.insert(all.end(), part, part + got);
        return all;
    }

    // One reply to a task, taken apart by the title's own rules.
    struct Reply
    {
        bool whole = false;
        uint32_t error = 0, results = 0;
        Bytes objects;
    };
    Reply TakeReply(Bytes& stream)
    {
        Reply reply;
        if (stream.size() < 4) return reply;
        const uint32_t size = Little32(stream.data());
        if (stream.size() < 4 + size_t(size) || size < 16) return reply;
        const uint8_t* p = stream.data() + 4;
        // not encrypted, a task reply, the transaction id, the error
        if (p[0] != 0 || p[1] != 1 || p[2] != 10 || p[11] != 8) return reply;
        reply.error = Little32(p + 12);
        if (!reply.error)
        {
            if (size < 23 || p[16] != 3 || p[18] != 8) return reply;
            reply.results = Little32(p + 19);
            const size_t at = reply.results ? 28 : 23;
            if (size < at) return reply;
            reply.objects.assign(p + at, p + size);
        }
        reply.whole = true;
        stream.erase(stream.begin(), stream.begin() + 4 + size);
        return reply;
    }

    Reply Ask(online::demonware::Lobby& lobby, uint8_t service, uint8_t task, const Bytes& parameters, bool spare = true)
    {
        const Bytes frame = Task(service, task, parameters, spare);
        lobby.Send(frame.data(), frame.size());
        Bytes stream = Drain(lobby);
        Reply reply = TakeReply(stream);
        if (!stream.empty()) reply.whole = false;
        return reply;
    }

    std::shared_ptr<online::demonware::Lobby> LoggedOn(const fs::path& files)
    {
        auto lobby = online::demonware::Connect(kPlayer, files);
        lobby->Send(kHello.data(), kHello.size());
        const Bytes logon = Logon();
        lobby->Send(logon.data(), logon.size());
        Drain(*lobby);
        return lobby;
    }

    void TestStream(const fs::path& files)
    {
        auto lobby = online::demonware::Connect(kPlayer, files);
        lobby->Send(kHello.data(), kHello.size());
        Check(!lobby->Readable(), "the opening bytes have no answer");
        const Bytes logon = Logon();
        lobby->Send(logon.data(), logon.size());
        const Bytes id = { 11, 0, 0, 0, 0, 4, 10, 1, 0, 0, 0, 0, 0, 0, 0 };
        Check(lobby->Readable() && Drain(*lobby) == id, "the logon is answered with the connection id");

        const Bytes alive(4, 0);
        lobby->Send(alive.data(), alive.size());
        Check(Drain(*lobby) == alive, "a keep-alive is answered in kind");
        Check(!lobby->Closed(), "the lobby stays connected");

        // The same stream a byte at a time gives the same answers.
        Bytes parameters;
        String(parameters, kSocialFile);
        Bytes stream = kHello;
        stream.insert(stream.end(), logon.begin(), logon.end());
        const Bytes task = Task(10, 7, parameters, true);
        stream.insert(stream.end(), task.begin(), task.end());
        auto whole = online::demonware::Connect(kPlayer, files);
        whole->Send(stream.data(), stream.size());
        auto pieces = online::demonware::Connect(kPlayer, files);
        for (const uint8_t byte : stream) pieces->Send(&byte, 1);
        const Bytes a = Drain(*whole), b = Drain(*pieces);
        Check(a.size() > id.size() && a == b, "answers do not depend on how the stream is cut");

        // A task nothing here knows succeeds with no results.
        const Reply unknown = Ask(*LoggedOn(files), 67, 1, {});
        Check(unknown.whole && unknown.error == 0 && unknown.results == 0, "an unknown task succeeds with nothing");
    }

#if defined(BO3_TITLE)
    // Black Ops III asks for the player's public profile before it opens
    // Calling Cards, and waits until it has one or is told that none is kept
    // (800); writing one succeeds.
    void TestPublicProfile(const fs::path& files)
    {
        auto lobby = LoggedOn(files);
        Bytes who;
        who.push_back(10);   // a 64-bit number: the player
        for (int i = 0; i < 8; i++) who.push_back(uint8_t(kPlayer >> (8 * i)));
        const Reply asked = Ask(*lobby, 8, 1, who);
        Check(asked.whole && asked.error == 800, "a public profile asked for is one that is not kept");
        const Reply written = Ask(*lobby, 8, 3, { 7, 3, 0, 0, 0, 19, 8, 2, 0, 0, 0, 0x63, 0x62 });
        Check(written.whole && written.error == 0 && written.results == 0, "writing one succeeds");
        Check(!lobby->Closed(), "and the lobby stays connected");
    }
#endif

    void TestPlayerFiles(const fs::path& files)
    {
        auto lobby = LoggedOn(files);
        Bytes get;
        String(get, "mpdata");
        UInt64(get, 0);
        Reply reply = Ask(*lobby, 10, 3, get);
        Check(reply.whole && reply.error == 1000, "a file that is not there is \"no such file\"");

        Bytes stats(0x3000);
        for (size_t i = 0; i < stats.size(); i++) stats[i] = uint8_t(i * 7 + (i >> 8));
        Bytes put;
        String(put, "mpdata");
        put.insert(put.end(), { 1, 1 });
        Blob(put, stats);
        reply = Ask(*lobby, 10, 1, put);
        Check(reply.whole && reply.error == 0 && reply.results == 1, "an upload is taken");
        Check(fs::file_size(files / "0009000012345678" / "mpdata") == stats.size(), "and kept under the player's XUID");

        // Another connection, as after a restart.
        reply = Ask(*LoggedOn(files), 10, 3, get);
        Bytes back;
        Blob(back, stats);
        Check(reply.whole && reply.error == 0 && reply.results == 1 && reply.objects == back, "and read back whole");

        Bytes list;
        UInt64(list, 0);
        list.insert(list.end(), { 8, 0, 0, 0, 0, 6, 10, 0, 6, 0, 0 });
        String(list, "mp");
        reply = Ask(*lobby, 10, 5, list);
        Check(reply.whole && reply.error == 0 && reply.results == 1, "a listing has the file, and not its backup");

        Bytes other = put;
        UInt64(other, kPlayer + 1);
        reply = Ask(*lobby, 10, 1, other);
        Check(reply.whole && reply.error == 1001 && !fs::exists(files / "0009000012345679"),
              "nothing is written for a player who is not logged on");

        for (const char* name : { "../mpdata", "a/b", "c:d", "..", "mpdata.bak", "" })
        {
            Bytes bad;
            String(bad, name);
            bad.insert(bad.end(), { 1, 1 });
            Blob(bad, stats);
            reply = Ask(*lobby, 10, 1, bad);
            Check(reply.whole && reply.error == 106, std::string("a file cannot be named \"") + name + "\"");
        }
        size_t kept = 0;
        for (const auto& entry : fs::recursive_directory_iterator(files)) kept += entry.is_regular_file();
        Check(kept == 1 && !fs::exists(files.parent_path() / "mpdata"), "and none of those wrote anything");

        Bytes remove;
        String(remove, "mpdata");
        reply = Ask(*lobby, 10, 2, remove);
        Check(reply.whole && reply.error == 0 && !fs::exists(files / "0009000012345678" / "mpdata"), "a file is removed");
    }

    // A zlib stream of stored blocks, inflated by the format.
    bool Inflate(const uint8_t* p, size_t size, Bytes& out)
    {
        if (size < 6 || ((p[0] << 8) | p[1]) % 31 != 0 || (p[0] & 0x0F) != 8 || (p[1] & 0x20)) return false;
        size_t at = 2;
        for (bool last = false; !last;)
        {
            if (at + 5 > size || (p[at] & 6) != 0) return false;
            last = p[at] & 1;
            const uint32_t length = p[at + 1] | (p[at + 2] << 8), check = p[at + 3] | (p[at + 4] << 8);
            if ((length ^ check) != 0xFFFF || at + 5 + length > size) return false;
            out.insert(out.end(), p + at + 5, p + at + 5 + length);
            at += 5 + length;
        }
        uint32_t a = 1, b = 0;
        for (const uint8_t byte : out)
        {
            a = (a + byte) % 65521;
            b = (b + a) % 65521;
        }
        return at + 4 == size && ((uint32_t(p[at]) << 24) | (p[at + 1] << 16) | (p[at + 2] << 8) | p[at + 3]) == ((b << 16) | a);
    }

#if defined(T_DW_WAD)
    uint32_t Big32(const uint8_t* p)
    {
        return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
    }

#if defined(T_DW_WAD_VERSION)
    constexpr uint32_t kArchiveVersion = T_DW_WAD_VERSION;
#else
    constexpr uint32_t kArchiveVersion = 0;
#endif

    // The archive, file by file, by the rules of the title's own reader
    // (demonware.cpp, OnlineWad): empty when it breaks one.
    std::map<std::string, std::string> Archive(const Reply& reply, uint32_t version)
    {
        if (!reply.whole || reply.error || reply.results != 1 || reply.objects.size() < 6 + 16 || reply.objects[0] != 19) return {};
        const uint8_t* file = reply.objects.data() + 6;
        const size_t size = Little32(reply.objects.data() + 2);
        if (size + 6 != reply.objects.size() || size > 0x10000) return {};
        const size_t files = Big32(file + 8);
        if (Big32(file) != 0x543377AB || Big32(file + 12) != version || size < 16 + 44 * files) return {};
        std::map<std::string, std::string> all;
        for (size_t i = 0; i < files; i++)
        {
            const uint8_t* entry = file + 16 + 44 * i;
            const size_t stored = Big32(entry + 32), plain = Big32(entry + 36), at = Big32(entry + 40);
            Bytes text;
            if (entry[31] || at < 16 + 44 * files || at + stored > size || plain > 0x40000 ||
                !Inflate(file + at, stored, text) || text.size() != plain)
                return {};
            all[reinterpret_cast<const char*>(entry)] = std::string(text.begin(), text.end());
        }
        return all;
    }

    void TestArchive(const fs::path& files)
    {
        auto lobby = LoggedOn(files);
        Bytes name;
        String(name, "online_mp_english.wad");
        auto archive = Archive(Ask(*lobby, 10, 7, name), kArchiveVersion);
        const std::string built(reinterpret_cast<const char*>(kPlaylists), kPlaylistsSize);
        Check(archive[T_DW_WAD_PLAYLISTS] == built, "the archive has the build's playlists");
        size_t wanted = 1;
#if defined(T_DW_WAD_CONTRACTS)
        wanted++;
        Check(!archive[T_DW_WAD_CONTRACTS].empty(), "and the contracts, which the menu waits for");
#endif
#if defined(T_DW_WAD_LEAGUES)
        wanted++;
        Check(archive[T_DW_WAD_LEAGUES].starts_with("{"), "and the league rules");
#endif
#if defined(T_DW_WAD_PLAYLISTS_ZOMBIES)
        wanted++;
        const std::string zombies(reinterpret_cast<const char*>(kPlaylistsZombies), kPlaylistsZombiesSize);
        Check(archive[T_DW_WAD_PLAYLISTS_ZOMBIES] == zombies, "and the other mode's playlists");
#endif
        Check(archive.size() == wanted, "and nothing else");

        Relay relay;
        relay.playlists = "version 7\nplaylist 1\n";
        g_relay = &relay;
        archive = Archive(Ask(*lobby, 10, 7, name), kArchiveVersion);
        Check(archive[T_DW_WAD_PLAYLISTS] == relay.playlists, "a relay's playlists come first");
#if defined(T_DW_WAD_PLAYLISTS_ZOMBIES)
        Check(archive[T_DW_WAD_PLAYLISTS_ZOMBIES] == zombies, "and are the multiplayer's alone");
#endif
        relay.playlists.assign(0x10000, 'x');
        const Reply reply = Ask(*lobby, 10, 7, name);
        Check(reply.whole && reply.error == 1000, "playlists the title has no room for are not served");
        g_relay = nullptr;

        for (const char* other : { "social.cfg", "playlists.aggr", "motd-english.txt" })
        {
            name.clear();
            String(name, other);
            Check(Ask(*lobby, 10, 7, name).error == 1000, std::string(other) + " is \"no such file\"");
        }
    }
#endif

#if defined(T_DW_SESSIONS)
    void Int32(Bytes& to, uint32_t value) { to.push_back(7); Little(to, value, 4); }
    void UInt32(Bytes& to, uint32_t value) { to.push_back(8); Little(to, value, 4); }
    void Float32(Bytes& to, uint32_t bits) { to.push_back(13); Little(to, bits, 4); }

    constexpr uint8_t kSession[8] = { 0x82, 0xE1, 0x62, 0xCA, 0x08, 0x46, 0x74, 0xE4 };

    // A host's session as the title sends it (seen, 26 December 2026): `room`
    // is what is left in the lobby.
    void MatchSession(Bytes& to, uint32_t room)
    {
        Bytes address(36, 0);
        address.insert(address.end(), { 0xE8, 0x03, 0, 0, 0, 0 });
        Blob(to, address);
        UInt32(to, 0);
        UInt32(to, 18);
        uint64_t number = 0;
        for (const uint8_t byte : kSession) number = number << 8 | byte;
        UInt64(to, number);
        Blob(to, Bytes(16, 0x5A));
        for (const uint32_t word : { 1000u, 1u, 0x807u, 2u, 1u, 1u, 0u, room }) Int32(to, word);
        Float32(to, 0);
        for (const uint32_t word : { 0x1505u, 0x1505u, 0x1505u, 0u }) Int32(to, word);
    }
    Bytes Query(uint32_t playlist)
    {
        Bytes query;
        for (const uint32_t word : { 2u, 0u, 50u }) UInt32(query, word);
        for (const uint32_t word : { playlist, 0x807u, 2u, 1u, 1u, 0u, 1u }) Int32(query, word);
        Float32(query, 0);
        Float32(query, 0x3F800000);
        for (const uint32_t word : { 0x1505u, 0x1505u, 0x1505u, 0u }) Int32(query, word);
        for (const uint32_t bits : { 0x3F800000u, 0x3F800000u, 0x3F800000u, 0u }) Float32(query, bits);
        return query;
    }

    void TestMatches(const fs::path& files)
    {
        Relay relay;
        g_relay = &relay;
        auto lobby = LoggedOn(files);
        Reply reply = Ask(*lobby, 21, 5, Query(1));
        Check(reply.whole && !reply.error && reply.results == 0, "with no lobby to find a search finds none");

        Bytes create;
        MatchSession(create, 18);
        reply = Ask(*lobby, 21, 1, create);
        const Bytes id(kSession, kSession + sizeof kSession);
        Bytes named;
        Blob(named, id);
        Check(reply.whole && !reply.error && reply.results == 1 && reply.objects == named, "a created session is known by the console's id");
        Check(relay.listed && relay.lobby.openPublic == 18 && relay.lobby.filledPublic == 0 &&
                  !std::memcmp(relay.lobby.session, kSession, sizeof kSession), "and is listed, empty");

        Bytes update = named;
        UInt32(update, 1);
        MatchSession(update, 17);
        reply = Ask(*lobby, 21, 12, update);
        Check(reply.whole && !reply.error && relay.lobby.openPublic == 17 && relay.lobby.filledPublic == 1, "an update changes its room");
        const auto listed = [&](uint32_t id)
        {
            for (const auto& number : relay.lobby.numbers)
                if (number.id == id) return number.value;
            return ~0u;
        };
        const auto finds = [&](uint32_t playlist)
        {
            Ask(*lobby, 21, 5, Query(playlist));
            for (const auto& want : relay.sought.wants)
                if (listed(want.id) != want.value) return false;
            return !relay.sought.wants.empty();
        };
        Check(finds(1) && relay.sought.room == 1 && relay.sought.most == 50, "a search for its playlist compares equal in every number");
        Check(!finds(2), "one for another playlist does not");

        reply = Ask(*lobby, 21, 5, Query(1));
        Bytes found;
        {
            Bytes address(36, 0);
            address.insert(address.end(), { 0xE8, 0x03, 0, 0, 0, 0 });
            Blob(found, address);
            Blob(found, id);
            for (const uint32_t word : { 0u, 18u, 1u }) UInt32(found, word);
            Bytes whole;
            MatchSession(whole, 17);
            // From the session's number on it is what the host sent: past
            // the address (6 + 42 bytes) and the two numbers after it.
            found.insert(found.end(), whole.begin() + 48 + 10, whole.end());
        }
        Check(reply.whole && !reply.error && reply.results == 1 && reply.objects == found, "a found session is the host's own");

        // The reply waits for the service, and nothing overtakes it.
        relay.answered = false;
        Check(!Ask(*lobby, 21, 5, Query(1)).whole, "a search is answered when the service is");
        relay.answered = true;
        Bytes stream = Drain(*lobby);
        Check(TakeReply(stream).results == 1, "and then with what it found");

        reply = Ask(*lobby, 21, 1, Bytes(create.begin(), create.end() - 9));
        Check(reply.whole && reply.error, "a session cut short is refused");
        reply = Ask(*lobby, 21, 3, named);
        Check(reply.whole && !reply.error && !relay.listed, "a deleted session is listed no more");
        g_relay = nullptr;
    }
#endif

#if !defined(T_DW_WAD)
    // The text inside a playlists.aggr reply; empty when it is not one.
    std::string Playlists(const Reply& reply)
    {
        // a blob: its type, its length as a typed number, the bytes
        if (!reply.whole || reply.error || reply.results != 1 || reply.objects.size() < 14 || reply.objects[0] != 19) return {};
        const uint8_t* file = reply.objects.data() + 6;
        const size_t size = Little32(reply.objects.data() + 2);
        if (size + 6 != reply.objects.size() || size > 0xF000) return {};
        const auto big16 = [&](size_t at) { return size_t(file[at] << 8 | file[at + 1]); };
        const size_t offset = big16(2), length = big16(4);
        if (big16(0) != kAggregateVersion || offset + length != size) return {};
#if defined(AW_TITLE_TU17)
        // The update's fourth word counts the recipes, and the title copies
        // the bytes from the lowest start to the highest end into 0x1000
        // bytes, its bounds unset (the end of its 0xF000 bytes, and nothing)
        // when there is no recipe: at least one, at most the fourteen its
        // table holds, all inside the file.
        const size_t recipes = big16(6);
        if (recipes < 1 || recipes > 14 || offset < 8 + 4 * recipes) return {};
        size_t first = 0xF000, last = 0;
        for (size_t recipe = 0; recipe < recipes; recipe++)
        {
            const size_t start = big16(8 + 4 * recipe), end = start + big16(10 + 4 * recipe);
            if (start < 8 + 4 * recipes || end > size) return {};
            if (start < first) first = start;
            if (end > last) last = end;
        }
        if (last != first) return {};   // every recipe is empty
#else
        if (offset < 8 + 4 * 256) return {};
        for (size_t at = 8; at < offset; at++)
            if (file[at]) return {};   // every recipe is empty
#endif
        Bytes text;
        if (!Inflate(file + offset, length, text)) return {};
        return std::string(text.begin(), text.end());
    }

    void TestPublisherFiles(const fs::path& files)
    {
        auto lobby = LoggedOn(files);
        Bytes name;
        String(name, kSocialFile);
        Reply reply = Ask(*lobby, 10, 7, name);
        const std::string social(reply.objects.begin(), reply.objects.end());
        Check(reply.whole && reply.error == 0 && reply.results == 1 && social.find("set facebook_active 0\n") != std::string::npos,
              std::string(kSocialFile) + " is served");

        name.clear();
        String(name, kPlaylistsFile);
        Check(Playlists(Ask(*lobby, 10, 7, name)) == std::string(reinterpret_cast<const char*>(kPlaylists), kPlaylistsSize),
              "without a relay the playlists are the build's, as the aggregate the title inflates");

        Relay relay;
        relay.playlists = "version 7\nplaylist 1\n";
        g_relay = &relay;
        Check(Playlists(Ask(*lobby, 10, 7, name)) == relay.playlists, "a relay's playlists come first");
        relay.playlists.assign(0xF000, 'x');
        reply = Ask(*lobby, 10, 7, name);
        Check(reply.whole && reply.error == 1000, "playlists the title has no room for are not served");
        g_relay = nullptr;

        name.clear();
        String(name, "motd-english.txt");
        reply = Ask(*lobby, 10, 7, name);
        Check(reply.whole && reply.error == 1000, "a publisher's file nothing here has is \"no such file\"");

        // The other executable's names: each asks for its own, and for nothing
        // under the other's.
        for (const char* other : { kOtherSocialFile, kOtherPlaylistsFile })
        {
            name.clear();
            String(name, other);
            reply = Ask(*lobby, 10, 7, name);
            Check(reply.whole && reply.error == 1000, std::string(other) + " is not this executable's and is \"no such file\"");
        }

        reply = Ask(*lobby, 12, 6, {});
        Check(reply.whole && reply.error == 0 && reply.results == 1 && reply.objects.size() == 5 && reply.objects[0] == 8,
              "the time is one number");
    }
#endif

    // The playlists the title would read out of what the lobby gives it now:
    // empty when it gives none, or breaks the format.
    std::string Served(online::demonware::Lobby& lobby)
    {
        Bytes name;
#if defined(BO3_TITLE)
        // Task 21: a context name, which is empty, then the file's. The file
        // is a zlib stream of the line a signature would be on, the text and
        // the zero that ends it, in a reply of at most 0xFFFF bytes.
        String(name, "");
        String(name, "playlists_en_tu0.gz");
        const Reply reply = Ask(lobby, 10, 21, name);
        if (!reply.whole || reply.error || reply.results != 1 || reply.objects.size() < 6 || reply.objects[0] != 19) return {};
        const size_t size = Little32(reply.objects.data() + 2);
        Bytes file;
        if (size + 6 != reply.objects.size() || size > 0xFFFF - 64 || !Inflate(reply.objects.data() + 6, size, file)) return {};
        const std::string signature = "ECDSA:unsigned\n", text(file.begin(), file.end());
        if (!text.starts_with(signature) || text.size() == signature.size() || text.back() != 0) return {};
        return text.substr(signature.size(), text.size() - signature.size() - 1);
#elif defined(T_DW_WAD)
        String(name, "online_mp_english.wad");
        return Archive(Ask(lobby, 10, 7, name), kArchiveVersion)[T_DW_WAD_PLAYLISTS];
#else
        String(name, kPlaylistsFile);
        return Playlists(Ask(lobby, 10, 7, name));
#endif
    }

    std::string Text(const std::string& path)
    {
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    // The release's own playlists, which a relay serves when it is given no
    // others: every file named on the command line reaches the title as it
    // is. `zombies=` names the list of a title's other mode.
    void TestReleasePlaylists(const fs::path& files, int count, char** paths)
    {
        auto lobby = LoggedOn(files);
        Relay relay;
        g_relay = &relay;
        for (int i = 0; i < count; i++)
        {
            const std::string path = paths[i];
            if (path.starts_with("zombies="))
            {
#if defined(T_DW_WAD_PLAYLISTS_ZOMBIES)
                // The other mode's list goes in the same archive and is the
                // build's, which here is the stub's. Every file in it is
                // stored, not compressed, so the archive with the release's
                // in the stub's place is longer by what the two differ by,
                // and has to fit the title's 0x10000 bytes with the
                // multiplayer's list named before this one.
                const std::string other = Text(path.substr(8));
                Bytes name;
                String(name, "online_mp_english.wad");
                const Reply reply = Ask(*lobby, 10, 7, name);
                Check(!other.empty() && other.size() <= 0xFFFF && reply.whole && !reply.error && reply.objects.size() > 6 &&
                          reply.objects.size() - 6 - kPlaylistsZombiesSize + other.size() <= 0x10000,
                      path + " fits the archive beside the multiplayer's");
#else
                Check(false, path + ": this executable has one mode's playlists");
#endif
                continue;
            }
            relay.playlists = Text(path);
            Check(!relay.playlists.empty(), path + " is read");
            Check(Served(*lobby) == relay.playlists, path + " reaches the title whole");
        }
        g_relay = nullptr;
    }

    void TestStrangeBytes(const fs::path& files)
    {
        const Bytes garbage = { 'G', 'E', 'T', ' ', '/', ' ', 'H', 'T' };
        auto lobby = online::demonware::Connect(kPlayer, files);
        lobby->Send(garbage.data(), garbage.size());
        Check(lobby->Closed() && Drain(*lobby).empty(), "a stream that does not open as the lobby's is hung up on");
        lobby->Send(kHello.data(), kHello.size());
        Check(lobby->Closed(), "and stays hung up");

        lobby = LoggedOn(files);
        const Bytes huge = { 0, 0, 1, 0 };
        lobby->Send(huge.data(), huge.size());
        Check(lobby->Closed(), "so is a length no message has");

        lobby = LoggedOn(files);
        const Bytes secret = { 3, 0, 0, 0, 1, 10, 3 };
        lobby->Send(secret.data(), secret.size());
        Check(lobby->Closed(), "and an encrypted message");

        lobby = LoggedOn(files);
        const Bytes numberless = { 3, 0, 0, 0, 0, 10, 9 };
        lobby->Send(numberless.data(), numberless.size());
        Check(lobby->Closed(), "and a task with no number");

        // Parameters cut short, of the wrong type, or longer than they say.
        lobby = LoggedOn(files);
        const Bytes cuts[] = {
            {},                                             // nothing
            { 16, 'm', 'p', 'd', 'a', 't', 'a' },           // a name that never ends
            { 10, 1, 2, 3 },                                // a number where the name goes
            { 16, 'm', 0, 1, 1, 19, 8, 0xFF, 0xFF, 0xFF, 0x7F, 1, 2, 3 },   // a blob longer than the message
            { 16, 'm', 0, 1, 1, 19, 8, 4, 0 },              // a length cut short
        };
        for (const Bytes& cut : cuts)
            for (const uint8_t task : { uint8_t(1), uint8_t(2), uint8_t(3), uint8_t(5), uint8_t(6), uint8_t(7), uint8_t(8) })
            {
                const Reply reply = Ask(*lobby, 10, task, cut, false);
                Check(reply.whole && reply.error != 0, "parameters that are not the task's are refused");
            }
        Bytes longName;
        String(longName, std::string(0x80, 'a'));
        Check(Ask(*lobby, 10, 7, longName).error == 106, "so is a name longer than a file's");
        Check(!lobby->Closed(), "and the lobby goes on");
        std::error_code ec;
        Check(fs::is_empty(files, ec) || !fs::exists(files), "none of it wrote a file");
    }
}

int main(int argc, char** argv)
{
    // One folder per title's build of this test: they run side by side.
    const fs::path root = fs::temp_directory_path() / fs::path(argv[0]).stem();
    std::error_code ec;
    fs::remove_all(root, ec);
    const fs::path files = root / "online" / "user";

#if defined(BO3_TITLE)
    // The stream is every title's; the files are asked for by other names and
    // tasks than the ones below.
    TestStream(files);
    TestPublicProfile(files);
    TestReleasePlaylists(files, argc - 1, argv + 1);
    fs::remove_all(root, ec);
#else
    TestStream(files);
    TestPlayerFiles(files);
#if defined(T_DW_WAD)
    TestArchive(files);
#else
    TestPublisherFiles(files);
#endif
#if defined(T_DW_SESSIONS)
    TestMatches(files);
#endif
    TestReleasePlaylists(files, argc - 1, argv + 1);
    fs::remove_all(root, ec);
    TestStrangeBytes(files);
    fs::remove_all(root, ec);
#endif

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
