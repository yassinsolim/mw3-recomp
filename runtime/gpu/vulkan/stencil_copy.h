#pragma once
// A depth resolve's copy read for its stencil (renderer_resolve.cpp's
// CopyStencilOut, the fetch in renderer_draw.cpp).
//
// The console's resolve of a depth surface leaves a texture of the surface's
// 32 bits a sample, depth << 8 | stencil. Fetched as 24_8 that is the depth,
// which the titles' soft particles and depth of field read; fetched as
// 8_8_8_8 it is four bytes, the depth's in alpha, red and green and the
// stencil in blue. Advanced Warfare draws the outline round a marked figure
// from it (HudOutlineEnable, r_hudOutlineEnable: the hostage breach of
// Traffic, where a figure the reticle is on is cyan and a tagged one red).
// The figure's draws put its colour's number, one to seven, in the stencil's
// top three bits; the title resolves the scene's depth as it does every
// frame, and a quarter-size pass fetches that copy as 8_8_8_8 and turns
// floor(blue * 255 / 32) into the colour, which a blur and a blend then put
// round the figure.
//
// A copy here is a depth image sampled through a depth-only view, and a view
// of the stencil aspect cannot stand in for a colour texture (it is an
// integer one). So the stencil goes out a second time, into a colour image
// the 8_8_8_8 fetch is given: only while the title fetches the copy so, which
// it does in the frames that draw an outline and no others, because the
// resolve comes before the fetch that says so and a copy made for every
// frame's resolve would be made for nothing in all the rest of the game.
//
// Black Ops II's lighting, depth of field and last pass read the stencil's
// blue too, one of them in every frame of play, so there the copy was made in
// every frame: 1.3 ms of an Adreno 650's 18 a frame in the campaign's first
// level, 54.8 frames a second for 56.4 (a Flip 2 under Turnip, three runs
// against three), and no difference found in the picture. It is left out
// there (On), and its fetch reads the depth's view.
//
// Nothing here knows of Vulkan: the frame counts are the renderer's.

#include <cstdint>

namespace vk::stencilcopy
{
    // gpu::TextureFetch::Format() of 8_8_8_8.
    inline constexpr uint32_t k8888 = 6;
    // No frame: a destination never fetched for its bytes, an image never filled.
    inline constexpr uint64_t kNever = UINT64_MAX;
    // How many frames after such a fetch the depth resolves there go on
    // copying the stencil out. The title fetches in every frame that draws an
    // outline, so one would do; a few more keep the image through a frame
    // that came without the fetch.
    inline constexpr uint64_t kFrames = 4;

    // A fetch that reads a copy for the surface's bytes: a depth's copy, as 8_8_8_8.
    constexpr bool ReadsBytes(bool depthCopy, uint32_t fetchFormat)
    {
        return depthCopy && fetchFormat == k8888;
    }

#if defined(BO2_TITLE)
    inline constexpr bool kByDefault = false;
#else
    inline constexpr bool kByDefault = true;
#endif
    // Whether such a fetch gets the stencil at all: `asked` is
    // MW2_STENCIL_COPY, -1 unset, which decides either way.
    constexpr bool On(bool byDefault, int asked)
    {
        return asked >= 0 ? asked != 0 : byDefault;
    }

    // Whether a depth resolve in `frame` copies its stencil out as well: the
    // destination's copy was last fetched for its bytes in `fetched`.
    constexpr bool Copies(uint64_t frame, uint64_t fetched)
    {
        return fetched != kNever && frame >= fetched && frame - fetched <= kFrames;
    }

    // Whether a fetch in `frame` is given the stencil's image, which was last
    // filled in `filled`: only this frame's. An older one holds the stencil of
    // the frame it was filled in, an outline where the figure stood then; the
    // fetch reads the depth's view instead, as it did before there was one.
    constexpr bool Reads(uint64_t frame, uint64_t filled)
    {
        return filled != kNever && filled == frame;
    }

    // What the console's texture holds for a sample, and the blue a fetch of
    // it as 8_8_8_8 returns: the stencil over 255, which is what the colour
    // image's one channel holds too.
    constexpr uint32_t Texel(uint32_t depth24, uint32_t stencil)
    {
        return (depth24 & 0xFFFFFFu) << 8 | (stencil & 0xFFu);
    }
    constexpr float Blue(uint32_t texel)
    {
        return float(texel & 0xFFu) / 255.0f;
    }
}
