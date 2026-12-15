// The DNS question and the reading of its answer that ask the public resolvers for the relay's address when neither
// the one the system's resolver gave nor its last known one answers, with MW2_SERVER_PUBLIC_DNS
// (runtime/online/dns_query.h, server.cpp; C0424: a router's cache that still gave mw3.yassin.app the address the
// relay had left weeks before).
#include "online/dns_query.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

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

    const std::vector<uint8_t> kQuestion = {
        0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0,
        3, 'm', 'w', '3', 6, 'y', 'a', 's', 's', 'i', 'n', 3, 'a', 'p', 'p', 0, 0, 1, 0, 1,
    };

    // An answer to kQuestion: `flags`, then the question, then the records given.
    std::vector<uint8_t> Answer(uint16_t id, uint16_t flags, uint16_t count, const std::vector<uint8_t>& records)
    {
        std::vector<uint8_t> packet = kQuestion;
        packet[0] = uint8_t(id >> 8);
        packet[1] = uint8_t(id);
        packet[2] = uint8_t(flags >> 8);
        packet[3] = uint8_t(flags);
        packet[7] = uint8_t(count);
        packet.insert(packet.end(), records.begin(), records.end());
        return packet;
    }

    // A record whose name is a pointer to the question's name (offset 12).
    std::vector<uint8_t> Record(uint16_t type, const std::vector<uint8_t>& data)
    {
        std::vector<uint8_t> record = { 0xC0, 0x0C, uint8_t(type >> 8), uint8_t(type), 0, 1, 0, 0, 0x01, 0x2C,
                                        uint8_t(data.size() >> 8), uint8_t(data.size()) };
        record.insert(record.end(), data.begin(), data.end());
        return record;
    }

    std::vector<uint8_t> Join(std::vector<uint8_t> a, const std::vector<uint8_t>& b)
    {
        a.insert(a.end(), b.begin(), b.end());
        return a;
    }

    void TheQuestionIsTheNamesARecords()
    {
        Check(dns::Query(0x1234, "mw3.yassin.app") == kQuestion, "the question for mw3.yassin.app, byte for byte");
        Check(dns::Query(0x1234, "mw3.yassin.app.") == kQuestion, "a trailing dot is the same name");
        Check(dns::Query(1, "").empty(), "no name, no question");
        Check(dns::Query(1, "a..b").empty(), "an empty label, no question");
        Check(dns::Query(1, std::string(64, 'a') + ".app").empty(), "a label of 64 characters, no question");
        Check(!dns::Query(1, std::string(63, 'a') + ".app").empty(), "a label of 63 characters is asked");
        Check(dns::Query(1, std::string(254, 'a')).empty(), "a name of more than 253 characters, no question");
    }

    void TheAddressesOfTheARecords()
    {
        // A CNAME to another name of the same zone, then its A record: the address is the A record's.
        const std::vector<uint8_t> cname = Record(5, { 3, 'r', 'l', 'y', 0xC0, 0x10 });
        const std::vector<uint8_t> a = Record(1, { 129, 146, 70, 100 });
        const auto found = dns::Addresses(Answer(0x1234, 0x8180, 2, Join(cname, a)).data(),
                                          Answer(0x1234, 0x8180, 2, Join(cname, a)).size(), 0x1234);
        Check(found.size() == 1 && found[0] == Address(129, 146, 70, 100), "the A record's address, past a CNAME");

        const std::vector<uint8_t> two = Join(a, Record(1, { 85, 38, 29, 147 }));
        const auto both = dns::Addresses(Answer(0x1234, 0x8180, 2, two).data(), Answer(0x1234, 0x8180, 2, two).size(), 0x1234);
        Check(both.size() == 2 && both[0] == Address(129, 146, 70, 100) && both[1] == Address(85, 38, 29, 147),
              "two A records, in their order");
    }

    void WhatIsNotAnAnswerGivesNothing()
    {
        const std::vector<uint8_t> a = Record(1, { 129, 146, 70, 100 });
        const auto none = [](const std::vector<uint8_t>& packet, uint16_t id) {
            return dns::Addresses(packet.data(), packet.size(), id).empty();
        };
        Check(none(Answer(0x1234, 0x8180, 1, a), 0x4321), "an answer to another question");
        Check(none(Answer(0x1234, 0x0180, 1, a), 0x1234), "a question, not an answer");
        Check(none(Answer(0x1234, 0x8183, 1, a), 0x1234), "no such name (rcode 3)");
        Check(none(Answer(0x1234, 0x8380, 1, a), 0x1234), "a truncated answer");
        std::vector<uint8_t> cut = Answer(0x1234, 0x8180, 1, a);
        cut.resize(cut.size() - 2);
        Check(none(cut, 0x1234), "an answer that ends inside its record");
        Check(none(Answer(0x1234, 0x8180, 2, a), 0x1234), "an answer with fewer records than it counts");
        std::vector<uint8_t> label = Answer(0x1234, 0x8180, 1, a);
        label[kQuestion.size()] = 0x40;   // the record's name: a label type that does not exist
        Check(none(label, 0x1234), "a name with a label of a type that does not exist");
        Check(dns::Addresses(nullptr, 0, 0).empty() && none(std::vector<uint8_t>(11, 0), 0), "too short to be an answer");
        // Records of another type or class are passed over.
        const std::vector<uint8_t> aaaa = Record(28, std::vector<uint8_t>(16, 1));
        Check(none(Answer(0x1234, 0x8180, 1, aaaa), 0x1234), "an AAAA record alone gives no IPv4 address");
    }

    // What ends the wait for a resolver: any answer to its question, an error or a truncated one too ("no such
    // name" is said at once, and waiting on after it only delayed the start), and nothing else.
    void AnAnswerWithoutAnAddressStillReplies()
    {
        const std::vector<uint8_t> a = Record(1, { 129, 146, 70, 100 });
        const auto replies = [](const std::vector<uint8_t>& packet, uint16_t id) {
            return dns::Replies(packet.data(), packet.size(), id);
        };
        Check(replies(Answer(0x1234, 0x8180, 1, a), 0x1234), "an answer with an address replies");
        Check(replies(Answer(0x1234, 0x8183, 0, {}), 0x1234), "no such name (rcode 3) replies");
        Check(replies(Answer(0x1234, 0x8182, 0, {}), 0x1234), "a server failure (rcode 2) replies");
        Check(replies(Answer(0x1234, 0x8380, 1, a), 0x1234), "a truncated answer replies");
        Check(!replies(Answer(0x1234, 0x8180, 1, a), 0x4321), "an answer to another question does not");
        Check(!replies(Answer(0x1234, 0x0180, 1, a), 0x1234), "a question does not");
        Check(!dns::Replies(nullptr, 0, 0) && !replies(std::vector<uint8_t>(11, 0), 0), "too short to be an answer does not");
    }
}

int main()
{
    TheQuestionIsTheNamesARecords();
    TheAddressesOfTheARecords();
    WhatIsNotAnAnswerGivesNothing();
    AnAnswerWithoutAnAddressStillReplies();
    if (g_failures) { std::printf("%d checks failed\n", g_failures); return 1; }
    std::printf("dns query: all checks passed\n");
    return 0;
}
