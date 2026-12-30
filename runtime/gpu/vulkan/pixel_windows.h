#pragma once
// MW2_PIXEL_WINDOWS: where the uniform blocks of a pixel program (its float
// constants, and its record's texels with MW2_PIXEL_RECORD_BLOCK) are found
// without binding set 2 again at a draw: the rules alone, with no device in
// them (tests/pixel_windows_test.cpp).
//
// Turnip answers every vkCmdBindDescriptorSets on an Adreno 6xx by throwing
// away what the chip has cached of all five descriptor sets
// (SP_UPDATE_CNTL, tu_cmd_buffer.cc), and does not wait for the draws in
// flight, whose descriptors are read through that cache. On an Adreno 650
// (Turnip 27.0.0-R2) a test program whose draws each sample images of their
// own then sampled the image of a draw before, hundreds of times a frame in
// nearly every frame, where the same set was bound again at the same offset
// before each draw, and never where it was bound once, the two forms being
// one program otherwise. A dynamic uniform block is bound so at every draw
// whose constants are others.
//
// So there the set is bound once a command buffer. Its binding
// kPixelConstants is an array of windows over the slot's share of the arena,
// each as long as a uniform block may be, and a draw says which window, and
// which row of it, in push constants.
#include <cstdint>

#include "../../env.h"
#include "bindings.h"

namespace vk::pixel_windows
{
    // What a uniform block may be long on the chips this is for, and how far
    // the next window begins after one: a block of kLongest bytes that begins
    // in a window ends in it.
    constexpr uint32_t kBytes = 64u << 10;
    constexpr uint32_t kLongest = bindings::kFloatConstants * 16;
    constexpr uint32_t kStride = kBytes - kLongest;
    constexpr uint32_t kRows = kBytes / 16;
    static_assert(bindings::kRecordTexelVertexTextures * 4 <= kLongest);

    // The windows that cover `share` bytes, and the length of the binding: a
    // share is at most what a storage buffer reaches, 128 MB under Turnip.
    constexpr uint32_t CountFor(uint32_t share) { return (share + kStride - 1) / kStride; }
    constexpr uint32_t kMostShare = 128u << 20;
    constexpr uint32_t kMost = CountFor(kMostShare);

    // Where the block at `offset` bytes into the share is.
    struct Place
    {
        uint32_t window = 0, row = 0;
    };
    constexpr Place For(uint32_t offset) { return { offset / kStride, offset % kStride / 16 }; }

    // The push constants of a draw, the pixel stage's.
    struct Push
    {
        Place constants, record;
    };
    static_assert(sizeof(Push) == 16);

    // What MW2_PIXEL_WINDOWS says: -1 unset, else 0 or 1 as every flag is
    // read (env::Flag).
    inline int Asked()
    {
        return env::Text("MW2_PIXEL_WINDOWS") ? int(env::Flag("MW2_PIXEL_WINDOWS")) : -1;
    }

    // An Adreno 6xx by the device ID Turnip gives, its chip ID: 0x06050002 is
    // an Adreno 650. A 7xx has 0x43 or 0x07 there.
    constexpr bool Adreno6(uint32_t deviceID) { return deviceID >> 24 == 6; }

    // Whether the pixel programs are built so. `able`: their constants are a
    // uniform block, and the device takes the array of them. An Adreno 6xx
    // under Turnip has it unasked, nothing else does: another driver was not
    // seen to need it, and RADV places a draw's push constants slowly.
    constexpr bool On(bool able, int asked, bool turnip, uint32_t deviceID)
    {
        return able && (asked >= 0 ? asked != 0 : turnip && Adreno6(deviceID));
    }
}
