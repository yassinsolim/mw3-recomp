// A depth resolve's copy read for its stencil (runtime/gpu/vulkan/stencil_copy.h):
// which fetch reads the surface's bytes, in which frames the resolves copy the
// stencil out, which frames' image a fetch is given, and that the stencil a
// figure's draws wrote comes back out of the image's one channel as the
// number the title's outline pass makes of it. Advanced Warfare's hostage
// breach is the case: the outline round a figure the reticle is on, and
// round a tagged one, was not drawn at all, and the players could not tell
// what they had tagged (hub #569; C0437, C0503, C0573).
#include "stencil_copy.h"

#include <cmath>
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

    using namespace vk::stencilcopy;

    // The renderer's side of one frame, as renderer_resolve.cpp and
    // renderer_draw.cpp keep it: the frame the destination's copy was last
    // fetched for its bytes in, and the frame its stencil image was filled in.
    struct Destination
    {
        uint64_t fetched = kNever, filled = kNever;
        uint64_t copies = 0;

        // The frame's depth resolve, then the title's pass if it draws an
        // outline in this frame. Returns whether the pass read the stencil.
        bool Frame(uint64_t frame, bool outline)
        {
            if (Copies(frame, fetched))
            {
                filled = frame;
                copies++;
            }
            if (!outline) return false;
            const bool read = Reads(frame, filled);
            fetched = frame;
            return read;
        }
    };

    // The title's pass (pixel program C0683E1F50980AD6): the blue of the
    // 8_8_8_8 fetch times 255, rounded, and the colour's number out of its
    // top three bits.
    uint32_t ColourOf(float blue)
    {
        const float stencil = std::floor(blue * 255.0f + 0.5f);
        return uint32_t(std::floor(stencil * 0.03125f));
    }
}

int main()
{
    // Which fetch reads the bytes: a depth's copy as 8_8_8_8, and no other.
    Check(ReadsBytes(true, 6), "a depth copy fetched as 8_8_8_8 is read for its bytes");
    Check(!ReadsBytes(true, 22), "a depth copy fetched as 24_8 is read for its depth");
    Check(!ReadsBytes(true, 23), "a depth copy fetched as 24_8_FLOAT is read for its depth");
    Check(!ReadsBytes(false, 6), "a colour copy fetched as 8_8_8_8 is the colour");
    for (uint32_t format = 0; format < 64; format++)
        if (format != 6) Check(!ReadsBytes(true, format), "format " + std::to_string(format) + " reads no bytes");

    // Whether it is given them: the title's default, unless the switch is set.
    Check(On(true, -1) && !On(false, -1), "unset, the title's default decides");
    Check(!On(true, 0) && !On(false, 0), "MW2_STENCIL_COPY=0 leaves the copy out in every title");
    Check(On(true, 1) && On(false, 1), "MW2_STENCIL_COPY=1 makes it in every title");

    // When a resolve copies the stencil out.
    Check(!Copies(100, kNever), "a destination never fetched so copies no stencil");
    Check(Copies(100, 100), "a second resolve in the frame of the fetch copies it");
    for (uint64_t after = 1; after <= kFrames; after++)
        Check(Copies(100 + after, 100), std::to_string(after) + " frames after the fetch: copied");
    Check(!Copies(100 + kFrames + 1, 100), "past the last frame: not copied");
    Check(!Copies(1000000, 100), "long after: not copied");
    // A frame count that starts again (the renderer made anew) is before the fetch.
    Check(!Copies(3, 100), "a frame before the fetch copies nothing");
    Check(!Copies(0, kNever), "the first frame of all copies nothing");

    // Which image a fetch is given.
    Check(!Reads(100, kNever), "an image never filled is not read");
    Check(Reads(100, 100), "this frame's image is read");
    Check(!Reads(101, 100), "the frame before's image is not: its figure stood elsewhere");
    Check(!Reads(100, 101), "nor one of a later frame");

    // An outline for eleven frames: drawn from the second, and the copies
    // stop kFrames after the last.
    {
        Destination scene;
        uint64_t read = 0;
        for (uint64_t frame = 0; frame < 10; frame++) Check(!scene.Frame(frame, false), "no outline, nothing read");
        Check(scene.copies == 0, "no copy is made in a frame without an outline before it");
        for (uint64_t frame = 10; frame <= 20; frame++) read += scene.Frame(frame, true) ? 1 : 0;
        Check(read == 10, "the outline is drawn from its second frame on: " + std::to_string(read) + " of 11");
        for (uint64_t frame = 21; frame < 200; frame++) scene.Frame(frame, false);
        Check(scene.copies == 10 + kFrames, "the copies stop " + std::to_string(kFrames) +
                                            " frames after the last fetch: " + std::to_string(scene.copies));
        // The next outline starts as the first did: nothing of the old image is read.
        Check(!scene.Frame(200, true), "a new outline's first frame reads no image of the old one");
        Check(scene.Frame(201, true), "and its second is drawn");
    }

    // An outline that misses a frame is drawn again in the frame it comes back in.
    {
        Destination scene;
        scene.Frame(0, true);
        Check(scene.Frame(1, true), "the second frame is drawn");
        Check(!scene.Frame(2, false), "a frame without the pass");
        Check(scene.Frame(3, true), "the frame after it is drawn: the resolves went on copying");
    }

    // The texel and its blue: the stencil, whatever the depth.
    Check(Texel(0xABCDEF, 0x80) == 0xABCDEF80, "depth << 8 | stencil");
    Check(Texel(0xFFFFFFFF, 0x1FF) == 0xFFFFFFFF, "24 bits of depth and 8 of stencil");
    for (uint32_t stencil = 0; stencil < 256; stencil++)
    {
        const float blue = Blue(Texel(0x123456 * (stencil + 1), stencil));
        Check(std::floor(blue * 255.0f + 0.5f) == float(stencil),
              "stencil " + std::to_string(stencil) + " comes back out of the blue");
        Check(ColourOf(blue) == stencil >> 5, "stencil " + std::to_string(stencil) + " is colour " +
                                              std::to_string(stencil >> 5));
    }
    // The figures of the hostage breach: the reticle's (HudOutlineEnable(3):
    // the stencil's reference 0x80) and a tagged one (colour 1: 0x40), beside
    // the two bits the wall's x-ray keeps in the same stencil (reference 9).
    Check(ColourOf(Blue(Texel(0, 0x80))) == 4, "the reticle's figure is the fourth colour of seven");
    Check(ColourOf(Blue(Texel(0, 0x40))) == 2, "a tagged figure is the second");
    Check(ColourOf(Blue(Texel(0, 0x89))) == 4, "and the x-ray's bits do not change it");
    Check(ColourOf(Blue(Texel(0, 0x09))) == 0, "the x-ray alone is no outline");

    if (g_failures) std::printf("%d checks failed\n", g_failures);
    else std::printf("stencil copy: all checks passed\n");
    return g_failures ? 1 : 0;
}
