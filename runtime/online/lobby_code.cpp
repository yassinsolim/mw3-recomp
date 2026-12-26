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

std::string online::lobby::Read(std::string_view typed)
{
    std::string code;
    for (char c : typed)
    {
        if (c == ' ' || c == '-') continue;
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
