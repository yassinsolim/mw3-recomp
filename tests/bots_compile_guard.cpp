// Built beside runtime/bots.cpp by the bots-compile-* tests (tests/CMakeLists.txt):
// bots.cpp is all inside `#ifdef T_SV_BotUserMoves`, so a title that does not
// have that hook (or a test that names the title wrong) would compile it to an
// empty object and pass. The includes are bots.cpp's own, in its order, so the
// same title.h branch is chosen.
#include <ppc_recomp_shared.h>
#include "title.h"

#ifndef T_SV_BotUserMoves
#error "runtime/bots.cpp compiles to nothing for this title: name the title the way the root CMakeLists.txt does (MW2's disc version needs MW2_VERSION_TU0)"
#endif
