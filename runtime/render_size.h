#pragma once
// The sizes the title draws at: its frame, which it shows -- the menus and the
// HUD are drawn into it -- and its scene, the 3D view it draws first and copies
// into the frame. The console's are a 1280x720 frame and a 1024x600 scene; a
// frame of another shape gives the picture that shape, and the title follows
// it, its menus and HUD included (render_size.cpp). MW2_RENDER=<w>x<h> is the
// frame, and the renderer draws it MW2_SCALE times wider and taller. The
// runtime and the launcher both work the sizes out here.
#include <cstdint>
#include <cstdio>
#include <optional>

#include "scene_share.h"

namespace render
{
    struct Size
    {
        uint32_t width = 0, height = 0;
        bool operator==(const Size&) const = default;
    };

    constexpr Size kConsoleFrame{ 1280, 720 };
    // Black Ops II's too: its video configuration holds an 880x720 scene in a
    // 1280x720 frame (docs/BO2-BRINGUP.md).
#if defined(BO3_TITLE) || defined(BO2_TITLE)
    // Black Ops III's scene is as tall as its frame and 880 wide.
    constexpr Size kConsoleScene{ 880, 720 };
#elif defined(BO1_TITLE)
    // Black Ops' scene is 8 rows taller: each of the three functions that
    // fill its video sizes gives a 1024x608 scene in the 1280x720 frame, and
    // its graded scene is a 1040x608 surface (docs/BO1-BRINGUP.md). The
    // renderer takes a share of these rows for the part of the scene a frame
    // draws (scene_share.h, renderer_scene.cpp): with 600 here the game's 608
    // rows went 8 rows' share past that part, and the resolve stretched the
    // part alone over all 608 (tests/scene_rows_test.cpp).
    constexpr Size kConsoleScene{ 1024, 608 };
#else
    constexpr Size kConsoleScene{ 1024, 600 };
#endif

    // The title draws into EDRAM: 2048 tiles of 80x16 samples. A surface is a
    // whole number of tiles wide, and as many rows of samples tall as its
    // pixels times its samples (a 2x surface has two rows a pixel).
    constexpr uint32_t Tiles(Size size, uint32_t samples)
    {
        return (size.width + 79) / 80 * ((size.height * samples + 15) / 16);
    }

    // The frame is drawn at 1x, its colour and its depth in EDRAM together.
    constexpr bool FrameFits(Size frame) { return 2 * Tiles(frame, 1) <= 2048; }

    // The scene is drawn at the console's 2x, colour and depth together, and
    // takes no more tiles than the console's does: what the title keeps in
    // the rest beside it is not known.
    constexpr bool SceneFits(Size scene) { return Tiles(scene, 2) <= Tiles(kConsoleScene, 2); }

    // A frame the title can be given: as large as the console's at most in
    // either direction, and no smaller than its standard-definition 640 wide,
    // a whole number of 16 pixels wide and 4 tall, and fitting EDRAM.
    constexpr bool FrameValid(Size frame)
    {
        return frame.width >= 640 && frame.height >= 360 && frame.width <= 1280 && frame.height <= 800 &&
               frame.width % 16 == 0 && frame.height % 4 == 0 && FrameFits(frame);
    }

    // The scene that goes with a frame: the console's with the console's
    // frame; else the frame itself when it fits, or the largest of its shape,
    // 16 pixels narrower at a time, that does.
    constexpr Size Scene(Size frame)
    {
        if (frame == kConsoleFrame) return kConsoleScene;
        for (uint32_t width = frame.width / 16 * 16; width >= 16; width -= 16)
        {
            const Size scene{ width, width * frame.height / frame.width / 2 * 2 };
            if (SceneFits(scene)) return scene;
        }
        return kConsoleScene;
    }

    // A scene asked for by itself (MW2_SCENE), under a frame that keeps its
    // size: no larger than the one that goes with the frame, no smaller than
    // a quarter of the console's, a whole number of 16 pixels wide and 2 tall.
    // Its shape is free: the title stretches the scene over the frame, as it
    // does the console's 1024x600 over 1280x720.
    constexpr bool SceneValid(Size scene, Size frame)
    {
        const Size most = Scene(frame);
        return scene.width >= 512 && scene.height >= 300 && scene.width <= most.width &&
               scene.height <= most.height && scene.width % 16 == 0 && scene.height % 2 == 0;
    }

    // The scene a title that keeps no frame of its own beside a scene of the
    // frame's size is given in place of that one, where the scene is drawn
    // at a share of its size (render_size.cpp, MW2_FRAME_APART): 16 pixels
    // narrower than the frame and of its shape, as near as a whole number of
    // 2 rows comes, so that the title makes the two apart and the share is
    // the scene's alone. 944x530 under a small chip's 960x540 frame: there
    // the scene's surfaces stay as wide as the frame's in EDRAM tiles (12).
    // Under another frame they may be a tile narrower (880 under 896: 11
    // against 12), and the scene is then told from the frame by its pitch.
    constexpr Size SceneApart(Size frame)
    {
        const uint32_t width = frame.width - 16;
        return { width, width * frame.height / frame.width / 2 * 2 };
    }

    // What a run is started with, as far as it decides whether such a title
    // is given the scene apart (render_size.cpp reads it from the build and
    // the environment).
    struct ApartRun
    {
        bool keepsNoFrame = false;  // the title is one that keeps no frame beside a scene of its size: Call of Duty 4
        bool asked = true;          // MW2_FRAME_APART (unset is 1)
        bool bySamples = true;      // MW2_SCENE_BY_SAMPLES (unset is 1): the scene as wide as the frame takes a share
        bool larger = false;        // MW2_SCALE above 1, which takes no share
        bool follows = false;       // the scene follows the load (MW2_SCENE_DYNAMIC, or what the device sustains)
        uint32_t share = 0;         // MW2_SCENE_SHARE's percent, 0 for none
        uint64_t ceiling = 0;       // MW2_SCENE_CEILING's percent, 0 for none
    };

    // The scene the title is given for the one asked for: the scene apart
    // where the title keeps no frame of its own, the scene asked for is the
    // frame's size and the run draws it smaller at any time
    // (scene_share::DrawsSmaller); the scene asked for everywhere else.
    inline Size SceneGiven(Size scene, Size frame, const ApartRun& run)
    {
        if (!run.keepsNoFrame || scene != frame || !run.asked || !run.bySamples || run.larger ||
            !scene_share::DrawsSmaller(run.follows, run.share, run.ceiling))
            return scene;
        return SceneApart(frame);
    }

    // The scene an Adreno 6xx under Android starts Modern Warfare 2 with
    // (render_size.cpp): two thirds of the console's pixels, its shape.
    constexpr Size kAdreno6Scene{ 832, 480 };
    // What a small graphics chip is given where nothing asks otherwise
    // (SmallGpu, render_size.cpp): three quarters of the console's frame
    // each way, and under it a scene of the frame's shape. Every pass over
    // the frame -- the title's own full-screen effects, its HUD, the copy
    // through the display's colour table and the one to the window -- is
    // 56% of the pixels, and on a Mali-G57 with one shader core each of
    // those passes is 1 to 12 ms of a frame at the console's size.
    constexpr Size kSmallFrame{ 960, 540 };
    constexpr Size kSmallScene{ 768, 432 };
    // Whether a frame is wider than 4:3. The video mode says the TV is
    // widescreen when it is, and the title takes its 4:3 layout when not, as
    // on a console set to a 4:3 TV.
    constexpr bool Widescreen(Size frame) { return frame.width * 3 > frame.height * 4; }

    // A film (the logos, a mission's loading film, a cutscene) is made for the
    // console's 16:9 screen. The title draws one as three pictures, in this
    // order: a black bar, the other black bar, the film. It works their places
    // out for a frame no wider than 16:9 alone -- the bars above and below --
    // so over a wider frame (Ultrawide) its bars have no height and the film
    // is pulled out to the frame's sides. FilmStretched is whether a frame is
    // such a one, and FilmPicture the place of each of the three pictures on
    // it: the film as tall as the frame, in its own shape, in the middle, and
    // a bar at each side. The bars are whole pixels wide, so nothing shows
    // between a bar and the film. pixelAspect is how wide a pixel of the
    // frame is for its height.
    constexpr float kConsoleAspect = 16.0f / 9.0f;

    struct Place
    {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };

    constexpr bool FilmStretched(float width, float height, float pixelAspect)
    {
        return pixelAspect > 0.0f && height >= 1.0f && width * pixelAspect - height * kConsoleAspect >= 2.0f * pixelAspect;
    }

    constexpr Place FilmPicture(uint32_t picture, float width, float height, float pixelAspect)
    {
        const float bar = float(uint32_t((width - height * kConsoleAspect / pixelAspect) * 0.5f));
        switch (picture)
        {
        case 0: return { 0.0f, 0.0f, bar, height };
        case 1: return { width - bar, 0.0f, bar, height };
        default: return { bar, 0.0f, width - 2.0f * bar, height };
        }
    }

    // Whether the player chose the 4:3 picture (MW2_PICTURE_43=1, the app's
    // Picture shape): the video mode then tells the title the TV is not
    // widescreen, as on a console set to a 4:3 TV, and the title lays its
    // menus and HUD out for 4:3 and uses its 4:3 field of view. Its frame is
    // the size it always draws at, the layout squeezed into it, and the
    // presenter shows the frame at 4:3 between black bars (Shown). The
    // runtime's.
    bool Picture43();

    // What the video mode says of the TV (video.cpp): widescreen for a frame
    // wider than 4:3, unless the 4:3 picture is chosen.
    bool VideoWidescreen();

    // The proportions a presented image of `image`'s size is shown at: its
    // own, or 4:3 for an image wider than that under the 4:3 picture.
    Size Shown(Size image);

    // "960x600"; nullopt for anything else.
    inline std::optional<Size> Parse(const char* text)
    {
        unsigned width = 0, height = 0;
        char rest = 0;
        if (!text || std::sscanf(text, "%ux%u%c", &width, &height, &rest) != 2) return std::nullopt;
        return Size{ width, height };
    }

    // The runtime's: the frame MW2_RENDER asks for, or the console's when it
    // asks for none, for one FrameValid refuses, or when this build of the
    // title cannot be given one (render_size.cpp).
    Size Frame();

    // The runtime's: the scene the title draws under that frame, MW2_SCENE's
    // when it asks for one SceneValid takes, else the one that goes with the
    // frame.
    Size SceneAsked();

    // Whether the graphics chip is a small one: as MW2_SMALL_GPU=0|1 says
    // (the app's setting), else under Android a Mali of one or two shader
    // cores by the kernel's count. The runtime's.
    bool SmallGpu();
}
