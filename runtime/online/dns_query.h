#pragma once
// A DNS question for a name's IPv4 addresses and the reading of its answer
// (RFC 1035), for asking the public resolvers directly when neither the
// address the system's resolver gives the relay server nor its last known one
// answers, and MW2_SERVER_PUBLIC_DNS allows it (server.cpp). No sockets in
// here: tests/dns_query_test.cpp reads made-up answers.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace dns
{
    // The question "the A records of `host`", recursion desired, numbered `id`;
    // empty for a name that cannot be asked (a label of none or more than 63
    // characters, more than 253 in all).
    inline std::vector<uint8_t> Query(uint16_t id, const std::string& host)
    {
        std::vector<uint8_t> packet = { uint8_t(id >> 8), uint8_t(id), 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0 };
        std::string name = host;
        if (!name.empty() && name.back() == '.') name.pop_back();
        if (name.empty() || name.size() > 253) return {};
        size_t start = 0;
        while (start <= name.size())
        {
            size_t end = name.find('.', start);
            if (end == std::string::npos) end = name.size();
            const size_t length = end - start;
            if (length == 0 || length > 63) return {};
            packet.push_back(uint8_t(length));
            packet.insert(packet.end(), name.begin() + start, name.begin() + end);
            start = end + 1;
        }
        packet.insert(packet.end(), { 0, 0, 1, 0, 1 });   // the root, type A, class IN
        return packet;
    }

    namespace detail
    {
        // Past the name at `at`, following no pointer: the place after it, or 0
        // when the packet ends first. A pointer ends a name.
        inline size_t SkipName(const uint8_t* data, size_t size, size_t at)
        {
            for (int labels = 0; at < size && labels < 128; labels++)
            {
                const uint8_t length = data[at];
                if (length == 0) return at + 1;
                if ((length & 0xC0) == 0xC0) return at + 2 <= size ? at + 2 : 0;
                if (length & 0xC0) return 0;
                at += 1 + size_t(length);
            }
            return 0;
        }

        inline uint16_t Word(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
    }

    // Whether the bytes are the answer to question `id`, whatever it says: an
    // error ("no such name") or a truncated answer is one, and the resolver
    // that gave it is not waited for again.
    inline bool Replies(const uint8_t* data, size_t size, uint16_t id)
    {
        return data && size >= 12 && detail::Word(data) == id && (detail::Word(data + 2) & 0x8000);
    }

    // The IPv4 addresses (in network order, as in_addr holds them) of the A
    // records of class IN in an answer to question `id`. Empty for what is not
    // such an answer: another number, a question, an error, a truncated answer,
    // or bytes that end inside a record.
    inline std::vector<uint32_t> Addresses(const uint8_t* data, size_t size, uint16_t id)
    {
        using detail::Word;
        std::vector<uint32_t> found;
        if (!data || size < 12 || Word(data) != id) return found;
        const uint16_t flags = Word(data + 2);
        if (!(flags & 0x8000) || (flags & 0x0200) || (flags & 0x000F)) return found;   // a response, whole, no error
        const unsigned questions = Word(data + 4), answers = Word(data + 6);
        size_t at = 12;
        for (unsigned i = 0; i < questions; i++)
        {
            at = detail::SkipName(data, size, at);
            if (!at || at + 4 > size) return {};
            at += 4;
        }
        for (unsigned i = 0; i < answers; i++)
        {
            at = detail::SkipName(data, size, at);
            if (!at || at + 10 > size) return {};
            const uint16_t type = Word(data + at), klass = Word(data + at + 2), length = Word(data + at + 8);
            at += 10;
            if (at + length > size) return {};
            if (type == 1 && klass == 1 && length == 4)
            {
                uint32_t address;
                const uint8_t* p = data + at;
                std::memcpy(&address, p, 4);
                found.push_back(address);
            }
            at += length;
        }
        return found;
    }
}
