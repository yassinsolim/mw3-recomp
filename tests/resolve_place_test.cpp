// Where in a surface a depth resolve lands when its address is inside one an
// earlier resolve of the frame started (runtime/gpu/vulkan/resolve_place.h).
// World at War's spot lights are the case: a 1,024x1,024 atlas of four
// 512x512 shadow maps, two across. The second map was written 16 rows down
// the first instead of beside it and the fourth 16 rows past the atlas's end,
// which made the renderer build the atlas's image again twice a frame
// (Dome with bots on a Flip 2: resolves to 17C04000, 17C14000, 17E04000 and
// 17E14000, the atlas fetched at 17C04000 as 1,024x1,024).
#include "resolve_place.h"

#include <cstdint>
#include <cstdio>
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

    using namespace vk::resolveplace;

    // The console's own arithmetic for where a texel of a tiled texture is
    // stored (XGAddress2DTiledOffset), written out apart from the header's so
    // that the two can disagree.
    uint32_t TiledOffset(uint32_t x, uint32_t y, uint32_t width, uint32_t texelBytes)
    {
        const uint32_t aligned = (width + 31) & ~31u;
        const uint32_t logBytes = (texelBytes >> 2) + ((texelBytes >> 1) >> (texelBytes >> 2));
        const uint32_t macro = ((x >> 5) + (y >> 5) * (aligned >> 5)) << (logBytes + 7);
        const uint32_t micro = ((x & 7) + ((y & 6) << 2)) << logBytes;
        const uint32_t offset = macro + ((micro & ~15u) << 1) + (micro & 15) +
                                ((y & 8) << (3 + logBytes)) + ((y & 1) << 4);
        return ((offset & ~511u) << 3) + ((offset & 448) << 2) + (offset & 63) +
               ((y & 16) << 7) + ((((y & 8) >> 2) + (x >> 3)) & 3) * 64;
    }

    bool At(const Place& place, uint32_t column, uint32_t row)
    {
        return place.inside && place.column == column && place.row == row;
    }
}

int main()
{
    // World at War's spot light atlas as the title's resolves name it.
    const uint32_t atlas = 0x17C04000, atlasBytes = 1024 * 1024 * 4;
    Check(At(PlaceIn(atlas, atlasBytes, 1024, 4, 0x17C14000), 512, 0), "the second map is beside the first");
    Check(At(PlaceIn(atlas, atlasBytes, 1024, 4, 0x17E04000), 0, 512), "the third is under the first");
    Check(At(PlaceIn(atlas, atlasBytes, 1024, 4, 0x17E14000), 512, 512), "the fourth is under the second");
    Check(!PlaceIn(atlas, atlasBytes, 1024, 4, atlas).inside, "the atlas's own address starts it, and is no part of it");

    // The sun's cascades, one under the other in a 1,024x2,048 surface.
    Check(At(PlaceIn(0x18004000, 1024 * 2048 * 4, 1024, 4, 0x18404000), 0, 1024),
          "the far cascade is 1,024 rows down the near one's surface");

    // Every block's corner of a surface comes back from the address the
    // console gives it, for a width that is not a power of two as well.
    for (const uint32_t pitch : { 1024u, 832u, 2048u, 32u })
    {
        const uint32_t rows = 1056, bytes = pitch * rows * 4;
        bool all = true;
        for (uint32_t y = 0; y < rows && all; y += 32)
            for (uint32_t x = 0; x < pitch && all; x += 32)
            {
                if (!x && !y) continue;
                all = At(PlaceIn(0x10000000, bytes, pitch, 4, 0x10000000 + TiledOffset(x, y, pitch, 4)), x, y);
                if (!all) std::printf("  pitch %u: the block at %u,%u\n", pitch, x, y);
            }
        Check(all, "every block of a surface " + std::to_string(pitch) + " wide is where the console stores it");
    }

    // What is not a part of the surface.
    Check(!PlaceIn(atlas, atlasBytes, 1024, 4, atlas - 0x10000).inside, "an address before the surface");
    Check(!PlaceIn(atlas, atlasBytes, 1024, 4, atlas + atlasBytes).inside, "the address just past its end");
    Check(At(PlaceIn(atlas, atlasBytes, 1024, 4, atlas + atlasBytes - 0x1000), 992, 992), "its last block");
    Check(!PlaceIn(atlas, atlasBytes, 1024, 4, atlas + 0x800).inside, "an address that is no block's");
    Check(!PlaceIn(atlas, atlasBytes, 1000, 4, atlas + 0x10000).inside, "a pitch that is not whole blocks");
    Check(!PlaceIn(atlas, atlasBytes, 0, 4, atlas + 0x10000).inside, "no pitch");
    // A two-byte texel's blocks are interleaved in pairs: the second block of
    // a row is not one block's bytes on, and this rule is not used for them.
    Check(TiledOffset(32, 0, 1024, 2) != 32 * 32 * 2, "a two-byte texel's blocks are not stored on end");
    Check(!PlaceIn(atlas, atlasBytes, 1024, 2, atlas + 0x10000).inside, "so a two-byte destination is no part");

    if (g_failures) std::printf("%d checks failed\n", g_failures);
    else std::printf("resolve place: all checks passed\n");
    return g_failures ? 1 : 0;
}
