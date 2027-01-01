# The checks `ctest` runs: the durable write, the log's repeat counting, the
# software block-compressed decoder and the DemonWare lobby stand-in. They are
# defined in a project of their own
# so they can be configured on a tree that cannot build the runtime -- the root
# CMakeLists refuses to configure without the recompiled guest code, which is
# made from the disc's executables and is in no repository, so a CI runner has
# none of it (.github/workflows/tests.yml). The root includes this same file,
# so a local `ctest` runs exactly what CI runs:
#
#   cmake -S tests -B build-tests -G Ninja
#   ctest --test-dir build-tests --output-on-failure
#
# Nothing here needs a disc, a game file, a GPU or the guest image: each check
# depends on one source file and the headers around it.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.20)
    project(mw2checks CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release)
    endif()
    enable_testing()
endif()

# What the root defines for every target is the title it builds. Each check here names its own,
# so none of that is for them: with it, Modern Warfare 2's checks ran as the configured title.
set_directory_properties(PROPERTIES COMPILE_DEFINITIONS "")

set(MW2_RUNTIME "${CMAKE_CURRENT_SOURCE_DIR}/../runtime")

# bc_decoder.cpp includes <vulkan/vulkan.h> for the format constants it answers
# with. It opens no device and calls into no driver, so the headers are all it
# needs; Windows has none to find and fetches them as the root build does. The
# root build has already done this when it includes this file, hence the test
# for the target rather than for the platform alone.
if(NOT TARGET Vulkan::Vulkan)
    if(WIN32)
        include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/vulkan-windows.cmake")
    else()
        find_package(Vulkan)
    endif()
endif()

# ---- durable writes --------------------------------------------------------
# Unlike the tools in ../tools, which are harnesses to be read, this asserts:
# a save survives losing the process part-way, a replacement leaves the previous
# contents whole, a successful write leaves no `.tmp`, one left by a dead run is
# not mistaken for the target, and sizes round-trip across block boundaries.
add_executable(durable-test
    "${CMAKE_CURRENT_SOURCE_DIR}/durable_test.cpp"
    "${MW2_RUNTIME}/kernel/durable.cpp")
target_include_directories(durable-test PRIVATE "${MW2_RUNTIME}")
find_package(Threads REQUIRED)
target_link_libraries(durable-test PRIVATE Threads::Threads)
add_test(NAME durable COMMAND durable-test)

# ---- each game's window has the game's own name ------------------------------
# Every game's window was called Modern Warfare 2. The name comes from the
# defines the root CMakeLists.txt gives a game (runtime/game_name.h), and a game
# has those of the ones it is built as too: one executable a game, with its set.
# The test is made and registered here, not in a function: the workflow's count
# of add_test lines is of lines (as xma_raise_title's and the rest are), and a
# function's one line would register one check for every game named here.
function(mw2_game_name_test id expected)
    add_executable(game-name-${id}-test "${CMAKE_CURRENT_SOURCE_DIR}/game_name_test.cpp")
    target_include_directories(game-name-${id}-test PRIVATE "${MW2_RUNTIME}")
    target_compile_definitions(game-name-${id}-test PRIVATE "EXPECTED_NAME=\"${expected}\"" ${ARGN})
endfunction()
mw2_game_name_test(mw2 "Modern Warfare 2")
mw2_game_name_test(mw3 "Modern Warfare 3" MW3_TITLE)
mw2_game_name_test(cod4 "Call of Duty 4: Modern Warfare" MW3_TITLE COD4_TITLE)
mw2_game_name_test(aw "Call of Duty: Advanced Warfare" MW3_TITLE AW_TITLE)
mw2_game_name_test(bo3 "Call of Duty: Black Ops III" MW3_TITLE BO3_TITLE)
mw2_game_name_test(ghosts "Call of Duty: Ghosts" MW3_TITLE AW_TITLE GHOSTS_TITLE)
mw2_game_name_test(waw "Call of Duty: World at War" MW3_TITLE WAW_TITLE)
mw2_game_name_test(bo1 "Call of Duty: Black Ops" MW3_TITLE BO1_TITLE)
mw2_game_name_test(bo2 "Call of Duty: Black Ops II" MW3_TITLE BO1_TITLE BO2_TITLE)
# Registered here, not in the function: the workflow's count of add_test lines
# is of lines.

# ---- the log's name of each executable of each title --------------------------
# MW2_TITLE_NAME (runtime/title.h) for each of the table's blocks, as the
# definitions the top CMakeLists.txt gives that title: a block that gains
# another's name by an edit to the table does not build. Compiled as each
# title and version (NAME_AS_*), with what that build is to say (NAME_EXPECTED);
# the versions of Modern Warfare 2 are told by MW2_VERSION_TU0, as the root
# CMakeLists has it. Registered line by line, as the game names' are.
function(title_name name expected)
    add_executable(title-name-${name}-test "${CMAKE_CURRENT_SOURCE_DIR}/title_name_titles.cpp")
    target_include_directories(title-name-${name}-test PRIVATE "${MW2_RUNTIME}")
    target_compile_definitions(title-name-${name}-test PRIVATE "NAME_EXPECTED=\"${expected}\"" ${ARGN})
endfunction()
title_name(bo2mp-tu18 "BO2 multiplayer (title update 18)" NAME_AS_BO2=1 NAME_AS_MP=1 NAME_AS_TU18=1)
title_name(bo2-tu18 "BO2 campaign (title update 18)" NAME_AS_BO2=1 NAME_AS_TU18=1)
title_name(bo2mp "BO2 multiplayer" NAME_AS_BO2=1 NAME_AS_MP=1)
title_name(bo2 "BO2 campaign" NAME_AS_BO2=1)
title_name(ghostsmp "Ghosts multiplayer" NAME_AS_GHOSTS=1 NAME_AS_MP=1)
title_name(ghosts "Ghosts campaign" NAME_AS_GHOSTS=1)
title_name(awmp17 "AW multiplayer (title update 17)" NAME_AS_AW=1 NAME_AS_MP=1 NAME_AS_TU17=1)
title_name(bo3zm "BO3 zombies" NAME_AS_BO3=1 NAME_AS_ZM=1)
title_name(bo3mp "BO3 multiplayer" NAME_AS_BO3=1)
title_name(awmp "AW multiplayer" NAME_AS_AW=1 NAME_AS_MP=1)
title_name(aw "AW campaign" NAME_AS_AW=1)
title_name(wawmptu7 "WaW multiplayer TU7" NAME_AS_WAW=1 NAME_AS_MP=1 NAME_AS_TU7=1)
title_name(wawtu7 "WaW campaign TU7" NAME_AS_WAW=1 NAME_AS_TU7=1)
title_name(wawmp "WaW multiplayer" NAME_AS_WAW=1 NAME_AS_MP=1)
title_name(waw "WaW campaign" NAME_AS_WAW=1)
title_name(bo1mp "BO1 multiplayer" NAME_AS_BO1=1 NAME_AS_MP=1)
title_name(bo1 "BO1 campaign" NAME_AS_BO1=1)
title_name(cod4mptu4 "CoD4 multiplayer TU4" NAME_AS_COD4=1 NAME_AS_MP=1 NAME_AS_TU4=1)
title_name(cod4mp "CoD4 multiplayer" NAME_AS_COD4=1 NAME_AS_MP=1)
title_name(cod4 "CoD4 campaign" NAME_AS_COD4=1)
title_name(mw3mp "MW3 multiplayer" NAME_AS_MW3=1 NAME_AS_MP=1)
title_name(mw3 "MW3 campaign" NAME_AS_MW3=1)
title_name(mw2mp-tu0 "MW2 multiplayer, disc version" NAME_AS_MP=1 NAME_AS_TU0=1)
title_name(mw2-tu0 "MW2 campaign, disc version" NAME_AS_TU0=1)
# Registered here, not in the function: the workflow's count of add_test lines
# is of lines.
add_test(NAME title-name-bo2mp-tu18 COMMAND title-name-bo2mp-tu18-test)
add_test(NAME title-name-bo2-tu18 COMMAND title-name-bo2-tu18-test)
add_test(NAME title-name-bo2mp COMMAND title-name-bo2mp-test)
add_test(NAME title-name-bo2 COMMAND title-name-bo2-test)
add_test(NAME title-name-ghostsmp COMMAND title-name-ghostsmp-test)
add_test(NAME title-name-ghosts COMMAND title-name-ghosts-test)
add_test(NAME title-name-awmp17 COMMAND title-name-awmp17-test)
add_test(NAME title-name-bo3zm COMMAND title-name-bo3zm-test)
add_test(NAME title-name-bo3mp COMMAND title-name-bo3mp-test)
add_test(NAME title-name-awmp COMMAND title-name-awmp-test)
add_test(NAME title-name-aw COMMAND title-name-aw-test)
add_test(NAME title-name-wawmptu7 COMMAND title-name-wawmptu7-test)
add_test(NAME title-name-wawtu7 COMMAND title-name-wawtu7-test)
add_test(NAME title-name-wawmp COMMAND title-name-wawmp-test)
add_test(NAME title-name-waw COMMAND title-name-waw-test)
add_test(NAME title-name-bo1mp COMMAND title-name-bo1mp-test)
add_test(NAME title-name-bo1 COMMAND title-name-bo1-test)
add_test(NAME title-name-cod4mptu4 COMMAND title-name-cod4mptu4-test)
add_test(NAME title-name-cod4mp COMMAND title-name-cod4mp-test)
add_test(NAME title-name-cod4 COMMAND title-name-cod4-test)
add_test(NAME title-name-mw3mp COMMAND title-name-mw3mp-test)
add_test(NAME title-name-mw3 COMMAND title-name-mw3-test)
add_test(NAME title-name-mw2mp-tu0 COMMAND title-name-mw2mp-tu0-test)
add_test(NAME title-name-mw2-tu0 COMMAND title-name-mw2-tu0-test)

add_test(NAME game-name-mw2 COMMAND game-name-mw2-test)
add_test(NAME game-name-mw3 COMMAND game-name-mw3-test)
add_test(NAME game-name-cod4 COMMAND game-name-cod4-test)
add_test(NAME game-name-aw COMMAND game-name-aw-test)
add_test(NAME game-name-bo3 COMMAND game-name-bo3-test)
add_test(NAME game-name-ghosts COMMAND game-name-ghosts-test)
add_test(NAME game-name-waw COMMAND game-name-waw-test)
add_test(NAME game-name-bo1 COMMAND game-name-bo1-test)
add_test(NAME game-name-bo2 COMMAND game-name-bo2-test)

# ---- a checkpoint's file waits for its save to be whole --------------------
# World at War's saves are made in two halves, the client's a frame or more
# after the server's, and a script's SaveGame commits between them: a file
# written at that commit has no second half and the title cannot read it back
# (Resume Game: "Unable to read from memory device", C0262). The rule that
# holds such a commit's file until the client's half is made
# (runtime/checkpoint_gate.h).
add_executable(checkpoint-gate-test
    "${CMAKE_CURRENT_SOURCE_DIR}/checkpoint_gate_test.cpp")
target_include_directories(checkpoint-gate-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
add_test(NAME checkpoint-gate COMMAND checkpoint-gate-test)

# ---- a save whose name is not the campaign's stays in memory --------------
# World at War's device holds the campaign's save and Resume Game loads that
# one file; a Nazi Zombies match's start save and the menu's Credits
# level-start save (C0423) each commit a save of their own, and written they
# replaced the campaign's checkpoint. The rule that keeps such names in memory
# (runtime/checkpoint_names.h).
add_executable(checkpoint-names-test
    "${CMAKE_CURRENT_SOURCE_DIR}/checkpoint_names_test.cpp")
target_include_directories(checkpoint-names-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
add_test(NAME checkpoint-names COMMAND checkpoint-names-test)

# ---- a save package the title cannot read back -----------------------------
# What is judged unreadable of World at War's save file (a length of 0, a
# file shorter than its header says, another version left alone) and what is
# done with the package: the backup takes its place when it is whole, the
# broken one is kept aside, the files are made here
# (runtime/kernel/save_mend.h).
add_executable(save-mend-test
    "${CMAKE_CURRENT_SOURCE_DIR}/save_mend_test.cpp"
    "${MW2_RUNTIME}/kernel/save_mend.cpp")
target_include_directories(save-mend-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
add_test(NAME save-mend COMMAND save-mend-test)

# ---- the commit of a file written beside its place -------------------------
# The shader cache is saved as "<cache>.tmp" renamed onto the cache. std::rename
# fails on Windows when the cache is there, so a Windows run saved it once and
# logged "failed to commit shader cache" at every save after (file_commit.h).
# Written twice: the second content is what is read back.
add_executable(file-commit-test
    "${CMAKE_CURRENT_SOURCE_DIR}/file_commit_test.cpp")
target_include_directories(file-commit-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME file-commit COMMAND file-commit-test)

# ---- achievements ----------------------------------------------------------
# The SPA's reader on an XDBF made in the test and on damaged ones, the XEX
# resource the SPA is found by, the unlock file (once only, on disk before the
# title hears, read back, its backup read when it was lost), names.toml's text
# and the popup's queue and fade (runtime/achievements.h).
add_executable(achievements-test
    "${CMAKE_CURRENT_SOURCE_DIR}/achievements_test.cpp"
    "${MW2_RUNTIME}/xdbf.cpp"
    "${MW2_RUNTIME}/achievement_store.cpp"
    "${MW2_RUNTIME}/toast.cpp"
    "${MW2_RUNTIME}/kernel/durable.cpp")
target_include_directories(achievements-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME achievements COMMAND achievements-test)

# ---- the log's repeat counting ---------------------------------------------
# The rule that keeps a run readable when it logs one thing a thousand times
# (runtime/log.h): a line is written as it doubles with the count beside it, two
# lines differing only by an address are one kind, and a repetition in progress
# cannot flood.
add_executable(log-test
    "${CMAKE_CURRENT_SOURCE_DIR}/log_repeat_test.cpp")
target_include_directories(log-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME log COMMAND log-test)

# ---- the names the player's content packages are listed under ---------------
# Two packs whose file names begin alike for more than the 41 characters the
# title's record keeps are two names and not one (runtime/kernel/
# content_names.h): the second was dropped from the list, so the title never
# mounted it (C0240: Black Ops III's Compatibility Pack 1).
add_executable(content-names-test
    "${CMAKE_CURRENT_SOURCE_DIR}/content_names_test.cpp")
target_include_directories(content-names-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
add_test(NAME content-names COMMAND content-names-test)

# ---- the software block-compressed decoder ---------------------------------
# What a GPU without native BC support samples (bc_decoder.cpp), checked against
# a decoder written from the formats themselves -- so a wrong index bit order,
# an endpoint swap or a row stride fails here rather than looking like a bad
# texture on one phone.
add_executable(bc-test
    "${CMAKE_CURRENT_SOURCE_DIR}/bc_decoder_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/bc_decoder.cpp")
target_include_directories(bc-test PRIVATE "${MW2_RUNTIME}")
if(TARGET Vulkan::Vulkan)
    target_link_libraries(bc-test PRIVATE Vulkan::Vulkan)
    target_compile_definitions(bc-test PRIVATE MW2_HAVE_VULKAN=1)
elseif(Vulkan_INCLUDE_DIR)
    # The headers without the loader (tools/ci_toolchain.sh): FindVulkan
    # calls that not found, but nothing here calls into the loader, so the
    # headers are all the check needs.
    target_include_directories(bc-test PRIVATE "${Vulkan_INCLUDE_DIR}")
    target_compile_definitions(bc-test PRIVATE MW2_HAVE_VULKAN=1)
endif()
add_test(NAME bc COMMAND bc-test)

# ---- volume textures -------------------------------------------------------
# Where every level of a 3D texture lives in guest memory (runtime/gpu/texture.cpp),
# checked against Xenia's GetGuestTextureLayout transcribed for the comparison:
# the spans, the level offsets, and that untiling a volume reads each level from
# its own place. The depth term of a volume's level stride is what the code
# called unchecked.
add_executable(volume-test
    "${CMAKE_CURRENT_SOURCE_DIR}/texture_volume_test.cpp"
    "${MW2_RUNTIME}/gpu/texture.cpp")
target_include_directories(volume-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME volume COMMAND volume-test)

# ---- release tag order -----------------------------------------------------
# launcher/version.h decides whether a release is newer than the running build
# (launcher/update.cpp). A tag it cannot read means the launcher never offers
# that release -- which is what happened to this project's own -alpha tags --
# so the order and the refusals are checked here, with no network or launcher.
add_executable(version-test
    "${CMAKE_CURRENT_SOURCE_DIR}/version_test.cpp")
target_include_directories(version-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../launcher")
add_test(NAME version COMMAND version-test)

# ---- what a run's first frames look like -----------------------------------
# The three numbers the app judges a driver's first frames by
# (runtime/gpu/vulkan/picture_probe.h): one colour, noise, a picture. The
# presenter's copy needs a device; what is made of the copy does not.
add_executable(picture-probe-test
    "${CMAKE_CURRENT_SOURCE_DIR}/picture_probe_test.cpp")
target_include_directories(picture-probe-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME picture-probe COMMAND picture-probe-test)

# ---- how the frame sits on the panel ---------------------------------------
# The swapchain's transform and what the log says of it
# (runtime/gpu/vulkan/surface_transform.h): the warning that the picture may be
# rotated only where the surface refuses identity.
add_executable(surface-transform-test
    "${CMAKE_CURRENT_SOURCE_DIR}/surface_transform_test.cpp")
target_include_directories(surface-transform-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME surface-transform COMMAND surface-transform-test)

# ---- which record of the display the presenter follows ----------------------
# runtime/gpu/vulkan/present_clock.h: never VK_KHR_present_wait under Android's
# loader, whose swapchain the driver does not know (Mali SIGBUS, C0099).
add_executable(present-clock-test
    "${CMAKE_CURRENT_SOURCE_DIR}/present_clock_test.cpp")
target_include_directories(present-clock-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME present-clock COMMAND present-clock-test)

# ---- what the processor reads of a transfer's buffer ------------------------
# runtime/gpu/vulkan/host_read.h: the transfer-to-host barrier Advanced
# Warfare's luminance read-back needs on a command stream Mali (aw #9/#19,
# C0081). The headers only, as for bc-test.
add_executable(host-read-test
    "${CMAKE_CURRENT_SOURCE_DIR}/host_read_test.cpp")
target_include_directories(host-read-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
if(TARGET Vulkan::Vulkan)
    target_link_libraries(host-read-test PRIVATE Vulkan::Vulkan)
elseif(Vulkan_INCLUDE_DIR)
    target_include_directories(host-read-test PRIVATE "${Vulkan_INCLUDE_DIR}")
endif()
add_test(NAME host-read COMMAND host-read-test)

# ---- what a draw that binds a pipeline sets again ---------------------------
# The dynamic state the renderer does not send twice, and what of it a draw
# that binds another pipeline sends again (runtime/gpu/vulkan/bind_state.h): on
# a Mali the tests, the stencil, culling and the depth bias, which the K56's
# driver did not keep across a bind (Black Ops III's world failed its stencil
# test); elsewhere the commands as before.
add_executable(bind-state-test
    "${CMAKE_CURRENT_SOURCE_DIR}/bind_state_test.cpp")
target_include_directories(bind-state-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME bind-state COMMAND bind-state-test)

# ---- a depth resolve's copy read for its stencil -----------------------------
# Which fetch of a depth copy reads the surface's bytes (8_8_8_8: the stencil
# is its blue), in which frames the resolves copy the stencil out for it, and
# which frame's image a fetch is given (runtime/gpu/vulkan/stencil_copy.h):
# Advanced Warfare's outline round a marked figure, which was not drawn.
add_executable(stencil-copy-test
    "${CMAKE_CURRENT_SOURCE_DIR}/stencil_copy_test.cpp")
target_include_directories(stencil-copy-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME stencil-copy COMMAND stencil-copy-test)

# ---- where in a surface a depth resolve lands ---------------------------------
# A resolve whose address is inside a surface an earlier resolve of the frame
# started is a part of it; the address says how far down and how far across
# (runtime/gpu/vulkan/resolve_place.h). World at War's atlas of four spot
# light shadow maps, whose second and fourth were written in the wrong place.
add_executable(resolve-place-test
    "${CMAKE_CURRENT_SOURCE_DIR}/resolve_place_test.cpp")
target_include_directories(resolve-place-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME resolve-place COMMAND resolve-place-test)

# ---- how much of a frame may wait for a pipeline unskipped --------------------
# The share of a frame's draws a Mali skips for pipelines still compiling
# before the next waits for its own (runtime/gpu/vulkan/miss_budget.h); none
# elsewhere, where every such draw is skipped as it was.
add_executable(miss-budget-test
    "${CMAKE_CURRENT_SOURCE_DIR}/miss_budget_test.cpp")
target_include_directories(miss-budget-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME miss-budget COMMAND miss-budget-test)

# ---- the constants a stand-in is drawn with ------------------------------------
# An object whose pipeline is compiling is drawn with its earlier draw's pixel
# constants, which lie in the arena of a frame slot that a frame of two or
# three slots writes over; they are kept first
# (runtime/gpu/vulkan/stand_in_constants.h).
add_executable(stand-in-constants-test
    "${CMAKE_CURRENT_SOURCE_DIR}/stand_in_constants_test.cpp")
target_include_directories(stand-in-constants-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME stand-in-constants COMMAND stand-in-constants-test)

# ---- which vertices a draw reaches ---------------------------------------------
# The vertex index offset the chip adds to every index of a draw
# (runtime/gpu/vulkan/vertex_window.h): the vertices reached, what of a
# vertex buffer is copied for them, where the copy has to stand, and the
# vertex stage's arithmetic over all three; nothing changed where the offset
# is nought.
add_executable(vertex-window-test
    "${CMAKE_CURRENT_SOURCE_DIR}/vertex_window_test.cpp")
target_include_directories(vertex-window-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME vertex-window COMMAND vertex-window-test)

# ---- whether a Mali builds a first visit's pipelines side by side -------------
# On for an Arm GPU under driver r41 (where it was measured) with two compile
# threads or more; off for every other chip and release unless asked, and where
# MW2_PARALLEL_PIPELINES=0 (runtime/gpu/vulkan/parallel_pipelines.h).
add_executable(parallel-pipelines-test
    "${CMAKE_CURRENT_SOURCE_DIR}/parallel_pipelines_test.cpp")
target_include_directories(parallel-pipelines-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME parallel-pipelines COMMAND parallel-pipelines-test)

# ---- which names a device's dynamic rendering commands are asked for by -------
# The renderer and the driver self-test ask one list the same way
# (runtime/gpu/vulkan/device_commands.h): the extension's names where the device
# was made with it, Vulkan 1.3's own where it works at 1.3, which needs an
# instance made for 1.3 (Discord C0322: Turnip 1.3 on Android 10, whose loader
# says 1.1; the test passed the driver and the renderer refused it).
add_executable(device-commands-test
    "${CMAKE_CURRENT_SOURCE_DIR}/device_commands_test.cpp")
target_include_directories(device-commands-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
target_compile_definitions(device-commands-test PRIVATE
    MW2_VULKAN_SOURCES="${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME device-commands COMMAND device-commands-test)

# ---- what a ring batch that has run for seconds is ----------------------------
# The hang monitor's rule (runtime/gpu/batch_watch.h): a batch that took its
# seconds standing still for a level's pipelines is not a hang, whatever stage
# the consumer has reached when it is looked at; four seconds of anything else
# is one.
add_executable(batch-watch-test
    "${CMAKE_CURRENT_SOURCE_DIR}/batch_watch_test.cpp")
target_include_directories(batch-watch-test PRIVATE "${MW2_RUNTIME}/gpu")
add_test(NAME batch-watch COMMAND batch-watch-test)

# ---- how far the pipeline warm-up has got -----------------------------------
# The shaders counter (runtime/gpu/vulkan/warmup_progress.h): done is never more
# than the total, and reaches it however each pipeline came out (Discord C0137,
# aw-recomp#4: "712 / 703 (101%)" and a counter that stopped at 99%).
find_package(Threads REQUIRED)
add_executable(warmup-progress-test
    "${CMAKE_CURRENT_SOURCE_DIR}/warmup_progress_test.cpp")
target_include_directories(warmup-progress-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
target_link_libraries(warmup-progress-test PRIVATE Threads::Threads)
add_test(NAME warmup-progress COMMAND warmup-progress-test)

# ---- a title's busy waits that sleep -----------------------------------------
# Which devices a title's waits sleep on unless a switch says otherwise (the
# class they were measured on alone, runtime/busy_waits.h), and how long a
# job worker that sleeps where it goes round its batches keeps a new batch
# waiting: one sleep at most, against a queue like the title's
# (runtime/jq_laps.h).
add_executable(busy-waits-test
    "${CMAKE_CURRENT_SOURCE_DIR}/busy_waits_test.cpp")
target_include_directories(busy-waits-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME busy-waits COMMAND busy-waits-test)

# ---- the pipelines a level is known to be drawn with -------------------------
# How a program the title has just loaded is told to be one the app's list
# names (runtime/gpu/vulkan/known_pipelines.h), under every name a draw asks
# for it by and under none a list does not hold, and that the lists the app
# is built with are well formed.
add_executable(known-pipelines-test
    "${CMAKE_CURRENT_SOURCE_DIR}/known_pipelines_test.cpp")
target_include_directories(known-pipelines-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME known-pipelines COMMAND known-pipelines-test)

# ---- the textures a load's first frames bound, uploaded at the next load ------
# The list's file read back as written and refused when it is anything else,
# a load's entries first in the merged list with each fetch constant once, and
# when a load and the frames after it are: a title that shows the interface
# over the last world pass between two of them makes no load of it
# (runtime/gpu/vulkan/textures_ahead.h).
add_executable(textures-ahead-test
    "${CMAKE_CURRENT_SOURCE_DIR}/textures_ahead_test.cpp")
target_include_directories(textures-ahead-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME textures-ahead COMMAND textures-ahead-test)

# ---- how much the sound sink holds beyond what the device takes at once ------
# The mixer's lateness and the device's silences (runtime/audio_cushion.h): a
# story movie's sound over a level loading, on two fast cores (aw-recomp#22).
add_executable(audio-cushion-test
    "${CMAKE_CURRENT_SOURCE_DIR}/audio_cushion_test.cpp")
target_include_directories(audio-cushion-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME audio-cushion COMMAND audio-cushion-test)

# ---- how the sound sink opens a stream again ---------------------------------
# What it does when a stream will not start or is disconnected, over and over,
# or after a long time (runtime/audio_recovery.h): the low-latency mode, then
# the ordinary one, waits that grow and are never given up (C0475, C0498, C0382).
add_executable(audio-recovery-test
    "${CMAKE_CURRENT_SOURCE_DIR}/audio_recovery_test.cpp")
target_include_directories(audio-recovery-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME audio-recovery COMMAND audio-recovery-test)

# ---- what a texture read of a movie plane is given ---------------------------
# The picture as it was published while the decoder writes the next one into
# the same memory, and all of the texture's rows (runtime/movie_planes.h):
# MW2's S.S.D.D. briefing split across at the 30 FPS limit (mw2-recomp#16).
add_executable(movie-planes-test
    "${CMAKE_CURRENT_SOURCE_DIR}/movie_planes_test.cpp")
target_include_directories(movie-planes-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME movie-planes COMMAND movie-planes-test)

# ---- which titles raise the threads that kick the sound decoder -----------------
# T_XMA_KICK_RAISES (runtime/title.h) for each title, as the title's own
# definitions give it: the raise is for XAudio2's own threads; a title that
# kicks the decoder from the threads that make its frame is left without it.
# Registered line by line, not in the function: the workflow's count of
# add_test lines is of lines.
function(xma_raise_title name expected)
    add_executable(xma-raise-${name}-test "${CMAKE_CURRENT_SOURCE_DIR}/xma_raise_titles.cpp")
    target_include_directories(xma-raise-${name}-test PRIVATE "${MW2_RUNTIME}")
    target_compile_definitions(xma-raise-${name}-test PRIVATE XMA_EXPECT_RAISES=${expected} ${ARGN})
endfunction()
xma_raise_title(mw2 1)
xma_raise_title(mw3 1 XMA_AS_MW3=1)
xma_raise_title(cod4 1 XMA_AS_COD4=1)
xma_raise_title(aw 1 XMA_AS_AW=1)
xma_raise_title(bo3 1 XMA_AS_BO3=1)
add_test(NAME xma-raise-mw2 COMMAND xma-raise-mw2-test)
add_test(NAME xma-raise-mw3 COMMAND xma-raise-mw3-test)
add_test(NAME xma-raise-cod4 COMMAND xma-raise-cod4-test)
add_test(NAME xma-raise-aw COMMAND xma-raise-aw-test)
add_test(NAME xma-raise-bo3 COMMAND xma-raise-bo3-test)
xma_raise_title(waw 1 XMA_AS_WAW=1)
xma_raise_title(bo1 1 XMA_AS_BO1=1)
xma_raise_title(ghosts 1 XMA_AS_GHOSTS=1)
xma_raise_title(bo2 0 XMA_AS_BO2=1)
add_test(NAME xma-raise-waw COMMAND xma-raise-waw-test)
add_test(NAME xma-raise-bo1 COMMAND xma-raise-bo1-test)
add_test(NAME xma-raise-ghosts COMMAND xma-raise-ghosts-test)
add_test(NAME xma-raise-bo2 COMMAND xma-raise-bo2-test)

# ---- which titles add a draw's vertex index offset to its vertices ------------
# T_INDEX_OFFSET (runtime/title.h) for each title, as the title's own
# definitions give it: the titles that shipped before the renderer read the
# register keep the published build's draw path, a title brought up with it
# draws by it (docs/rendering.md, The vertex index offset). Registered line
# by line, as the raise's.
function(index_offset_title name expected)
    add_executable(index-offset-${name}-test "${CMAKE_CURRENT_SOURCE_DIR}/index_offset_titles.cpp")
    target_include_directories(index-offset-${name}-test PRIVATE "${MW2_RUNTIME}")
    target_compile_definitions(index-offset-${name}-test PRIVATE INDEX_EXPECT_OFFSET=${expected} ${ARGN})
endfunction()
index_offset_title(mw2 0)
index_offset_title(mw3 0 INDEX_AS_MW3=1)
index_offset_title(cod4 0 INDEX_AS_COD4=1)
index_offset_title(aw 0 INDEX_AS_AW=1)
index_offset_title(bo3 0 INDEX_AS_BO3=1)
add_test(NAME index-offset-mw2 COMMAND index-offset-mw2-test)
add_test(NAME index-offset-mw3 COMMAND index-offset-mw3-test)
add_test(NAME index-offset-cod4 COMMAND index-offset-cod4-test)
add_test(NAME index-offset-aw COMMAND index-offset-aw-test)
add_test(NAME index-offset-bo3 COMMAND index-offset-bo3-test)
index_offset_title(waw 0 INDEX_AS_WAW=1)
index_offset_title(bo1 0 INDEX_AS_BO1=1)
index_offset_title(ghosts 0 INDEX_AS_GHOSTS=1)
index_offset_title(bo2 1 INDEX_AS_BO2=1)
add_test(NAME index-offset-waw COMMAND index-offset-waw-test)
add_test(NAME index-offset-bo1 COMMAND index-offset-bo1-test)
add_test(NAME index-offset-ghosts COMMAND index-offset-ghosts-test)
add_test(NAME index-offset-bo2 COMMAND index-offset-bo2-test)

# ---- what the driver self-test asks of a driver -----------------------------
# Its pixel shaders (runtime/gpu/vulkan/selftest.cpp): each the texture
# indexing of one form the renderer's own take, nothing more.
add_executable(selftest-shaders-test
    "${CMAKE_CURRENT_SOURCE_DIR}/selftest_shaders_test.cpp")
target_include_directories(selftest-shaders-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME selftest-shaders COMMAND selftest-shaders-test)

# ---- the console's gamma curve ----------------------------------------------
# The numbers the shader translator emits for a gamma target's colour and for
# a resolve's copy read back through a fetch that says `gamma`
# (runtime/gpu/vulkan/pwl_gamma.h): against Xenia's, that what is drawn is
# what is read, and how far an sRGB view is from it. Which titles read their
# copies back that way (bindings::kPiecewiseReadBack): one that is not as
# listed here does not compile. And what the translator emits after a fetch,
# run on a pixel shader written for it (pwl_readback_shader_test.cpp): with
# the handle's bit clear the texel is the sampler's bit for bit, with it set
# the colour is the curve's and the alpha untouched.
add_executable(pwl-gamma-test
    "${CMAKE_CURRENT_SOURCE_DIR}/pwl_gamma_test.cpp")
target_include_directories(pwl-gamma-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME pwl-gamma COMMAND pwl-gamma-test)
function(pwl_readback_title name expected)
    add_library(pwl-readback-${name} OBJECT "${CMAKE_CURRENT_SOURCE_DIR}/pwl_readback_titles.cpp")
    target_include_directories(pwl-readback-${name} PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
    target_compile_definitions(pwl-readback-${name} PRIVATE PWL_EXPECT_READBACK=${expected} ${ARGN})
endfunction()
pwl_readback_title(mw2 1)
pwl_readback_title(mw3 1 PWL_AS_MW3=1)
pwl_readback_title(cod4 0 PWL_AS_COD4=1)
pwl_readback_title(aw 0 PWL_AS_AW=1)
pwl_readback_title(bo3 0 PWL_AS_BO3=1)
add_executable(pwl-readback-shader-test
    "${CMAKE_CURRENT_SOURCE_DIR}/pwl_readback_shader_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(pwl-readback-shader-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME pwl-readback-shader COMMAND pwl-readback-shader-test)

# ---- a pixel program without the alpha test --------------------------------
# A draw with the alpha test off is drawn, on a Mali, with its pixel program
# built without the test: no discard, so the depth is tested and written
# before the program runs. With the test the module is what it was.
add_executable(untested-program-test
    "${CMAKE_CURRENT_SOURCE_DIR}/untested_program_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(untested-program-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME untested-program COMMAND untested-program-test)

# ---- a pixel program with a 1D lookup, out of the waterfall ----------------
# Under Turnip a pixel program that looks a value up in a 1D texture reads its
# own draw record (shader::PixelRecord::SubgroupButRamps): it is the module
# the form without the waterfall gives, and every other program the module it
# was.
add_executable(ramp-record-test
    "${CMAKE_CURRENT_SOURCE_DIR}/ramp_record_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(ramp-record-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME ramp-record COMMAND ramp-record-test)

# ---- a pixel program's generated parameter ---------------------------------
# Where the title asks for it, a pixel program finds the pixel's place on the
# title's surface and the primitive's kind in a temporary (World at War's
# soft sprites fade against the depth there). Without it the module is what
# it was; the name, the primitive's flags and the image's pixel to the
# title's under a scale, for another target and for the scene drawn smaller.
add_executable(param-gen-test
    "${CMAKE_CURRENT_SOURCE_DIR}/param_gen_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(param-gen-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME param-gen COMMAND param-gen-test)

# ---- the generated parameter, drawn ----------------------------------------
# The same module put before a Vulkan driver: a triangle over a small float
# target, every pixel read back. The face's sign under both of the register's
# windings, both ways round, under a viewport of negative and of positive
# height, with the winding set at the draw and built into the pipeline; the
# place under a scale and for the scene drawn smaller; a line, a point and a
# rectangle list. Made where there is a loader to link, under Linux (Mesa's
# lavapipe is device enough; not tried in a Windows build); skipped where no
# device is found. Where there is no loader (tests.yml's runner has Vulkan's
# headers only, tools/ci_toolchain.sh) it is registered as skipped, so the
# count tests.yml checks against this file's add_test lines holds and the run
# says why.
if(NOT WIN32)
    if(TARGET Vulkan::Vulkan)
        add_executable(param-gen-draw-test
            "${CMAKE_CURRENT_SOURCE_DIR}/param_gen_draw_test.cpp"
            "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
            "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp"
            "${MW2_RUNTIME}/gpu/vulkan/pipeline.cpp"
            "${MW2_RUNTIME}/gpu/vulkan/bc_decoder.cpp")
        target_compile_definitions(param-gen-draw-test PRIVATE MW2_HAVE_VULKAN=1)
        target_include_directories(param-gen-draw-test PRIVATE "${MW2_RUNTIME}" "${MW2_RUNTIME}/gpu/vulkan")
        target_link_libraries(param-gen-draw-test PRIVATE Vulkan::Vulkan)
        set(PARAM_GEN_DRAW param-gen-draw-test)
    else()
        set(PARAM_GEN_DRAW sh -c "echo no Vulkan loader to link, skipped && exit 77")
    endif()
    add_test(NAME param-gen-draw COMMAND ${PARAM_GEN_DRAW})
    set_tests_properties(param-gen-draw PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
    # The same bench with the uniform blocks in windows over the arena and
    # set 2 bound once a command buffer, which is how Turnip on an Adreno 6xx
    # is drawn with (pixel_windows.h).
    add_test(NAME pixel-windows-draw COMMAND ${PARAM_GEN_DRAW})
    set_tests_properties(pixel-windows-draw PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120
                         ENVIRONMENT "MW2_PIXEL_WINDOWS=1")
endif()

# ---- the frame through the colour table, by the compute pass and drawn ------
# MW2_FRAME_DRAWN=0 and 1 (gpu/vulkan/display_table.cpp, Apply and Draw). On a
# device: the shown image is read back and must be the table's bytes both ways.
# Made and skipped as param-gen-draw is.
if(NOT WIN32)
    if(TARGET Vulkan::Vulkan)
        add_executable(frame-table-draw-test
            "${CMAKE_CURRENT_SOURCE_DIR}/frame_table_draw_test.cpp"
            "${MW2_RUNTIME}/gpu/vulkan/display_table.cpp"
            "${MW2_RUNTIME}/gpu/vulkan/recorder.cpp"
            "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
            "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp"
            "${MW2_RUNTIME}/gpu/vulkan/pipeline.cpp"
            "${MW2_RUNTIME}/gpu/vulkan/bc_decoder.cpp")
        target_compile_definitions(frame-table-draw-test PRIVATE MW2_HAVE_VULKAN=1)
        target_include_directories(frame-table-draw-test PRIVATE "${MW2_RUNTIME}" "${MW2_RUNTIME}/gpu/vulkan")
        target_link_libraries(frame-table-draw-test PRIVATE Vulkan::Vulkan)
        set(FRAME_TABLE_DRAW frame-table-draw-test)
    else()
        set(FRAME_TABLE_DRAW sh -c "echo no Vulkan loader to link, skipped && exit 77")
    endif()
    add_test(NAME frame-table-draw COMMAND ${FRAME_TABLE_DRAW})
    set_tests_properties(frame-table-draw PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
endif()

# ---- the recorder's queue, its thread run for real ---------------------------
# Every call is made once and in order, and a sleeping recorder is woken by
# what is due (gpu/vulkan/recorder.cpp, whose sleep is the futex itself on
# Linux and Android). A lost wake is a wait for ever, which the test's own
# watchdog fails. It calls nothing of Vulkan: the headers are enough.
if(TARGET Vulkan::Vulkan OR Vulkan_INCLUDE_DIR)
    find_package(Threads REQUIRED)
    add_executable(recorder-test
        "${CMAKE_CURRENT_SOURCE_DIR}/recorder_test.cpp"
        "${MW2_RUNTIME}/gpu/vulkan/recorder.cpp")
    target_compile_definitions(recorder-test PRIVATE MW2_HAVE_VULKAN=1)
    target_include_directories(recorder-test PRIVATE "${MW2_RUNTIME}" "${MW2_RUNTIME}/gpu/vulkan")
    target_link_libraries(recorder-test PRIVATE Threads::Threads)
    if(TARGET Vulkan::Vulkan)
        target_link_libraries(recorder-test PRIVATE Vulkan::Vulkan)
    else()
        target_include_directories(recorder-test PRIVATE "${Vulkan_INCLUDE_DIR}")
    endif()
    add_test(NAME recorder COMMAND recorder-test)
    set_tests_properties(recorder PROPERTIES TIMEOUT 180)
endif()

# ---- the records a program with the generated parameter took the place of --
# A program drawn with the parameter goes by another name. The pipelines a run
# from before the parameter recorded under the old one leave the list when the
# new program is first built, so they are not built at every start for ever;
# a title that never asks writes its cache back byte for byte.
add_executable(superseded-records-test "${CMAKE_CURRENT_SOURCE_DIR}/superseded_records_test.cpp")
target_include_directories(superseded-records-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME superseded-records COMMAND superseded-records-test)

# ---- the programs the sun's shadows draw with, by the ones without them ----
# The pipelines are built before the shadows come on, from what the title's
# loader says of each material: a pair is counted once, one the shadows do not
# change is none, and a pair two materials share has both their shadowed ones.
add_executable(shadow-twins-test "${CMAKE_CURRENT_SOURCE_DIR}/shadow_twins_test.cpp")
target_include_directories(shadow-twins-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME shadow-twins COMMAND shadow-twins-test)

# ---- a recorded command stream is played only when it is whole -------------
# The replay executes a recording's records as it reads them; a file whose
# run ended before the recording did stops short. Its records must chain from
# the header to an End record at the file's last byte, or nothing is played.
add_executable(stream-format-test "${CMAKE_CURRENT_SOURCE_DIR}/stream_format_test.cpp")
target_include_directories(stream-format-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME stream-format COMMAND stream-format-test)

add_executable(relaxed-pixels-test
    "${CMAKE_CURRENT_SOURCE_DIR}/relaxed_pixels_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(relaxed-pixels-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME relaxed-pixels COMMAND relaxed-pixels-test)

# MW2_PIXEL_RECORD_BLOCK: a pixel program's record texels from a uniform block
# bound at the draw's record; no fetch of the arena is left in that form, and
# every other form and the option off are the modules they were. Also the two
# rules of record_block.h: which devices have the block (a Mali unasked, the
# switch either way) and which draws bind it again.
add_executable(pixel-record-block-test
    "${CMAKE_CURRENT_SOURCE_DIR}/pixel_record_block_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(pixel-record-block-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME pixel-record-block COMMAND pixel-record-block-test)

# Set 2 is not bound again between draws on an Adreno 6xx under Turnip, whose
# answer to a bind draws in flight do not survive (pixel_windows.h): which
# devices are given the windows, where a block is in them, and that a pixel
# program built for them finds its constants and its record there.
add_executable(pixel-windows-test
    "${CMAKE_CURRENT_SOURCE_DIR}/pixel_windows_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(pixel-windows-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME pixel-windows COMMAND pixel-windows-test)

# ---- what the gradients instruction answers with ------------------------------
# getGradients names two components of its source and answers each one's
# change across the screen and then down it, (d/dx a, d/dy a, d/dx b, d/dy b):
# all sixteen pairs, read out of the emitted module. It was translated as x
# and y of the register with the two middle answers changed about.
add_executable(gradients-test
    "${CMAKE_CURRENT_SOURCE_DIR}/gradients_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(gradients-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME gradients COMMAND gradients-test)

# ---- the sequencer's own loops are structured loops ---------------------------
# Through the dispatcher a Mali's compiler took 87 to 114 s over Call of Duty
# 4's water (three loop_start ... loop_end), and every pipeline waited behind it.
add_executable(sequencer-loops-test
    "${CMAKE_CURRENT_SOURCE_DIR}/sequencer_loops_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(sequencer-loops-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME sequencer-loops COMMAND sequencer-loops-test)

# ---- a NaN vertex position is clipped where asked --------------------------
# A title computes a NaN position to throw a vertex away; a Mali's compiler at
# r32p1 aborts the process on the constant NaN it folds to (aw-recomp #2).
# With finitePosition the module clips it; without, it is what it was.
add_executable(vertex-position-test
    "${CMAKE_CURRENT_SOURCE_DIR}/vertex_position_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(vertex-position-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME vertex-position COMMAND vertex-position-test)

# ---- a predicated setp ------------------------------------------------------
# The console does not run an instruction whose predicate fails, so a scalar
# setp in one leaves the predicate as it was: the translator stores it under
# the instruction's condition like any other write (Call of Duty 4's sun
# shadow, Blackout's white bushes).
add_executable(predicated-setp-test
    "${CMAKE_CURRENT_SOURCE_DIR}/predicated_setp_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(predicated-setp-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME predicated-setp COMMAND predicated-setp-test)

# ---- a kill or push with no destination; a depth clamped where asked --------
# A vector kill discards and a predicate push sets the predicate though the
# instruction names no register (World at War's sea ends in such a kill:
# unbuilt, the pixels it discards were written black). A vertex program built
# `unclipped` clamps its depth into the clip volume, for the rectangles a
# title draws in window coordinates with clipping off (D3D's Clear).
add_executable(unwritten-acts-test
    "${CMAKE_CURRENT_SOURCE_DIR}/unwritten_acts_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(unwritten-acts-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME unwritten-acts COMMAND unwritten-acts-test)

# ---- a pixel program's own depth ---------------------------------------------
# A pixel program that exports its depth (export 61) writes gl_FragDepth with
# it: Advanced Warfare's `dof_depthhack` was refused ("depth export 61 is not
# translated yet", Discord C0267 and C0009) and its draws skipped. A program
# of its shape is translated in every form and its module run on a pixel's
# numbers.
add_executable(depth-export-test
    "${CMAKE_CURRENT_SOURCE_DIR}/depth_export_test.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/shader_translator.cpp"
    "${MW2_RUNTIME}/gpu/vulkan/spirv.cpp")
target_include_directories(depth-export-test PRIVATE "${MW2_RUNTIME}/gpu/vulkan")
add_test(NAME depth-export COMMAND depth-export-test)

# ---- what a device sustains ------------------------------------------------
# The rule that holds a run to the frame rate its device keeps and gives it
# the sun's shadows when its frames have room for them (runtime/adaptive.h):
# checked on windows of play as a phone would measure them, since the phones
# it is for -- every chip but the two the project owns -- are not here.
add_executable(adaptive-test
    "${CMAKE_CURRENT_SOURCE_DIR}/adaptive_test.cpp"
    "${MW2_RUNTIME}/adaptive_governor.cpp")
target_include_directories(adaptive-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME adaptive COMMAND adaptive-test)

# The shares of its width the 3D scene is drawn at and the steps a run goes
# through (runtime/scene_share.h): MW2_SCENE_SHARE, MW2_SCENE_FLOOR and
# MW2_SCENE_CEILING, which the app's Resolution scale gives on a Mali.
add_executable(scene-share-test
    "${CMAKE_CURRENT_SOURCE_DIR}/scene_share_test.cpp")
target_include_directories(scene-share-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME scene-share COMMAND scene-share-test)

# The rows and columns of its 3D scene a title draws against the ones the
# renderer takes the scene to have (render::kConsoleScene,
# runtime/render_size.h), for a title that is not told its sizes: drawn at a
# share of its size, the title's whole scene has to end where the part a
# resolve stretches out ends. Black Ops draws 1024x608 (its video sizes, read
# in the game's code), Black Ops II 880x720, the build with no title's
# definitions 1024x600.
function(scene_rows_title name columns rows)
    add_executable(scene-rows-${name}-test
        "${CMAKE_CURRENT_SOURCE_DIR}/scene_rows_test.cpp")
    target_include_directories(scene-rows-${name}-test PRIVATE "${MW2_RUNTIME}")
    target_compile_definitions(scene-rows-${name}-test PRIVATE
        TITLE_SCENE_COLUMNS=${columns} TITLE_SCENE_ROWS=${rows} ${ARGN})
endfunction()
scene_rows_title(console 1024 600)
scene_rows_title(bo1 1024 608 MW3_TITLE=1 BO1_TITLE=1)
scene_rows_title(bo1mp 1024 608 MW3_TITLE=1 BO1_TITLE=1 BO1_TITLE_MP=1)
scene_rows_title(bo2 880 720 MW3_TITLE=1 BO1_TITLE=1 BO2_TITLE=1)
# Black Ops III shares Black Ops II's line in render_size.h; 880x720 here is
# that line's size, kept so the line cannot lose the title unseen (its size
# was not read again in that game's code for this check).
scene_rows_title(bo3 880 720 MW3_TITLE=1 BO3_TITLE=1)
# Registered here, not in the function: the workflow's count of add_test lines
# is of lines.
add_test(NAME scene-rows-console COMMAND scene-rows-console-test)
add_test(NAME scene-rows-bo1 COMMAND scene-rows-bo1-test)
add_test(NAME scene-rows-bo1mp COMMAND scene-rows-bo1mp-test)
add_test(NAME scene-rows-bo2 COMMAND scene-rows-bo2-test)
add_test(NAME scene-rows-bo3 COMMAND scene-rows-bo3-test)

# Where a film and the bars beside it go on a frame wider than the film
# (runtime/render_size.h): Modern Warfare 2's and 3's Ultrawide picture.
add_executable(film-place-test
    "${CMAKE_CURRENT_SOURCE_DIR}/film_place_test.cpp")
target_include_directories(film-place-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME film-place COMMAND film-place-test)

# The hooks that place them (runtime/render_size.cpp), in each of Modern
# Warfare 2's and 3's executables that has the film's (its block of runtime/title.h),
# against a stand-in for the title's function that draws a film: on an
# Ultrawide frame the two bars and the film arrive at the sides and between
# them, what is drawn after a film is the title's own, and on the console's
# frame and on a 4:3 one the title's pictures arrive as it asked for them.
function(film_hook_title name)
    add_executable(film-hook-${name}-test
        "${CMAKE_CURRENT_SOURCE_DIR}/film_hook_test.cpp"
        "${MW2_RUNTIME}/render_size.cpp")
    target_include_directories(film-hook-${name}-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/stubs/film" "${MW2_RUNTIME}")
    target_compile_definitions(film-hook-${name}-test PRIVATE ${ARGN})
    if(WIN32)
        target_link_options(film-hook-${name}-test PRIVATE -static)
    endif()
endfunction()
film_hook_title(mw2 MW2_VERSION_TU0=1)
film_hook_title(mw2mp MW2_TITLE_MP=1 MW2_VERSION_TU0=1)
film_hook_title(mw2-tu6)
film_hook_title(mw3 MW3_TITLE=1)
film_hook_title(mw3mp MW3_TITLE=1 MW3_TITLE_MP=1)
# Registered here, not in the function: the workflow's count of add_test lines
# is of lines.
add_test(NAME film-hook-mw2 COMMAND film-hook-mw2-test)
add_test(NAME film-hook-mw2mp COMMAND film-hook-mw2mp-test)
add_test(NAME film-hook-mw2-tu6 COMMAND film-hook-mw2-tu6-test)
add_test(NAME film-hook-mw3 COMMAND film-hook-mw3-test)
add_test(NAME film-hook-mw3mp COMMAND film-hook-mw3mp-test)

# When the shaders the workers made at load and no draw has taken are given
# back (runtime/prepared_release.h): MW2_PREPARED_RELEASE_SECONDS.
add_executable(prepared-release-test
    "${CMAKE_CURRENT_SOURCE_DIR}/prepared_release_test.cpp")
target_include_directories(prepared-release-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME prepared-release COMMAND prepared-release-test)

# How much of a phone's memory the texture cache may hold, and when it gives
# some back (runtime/memory_policy.h): the budget by the phone's memory, the
# levels of onTrimMemory and of what the kernel has left, MW2_MEMORY_LOW_MB.
add_executable(memory-policy-test
    "${CMAKE_CURRENT_SOURCE_DIR}/memory_policy_test.cpp")
target_include_directories(memory-policy-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME memory-policy COMMAND memory-policy-test)

# Which images go past the texture cache's budget, and how large the staging of
# its uploads is (runtime/gpu/vulkan/texture_eviction.h, staging_size.h).
add_executable(texture-eviction-test
    "${CMAKE_CURRENT_SOURCE_DIR}/texture_eviction_test.cpp")
target_include_directories(texture-eviction-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME texture-eviction COMMAND texture-eviction-test)

# Which devices reset the title's occlusion brackets' queries from the host and
# which bracket does (runtime/occlusion_reset.h): MW2_HOST_QUERY_RESET, and
# the bracket the title left open, which is reset in the recording.
add_executable(occlusion-reset-test
    "${CMAKE_CURRENT_SOURCE_DIR}/occlusion_reset_test.cpp")
target_include_directories(occlusion-reset-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME occlusion-reset COMMAND occlusion-reset-test)

# The Adreno 6xx gen1 class (runtime/adreno_class.h: 615 to 619) over the chip
# names a kernel gives, and what only it is given: the shader budget the start
# compiles, the scene's floor, and the bytes the scheduler's utilization clamp
# is asked for with (runtime/android/uclamp.h). Against an Adreno 650, a 740
# and a Mali, which are left as they were.
add_executable(adreno-class-test
    "${CMAKE_CURRENT_SOURCE_DIR}/adreno_class_test.cpp")
target_include_directories(adreno-class-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME adreno-class COMMAND adreno-class-test)

# What paces a frame-rate limit (runtime/frame_rate.h): the console's blank
# at 60, 30 and 20, the display at its own rate, the limiter for the rest.
add_executable(frame-rate-test
    "${CMAKE_CURRENT_SOURCE_DIR}/frame_rate_test.cpp")
target_include_directories(frame-rate-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME frame-rate COMMAND frame-rate-test)

# When a menu is drawn slower (runtime/menu_rate.h): never in play, never in a
# match with others under the app's menu, and evenly.
add_executable(menu-rate-test
    "${CMAKE_CURRENT_SOURCE_DIR}/menu_rate_test.cpp")
target_include_directories(menu-rate-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME menu-rate COMMAND menu-rate-test)

# A press shorter than a frame is a press (runtime/tap_latch.h): a tap between two
# reads of the pad is seen once, a held button as long as it is held and no longer,
# a trigger the same at its pulled point; and the Android pad itself
# (runtime/android/input.cpp, the real file with the log and the view stubbed),
# driven as the app drives it: the touch controls, a physical pad, the sticks left alone.
add_executable(tap-latch-test
    "${CMAKE_CURRENT_SOURCE_DIR}/tap_latch_test.cpp")
target_include_directories(tap-latch-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME tap-latch COMMAND tap-latch-test)

add_executable(android-input-test
    "${CMAKE_CURRENT_SOURCE_DIR}/android_input_test.cpp"
    "${MW2_RUNTIME}/android/input.cpp")
target_include_directories(android-input-test PRIVATE "${MW2_RUNTIME}" "${MW2_RUNTIME}/android")
target_compile_definitions(android-input-test PRIVATE MW2_ANDROID)
add_test(NAME android-input COMMAND android-input-test)

# The gyroscope's noise reaches no right stick, a hand's turn still does (runtime/android/input.cpp); once as a
# title whose view is turned only by the stick, once as one that takes the turn as an angle as well.
add_executable(gyro-noise-test "${CMAKE_CURRENT_SOURCE_DIR}/gyro_noise_test.cpp" "${MW2_RUNTIME}/android/input.cpp")
target_include_directories(gyro-noise-test PRIVATE "${MW2_RUNTIME}" "${MW2_RUNTIME}/android")
target_compile_definitions(gyro-noise-test PRIVATE MW2_ANDROID)
add_test(NAME gyro-noise COMMAND gyro-noise-test)
add_executable(gyro-noise-angle-test "${CMAKE_CURRENT_SOURCE_DIR}/gyro_noise_test.cpp" "${MW2_RUNTIME}/android/input.cpp")
target_include_directories(gyro-noise-angle-test PRIVATE "${MW2_RUNTIME}" "${MW2_RUNTIME}/android")
target_compile_definitions(gyro-noise-angle-test PRIVATE MW2_ANDROID GYRO_NOISE_ANGLE T_AimAssist_TurnByStick=1 T_AIM_TURN_OWED=1)
add_test(NAME gyro-noise-angle COMMAND gyro-noise-angle-test)

# ---- the DemonWare lobby stand-in ------------------------------------------
# What MW3's multiplayer logs on to instead of its publisher's servers
# (runtime/online/demonware.cpp): the stream's framing, the player's files read
# back whole and kept in the player's own folder, the playlists as the
# aggregate the title inflates, and that bytes which are not the protocol end
# the connection or the task without a read past them or a file written. Each
# title's test is given the playlists the release ships for it
# (relay/playlists_<title>.info), which must reach the title whole.
set(MW2_RELAY "${CMAKE_CURRENT_SOURCE_DIR}/../relay")
add_executable(demonware-test
    "${CMAKE_CURRENT_SOURCE_DIR}/demonware_test.cpp"
    "${MW2_RUNTIME}/online/demonware.cpp"
    "${MW2_RUNTIME}/kernel/durable.cpp")
target_include_directories(demonware-test PRIVATE "${MW2_RUNTIME}" "${CMAKE_CURRENT_SOURCE_DIR}/stubs")
add_test(NAME demonware COMMAND demonware-test "${MW2_RELAY}/playlists_mw3.info")
# The same as Advanced Warfare's title update 17 builds it, which asks for the
# publisher's files under names of its own (social_tu20.cfg,
# playlists_tu20.aggr).
add_executable(demonware-aw17-test
    "${CMAKE_CURRENT_SOURCE_DIR}/demonware_test.cpp"
    "${MW2_RUNTIME}/online/demonware.cpp"
    "${MW2_RUNTIME}/kernel/durable.cpp")
target_include_directories(demonware-aw17-test PRIVATE "${MW2_RUNTIME}" "${CMAKE_CURRENT_SOURCE_DIR}/stubs")
target_compile_definitions(demonware-aw17-test PRIVATE AW_TITLE_MP=1 AW_TITLE_TU17=1)
add_test(NAME demonware-aw17 COMMAND demonware-aw17-test "${MW2_RELAY}/playlists_aw.info")
# And as Black Ops III builds it: the stream, and the public profile the title
# asks for before it opens Calling Cards, which is one that is not kept.
add_executable(demonware-bo3-test
    "${CMAKE_CURRENT_SOURCE_DIR}/demonware_test.cpp"
    "${MW2_RUNTIME}/online/demonware.cpp"
    "${MW2_RUNTIME}/kernel/durable.cpp")
target_include_directories(demonware-bo3-test PRIVATE "${MW2_RUNTIME}" "${CMAKE_CURRENT_SOURCE_DIR}/stubs")
target_compile_definitions(demonware-bo3-test PRIVATE BO3_TITLE=1)
add_test(NAME demonware-bo3 COMMAND demonware-bo3-test "${MW2_RELAY}/playlists_bo3.info")

# As Ghosts builds it, which shares Advanced Warfare's code.
add_executable(demonware-ghosts-test
    "${CMAKE_CURRENT_SOURCE_DIR}/demonware_test.cpp"
    "${MW2_RUNTIME}/online/demonware.cpp"
    "${MW2_RUNTIME}/kernel/durable.cpp")
target_include_directories(demonware-ghosts-test PRIVATE "${MW2_RUNTIME}" "${CMAKE_CURRENT_SOURCE_DIR}/stubs")
target_compile_definitions(demonware-ghosts-test PRIVATE MW3_TITLE=1 AW_TITLE=1 GHOSTS_TITLE=1 AW_TITLE_MP=1 GHOSTS_TITLE_MP=1)
add_test(NAME demonware-ghosts COMMAND demonware-ghosts-test "${MW2_RELAY}/playlists_ghosts.info")

# As Black Ops' two executables build it: the archive each one's online menu
# waits for, with that executable's files in it.
add_executable(demonware-bo1-test
    "${CMAKE_CURRENT_SOURCE_DIR}/demonware_test.cpp"
    "${MW2_RUNTIME}/online/demonware.cpp"
    "${MW2_RUNTIME}/kernel/durable.cpp")
target_include_directories(demonware-bo1-test PRIVATE "${MW2_RUNTIME}" "${CMAKE_CURRENT_SOURCE_DIR}/stubs")
target_compile_definitions(demonware-bo1-test PRIVATE MW3_TITLE=1 BO1_TITLE=1 BO1_TITLE_MP=1)
add_test(NAME demonware-bo1 COMMAND demonware-bo1-test "${MW2_RELAY}/playlists_bo1.info")
add_executable(demonware-bo1-zombies-test
    "${CMAKE_CURRENT_SOURCE_DIR}/demonware_test.cpp"
    "${MW2_RUNTIME}/online/demonware.cpp"
    "${MW2_RUNTIME}/kernel/durable.cpp")
target_include_directories(demonware-bo1-zombies-test PRIVATE "${MW2_RUNTIME}" "${CMAKE_CURRENT_SOURCE_DIR}/stubs")
target_compile_definitions(demonware-bo1-zombies-test PRIVATE MW3_TITLE=1 BO1_TITLE=1)
add_test(NAME demonware-bo1-zombies COMMAND demonware-bo1-zombies-test "${MW2_RELAY}/playlists_bo1.info")

# As Black Ops II's multiplayer builds it: both modes' playlists and the
# league rules in the archive, and its public matches in the lobby.
add_executable(demonware-bo2-test
    "${CMAKE_CURRENT_SOURCE_DIR}/demonware_test.cpp"
    "${MW2_RUNTIME}/online/demonware.cpp"
    "${MW2_RUNTIME}/kernel/durable.cpp")
target_include_directories(demonware-bo2-test PRIVATE "${MW2_RUNTIME}" "${CMAKE_CURRENT_SOURCE_DIR}/stubs")
target_compile_definitions(demonware-bo2-test PRIVATE MW3_TITLE=1 BO1_TITLE=1 BO2_TITLE=1 BO1_TITLE_MP=1 BO2_TITLE_MP=1)
add_test(NAME demonware-bo2 COMMAND demonware-bo2-test "${MW2_RELAY}/playlists_bo2.info" "zombies=${MW2_RELAY}/playlists_bo2_zm.info")

# ---- the release's playlists ------------------------------------------------
# Every playlists file the release ships (relay/playlists*.info) read for what
# all the titles' readers ask of one: its size, its version, playlist numbers
# used once, a rotation with a map in it, game types and categories that are
# defined. A title drops what it cannot read and says nothing, and there is no
# phone at hand when a file changes. Each title's own words and its disc's
# names are checked in relay/tests/playlists.rs.
add_executable(playlists-test
    "${CMAKE_CURRENT_SOURCE_DIR}/playlists_test.cpp")
add_test(NAME playlists COMMAND playlists-test "${MW2_RELAY}")

# ---- the pipeline cache between runs ---------------------------------------
# Whether the driver's pipeline cache is kept for the next run, by GPU and Mali
# driver release, and that a blob read back reaches the driver only when its
# VkPipelineCacheHeaderVersionOne names this device
# (runtime/gpu/vulkan/pipeline_cache_rules.h): no Mali phone is here to say so.
add_executable(pipeline-cache-test
    "${CMAKE_CURRENT_SOURCE_DIR}/pipeline_cache_test.cpp")
target_include_directories(pipeline-cache-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME pipeline-cache COMMAND pipeline-cache-test)

# ---- the executables a disc must have --------------------------------------
# The installer in the runtime (CMakeLists.txt), the Android app's check of a
# disc (android/app/build.gradle.kts) and the release workflow name them
# apart; a disc one accepts and another refuses reaches a player as a
# refusal the app's own check never gave. A script, with no build.
add_test(NAME xex-hashes
    COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/xex_hashes_test.cmake")

# ---- a warning a frame repeats is said once per thing ----------------------
# A draw asks every frame for a pipeline whose shaders are not loaded; the
# warning about it is written once per pipeline (runtime/said_once.h).
add_executable(said-once-test
    "${CMAKE_CURRENT_SOURCE_DIR}/said_once_test.cpp")
target_include_directories(said-once-test PRIVATE "${MW2_RUNTIME}")
find_package(Threads REQUIRED)
target_link_libraries(said-once-test PRIVATE Threads::Threads)
add_test(NAME said-once COMMAND said-once-test)

# ---- how a crash reaches the system's handler ------------------------------
# The last fault handler calls the one before it from the crashing thread
# (runtime/signal_forward.h), and another thread's write to a page the GPU
# watch keeps read-only is still the watch's while it runs: the system then
# records the crash, not that write (case C0009). Signals as POSIX has them:
# not on Windows, whose crash.cpp is a vectored exception handler.
if(NOT WIN32)
    add_executable(signal-forward-test
        "${CMAKE_CURRENT_SOURCE_DIR}/signal_forward_test.cpp")
    target_include_directories(signal-forward-test PRIVATE "${MW2_RUNTIME}")
    find_package(Threads REQUIRED)
    target_link_libraries(signal-forward-test PRIVATE Threads::Threads)
    add_test(NAME signal-forward COMMAND signal-forward-test)
endif()

# ---- a stack walk that faults -----------------------------------------------
# A fault inside a walk of a thread's stack ends the walk, not the process
# (runtime/unwind_guard.h): on a processor that traps a failed pointer
# authentication, the unwinder's check of a stopped thread's return address
# took SIGILL and MW3 died of the stall watch's diagnostic (case C0062).
if(NOT WIN32)
    add_executable(unwind-guard-test
        "${CMAKE_CURRENT_SOURCE_DIR}/unwind_guard_test.cpp")
    target_include_directories(unwind-guard-test PRIVATE "${MW2_RUNTIME}")
    find_package(Threads REQUIRED)
    target_link_libraries(unwind-guard-test PRIVATE Threads::Threads)
    add_test(NAME unwind-guard COMMAND unwind-guard-test)
endif()

# ---- another thread's stack, from a stall dump ------------------------------
# The stall watch and the hang monitor ask each thread for its stack with a
# signal (runtime/thread_sample.h). The thread may be inside the allocator, or
# writing to a full stderr pipe, when it is asked: its answer may neither
# allocate nor print, or the thread never comes back and the game stops (the
# ANR of 27 Dec, BACKLOG). The test puts its own lock into malloc, so it needs
# glibc's (__libc_malloc), and walks frame pointers, as the game is built with;
# without shrink-wrapping, so the functions it stops in have made their frame
# records by the time they are stopped (x86-64 has no link register to fall
# back on, as the phone's arm64 has).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(thread-sample-test
        "${CMAKE_CURRENT_SOURCE_DIR}/thread_sample_test.cpp")
    target_include_directories(thread-sample-test PRIVATE "${MW2_RUNTIME}")
    target_compile_options(thread-sample-test PRIVATE -fno-omit-frame-pointer -fno-shrink-wrap)
    set_target_properties(thread-sample-test PROPERTIES ENABLE_EXPORTS ON)
    find_package(Threads REQUIRED)
    target_link_libraries(thread-sample-test PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
    add_test(NAME thread-sample COMMAND thread-sample-test)
endif()

# ---- exit() by someone else -------------------------------------------------
# Once armed, exit() from anywhere runs the report and ends the process with
# the armed status, without the destructors registered before the latest arm
# (runtime/exit_guard.h): on a phone, a driver's compiler that called exit()
# left the audio client's binder thread reading a destroyed table (C0057).
# The test runs itself as a child for each case, so it ends real processes.
add_executable(exit-guard-test
    "${CMAKE_CURRENT_SOURCE_DIR}/exit_guard_test.cpp"
    "${MW2_RUNTIME}/exit_guard.cpp")
target_include_directories(exit-guard-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME exit-guard COMMAND exit-guard-test)

# ---- a fault after the exit was chosen ---------------------------------------
# The shutdown runs beside guest threads that cannot be stopped, and one of
# them can fault while it does (runtime/exit_fault.h). That is said in three
# lines and the shutdown ends the process with its own status; a fault in
# play, a fault in the shutdown itself and a shutdown that does not finish
# keep the full report and the fault's status. POSIX only: the fault handler
# that asks is the one of the phone and of Linux.
if(NOT WIN32)
    find_package(Threads REQUIRED)
    add_executable(exit-fault-test "${CMAKE_CURRENT_SOURCE_DIR}/exit_fault_test.cpp")
    target_include_directories(exit-fault-test PRIVATE "${MW2_RUNTIME}")
    target_link_libraries(exit-fault-test PRIVATE Threads::Threads)
    add_test(NAME exit-fault COMMAND exit-fault-test)
endif()

# ---- which copy of a save folder a copy is ----------------------------------
# The player's XUIDs are the folder's profile plus this number
# (runtime/online/copy_lock.h). It is counted in the folder: a copy alone in
# its folder is the same player in every run, whatever else the machine runs,
# and only a second copy of the same folder is a second player.
add_executable(copy-lock-test
    "${CMAKE_CURRENT_SOURCE_DIR}/copy_lock_test.cpp")
target_include_directories(copy-lock-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME copy-lock COMMAND copy-lock-test)

# ---- a network that does not answer never holds the title ---------------------
# The relay server's start runs beside the title (runtime/online/service.cpp): a
# phone with a Wi-Fi that carried nothing sat 40 to 57 seconds in the one name
# lookup of the start, with a black screen, because the lookup was made on the
# thread that starts the game. Three checks, each with the resolver, the tries
# or the relay under the test's hand:
#   online-lookup: the lookup (lookup.h): answers at once and late, fails,
#     blocks; one in flight whatever the askers; gone in a moment with the
#     resolver out.
#   online-start: the retrying start (background_start.h): not delayed whether
#     the try blocks, fails, works late or works at once; waits that double and
#     are never a loop; the owner returns at once with a try blocked.
#   online-server: the transport (server.cpp) against a relay of the test's on
#     the loopback: welcomed, a name that answers late, fails or does not come
#     back, a relay that refuses or says nothing, Cancel.
find_package(Threads REQUIRED)
add_executable(online-lookup-test
    "${CMAKE_CURRENT_SOURCE_DIR}/online_lookup_test.cpp")
target_include_directories(online-lookup-test PRIVATE "${MW2_RUNTIME}")
target_link_libraries(online-lookup-test PRIVATE Threads::Threads)
if(WIN32)
    target_link_libraries(online-lookup-test PRIVATE ws2_32)
endif()
add_test(NAME online-lookup COMMAND online-lookup-test)
set_tests_properties(online-lookup PROPERTIES TIMEOUT 60)
add_executable(online-start-test
    "${CMAKE_CURRENT_SOURCE_DIR}/online_start_test.cpp")
target_include_directories(online-start-test PRIVATE "${MW2_RUNTIME}")
target_link_libraries(online-start-test PRIVATE Threads::Threads)
add_test(NAME online-start COMMAND online-start-test)
set_tests_properties(online-start PROPERTIES TIMEOUT 60)
add_executable(online-server-test
    "${CMAKE_CURRENT_SOURCE_DIR}/online_server_test.cpp"
    "${MW2_RUNTIME}/online/server.cpp")
target_include_directories(online-server-test PRIVATE "${MW2_RUNTIME}" "${CMAKE_CURRENT_SOURCE_DIR}/.." "${CMAKE_CURRENT_SOURCE_DIR}/stubs")
target_link_libraries(online-server-test PRIVATE Threads::Threads)
if(WIN32)
    target_link_libraries(online-server-test PRIVATE ws2_32)
endif()
add_test(NAME online-server COMMAND online-server-test)
# Its cases that wait out a relay's silence take five to seven seconds each.
set_tests_properties(online-server PROPERTIES TIMEOUT 120)
add_test(NAME online-server-exit COMMAND online-server-test exit)
set_tests_properties(online-server-exit PROPERTIES TIMEOUT 60)
# The question the relay's start asks the public resolvers when neither the
# address the system's resolver gave nor the relay's last known one answers,
# with MW2_SERVER_PUBLIC_DNS (runtime/online/dns_query.h; C0424: a router's
# cache with the relay's address of weeks before), and the reading of their
# answer: the A records, past a CNAME, and nothing from what is not one; an
# answer without an address still ends the wait for that resolver.
add_executable(dns-query-test
    "${CMAKE_CURRENT_SOURCE_DIR}/dns_query_test.cpp")
target_include_directories(dns-query-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME dns-query COMMAND dns-query-test)
# The address the project's relay was last known at, which the start tries
# before anything else when the system's address does not answer
# (runtime/online/known_address.h): only for that relay's name, however it is
# written, and the release notes' address (MW2_SERVER_KNOWN) in place of the
# built-in one when it is an IPv4 address.
add_executable(known-address-test
    "${CMAKE_CURRENT_SOURCE_DIR}/known_address_test.cpp")
target_include_directories(known-address-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME known-address COMMAND known-address-test)

# ---- friends, parties and lobby codes ----------------------------------------
# The friends server's client (runtime/online/social_client.cpp) without a
# server: every message and answer it knows, what it asks and when, and that a
# dropped connection or bytes that are not the protocol leave nothing behind.
# And a private lobby's code (lobby_code.cpp), asked and answered between
# copies (players.cpp) over a relay in the test's memory, where a stranger
# listens, repeats and changes what he hears.
add_executable(social-client-test
    "${CMAKE_CURRENT_SOURCE_DIR}/social_client_test.cpp"
    "${MW2_RUNTIME}/online/social_client.cpp")
target_include_directories(social-client-test PRIVATE "${MW2_RUNTIME}")
target_link_libraries(social-client-test PRIVATE Threads::Threads)
add_test(NAME social-client COMMAND social-client-test)
set_tests_properties(social-client PROPERTIES TIMEOUT 60)
add_executable(lobby-code-test
    "${CMAKE_CURRENT_SOURCE_DIR}/lobby_code_test.cpp"
    "${MW2_RUNTIME}/online/lobby_code.cpp"
    "${MW2_RUNTIME}/online/players.cpp"
    "${MW2_RUNTIME}/online/social_client.cpp"
    "${MW2_RUNTIME}/kernel/sha.cpp")
target_include_directories(lobby-code-test PRIVATE "${MW2_RUNTIME}" "${CMAKE_CURRENT_SOURCE_DIR}/stubs")
target_link_libraries(lobby-code-test PRIVATE Threads::Threads)
add_test(NAME lobby-code COMMAND lobby-code-test)
set_tests_properties(lobby-code PROPERTIES TIMEOUT 60)
# The client as a process the Android app's test of a real server talks to
# (SocialServerTest.kt); it is no test by itself.
add_executable(social-host "${CMAKE_CURRENT_SOURCE_DIR}/social_host.cpp" "${MW2_RUNTIME}/online/social_client.cpp")
target_include_directories(social-host PRIVATE "${MW2_RUNTIME}")
target_link_libraries(social-host PRIVATE Threads::Threads)

# ---- whose a slot is, in a match with bots ----------------------------------
# The test the title's own kick is overruled by (runtime/bot_slot.h, bots.cpp):
# Call of Duty 4's script kicks a client with no stats in an online game, which
# a bot has none of. A bot this copy added is left alone, and nobody else is: a
# remote player, the host's own client and a slot no bot of ours holds never are.
add_executable(bot-slot-test
    "${CMAKE_CURRENT_SOURCE_DIR}/bot_slot_test.cpp")
target_include_directories(bot-slot-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME bot-slot COMMAND bot-slot-test)

# ---- bots in a public lobby nobody joins -------------------------------------
# When a lobby is filled, with how many bots, who makes room for whom and when
# it stays as it was (runtime/bot_backfill.h). bot_backfill.cpp itself is built
# beside bots.cpp below.
add_executable(bot-backfill-test
    "${CMAKE_CURRENT_SOURCE_DIR}/bot_backfill_test.cpp")
target_include_directories(bot-backfill-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME bot-backfill COMMAND bot-backfill-test)

# ---- which default class a bot asks for -------------------------------------
# MW2_BOT_CLASS=<1-5|random> and the console's `bots class` (runtime/bot_class.h,
# bots.cpp, C0436): a player's answer is read, one that is not an answer keeps
# the setting, a pinned class is every bot's and an unpinned bot takes the draw.
add_executable(bot-class-test
    "${CMAKE_CURRENT_SOURCE_DIR}/bot_class_test.cpp")
target_include_directories(bot-class-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME bot-class COMMAND bot-class-test)

# ---- bot roles, flanking headings, combat spacing and learned waypoints ------
# Pure tactical rules used by runtime/bots.cpp (runtime/bot_tactics.h, C0727).
add_executable(bot-tactics-test
    "${CMAKE_CURRENT_SOURCE_DIR}/bot_tactics_test.cpp")
target_include_directories(bot-tactics-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME bot-tactics COMMAND bot-tactics-test)

# runtime/bots.cpp itself compiles for each title it serves (C0436: the pin was
# first written without any build of the file). The recompiled code does not
# exist here, so stubs/bots stands in for ppc_recomp_shared.h and the game
# library's split (MW2_SPLIT_GAME) is the one that needs no recompiled symbols;
# the object is built, not linked, and a title.h that no longer fits bots.cpp
# fails this test as it fails a game build. Each ctest builds its own object.
# bots.cpp is one `#ifdef T_SV_BotUserMoves` for a title that has the hook, so a
# title that is not named right (MW2's disc version needs MW2_VERSION_TU0, as the
# root CMakeLists has it) compiles to an empty object and passes; the guard
# source (bots_compile_guard.cpp) is built with it and fails if the hook is not
# there. The tests are registered below, one add_test line each (the workflow
# counts the lines), and share a lock: they build in one directory.
function(mw2_bots_compile_object name)
    add_library(bots-compile-${name} OBJECT EXCLUDE_FROM_ALL
        "${MW2_RUNTIME}/bots.cpp" "${MW2_RUNTIME}/bot_backfill.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/bots_compile_guard.cpp")
    target_include_directories(bots-compile-${name} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/stubs/bots" "${MW2_RUNTIME}")
    target_compile_definitions(bots-compile-${name} PRIVATE MW2_SPLIT_GAME=1 ${ARGN})
endfunction()

mw2_bots_compile_object(mw2mp MW2_TITLE_MP=1 MW2_VERSION_TU0=1)
mw2_bots_compile_object(mw3mp MW3_TITLE=1 MW3_TITLE_MP=1)
mw2_bots_compile_object(cod4mp MW3_TITLE=1 COD4_TITLE=1 COD4_TITLE_MP=1)
mw2_bots_compile_object(cod4mptu4 MW3_TITLE=1 COD4_TITLE=1 COD4_TITLE_MP=1 COD4_TU4=1)
add_test(NAME bots-compile-mw2mp
    COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target bots-compile-mw2mp)
add_test(NAME bots-compile-mw3mp
    COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target bots-compile-mw3mp)
add_test(NAME bots-compile-cod4mp
    COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target bots-compile-cod4mp)
add_test(NAME bots-compile-cod4mptu4
    COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target bots-compile-cod4mptu4)
set_tests_properties(bots-compile-mw2mp bots-compile-mw3mp bots-compile-cod4mp bots-compile-cod4mptu4
    PROPERTIES RESOURCE_LOCK bots_compile)
mw2_bots_compile_object(wawmp MW3_TITLE=1 WAW_TITLE=1 WAW_TITLE_MP=1)
mw2_bots_compile_object(wawmptu7 MW3_TITLE=1 WAW_TITLE=1 WAW_TITLE_MP=1 WAW_TU7=1)
add_test(NAME bots-compile-wawmp
    COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target bots-compile-wawmp)
add_test(NAME bots-compile-wawmptu7
    COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target bots-compile-wawmptu7)
set_tests_properties(bots-compile-wawmp bots-compile-wawmptu7 PROPERTIES RESOURCE_LOCK bots_compile)

# ---- a game left in the background ------------------------------------------
# The gate the frame loop and the mixer stop at while the app is not in front
# (runtime/pause_gate.h): Modern Warfare 3's multiplayer went on at 240% of
# the processor on an AYN Thor behind another app. A closed gate holds every thread that reaches
# it until it opens or the run ends, and an opening is never missed.
add_executable(pause-gate-test
    "${CMAKE_CURRENT_SOURCE_DIR}/pause_gate_test.cpp")
target_include_directories(pause-gate-test PRIVATE "${MW2_RUNTIME}")
find_package(Threads REQUIRED)
target_link_libraries(pause-gate-test PRIVATE Threads::Threads)
add_test(NAME pause-gate COMMAND pause-gate-test)
set_tests_properties(pause-gate PROPERTIES TIMEOUT 60)

# ---- a game away with other players in it is kept for a bound, then left ------
# What a game does while it is not in front (runtime/away_policy.h, away.h):
# held when nobody else is in it, kept dark for ten minutes at most when others
# are, and then left. A hosted Advanced Warfare match was found on a Retroid
# Pocket Flip 2 after fifteen hours behind a screen that was off.
add_executable(away-policy-test
    "${CMAKE_CURRENT_SOURCE_DIR}/away_policy_test.cpp")
target_include_directories(away-policy-test PRIVATE "${MW2_RUNTIME}")
target_link_libraries(away-policy-test PRIVATE Threads::Threads)
add_test(NAME away-policy COMMAND away-policy-test)
set_tests_properties(away-policy PROPERTIES TIMEOUT 60)

# ---- a flip the title waits for is not held back -----------------------------
# While away, the blank timer stops only once the title's last swap has had the
# blanks that flip it (runtime/gpu/blank_hold.h): Black Ops III's render thread
# spun at a whole core in the background polling for a flip that never came.
# A render thread that polls so and the timer are both held, go on at the
# resume, and are not held with other players heard.
add_executable(blank-hold-test
    "${CMAKE_CURRENT_SOURCE_DIR}/blank_hold_test.cpp")
target_include_directories(blank-hold-test PRIVATE "${MW2_RUNTIME}")
target_link_libraries(blank-hold-test PRIVATE Threads::Threads)
add_test(NAME blank-hold COMMAND blank-hold-test)
set_tests_properties(blank-hold PROPERTIES TIMEOUT 60)

# ---- a stall is not a pause --------------------------------------------------
# The watchdog that dumps every thread when the title's frames stop
# (runtime/stall_watch.h) leaves out the time the app's pause held the run, and
# times again from the resume; a real stall after it still fires.
add_executable(stall-watch-test
    "${CMAKE_CURRENT_SOURCE_DIR}/stall_watch_test.cpp")
target_include_directories(stall-watch-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME stall-watch COMMAND stall-watch-test)

# ---- a title that has stopped is not a driver that draws nothing -------------
# When the title's main thread last came round (runtime/title_pulse.h): quiet
# from its start, from each time it asks for a controller after that, and not
# while the app is behind another. FrameWatch.kt reads it to tell a minute of
# black from a stopped title from a driver's.
add_executable(title-pulse-test
    "${CMAKE_CURRENT_SOURCE_DIR}/title_pulse_test.cpp")
target_include_directories(title-pulse-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME title-pulse COMMAND title-pulse-test)

# Which event's reset is the job worker's hold on the console's hardware
# thread 1, which is left out (runtime/processor_share.h).
add_executable(processor-share-test
    "${CMAKE_CURRENT_SOURCE_DIR}/processor_share_test.cpp")
target_include_directories(processor-share-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME processor-share COMMAND processor-share-test)

# The level a stack dump is written at (runtime/stack_dump_level.h): a fault's
# report and a hang's dump stay [E]; a stall's sample is [I].
add_executable(stack-dump-level-test
    "${CMAKE_CURRENT_SOURCE_DIR}/stack_dump_level_test.cpp")
target_include_directories(stack-dump-level-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME stack-dump-level COMMAND stack-dump-level-test)

# ---- progress read as unlocked, saved as earned -----------------------------
# The rule of a value the menus read where it lives (runtime/unlock_raised.h):
# raised between the title's reads and writes, the player's own to a script
# that decides what is recorded and to the save, so a mission finished with
# everything unlocked is recorded as it would be without.
add_executable(unlock-raised-test
    "${CMAKE_CURRENT_SOURCE_DIR}/unlock_raised_test.cpp")
target_include_directories(unlock-raised-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME unlock-raised COMMAND unlock-raised-test)

# ---- D3D's frames-a-second counter in whole blanks ---------------------------
# The rule World at War's effects' budget is answered by (runtime/
# blank_locked_rate.h): the title's own measure of a steady 60 reads 60 in
# every frame, a frame more than a quarter of a blank late reads 30, then 20,
# and 60 and above stays as measured.
add_executable(blank-locked-rate-test
    "${CMAKE_CURRENT_SOURCE_DIR}/blank_locked_rate_test.cpp")
target_include_directories(blank-locked-rate-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME blank-locked-rate COMMAND blank-locked-rate-test)

# ---- one sample or the player's count ------------------------------------------
# runtime/gpu/vulkan/msaa_choice.h: MW2_NO_MSAA=1 (the phone's default, the app's Off and
# FXAA) draws 1x unless MW2_MSAA=<n> of 2 to 8 is set, which stands over it; the
# renderer's and the launcher's wiring of it (the test reads their sources).
add_executable(msaa-choice-test
    "${CMAKE_CURRENT_SOURCE_DIR}/msaa_choice_test.cpp")
target_include_directories(msaa-choice-test PRIVATE "${MW2_RUNTIME}")
target_compile_definitions(msaa-choice-test PRIVATE MW2_RUNTIME_DIR="${MW2_RUNTIME}")
add_test(NAME msaa-choice COMMAND msaa-choice-test)

# ---- the graphics driver's variables from a game folder's .env ---------------
# settings::LoadDriverVariables (runtime/settings.cpp): the Android app's only
# way to give Turnip an FD_DEV_FEATURES or a TU_DEBUG. FD_, TU_, IR3_ and MESA_
# names, and a community PanVK's PANVK_, PAN_ and BIFROST_; the environment's own value wins; no MW2_ switch, no LD_PRELOAD.
add_executable(driver-variables-test
    "${CMAKE_CURRENT_SOURCE_DIR}/driver_variables_test.cpp"
    "${MW2_RUNTIME}/settings.cpp")
target_include_directories(driver-variables-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME driver-variables COMMAND driver-variables-test)

# ---- the key that loses the Vulkan device on purpose --------------------------
# MW2_DEBUG_LOSE_DEVICE=<seconds> (runtime/gpu/vulkan/lose_device.h): off unless
# it is a number of seconds, 0 a value and not off, a misspelt one never loses
# the device, and the loss begins at its second and stays begun.
add_executable(lose-device-test
    "${CMAKE_CURRENT_SOURCE_DIR}/lose_device_test.cpp")
target_include_directories(lose-device-test PRIVATE "${MW2_RUNTIME}")
add_test(NAME lose-device COMMAND lose-device-test)

# ---- the field of view where the aim assist keeps the turn rate's scale ----
# Black Ops' two executables (runtime/field_of_view.cpp with their entries of
# runtime/title.h) against stand-ins for the title's three functions: the
# view widens by MW2_FOV / 65 and stops at 170, the hip's turn rate and
# sensitivity scales stay 1, a state not in use is not written, 65 changes
# nothing.
function(field_of_view_title name)
    add_executable(field-of-view-${name}-test
        "${CMAKE_CURRENT_SOURCE_DIR}/field_of_view_test.cpp"
        "${MW2_RUNTIME}/field_of_view.cpp")
    target_include_directories(field-of-view-${name}-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/stubs/fov" "${MW2_RUNTIME}")
    target_compile_definitions(field-of-view-${name}-test PRIVATE ${ARGN})
    if(WIN32)
        target_link_options(field-of-view-${name}-test PRIVATE -static)
    endif()
endfunction()
field_of_view_title(bo1 MW3_TITLE=1 BO1_TITLE=1)
field_of_view_title(bo1mp MW3_TITLE=1 BO1_TITLE=1 BO1_TITLE_MP=1)
# Registered here, not in the function: the workflow's count of add_test lines
# is of lines, and a function's one line would register two checks.
add_test(NAME field-of-view-bo1 COMMAND field-of-view-bo1-test)
add_test(NAME field-of-view-bo1mp COMMAND field-of-view-bo1mp-test)
# Black Ops II's two executables the same way: its three functions are Black
# Ops' with the offsets moved, and its campaign has one cg (no stride).
field_of_view_title(bo2 MW3_TITLE=1 BO1_TITLE=1 BO2_TITLE=1)
field_of_view_title(bo2mp MW3_TITLE=1 BO1_TITLE=1 BO1_TITLE_MP=1 BO2_TITLE=1 BO2_TITLE_MP=1)
add_test(NAME field-of-view-bo2 COMMAND field-of-view-bo2-test)
add_test(NAME field-of-view-bo2mp COMMAND field-of-view-bo2mp-test)
# Modern Warfare 2's multiplayer, the disc's executable: no CG_CalcFov, the aim
# state in a register, and a turn rate's factor kept against 65 degrees alone,
# so the hip is read with cg_fovScale: split screen's hip turns as the
# console's does there. The second factor (+292) is left to the title.
add_executable(field-of-view-mw2mp-test
    "${CMAKE_CURRENT_SOURCE_DIR}/field_of_view_mw2mp_test.cpp"
    "${MW2_RUNTIME}/field_of_view.cpp")
target_include_directories(field-of-view-mw2mp-test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/stubs/fov" "${MW2_RUNTIME}")
target_compile_definitions(field-of-view-mw2mp-test PRIVATE MW2_TITLE_MP=1 MW2_VERSION_TU0=1)
if(WIN32)
    target_link_options(field-of-view-mw2mp-test PRIVATE -static)
endif()
add_test(NAME field-of-view-mw2mp COMMAND field-of-view-mw2mp-test)

if(WIN32)
    # The same rule the game is linked with: no C++ runtime beside the
    # executable. Without it a check that pulls in one more libstdc++ symbol
    # than the shell's PATH can supply -- a std::filesystem one, say -- fails at
    # process start (0xc0000139, or 0xc0000135 for a missing libc++.dll) instead
    # of failing on the code under test, and a check that never starts looks like
    # a check that never ran. Every check in this file, so a new one needs no line.
    get_property(checkTargets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(check ${checkTargets})
        get_target_property(checkType ${check} TYPE)
        if(checkType STREQUAL "EXECUTABLE")
            target_link_options(${check} PRIVATE -static)
        endif()
    endforeach()
endif()
