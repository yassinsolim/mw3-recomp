// The native bodies of the titles' leaf routines (runtime/native_routines.h)
// against what the recompiled routines made of the same input: the hashes
// below were taken from Call of Duty 4's own recompiled functions, run over
// the synthetic guest memory made here. Nothing of the game is in this file.
#include "runtime/native_routines.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
    constexpr uint32_t kConstants = 0x100, kVertices = 0x1000, kBones = 0x3000, kMatrices = 0x4000, kOut = 0x5000;
    constexpr uint32_t kEqualiser = 0x100, kSamples = 0x1000;
    constexpr uint32_t kCount = 200, kMatrixCount = 32;
    constexpr native::SkinConstants kAt = { kConstants, kConstants + 16, kConstants + 32, kConstants + 48,
                                            kConstants + 64, kConstants + 80, kConstants + 96, kConstants + 112 };

    // The same numbers on every machine.
    struct Numbers
    {
        uint64_t state;
        uint32_t Next()
        {
            state = state * 6364136223846793005ull + 1442695040888963407ull;
            return uint32_t(state >> 32);
        }
        // -range..range in steps of range / 32768: no denormal comes of them.
        float Real(float range) { return float(int32_t(Next() >> 16) - 32768) * (range / 32768.0f); }
    };

    void Store32(uint8_t* base, uint32_t address, uint32_t value)
    {
        value = __builtin_bswap32(value);
        std::memcpy(base + address, &value, sizeof(value));
    }
    void Store16(uint8_t* base, uint32_t address, uint16_t value)
    {
        value = __builtin_bswap16(value);
        std::memcpy(base + address, &value, sizeof(value));
    }

    uint64_t Hash(const uint8_t* bytes, size_t count)   // FNV-1a
    {
        uint64_t hash = 0xCBF29CE484222325ull;
        for (size_t i = 0; i < count; i++) hash = (hash ^ bytes[i]) * 0x100000001B3ull;
        return hash;
    }

    void MakeSkin(uint8_t* base, bool blended)
    {
        static constexpr uint32_t kWords[32] = {
            0x46004020, 0x46004020, 0x46004020, 0, 0xC6C06030, 0xC6C06030, 0xC6C06030, 0,
            0x38FF8000, 0x38FF8000, 0x38FF8000, 0, 0x40400000, 0x40400000, 0x40400000, 0x40400000,
            0x00010203, 0x04050607, 0x08090A0B, 0x1C1D1E1F, 0x3F800000, 0x3F800000, 0x3F800000, 0x3F800000,
            0, 0, 0, 0, 0x10100001, 0x10100001, 0x10100001, 0x10111213 };
        for (uint32_t i = 0; i < 32; i++) Store32(base, kConstants + i * 4, kWords[i]);
        Numbers numbers{ blended ? 2u : 1u };
        // Axes up to 1.5 long, so some normals pass the ends of their range.
        for (uint32_t i = 0; i < kMatrixCount * 16; i++)
            native::StoreFloat(base, kMatrices + i * 4, numbers.Real((i & 15) < 12 ? 1.5f : 60.0f));
        for (uint32_t i = 0; i < kCount; i++)
        {
            for (uint32_t word = 0; word < 8; word++) Store32(base, kVertices + i * 32 + word * 4, numbers.Next());
            for (uint32_t word = 0; word < 3; word++)
                native::StoreFloat(base, kVertices + i * 32 + word * 4, numbers.Real(50.0f));
            native::StoreFloat(base, kVertices + i * 32 + 12, 1.0f);
            const uint32_t record = kBones + i * (blended ? 6 : 2);
            Store16(base, record, uint16_t(numbers.Next() % kMatrixCount * 64));
            if (!blended) continue;
            Store16(base, record + 2, uint16_t(numbers.Next() % kMatrixCount * 64));
            // Both ends of a weight as well as what is between them.
            Store16(base, record + 4, uint16_t(i == 0 ? 0 : i == 1 ? 0xFFFF : numbers.Next() >> 16));
        }
    }

    // `on` has a bit for each of the two sets' three filters.
    void MakeEqualiser(uint8_t* base, float fade, uint32_t on)
    {
        Numbers numbers{ 3 };
        native::StoreFloat(base, kEqualiser + 16, fade);
        for (uint32_t i = 0; i < 6; i++)
        {
            const uint32_t filter = kEqualiser + 20 + i * 72;
            base[filter + 16] = uint8_t(on >> i & 1);
            static constexpr float kShape[5] = { 1.03f, -1.86f, 0.87f, -1.86f, 0.9f };
            for (uint32_t k = 0; k < 5; k++)
                native::StoreFloat(base, filter + 20 + k * 4, kShape[k] + numbers.Real(0.03f));
            for (uint32_t k = 0; k < 8; k++) native::StoreFloat(base, filter + 40 + k * 4, numbers.Real(0.5f));
        }
        for (uint32_t s = 0; s < native::kEqualiserSamples * 2; s++)
            native::StoreFloat(base, kSamples + s * 4, numbers.Real(1.0f));
    }

    struct EqualiserCase { float fade; uint32_t on; uint64_t hash; };
    constexpr EqualiserCase kEqualiserCases[] = {
        { 1.0f, 0x07, 0x75462C681B1E8BC8 },      // the first set alone, all of it on
        { 0.0f, 0x3F, 0x4A5F6D44688C0128 },      // the second alone
        { 0.375f, 0x3F, 0xC2D5F685B5FE5EF5 },    // both, as one fades into the other
        { 0.375f, 0x15, 0xE913A4087A67D634 },    // some filters off: their state stays as it was
        { 0.5f, 0x00, 0x41EF3DD3AF56F19A },      // none on: the gains alone
    };
    constexpr uint64_t kRigidHash = 0x34053B6FA761BEDC, kBlendedHash = 0xCAD8B84CC9F012B9;
    constexpr size_t kMemory = 0x8000;
    alignas(16) uint8_t memory[kMemory];

    int failures = 0;
    void Check(bool good, const char* what)
    {
        if (good) return;
        std::printf("FAIL: %s\n", what);
        failures++;
    }
}

#ifndef NATIVE_ROUTINES_TEST_NO_MAIN
int main()
{
    MakeSkin(memory, false);
    Check(native::SkinConstantsHold(memory, kAt, false), "the rigid skin's constants are known");
    native::Skin<false>(memory, kAt, kVertices, kBones, kMatrices, kCount, kOut);
    Check(Hash(memory, kMemory) == kRigidHash, "skinning by one bone");

    std::memset(memory, 0, kMemory);
    MakeSkin(memory, true);
    Check(native::SkinConstantsHold(memory, kAt, true), "the blended skin's constants are known");
    native::Skin<true>(memory, kAt, kVertices, kBones, kMatrices, kCount, kOut);
    Check(Hash(memory, kMemory) == kBlendedHash, "skinning by two bones");

    // Another permutation is left to the recompiled routine.
    memory[kAt.widen + 3] ^= 1;
    Check(!native::SkinConstantsHold(memory, kAt, true), "another weight's permutation is refused");
    Check(native::SkinConstantsHold(memory, kAt, false), "which the rigid skin does not read");
    memory[kAt.withW + 15] ^= 1;
    Check(!native::SkinConstantsHold(memory, kAt, false), "another w's permutation is refused");

    for (const EqualiserCase& c : kEqualiserCases)
    {
        std::memset(memory, 0, kMemory);
        MakeEqualiser(memory, c.fade, c.on);
        native::Equalise(memory, kEqualiser, kSamples, 2, 0.001f);
        char what[64];
        std::snprintf(what, sizeof(what), "the equaliser at %g with filters %02x", double(c.fade), c.on);
        Check(Hash(memory, kMemory) == c.hash, what);
    }

    // The console's memcpy goes upwards: an overlap is not the host's to copy.
    for (uint32_t i = 0; i < 256; i++) memory[i] = uint8_t(i);
    const std::vector<uint8_t> before(memory, memory + 256);
    Check(!native::Copy(memory, 8, 0, 64) && !native::Copy(memory, 0, 8, 64), "an overlap is refused");
    Check(!native::Copy(memory, 0xFFFFFFF0u, 0, 64) && !native::Copy(memory, 0, 0xFFFFFFF0u, 64),
          "a copy past the end of memory is refused");
    Check(std::memcmp(memory, before.data(), 256) == 0, "and touches nothing");
    Check(native::Copy(memory, 64, 0, 64) && std::memcmp(memory + 64, memory, 64) == 0 && memory[128] == 128,
          "neighbours that do not overlap are copied");

    if (failures) return EXIT_FAILURE;
    std::puts("native routines: as the recompiled ones");
    return EXIT_SUCCESS;
}
#endif
