#include "lobby_code.h"
#include "../kernel/sha.h"

#include <algorithm>
#include <cstring>
#include <random>

namespace
{
    constexpr char kLetters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    constexpr size_t kDigits = 8;
    constexpr int kRounds = 1 << 14;
}

std::string online::lobby::NewCode()
{
    std::random_device random;
    std::string code;
    for (size_t i = 0; i < kDigits; i++)
    {
        if (i == kDigits / 2) code += '-';
        code += kLetters[random() & 31];
    }
    return code;
}

// How many bytes of `at` are a gap that a code may be written with: a space, a hyphen, a line's end or a tab, and
// what a chat app or a keyboard puts there instead (a no-break space, a hyphen or minus of another kind, a mark with
// no width). 0 when it is not a gap.
static size_t GapLength(std::string_view at)
{
    const auto b = [&](size_t i) { return i < at.size() ? static_cast<unsigned char>(at[i]) : 0u; };
    if (b(0) == ' ' || b(0) == '-' || (b(0) >= 9 && b(0) <= 13)) return 1;   // space, hyphen, tab ... carriage return
    if (b(0) == 0xC2 && b(1) == 0xA0) return 2;                                     // U+00A0
    if (b(0) == 0xEF && b(1) == 0xBB && b(2) == 0xBF) return 3;                     // U+FEFF
    if (b(0) == 0xE2 && b(1) == 0x80 && ((b(2) >= 0x8B && b(2) <= 0x8D)             // U+200B-U+200D
                                        || (b(2) >= 0x90 && b(2) <= 0x95)           // U+2010-U+2015
                                        || b(2) == 0xAF)) return 3;                 // U+202F
    if (b(0) == 0xE2 && b(1) == 0x88 && b(2) == 0x92) return 3;                     // U+2212
    return 0;
}

std::string online::lobby::Read(std::string_view typed)
{
    std::string code;
    for (size_t i = 0; i < typed.size(); ++i)
    {
        if (const size_t gap = GapLength(typed.substr(i)))
        {
            i += gap - 1;
            continue;
        }
        char c = typed[i];
        if (c >= 'a' && c <= 'z') c = char(c - 32);
        if (c == 'O') c = '0';
        if (c == 'I' || c == 'L') c = '1';
        if (!c || !std::strchr(kLetters, c) || code.size() > kDigits) return {};
        if (code.size() == kDigits / 2) code += '-';
        code += c;
    }
    return code.size() == kDigits + 1 ? code : std::string();
}

online::lobby::Key online::lobby::KeyOf(std::string_view code)
{
    using namespace kernel::sha;
    constexpr char kLabel[] = "mw2 lobby code 1";
    Key key{};
    for (int round = 0; round < kRounds; round++)
    {
        Sha256 sha;
        Init(sha);
        Update(sha, key.data(), key.size());
        Update(sha, reinterpret_cast<const uint8_t*>(kLabel), sizeof kLabel);
        Update(sha, reinterpret_cast<const uint8_t*>(code.data()), code.size());
        Final(sha, key.data());
    }
    return key;
}

online::lobby::Proof online::lobby::Prove(const Key& key, std::initializer_list<Bytes> parts)
{
    using namespace kernel::sha;
    std::array<uint8_t, 64> pad{};
    std::copy(key.begin(), key.end(), pad.begin());
    for (uint8_t& byte : pad) byte ^= 0x36;
    Proof proof{};
    Sha256 inner, outer;
    Init(inner);
    Update(inner, pad.data(), pad.size());
    for (const Bytes& part : parts) Update(inner, static_cast<const uint8_t*>(part.at), part.size);
    Final(inner, proof.data());
    for (uint8_t& byte : pad) byte ^= 0x36 ^ 0x5C;
    Init(outer);
    Update(outer, pad.data(), pad.size());
    Update(outer, proof.data(), proof.size());
    Final(outer, proof.data());
    return proof;
}

bool online::lobby::Same(const Proof& a, const Proof& b)
{
    uint8_t differ = 0;
    for (size_t i = 0; i < a.size(); i++) differ |= a[i] ^ b[i];
    return differ == 0;
}
