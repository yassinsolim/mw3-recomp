#pragma once
// A private lobby's code: eight letters and digits the host reads out and
// another player types, on the same relay server or network, with no account
// and no friends server. players.cpp sends the packets; this is the code and
// what is proved with it.
//
// The code itself never travels. Whoever is on the relay hears a joiner ask,
// so the question only proves that he knows the code, for his own address
// (another player who repeats it proves nothing), and the host's answer, the
// session, is proved the same way. The key is stretched, so that trying the
// 2^40 codes against a question overheard is not worth anyone's while.
#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

namespace online::lobby
{
    using Key = std::array<uint8_t, 32>;
    using Proof = std::array<uint8_t, 32>;

    struct Bytes { const void* at; size_t size; };

    // A new code, XXXX-XXXX in Crockford's letters: no I, L, O or U.
    std::string NewCode();
    // As a player types it (any case, spaces or hyphens or none, O for 0, I and
    // L for 1) to the form above. Empty when it is no code.
    std::string Read(std::string_view typed);
    // A few milliseconds of hashing. `code` as Read gives it.
    Key KeyOf(std::string_view code);
    // HMAC-SHA-256 over the parts in order; each part's size is fixed by the packet.
    Proof Prove(const Key& key, std::initializer_list<Bytes> parts);
    bool Same(const Proof& a, const Proof& b);   // in the same time wherever they differ
}
