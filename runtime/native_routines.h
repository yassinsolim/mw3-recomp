#pragma once
// Bodies for a few of the titles' hottest leaf routines, written for the host
// instead of an instruction at a time (runtime/native_routines.cpp hooks
// them). Each computes what the recompiled routine computes, to the bit: the
// same float operations on the same values in the same order and at the same
// precision. What they save is the work between those operations -- the
// recompiled code keeps each vector register in memory and packs a normal a
// component at a time, and it leaves a sound filter's state in guest memory
// from one sample to the next.
//
// Free of the runtime, so tests/native_routines_test.cpp can run them as the
// hooks do.
#include <cstdint>
#include <cstring>

#include <x86/sse4.1.h>

namespace native
{
    // ---- guest memory --------------------------------------------------------
    inline uint16_t Load16(const uint8_t* base, uint32_t address)
    {
        uint16_t value;
        std::memcpy(&value, base + address, sizeof(value));
        return __builtin_bswap16(value);
    }
    inline uint32_t Load32(const uint8_t* base, uint32_t address)
    {
        uint32_t value;
        std::memcpy(&value, base + address, sizeof(value));
        return __builtin_bswap32(value);
    }
    inline float LoadFloat(const uint8_t* base, uint32_t address)
    {
        const uint32_t bits = Load32(base, address);
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }
    inline void StoreFloat(uint8_t* base, uint32_t address, float value)
    {
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        bits = __builtin_bswap32(bits);
        std::memcpy(base + address, &bits, sizeof(bits));
    }

    // ---- memcpy --------------------------------------------------------------
    // The title's memcpy copies upwards, so an overlapping copy has a result of
    // its own that the host's need not give: false, and nothing is done.
    inline bool Copy(uint8_t* base, uint32_t to, uint32_t from, uint32_t bytes)
    {
        const uint32_t apart = to > from ? to - from : from - to;
        if (apart < bytes || uint64_t(to) + bytes > (1ull << 32) || uint64_t(from) + bytes > (1ull << 32))
            return false;
        std::memcpy(base + to, base + from, bytes);
        return true;
    }

    // ---- skinning ------------------------------------------------------------
    // A vector register as the recompiler has it: guest word 0 in lane 3.
    inline simde__m128i LoadVector(const uint8_t* base, uint32_t address)
    {
        const simde__m128i reverse = simde_mm_set_epi8(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
        return simde_mm_shuffle_epi8(
            simde_mm_load_si128(reinterpret_cast<const simde__m128i*>(base + (address & ~0xFu))), reverse);
    }
    inline simde__m128 LoadFloats(const uint8_t* base, uint32_t address)
    {
        return simde_mm_castsi128_ps(LoadVector(base, address));
    }
    inline void StoreVector(uint8_t* base, uint32_t address, simde__m128i value)
    {
        const simde__m128i reverse = simde_mm_set_epi8(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
        simde_mm_store_si128(reinterpret_cast<simde__m128i*>(base + (address & ~0xFu)),
                             simde_mm_shuffle_epi8(value, reverse));
    }
    // vmaddfp as recompiled: two roundings, not a fused one.
    inline simde__m128 MultiplyAdd(simde__m128 a, simde__m128 b, simde__m128 c)
    {
        return simde_mm_add_ps(simde_mm_mul_ps(a, b), c);
    }
    template <int Word>
    inline simde__m128 Splat(simde__m128 v)
    {
        return simde_mm_shuffle_ps(v, v, SIMDE_MM_SHUFFLE(3 - Word, 3 - Word, 3 - Word, 3 - Word));
    }

    // vupkd3d128 of a packed normal (NORMPACKED32: 10:10:10:2), x, y and z as
    // 3.0 plus the component in the last places. w, which the routines below do
    // not use, is left at 3.0.
    inline simde__m128 UnpackNormal(uint32_t packed)
    {
        const simde__m128i up = simde_mm_mullo_epi32(simde_mm_set1_epi32(int(packed)),
                                                    simde_mm_set_epi32(1 << 22, 1 << 12, 1 << 2, 0));
        return simde_mm_castsi128_ps(simde_mm_add_epi32(simde_mm_srai_epi32(up, 22),
                                                        simde_mm_set1_epi32(0x40400000)));
    }
    // vpkd3d128 to the same: each of x, y and z saturated to +-511 and w to
    // 0..3; a NaN is -512, or 0 for w.
    inline uint32_t PackNormal(simde__m128 v)
    {
        const simde__m128i bits = simde_mm_castps_si128(v);
        const simde__m128i bias = simde_mm_set1_epi32(0x40400000);
        simde__m128i n = simde_mm_max_epi32(bits, simde_mm_add_epi32(bias, simde_mm_set_epi32(-511, -511, -511, 0)));
        n = simde_mm_min_epi32(n, simde_mm_add_epi32(bias, simde_mm_set_epi32(511, 511, 511, 3)));
        n = simde_mm_sub_epi32(n, bias);
        const simde__m128i ordered = simde_mm_castps_si128(simde_mm_cmpord_ps(v, v));
        n = simde_mm_blendv_epi8(simde_mm_set_epi32(-512, -512, -512, 0), n, ordered);
        n = simde_mm_and_si128(n, simde_mm_set_epi32(0x3FF, 0x3FF, 0x3FF, 0x3));
        n = simde_mm_mullo_epi32(n, simde_mm_set_epi32(1, 1 << 10, 1 << 20, 1 << 30));
        n = simde_mm_or_si128(n, simde_mm_srli_si128(n, 8));
        n = simde_mm_or_si128(n, simde_mm_srli_si128(n, 4));
        return uint32_t(simde_mm_cvtsi128_si32(n));
    }
    // A bone's matrix: three axes and the origin.
    struct Bone
    {
        simde__m128 x, y, z, origin;
        Bone(const uint8_t* base, uint32_t address)
            : x(LoadFloats(base, address)), y(LoadFloats(base, address + 16)),
              z(LoadFloats(base, address + 32)), origin(LoadFloats(base, address + 48)) {}
        simde__m128 Point(simde__m128 p) const
        {
            return MultiplyAdd(Splat<0>(p), x, MultiplyAdd(Splat<1>(p), y, MultiplyAdd(z, Splat<2>(p), origin)));
        }
        simde__m128 Direction(simde__m128 d) const
        {
            return MultiplyAdd(Splat<0>(d), x, MultiplyAdd(Splat<1>(d), y, simde_mm_mul_ps(Splat<2>(d), z)));
        }
    };

    // The constants the routines read, by guest address.
    struct SkinConstants
    {
        uint32_t unpackScale, unpackBias;   // from a packed normal's 3.0 + n to -1..1
        uint32_t packScale, packBias;       // and back
        uint32_t withW;                     // a vperm: x, y and z of one, the last word of the other
        uint32_t one, zero, widen;          // blended only: 1.0, 0 and the vperm that widens a weight
    };
    // Whether the two permutations are the ones Skin has instead of them. The
    // title keeps them in variables that it fills as it starts.
    inline bool SkinConstantsHold(const uint8_t* base, const SkinConstants& at, bool blended)
    {
        if (Load32(base, at.withW) != 0x00010203 || Load32(base, at.withW + 4) != 0x04050607
            || Load32(base, at.withW + 8) != 0x08090A0B || Load32(base, at.withW + 12) != 0x1C1D1E1F)
            return false;
        if (!blended) return true;
        for (uint32_t word = 0; word < 12; word += 4)
            if (Load32(base, at.widen + word) != 0x10100001) return false;
        return !(Load32(base, at.zero) | Load32(base, at.zero + 4) | Load32(base, at.zero + 8)
                 | Load32(base, at.zero + 12));
    }

    // Vertices of 32 bytes: position and w, two words kept, tangent, normal.
    // `bones` has an offset into `matrices` for each, or with Blended two and
    // the second's weight in 65536ths: the second moves the position only.
    // Not inlined: the caller sets the FPU to flush denormals before it.
    template <bool Blended>
    __attribute__((noinline)) void Skin(uint8_t* base, const SkinConstants& at, uint32_t vertices, uint32_t bones,
                                        uint32_t matrices, uint32_t count, uint32_t out)
    {
        const simde__m128 unpackScale = LoadFloats(base, at.unpackScale), unpackBias = LoadFloats(base, at.unpackBias);
        const simde__m128 packScale = LoadFloats(base, at.packScale), packBias = LoadFloats(base, at.packBias);
        const simde__m128 one = Blended ? LoadFloats(base, at.one) : simde_mm_setzero_ps();
        for (; count; count--, vertices += 32, bones += Blended ? 6 : 2, out += 32)
        {
            const simde__m128 position = LoadFloats(base, vertices);
            simde__m128i rest = LoadVector(base, vertices + 16);
            const Bone bone(base, matrices + Load16(base, bones));
            simde__m128 moved = bone.Point(position);
            const simde__m128 normal = bone.Direction(MultiplyAdd(
                UnpackNormal(uint32_t(simde_mm_cvtsi128_si32(rest))), unpackScale, unpackBias));
            const simde__m128 tangent = bone.Direction(MultiplyAdd(
                UnpackNormal(uint32_t(simde_mm_extract_epi32(rest, 1))), unpackScale, unpackBias));
            rest = simde_mm_insert_epi32(rest, int(PackNormal(MultiplyAdd(tangent, packScale, packBias))), 1);
            rest = simde_mm_insert_epi32(rest, int(PackNormal(MultiplyAdd(normal, packScale, packBias))), 0);
            if constexpr (Blended)
            {
                const Bone second(base, matrices + Load16(base, bones + 2));
                const simde__m128 weight = simde_mm_set1_ps(float(Load16(base, bones + 4)) * (1.0f / 65536));
                moved = MultiplyAdd(simde_mm_sub_ps(one, weight), moved,
                                    simde_mm_mul_ps(second.Point(position), weight));
            }
            StoreVector(base, out + 16, rest);
            StoreVector(base, out, simde_mm_castps_si128(simde_mm_blend_ps(moved, position, 1)));
        }
    }

    // ---- a sound's equaliser ---------------------------------------------------
    // Two sets of three biquad filters over blocks of 256 samples, one block a
    // channel, faded from one set to the other. The recompiled code calls a
    // function for each sample and set.
    //
    // The object: the fade at +16, then the sets, 216 bytes each, of three
    // filters of 72: whether it is on (a byte, +16), five numbers (+20) and
    // four rows of state, a float for each of two channels (+40).
    inline constexpr uint32_t kEqualiserSamples = 256, kEqualiserChannels = 2, kEqualiserBytes = 20 + 2 * 216;

    // A filter on one channel. Each double holds a float.
    struct Biquad
    {
        double b0, b1, b2, a1, a2;
        double x1, x2, y1, y2;
        uint32_t state;

        void Load(const uint8_t* base, uint32_t filter, uint32_t channel)
        {
            b0 = LoadFloat(base, filter + 20); b1 = LoadFloat(base, filter + 24); b2 = LoadFloat(base, filter + 28);
            a1 = LoadFloat(base, filter + 32); a2 = LoadFloat(base, filter + 36);
            state = filter + 40 + channel * 4;
            x1 = LoadFloat(base, state); x2 = LoadFloat(base, state + 8);
            y1 = LoadFloat(base, state + 16); y2 = LoadFloat(base, state + 24);
        }
        void Store(uint8_t* base) const
        {
            StoreFloat(base, state, float(x1)); StoreFloat(base, state + 8, float(x2));
            StoreFloat(base, state + 16, float(y1)); StoreFloat(base, state + 24, float(y2));
        }
        // fmuls, two fmadds, two fnmsubs: computed in double, each result
        // rounded to a float.
        double Step(double x)
        {
            double y = double(float(b0 * x));
            y = double(float(b2 * x2 + y));
            y = double(float(x1 * b1 + y));
            y = double(float(-(a1 * y1 - y)));
            y = double(float(-(a2 * y2 - y)));
            x2 = x1; x1 = x;
            y2 = y1; y1 = y;
            return y;
        }
    };

    template <int Filters>
    void RunFilters(uint8_t* base, const Biquad* loaded, const float* in, double gain, float* out)
    {
        Biquad filter[Filters];   // a copy no store can reach, so it stays in registers
        for (int i = 0; i < Filters; i++) filter[i] = loaded[i];
        for (uint32_t s = 0; s < kEqualiserSamples; s++)
        {
            double y = double(float(double(in[s]) * gain));
            for (int i = 0; i < Filters; i++) y = filter[i].Step(y);
            out[s] = float(y);
        }
        for (int i = 0; i < Filters; i++) filter[i].Store(base);
    }

    // One set's part of a channel's block.
    inline void RunSet(uint8_t* base, uint32_t set, uint32_t channel, const float* in, float gain, float* out)
    {
        Biquad on[3];
        int count = 0;
        for (uint32_t i = 0; i < 3; i++)
            if (base[set + i * 72 + 16]) on[count++].Load(base, set + i * 72, channel);
        switch (count)
        {
        case 0: for (uint32_t s = 0; s < kEqualiserSamples; s++) out[s] = in[s] * gain; break;
        case 1: RunFilters<1>(base, on, in, gain, out); break;
        case 2: RunFilters<2>(base, on, in, gain, out); break;
        case 3: RunFilters<3>(base, on, in, gain, out); break;
        }
    }

    // `silence` is the gain below which a set is not run and adds nothing.
    // Not inlined: the caller sets the FPU to keep denormals before it.
    __attribute__((noinline)) inline void Equalise(uint8_t* base, uint32_t equaliser, uint32_t samples,
                                                   uint32_t channels, float silence)
    {
        for (uint32_t channel = 0; channel < channels; channel++, samples += kEqualiserSamples * 4)
        {
            float in[kEqualiserSamples], first[kEqualiserSamples] = {}, second[kEqualiserSamples] = {};
            for (uint32_t s = 0; s < kEqualiserSamples; s++) in[s] = LoadFloat(base, samples + s * 4);
            const float fade = LoadFloat(base, equaliser + 16);
            const float rest = 1.0f - fade;
            if (!(rest < silence)) RunSet(base, equaliser + 20 + 216, channel, in, rest, second);
            if (!(fade < silence)) RunSet(base, equaliser + 20, channel, in, fade, first);
            for (uint32_t s = 0; s < kEqualiserSamples; s++)
                StoreFloat(base, samples + s * 4, second[s] + first[s]);
        }
    }
}
