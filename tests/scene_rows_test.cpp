// The size of the 3D scene the renderer takes a title to draw
// (render::kConsoleScene, runtime/render_size.h) against the size the game
// itself draws, which tests/CMakeLists.txt gives as TITLE_SCENE_COLUMNS and
// TITLE_SCENE_ROWS beside the title's definitions. It matters for a title that
// cannot be told its sizes (Black Ops, Black Ops II): the renderer draws a
// share of what it takes the scene to be (scene_share::Part), takes the game's
// viewport and scissor to that part by the share (renderer_scene.cpp,
// ToDrawnScene) and stretches the part back over the game's rectangle
// (SceneBlit, scene_share::PartSpan). Where the game's scene is taller than the
// renderer's, its last rows are drawn below the part and never read.
#include "render_size.h"
#include "scene_share.h"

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

    // The rows (or columns) of the game's picture left below the last one a
    // resolve of the whole scene reads, in rows of the part drawn: the game
    // draws `titles` of them, the renderer takes the scene to have `hosts`
    // and draws it at step `level`. One is what every title leaves, the
    // resolve's linear filter reading no further than the part's last row.
    float Left(uint32_t titles, uint32_t hosts, uint32_t level, uint32_t tile)
    {
        const uint32_t drawn = scene_share::Part(hosts, level);
        const float share = float(drawn) / float(hosts);
        const auto read = scene_share::PartSpan(0, int32_t(titles), hosts, drawn, share, tile);
        return float(titles) * share - float(read.to);
    }
}

int main()
{
    const render::Size titles{ TITLE_SCENE_COLUMNS, TITLE_SCENE_ROWS };
    const render::Size hosts = render::Scene(render::kConsoleFrame);
    const std::string title = std::to_string(titles.width) + "x" + std::to_string(titles.height);
    Check(hosts == titles, "the renderer's scene under the console's frame is " + std::to_string(hosts.width) + "x" +
                               std::to_string(hosts.height) + ", the game draws " + title);

    // Drawn smaller, the game's whole scene ends where the part read ends.
    for (uint32_t level = 1; level < scene_share::kLevels; level++)
    {
        const std::string at = " of the " + title + " scene at " + std::to_string(scene_share::Percent(level)) + "%";
        const float rows = Left(titles.height, hosts.height, level, scene_share::kTileRows);
        const float columns = Left(titles.width, hosts.width, level, scene_share::kTileColumns);
        Check(rows > 0.0f && rows < 1.01f, std::to_string(rows) + " rows" + at + " are below the last one read");
        Check(columns > 0.0f && columns < 1.01f,
              std::to_string(columns) + " columns" + at + " are right of the last one read");
    }

    // What the measure is of: a 608-row scene taken as 600 rows is drawn into
    // 352.64 rows of a 348-row part at 58%, and the resolve reads 347.
    const float taller = Left(608, 600, 6, scene_share::kTileRows);
    Check(scene_share::Percent(6) == 58 && scene_share::Part(600, 6) == 348 && taller > 5.6f && taller < 5.7f,
          "608 rows taken as 600 leave " + std::to_string(taller) + " rows unread at 58%, wanted 5.64");
    const float same = Left(600, 600, 6, scene_share::kTileRows);
    Check(same > 0.99f && same < 1.01f, "600 rows taken as 600 leave " + std::to_string(same) + ", wanted 1");

    if (g_failures) std::printf("%d check(s) failed\n", g_failures);
    else std::printf("scene rows: the renderer's scene is the game's %s\n", title.c_str());
    return g_failures ? 1 : 0;
}
