// The address the project's relay was last known at, which a start tries when the one the system's resolver gave
// does not answer (runtime/online/known_address.h, server.cpp; C0424: a router's cache that still gave
// mw3.yassin.app the address the relay had left weeks before). Only the project's relay has one, however its name
// is written; the address the release notes give (MW2_SERVER_KNOWN) takes the built-in one's place when it is an
// IPv4 address, and nothing else does.
#include "online/known_address.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
    int g_failures = 0;

    void Check(bool ok, const std::string& what)
    {
        if (ok) return;
        g_failures++;
        std::printf("FAILED: %s\n", what.c_str());
    }

    uint32_t Address(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
    {
        const uint8_t bytes[4] = { a, b, c, d };
        uint32_t address;
        std::memcpy(&address, bytes, 4);
        return address;
    }

    void AnAddressIsFourNumbers()
    {
        Check(online::Ipv4("129.146.70.100") == Address(129, 146, 70, 100), "129.146.70.100");
        Check(online::Ipv4("1.2.3.4") == Address(1, 2, 3, 4), "1.2.3.4");
        Check(online::Ipv4("255.255.255.255") == Address(255, 255, 255, 255), "255.255.255.255");
        for (const char* text : { "", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1.2.3.1000", "1..2.3", "1.2.3.4 ", " 1.2.3.4",
                                  "a.b.c.d", "1.2.3.-4", "mw3.yassin.app", "1.2.3.4:3074" })
            Check(online::Ipv4(text) == 0, std::string("\"") + text + "\" is not an address");
    }

    void OnlyTheProjectsRelayIsKnown()
    {
        const uint32_t builtIn = Address(129, 146, 70, 100);
        Check(online::KnownAddress("mw3.yassin.app", "") == builtIn, "the project's relay: the built-in address");
        Check(online::KnownAddress("MW3.Yassin.App.", "") == builtIn, "...however its name is written");
        Check(online::KnownAddress("relay.example.org", "") == 0, "another relay has none");
        Check(online::KnownAddress("relay.example.org", "1.2.3.4") == 0, "...not even one the release notes give");
        Check(online::KnownAddress("129.146.70.100", "") == 0, "a relay given as an address has none");
        Check(online::KnownAddress("", "") == 0, "no name has none");
    }

    void TheReleaseNotesAddressComesFirst()
    {
        Check(online::KnownAddress("mw3.yassin.app", "203.0.113.7") == Address(203, 0, 113, 7),
              "the release notes' address takes the built-in one's place");
        Check(online::KnownAddress("mw3.yassin.app", "not an address") == Address(129, 146, 70, 100),
              "...and anything but an address does not");
    }

    void AnAddressOfNoOneHostIsNotTaken()
    {
        // The review of #21: a broadcast or "this network" address would have been taken as the relay's.
        for (const char* text : { "0.0.0.0", "0.1.2.3", "224.0.0.1", "239.255.255.250", "240.0.0.1", "255.255.255.255" })
        {
            Check(!online::Unicast(online::Ipv4(text)), std::string(text) + " names no one host");
            Check(online::KnownAddress("mw3.yassin.app", text) == Address(129, 146, 70, 100),
                  std::string(text) + " from the release notes leaves the built-in address");
        }
        // A loopback is one host: the online tests' relays are at one.
        Check(online::Unicast(Address(10, 0, 0, 2)) && online::Unicast(Address(127, 0, 0, 1)) &&
                  online::Unicast(Address(223, 255, 255, 254)),
              "10.0.0.2, 127.0.0.1 and 223.255.255.254 each name one host");
    }
}

int main()
{
    AnAddressIsFourNumbers();
    OnlyTheProjectsRelayIsKnown();
    TheReleaseNotesAddressComesFirst();
    AnAddressOfNoOneHostIsNotTaken();
    if (g_failures) { std::printf("%d checks failed\n", g_failures); return 1; }
    std::printf("known address: all checks passed\n");
    return 0;
}
