# The Windows setup program (docs/windows-setup.md): one .exe that needs
# nothing but Windows. build.ps1 builds and tests it; CI does through it.
#
#   SETUP_GAME  the game it is for (setup.ps1's -Game); empty: it asks
#   SETUP_TAG   the release whose source it builds; empty: the newest
cmake_minimum_required(VERSION 3.20)
project(cod_setup_gui LANGUAGES CXX RC)

set(SETUP_GAME "" CACHE STRING "The game this program is for, or empty for a choice")
set(SETUP_TAG "" CACHE STRING "The release tag whose source it builds, or empty for the newest")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# The C++ runtime is in the program: a player's PC may not have it.
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)

set(version 0 0 0)
if(SETUP_TAG MATCHES "^v([0-9]+)\\.([0-9]+)\\.([0-9]+)$")
    set(version ${CMAKE_MATCH_1} ${CMAKE_MATCH_2} ${CMAKE_MATCH_3})
elseif(SETUP_TAG)
    message(FATAL_ERROR "SETUP_TAG must look like v0.1.23, not ${SETUP_TAG}")
endif()
list(JOIN version "," version_numbers)
list(JOIN version "." version_text)

add_library(setup_core STATIC core.cpp engine.cpp)
target_compile_definitions(setup_core PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00
                                      PRIVATE SETUP_TAG="${SETUP_TAG}")
target_link_libraries(setup_core PUBLIC bcrypt shell32 ole32 uuid)
if(MSVC)
    target_compile_options(setup_core PUBLIC /W4 /WX /utf-8 /permissive- /EHsc)
else()
    target_compile_options(setup_core PUBLIC -Wall -Wextra -Werror)
    target_link_options(setup_core PUBLIC -static -municode)
endif()

add_executable(cod-setup-gui WIN32 app.cpp app.rc)
target_compile_definitions(cod-setup-gui PRIVATE SETUP_GAME="${SETUP_GAME}" SETUP_VERSION_NUMBERS=${version_numbers} SETUP_VERSION_TEXT="${version_text}")
target_link_libraries(cod-setup-gui PRIVATE setup_core user32 gdi32 comctl32 shlwapi)
if(MSVC)
    # The manifest is app.rc's; the linker's own would be a second one.
    target_link_options(cod-setup-gui PRIVATE /MANIFEST:NO)
else()
    target_link_options(cod-setup-gui PRIVATE -s)
endif()

enable_testing()
add_executable(setup_tests tests.cpp)
target_link_libraries(setup_tests PRIVATE setup_core)
add_test(NAME setup_tests COMMAND setup_tests)
add_test(NAME setup_window COMMAND cod-setup-gui --self-test)
