#pragma once

// The game this build is, as a player knows it: the window's title, message
// boxes and what the installer says of a disc. MW2_TITLE_NAME (title.h) is the
// log's name for an executable, not this.
//
// CMakeLists.txt defines MW3_TITLE for every game but Modern Warfare 2, and some
// games are built as another is with their own define beside it, so a game's own
// define is asked before the one it is built as.
#if defined(BO3_TITLE)
inline constexpr const char* kGameName = "Call of Duty: Black Ops III";
#elif defined(GHOSTS_TITLE)
inline constexpr const char* kGameName = "Call of Duty: Ghosts";
#elif defined(AW_TITLE)
inline constexpr const char* kGameName = "Call of Duty: Advanced Warfare";
#elif defined(COD4_TITLE)
inline constexpr const char* kGameName = "Call of Duty 4: Modern Warfare";
#elif defined(WAW_TITLE)
inline constexpr const char* kGameName = "Call of Duty: World at War";
#elif defined(BO2_TITLE)
inline constexpr const char* kGameName = "Call of Duty: Black Ops II";
#elif defined(BO1_TITLE)
inline constexpr const char* kGameName = "Call of Duty: Black Ops";
#elif defined(MW3_TITLE)
inline constexpr const char* kGameName = "Modern Warfare 3";
#else
inline constexpr const char* kGameName = "Modern Warfare 2";
#endif
