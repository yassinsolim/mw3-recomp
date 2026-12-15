#pragma once
// The address the project's relay server was last known at, for a start whose
// system resolver gives it one where nothing answers (server.cpp): a router's
// or a provider's cache keeps the address of before the relay moved, as a
// player's did (C0424: 85.38.29.147 for mw3.yassin.app, weeks after it had
// moved). Nobody is asked anything for it: the address is built in, and the
// app hands over a newer one when the release notes its update check already
// reads give one (MW2_SERVER_KNOWN; CROSSPLAY.md, the release policy). No
// other relay has one. No sockets in here: tests/known_address_test.cpp
// checks it.

#include <cctype>
#include <cstdint>
#include <cstring>
#include <string>

namespace online
{
    inline constexpr const char* kProjectRelay = "mw3.yassin.app";
    inline constexpr const char* kProjectRelayAddress = "129.146.70.100";

    // An IPv4 address written as four numbers, in network order (as in_addr
    // holds it); 0 for anything else.
    inline uint32_t Ipv4(const std::string& text)
    {
        uint8_t bytes[4];
        size_t at = 0;
        for (int i = 0; i < 4; i++)
        {
            if (i > 0 && (at >= text.size() || text[at++] != '.')) return 0;
            unsigned value = 0, digits = 0;
            while (at < text.size() && text[at] >= '0' && text[at] <= '9' && digits <= 3)
            {
                value = value * 10 + unsigned(text[at++] - '0');
                digits++;
            }
            if (digits == 0 || digits > 3 || value > 255) return 0;
            bytes[i] = uint8_t(value);
        }
        if (at != text.size()) return 0;
        uint32_t address;
        std::memcpy(&address, bytes, 4);
        return address;
    }

    // Whether an address (as Ipv4 gives it) names one host a relay can be
    // at: not 0.x.x.x ("this network"), multicast (224 to 239), or the
    // reserved and broadcast 240 and up. A loopback is one host, as the
    // tests' relays are (tests/online_server_test.cpp). The app holds the
    // release notes' address to this and refuses a loopback too, since the
    // project's relay is never on the player's own phone
    // (ReleaseNotes.relayAddress).
    inline bool Unicast(uint32_t address)
    {
        uint8_t bytes[4];
        std::memcpy(bytes, &address, 4);
        return bytes[0] != 0 && bytes[0] < 224;
    }

    // Where `host` was last known to be: `given` (MW2_SERVER_KNOWN) when it is
    // an IPv4 address of one host, else the built-in one, for the project's
    // relay however its name is written (MW3.Yassin.App.); 0 for any other
    // host.
    inline uint32_t KnownAddress(std::string host, const std::string& given)
    {
        if (!host.empty() && host.back() == '.') host.pop_back();
        for (char& c : host) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (host != kProjectRelay) return 0;
        if (const uint32_t address = Ipv4(given); Unicast(address)) return address;
        return Ipv4(kProjectRelayAddress);
    }
}
