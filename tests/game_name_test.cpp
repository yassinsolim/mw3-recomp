// The name a build gives its window (runtime/game_name.h), built once a game with
// the defines CMakeLists.txt gives that game: a game that is built as another is
// must not go by the other's name.
#include "game_name.h"

#include <cstdio>
#include <cstring>

int main()
{
    if (std::strcmp(kGameName, EXPECTED_NAME) == 0) return 0;
    std::fprintf(stderr, "this build calls itself \"%s\", not \"%s\"\n", kGameName, EXPECTED_NAME);
    return 1;
}
