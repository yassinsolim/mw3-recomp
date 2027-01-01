// The name of the executable in the log (MW2_TITLE_NAME, runtime/title.h):
// compiled once as each of the runtime's titles and versions and with the
// name that title is to have (tests/CMakeLists.txt), so an edit to a block of
// the table that names its executable wrongly does not build. The window's
// name is another file's (tests/game_name_test.cpp, game_name.h). Run, the
// file answers by its exit code, so that ctest lists each title.
//
// The definitions are a title's own as the top CMakeLists.txt gives them,
// made here from NAME_AS_* (a game, its multiplayer and its update): built
// from the top, this file comes with those of the title being built.
#undef MW3_TITLE
#undef COD4_TITLE
#undef AW_TITLE
#undef BO3_TITLE
#if defined(NAME_AS_MW3) || defined(NAME_AS_COD4) || defined(NAME_AS_AW) || defined(NAME_AS_BO3)
#define MW3_TITLE 1
#endif
#ifdef NAME_AS_COD4
#define COD4_TITLE 1
#endif
#ifdef NAME_AS_AW
#define AW_TITLE 1
#endif
#ifdef NAME_AS_BO3
#define BO3_TITLE 1
#endif
#undef WAW_TITLE
#undef BO1_TITLE
#undef BO2_TITLE
#undef GHOSTS_TITLE
#if defined(NAME_AS_WAW) || defined(NAME_AS_BO1) || defined(NAME_AS_BO2) || defined(NAME_AS_GHOSTS)
#undef MW3_TITLE
#define MW3_TITLE 1
#endif
#ifdef NAME_AS_WAW
#define WAW_TITLE 1
#endif
#if defined(NAME_AS_BO1) || defined(NAME_AS_BO2)
#define BO1_TITLE 1
#endif
#ifdef NAME_AS_BO2
#define BO2_TITLE 1
#endif
#ifdef NAME_AS_GHOSTS
#undef AW_TITLE
#define AW_TITLE 1
#define GHOSTS_TITLE 1
#endif
// The executable and the version, as the top CMakeLists.txt has them. The
// multiplayer is one define a game (MW2_TITLE_MP and the other titles' own).
#if defined(NAME_AS_MP)
#define MW2_TITLE_MP 1
#define MW3_TITLE_MP 1
#define COD4_TITLE_MP 1
#define AW_TITLE_MP 1
#define BO2_TITLE_MP 1
#define BO1_TITLE_MP 1
#define GHOSTS_TITLE_MP 1
#define WAW_TITLE_MP 1
#endif
#if defined(NAME_AS_TU18)
#define BO2_TITLE_TU18 1
#endif
#if defined(NAME_AS_TU17)
#define AW_TITLE_TU17 1
#endif
#if defined(NAME_AS_ZM)
#define BO3_TITLE_ZM 1
#endif
#if defined(NAME_AS_TU7)
#define WAW_TU7 1
#endif
#if defined(NAME_AS_TU4)
#define COD4_TU4 1
#endif
#if defined(NAME_AS_TU0)
#define MW2_VERSION_TU0 1
#endif
#include "title.h"

#ifndef NAME_EXPECTED
#error "NAME_EXPECTED is the name this title's MW2_TITLE_NAME is to have"
#endif

#include <cstdio>
#include <cstring>

int main()
{
    const bool right = std::strcmp(MW2_TITLE_NAME, NAME_EXPECTED) == 0;
    if (!right)
        std::fprintf(stderr, "this build names itself \"%s\", not \"%s\"\n", MW2_TITLE_NAME, NAME_EXPECTED);
    else
        std::printf("MW2_TITLE_NAME is \"%s\"\n", MW2_TITLE_NAME);
    return right ? 0 : 1;
}
