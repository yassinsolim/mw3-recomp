// Where a film and the bars beside it go on a frame wider than the film
// (runtime/render_size.h, FilmStretched and FilmPicture): Modern Warfare 2's
// Ultrawide picture, over which the title itself pulls a film out to the sides.
#include "render_size.h"

#include <cmath>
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

    std::string Name(float width, float height)
    {
        return std::to_string(int(width)) + "x" + std::to_string(int(height));
    }

    // The three pictures of a frame the title would stretch a film over: the
    // bars and the film cover the frame once, edge to edge, and the film has
    // its own shape to within the pixel the bars are rounded by.
    void Whole(float width, float height, float pixelAspect, float bar, float film)
    {
        const std::string name = Name(width, height);
        Check(render::FilmStretched(width, height, pixelAspect), name + " is wider than a film");
        const render::Place left = render::FilmPicture(0, width, height, pixelAspect);
        const render::Place right = render::FilmPicture(1, width, height, pixelAspect);
        const render::Place middle = render::FilmPicture(2, width, height, pixelAspect);
        Check(left.x == 0.0f && left.width == bar, name + ": the left bar is " + std::to_string(left.width) + " wide, wanted " +
                                                       std::to_string(bar));
        Check(right.width == bar && right.x + right.width == width, name + ": the right bar ends at the frame's edge");
        Check(middle.x == bar && middle.width == film && middle.x + middle.width == right.x,
              name + ": the film is " + std::to_string(middle.width) + " wide from " + std::to_string(middle.x) + ", wanted " +
                  std::to_string(film) + " from " + std::to_string(bar));
        for (const render::Place& place : { left, right, middle })
            Check(place.y == 0.0f && place.height == height, name + ": each picture is as tall as the frame");
        const float shape = middle.width * pixelAspect / middle.height;
        Check(shape >= render::kConsoleAspect - 0.0001f && shape < render::kConsoleAspect + 2.0f * pixelAspect / height,
              name + ": the film's shape is " + std::to_string(shape));
    }
}

int main()
{
    // The frames the app asks for (PictureShape.kt): 20:9 and 21:9, a full chip and a small one.
    Whole(1280.0f, 576.0f, 1.0f, 128.0f, 1024.0f);
    Whole(1280.0f, 548.0f, 1.0f, 152.0f, 976.0f);
    Whole(960.0f, 432.0f, 1.0f, 96.0f, 768.0f);
    Whole(960.0f, 412.0f, 1.0f, 113.0f, 734.0f);
    // A frame of pixels twice as wide as tall: the same picture in half the columns.
    Whole(640.0f, 576.0f, 2.0f, 64.0f, 512.0f);

    // The console's frame, a narrower one and one a pixel off are the title's own to place.
    const float kept[][2] = { { 1280, 720 }, { 1920, 1080 }, { 960, 540 }, { 1024, 576 }, { 832, 468 }, { 1024, 768 },
                              { 640, 480 }, { 1281, 720 }, { 1280, 719 } };
    for (const auto& frame : kept)
        Check(!render::FilmStretched(frame[0], frame[1], 1.0f), Name(frame[0], frame[1]) + " is left to the title");
    Check(!render::FilmStretched(1280.0f, 0.0f, 1.0f) && !render::FilmStretched(1280.0f, 576.0f, 0.0f),
          "a frame with no height or no pixel aspect is left to the title");

    // Every frame wider than that, by whole pixels: no gap and no overlap.
    for (uint32_t height = 240; height <= 1440; height += 7)
        for (uint32_t width = height * 16 / 9 + 2; width <= height * 3; width += 13)
        {
            if (!render::FilmStretched(float(width), float(height), 1.0f)) continue;
            const render::Place left = render::FilmPicture(0, float(width), float(height), 1.0f);
            const render::Place right = render::FilmPicture(1, float(width), float(height), 1.0f);
            const render::Place middle = render::FilmPicture(2, float(width), float(height), 1.0f);
            const bool whole = left.width >= 1.0f && left.width == std::floor(left.width) && left.width == right.width &&
                               middle.x == left.width && middle.x + middle.width == right.x &&
                               right.x + right.width == float(width) && middle.width >= float(height) * 16.0f / 9.0f - 0.01f &&
                               middle.width < float(height) * 16.0f / 9.0f + 2.0f;
            if (!whole)
            {
                Check(false, Name(float(width), float(height)) + ": bars " + std::to_string(left.width) + " and film " +
                                 std::to_string(middle.width));
                break;
            }
        }

    if (g_failures) std::printf("%d failures\n", g_failures);
    else std::printf("film places: ok\n");
    return g_failures ? 1 : 0;
}
