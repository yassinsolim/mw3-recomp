#pragma once
// Where in a surface a depth resolve lands when its address is inside one an
// earlier resolve of the frame started (renderer_resolve.cpp).
//
// A title fills an atlas of shadow maps with one resolve a map, and gives each
// resolve the address of the map's own corner in the atlas rather than the
// atlas's and a rectangle. The console's textures are stored tiled, as blocks
// of 32x32 texels, block after block along a row of blocks and row of blocks
// after row of blocks; for a texel of four bytes a block is 4,096 bytes on
// end. So the address of a corner that sits on a block says both how far
// down the atlas it is and how far across.
//
// The sun's two cascades sit one under the other, 1,024 wide in a surface
// 1,024 wide, and for those the distance in bytes over a row's bytes is the
// row. World at War's spot lights have a 1,024x1,024 atlas of four 512x512
// maps, two across: the second map's address is 16 blocks on, which read as
// rows put it 16 rows down the first map instead of beside it, and the fourth
// map's, 528 blocks on, 16 rows past the end of the atlas.
//
// Nothing here knows of Vulkan.

#include <cstdint>

namespace vk::resolveplace
{
    // A texel of a depth resolve's destination (24_8 and 24_8_FLOAT) is four
    // bytes, and only for those is a block of the tiled layout one run of
    // bytes: the smaller texels' blocks are interleaved in pairs.
    inline constexpr uint32_t kTexelBytes = 4;
    inline constexpr uint32_t kBlock = 32;
    inline constexpr uint32_t kBlockBytes = kBlock * kBlock * kTexelBytes;

    struct Place
    {
        bool inside = false;
        uint32_t column = 0, row = 0;
    };

    // The corner in the surface at `base`, `bytes` long and `pitch` texels
    // wide, that a resolve to `destination` starts at; `inside` is false
    // where the address is not a block's in that surface.
    inline Place PlaceIn(uint32_t base, uint32_t bytes, uint32_t pitch, uint32_t texelBytes, uint32_t destination)
    {
        if (texelBytes != kTexelBytes || !pitch || pitch % kBlock) return {};
        if (destination <= base || destination - base >= bytes) return {};
        const uint32_t offset = destination - base;
        if (offset % kBlockBytes) return {};
        const uint32_t block = offset / kBlockBytes, across = pitch / kBlock;
        return { true, block % across * kBlock, block / across * kBlock };
    }
}
