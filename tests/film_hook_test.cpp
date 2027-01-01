// A film's hooks (runtime/render_size.cpp) of Modern Warfare 2's and 3's executables
// that have them (their blocks of runtime/title.h), against a stand-in for
// the title's function that draws a film over the frame, which does what the
// title's is read to do: two black bars above and below the film, as tall as
// the frame leaves a 16:9 film (nothing on a frame wider than it), and then
// the film over the frame's whole width, each a call of R_DrawStretchPic.
//
//   on a frame wider than a film (the Ultrawide picture) the three pictures
//   arrive as a bar at the left, a bar at the right and the film between
//   them at 16:9, in whole pixels that fill the frame, each with the
//   material, the colour and the texture coordinates the title asked for;
//   the bars alone (the letterbox fading out after a film) are the
//   title's own, bars of no height: nothing is put at the sides;
//   a picture drawn after a film is the title's own, and a loading screen
//   still covers the frame;
//   on the console's frame, on one of its shape and on a 4:3 frame the
//   title's three pictures arrive as it asked for them, and on the console's
//   frame so does anything the vidConfig says.
//
// MW2_RENDER is read once in a process, so each frame is a run of this
// program with the frame as its argument; with none it runs them all. The
// guest's memory is reserved here and only the pages the hooks touch have
// memory behind them. No game code or data is involved.
#include <ppc_recomp_shared.h>
#include "title.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

// The film's function and what it draws with, as they were read in each
// executable's recompiled code (the campaign's update has the disc's).
#if defined(MW3_TITLE) && defined(MW3_TITLE_MP)
static_assert(GUEST_ADDR(T_R_Cinematic_DrawLetterboxed) == 0x823E1D40u);
static_assert(GUEST_ADDR(T_R_DrawStretchPic) == 0x8240D250u);
static_assert(T_DATA_VidConfig == 0x83C789C0u);
#elif defined(MW3_TITLE)
static_assert(GUEST_ADDR(T_R_Cinematic_DrawLetterboxed) == 0x823BE740u);
static_assert(GUEST_ADDR(T_R_DrawStretchPic) == 0x823E9C90u);
static_assert(T_DATA_VidConfig == 0x8402DDC0u);
#elif defined(MW2_TITLE_MP)
static_assert(GUEST_ADDR(T_R_Cinematic_DrawLetterboxed) == 0x823DA218u);
static_assert(GUEST_ADDR(T_R_DrawStretchPic) == 0x823C5CD0u);
static_assert(T_DATA_VidConfig == 0x83AE0C28u);
#else
static_assert(GUEST_ADDR(T_R_Cinematic_DrawLetterboxed) == 0x8238D848u);
static_assert(GUEST_ADDR(T_R_DrawStretchPic) == 0x823915B0u);
static_assert(T_DATA_VidConfig == 0x83C911A8u);
#endif

namespace
{
    // The vidConfig's fields the title's function reads, and where
    // R_DrawStretchPic's caller leaves the colour and the material
    constexpr uint32_t kAspect = 28, kFrameWidth = 8, kFrameHeight = 12, kFramePixelAspect = 36;
    constexpr uint32_t kColourParameter = 84, kMaterialParameter = 92;
    // Where the test keeps the caller's frame, a colour and three materials:
    // the bars' and the film's (no image loaded from a file) and a loading
    // screen's (one image, loaded from a file)
    constexpr uint32_t kStack = 0x70010000u, kColour = 0x40000000u;
    constexpr uint32_t kBars = 0x40001000u, kFilm = 0x40002000u, kScreen = 0x40003000u;
    constexpr uint32_t kScreenTextures = 0x40004000u, kScreenImage = 0x40005000u;
    // A Material's count of textures and their table: Modern Warfare 3's is 4
    // bytes longer ahead of them
#ifdef MW3_TITLE
    constexpr uint32_t kTextureCount = 61, kTextureTable = 72;
#else
    constexpr uint32_t kTextureCount = 57, kTextureTable = 68;
#endif

    struct Picture
    {
        float x, y, width, height, s0, t0, s1, t1;
        uint32_t material;
        float alpha;
        bool operator==(const Picture&) const = default;
    };

    uint8_t* g_base;
    std::vector<Picture> g_asked, g_drawn;

    void Commit(uint32_t address, uint32_t size)
    {
        const uint32_t from = address & ~0xFFFFu;
        const uint32_t bytes = ((address + size + 0xFFFFu) & ~0xFFFFu) - from;
#ifdef _WIN32
        assert(VirtualAlloc(g_base + from, bytes, MEM_COMMIT, PAGE_READWRITE));
#else
        (void)from; (void)bytes;    // the whole space is mapped without reserve
#endif
    }

    float Real(uint32_t address)
    {
        const uint32_t bits = PpcLoad32(g_base, address);
        float value;
        std::memcpy(&value, &bits, 4);
        return value;
    }

    void Store(uint32_t address, float value)
    {
        uint32_t bits;
        std::memcpy(&bits, &value, 4);
        PpcStore32(g_base, address, bits);
    }
}

PPC_FUNC(GUEST_FUNC(T_R_SetVidConfig));
PPC_FUNC(GUEST_FUNC(T_R_Cinematic_DrawLetterboxed));
PPC_FUNC(GUEST_FUNC(T_R_DrawStretchPic));

// The title's functions the file's other hooks are of, which no check here
// calls for more than the vidConfig's shape.
PPC_FUNC_IMPL(GUEST_ORIG(T_R_VideoSizes)) { (void)ctx; (void)base; }
PPC_FUNC_IMPL(GUEST_ORIG(T_R_SetVidConfig)) { (void)ctx; (void)base; }
PPC_FUNC_IMPL(GUEST_ORIG(T_UI_EvaluateStatement)) { (void)ctx; (void)base; }

// R_DrawStretchPic(x, y, width, height, s0, t0, s1, t1, colour, material):
// what reached the title.
PPC_FUNC_IMPL(GUEST_ORIG(T_R_DrawStretchPic))
{
    const uint32_t colour = PpcLoad32(base, ctx.r1.u32 + kColourParameter);
    g_drawn.push_back({ float(ctx.f1.f64), float(ctx.f2.f64), float(ctx.f3.f64), float(ctx.f4.f64),
                        float(ctx.f5.f64), float(ctx.f6.f64), float(ctx.f7.f64), float(ctx.f8.f64),
                        PpcLoad32(base, ctx.r1.u32 + kMaterialParameter), Real(colour + 12) });
}

namespace
{
    // A call of R_DrawStretchPic as the title makes one: every argument set
    // again before it.
    void Ask(PPCContext& ctx, const Picture& picture)
    {
        g_asked.push_back(picture);
        ctx.f1.f64 = picture.x;
        ctx.f2.f64 = picture.y;
        ctx.f3.f64 = picture.width;
        ctx.f4.f64 = picture.height;
        ctx.f5.f64 = picture.s0;
        ctx.f6.f64 = picture.t0;
        ctx.f7.f64 = picture.s1;
        ctx.f8.f64 = picture.t1;
        Store(kColour + 12, picture.alpha);
        PpcStore32(g_base, ctx.r1.u32 + kColourParameter, kColour);
        PpcStore32(g_base, ctx.r1.u32 + kMaterialParameter, picture.material);
        GUEST_FUNC(T_R_DrawStretchPic)(ctx, g_base);
    }
}

// The title's: (film, alpha). The film is as tall as its 16:9 makes it on the
// frame's width and no taller than the frame; the bars share what is left.
PPC_FUNC_IMPL(GUEST_ORIG(T_R_Cinematic_DrawLetterboxed))
{
    const bool film = (ctx.r3.u32 & 0xFF) != 0;
    const float alpha = float(ctx.f1.f64);
    const float width = float(PpcLoad32(base, T_DATA_VidConfig + kFrameWidth));
    const float height = float(PpcLoad32(base, T_DATA_VidConfig + kFrameHeight));
    float filmHeight = Real(T_DATA_VidConfig + kFramePixelAspect) * width * 0.5625f;
    if (filmHeight > height) filmHeight = height;
    const float bar = (height - filmHeight) * 0.5f;
    Ask(ctx, { 0.0f, 0.0f, width, bar, 0.0f, 0.0f, 1.0f, 1.0f, kBars, alpha });
    Ask(ctx, { 0.0f, height - bar, width, bar, 0.0f, 0.0f, 1.0f, 1.0f, kBars, alpha });
    if (film) Ask(ctx, { 0.0f, bar, width, filmHeight, 0.0f, 0.0f, 1.0f, 1.0f, kFilm, 1.0f });
}

namespace
{
    struct Frame
    {
        const char* name;       // MW2_RENDER's value, or "console" for none
        uint32_t width, height;
        uint32_t bar;           // each side's, where the frame is wider than a film; else 0
    };

    constexpr Frame kFrames[] = {
        { "console", 1280, 720, 0 },
        { "1280x576", 1280, 576, 128 },     // 20:9
        { "1280x548", 1280, 548, 152 },     // 21:9
        { "960x432", 960, 432, 96 },        // a small graphics chip's
        { "960x412", 960, 412, 113 },
        { "960x540", 960, 540, 0 },         // the console's shape
        { "1024x768", 1024, 768, 0 },       // 4:3: the title's own bars, above and below
    };

    void SetFrame(PPCContext& ctx, uint32_t width, uint32_t height)
    {
        // A scene of another shape than the frame, so that its pixels' shape
        // is not the frame's.
        PpcStore32(g_base, T_DATA_VidConfig + 0, width - 256);
        PpcStore32(g_base, T_DATA_VidConfig + 4, height);
        PpcStore32(g_base, T_DATA_VidConfig + kFrameWidth, width);
        PpcStore32(g_base, T_DATA_VidConfig + kFrameHeight, height);
        // What the title works out for a frame of the TV's shape; the hook
        // makes it the frame's own on another frame than the console's.
        Store(T_DATA_VidConfig + 28, 16.0f / 9.0f);
        Store(T_DATA_VidConfig + 32, 1.0f);
        Store(T_DATA_VidConfig + kFramePixelAspect, 1.0f);
        GUEST_FUNC(T_R_SetVidConfig)(ctx, g_base);
    }

    void Film(PPCContext& ctx, uint32_t flags, float alpha)
    {
        g_asked.clear();
        g_drawn.clear();
        ctx.r3.u32 = flags;
        ctx.f1.f64 = alpha;
        GUEST_FUNC(T_R_Cinematic_DrawLetterboxed)(ctx, g_base);
    }

    int Run(const Frame& frame)
    {
#ifdef _WIN32
        _putenv("MW2_SMALL_GPU=");
        _putenv("MW2_PICTURE_43=");
        _putenv((std::string("MW2_RENDER=") + (frame.bar || frame.width != 1280 ? frame.name : "")).c_str());
        g_base = static_cast<uint8_t*>(VirtualAlloc(nullptr, 1ull << 32, MEM_RESERVE, PAGE_READWRITE));
#else
        unsetenv("MW2_SMALL_GPU");
        unsetenv("MW2_PICTURE_43");
        if (frame.bar || frame.width != 1280) setenv("MW2_RENDER", frame.name, 1);
        else unsetenv("MW2_RENDER");
        g_base = static_cast<uint8_t*>(mmap(nullptr, 1ull << 32, PROT_READ | PROT_WRITE,
                                            MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
#endif
        assert(g_base && g_base != reinterpret_cast<uint8_t*>(-1));
        Commit(T_DATA_VidConfig, 64);
        Commit(kStack, 256);
        Commit(kColour, 16);
        Commit(kBars, 128);
        Commit(kFilm, 128);
        Commit(kScreen, 128);
        Commit(kScreenTextures, 16);
        Commit(kScreenImage, 64);
        // The loading screen's material: one texture, its image loaded from a file.
        g_base[kScreen + kTextureCount] = 1;
        PpcStore32(g_base, kScreen + kTextureTable, kScreenTextures);
        PpcStore32(g_base, kScreenTextures + 8, kScreenImage);
        g_base[kScreenImage + 58] = 3;

        PPCContext ctx;
        ctx.r1.u32 = kStack;
        const float width = float(frame.width), height = float(frame.height);
        SetFrame(ctx, frame.width, frame.height);

        // A film: the bars at half their alpha, as in a fade, and the film.
        Film(ctx, 1, 0.5f);
        assert(g_asked.size() == 3 && g_drawn.size() == 3);
        if (frame.bar)
        {
            const float bar = float(frame.bar);
            assert((g_drawn[0] == Picture { 0.0f, 0.0f, bar, height, 0.0f, 0.0f, 1.0f, 1.0f, kBars, 0.5f }));
            assert((g_drawn[1] == Picture { width - bar, 0.0f, bar, height, 0.0f, 0.0f, 1.0f, 1.0f, kBars, 0.5f }));
            assert((g_drawn[2] == Picture { bar, 0.0f, width - 2.0f * bar, height, 0.0f, 0.0f, 1.0f, 1.0f, kFilm, 1.0f }));
            // The film is 16:9 to within the pixels its bars are rounded by.
            assert(std::fabs(g_drawn[2].width - height * 16.0f / 9.0f) < 2.0f);
        }
        else
            assert(g_drawn == g_asked);

        // The bars alone: a flag whose low byte is clear draws no film, and
        // the title's own two bars are not moved, on any frame: on an
        // Ultrawide one they have no height, and no black shows at the
        // sides while the letterbox fades out over the scene.
        Film(ctx, 0x100, 0.25f);
        assert(g_asked.size() == 2 && g_drawn.size() == 2);
        assert(g_drawn == g_asked);
        if (frame.bar)
            for (const Picture& drawn : g_drawn)
                assert(drawn.height == 0.0f && drawn.alpha == 0.25f);

        // What the title draws after a film, whether three pictures were
        // drawn in it or two, is its own: a picture of the HUD, one over the
        // whole frame that is no loading screen, and a loading screen, which
        // covers a frame of another shape as it did (its coordinates are cut,
        // its place is not).
        for (const uint32_t flags : { 1u, 0u })
        {
            Film(ctx, flags, 1.0f);
            g_asked.clear();
            g_drawn.clear();
            Ask(ctx, { 100.0f, 50.0f, 64.0f, 32.0f, 0.25f, 0.5f, 0.75f, 1.0f, kBars, 1.0f });
            Ask(ctx, { 0.0f, 0.0f, width, height, 0.0f, 0.0f, 1.0f, 1.0f, kFilm, 1.0f });
            assert(g_drawn == g_asked);
            Ask(ctx, { 0.0f, 0.0f, width, height, 0.0f, 0.0f, 1.0f, 1.0f, kScreen, 1.0f });
            const Picture& screen = g_drawn.back();
            assert(screen.x == 0.0f && screen.y == 0.0f && screen.width == width && screen.height == height);
            assert(screen.material == kScreen);
            const float shape = width / height * 9.0f / 16.0f;      // the frame's against 16:9
            const float across = frame.bar || shape >= 1.0f || frame.width == 1280 ? 1.0f : shape;
            const float down = frame.bar ? 1.0f / shape : 1.0f;
            assert(std::fabs(screen.s0 - (0.5f - 0.5f * across)) < 1e-5f && std::fabs(screen.s1 - (0.5f + 0.5f * across)) < 1e-5f);
            assert(std::fabs(screen.t0 - (0.5f - 0.5f * down)) < 1e-5f && std::fabs(screen.t1 - (0.5f + 0.5f * down)) < 1e-5f);
        }

        // On the console's frame nothing is the hooks' to move, whatever the
        // vidConfig holds: a 1280x576 one at 20:9 would have a film placed
        // with bars and a covering loading screen cut. (The film hook's own
        // test of the frame is only a saving: R_DrawStretchPic tests it again
        // before it uses what the hook left, so dropping that one alone cannot
        // be seen; dropping this test of R_DrawStretchPic, or both, can.)
        if (!frame.bar && frame.width == 1280)
        {
            PpcStore32(g_base, T_DATA_VidConfig + kFrameHeight, 576);
            Store(T_DATA_VidConfig + kAspect, 20.0f / 9.0f);
            Film(ctx, 1, 1.0f);
            assert(g_drawn.size() == 3 && g_drawn == g_asked);
            Ask(ctx, { 0.0f, 0.0f, 1280.0f, 576.0f, 0.0f, 0.0f, 1.0f, 1.0f, kScreen, 1.0f });
            assert(g_drawn == g_asked);
        }
        return 0;
    }
}

int main(int argc, char** argv)
{
    if (argc > 1)
    {
        for (const Frame& frame : kFrames)
            if (!std::strcmp(argv[1], frame.name)) return Run(frame);
        std::printf("film-hook: no frame %s\n", argv[1]);
        return 2;
    }
    int failed = 0;
    for (const Frame& frame : kFrames)
    {
        const std::string command = std::string("\"") + argv[0] + "\" " + frame.name;
        if (std::system(command.c_str()) != 0)
        {
            std::printf("film-hook: the %s frame failed\n", frame.name);
            failed++;
        }
    }
    if (failed) return 1;
    std::printf("film-hook: ok (" MW2_TITLE_NAME ", %zu frames)\n", sizeof kFrames / sizeof kFrames[0]);
    return 0;
}
