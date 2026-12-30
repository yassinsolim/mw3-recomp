# Title updates

A title update (TU) is the console's patch to a game. The package holds XEX
patches (`*.xexp`), which change the disc's executables, and often data files.
Recompiled code matches exactly one executable, so an updated executable needs
its own build. This page says which executables each of the nine Android ports
runs.

## Readiness

"Disc" means the executable as it is on the USA/Europe disc. No port ships a
title update or any game file.

| Game | What the port runs | Title update | Executables the port takes from the update | Compatibility Packs | Libraries |
|---|---|---|---|---|---|
| Modern Warfare 2 | Disc (TU0) in the app; TU6 in desktop builds by default and in the `.tu6` apps | TU6, separate builds only; not in the `mw2` app | Campaign, multiplayer | None | `mw2`, `mw2mp` (disc) |
| Modern Warfare 3 | Disc | Not supported | None | None | `mw3`, `mw3mp` |
| Call of Duty 4 | Disc; multiplayer at TU4 if the player adds it | TU4, optional | Multiplayer | None | `cod4`, `cod4mp`, `cod4mptu4` |
| Advanced Warfare | Disc; multiplayer at TU17 if the player adds it | TU17, optional | Multiplayer | 1 to 6 | `aw`, `awmp`, `awmp17` |
| Black Ops III | Its newest update only | Required | Multiplayer, Zombies (the disc has no campaign) | 1 and 2 | `bo3`, `bo3zm` |
| World at War | Disc; campaign and multiplayer at TU7 if the player adds it | TU7, optional; the map packs are for it | Campaign (with Nazi Zombies), multiplayer | None | `waw`, `wawmp`, `wawtu7`, `wawmptu7` |
| Black Ops | Disc | Not supported | None | None | `bo1`, `bo1mp` |
| Ghosts | Disc | Not supported | None | None | `ghosts`, `ghostsmp` |
| Black Ops II | Disc; campaign and multiplayer at TU18 if the player adds it | TU18, optional | Campaign, multiplayer (with Zombies) | None | `bo2`, `bo2mp`, `bo2tu18`, `bo2mptu18` |

## How a title update is used

This applies to Call of Duty 4, Advanced Warfare, Black Ops III, World at War
and Black Ops II. Modern Warfare 2's TU6 builds are described in its own section.

1. **The player's package.** The player copies the package from their own
   console, from `Content\0000000000000000\<title id>\000B0000`, into the
   `dlc` folder: with **Add DLC** in the app, or into
   `Android/data/<app>/files/dlc/` or a `dlc` folder beside the disc image. On
   desktop it is `MW2_DLC_DIR` or a `dlc` folder beside the game folder
   ([dlc.md](dlc.md)). Nothing is downloaded or shipped.
2. **The patch.** At every start the runtime applies the package's `.xexp` to
   the disc's `.xex` in memory (`runtime/install/install.cpp`).
3. **The check.** The patched image is compared by SHA-256 with the one the
   build was made for. A package that makes another image is not used, and any
   further update package is tried.
4. **The build.** The matching update-specific recompiled library runs that
   image. For the on-device build, the app writes the patched executable once
   so the recompiler can read it (`MakeUpdatedExecutable`,
   [ondevice-build.md](ondevice-build.md)).

In the apps where the update is optional, the updated game is used when the
package, the Compatibility Packs it needs and the built code are all present.
Otherwise the disc's game runs (`TitleUpdate` in
`android/app/src/main/java/com/mw2/recomp/Dlc.kt`).

## The games

### Modern Warfare 2

- The `mw2` Android app plays the disc's executables (version 1.0.557). Its
  README lists title update 6 as not in that app (`README-MW2.md`).
- Title update 6 changes `default.xex` and `default_mp.xex`, and brings
  `patch_mp.ff`, `dlc1_ui_mp.ff` and `dlc2_ui_mp.ff` (`CMakeLists.txt`,
  `CROSSPLAY.md`). Desktop builds use it by default; `VERSION=tu0` builds the
  disc's (`build.sh`). On Android it is in separate campaign and multiplayer
  apps, `.sp.tu6` and `.mp.tu6` ([MW2-ANDROID.md](MW2-ANDROID.md)).
- Unlike the other games here, the TU6 apps and the PC launcher download the
  update package at setup (`MW2_TU6_URL` in `android/app/build.gradle.kts`,
  `kUpdateUrl` in `launcher/setup.cpp`). A desktop build from source takes the
  builder's own package (`TU=` in `build.sh`).
- TU6 plays only with TU6 (`CROSSPLAY.md`).
- Map packs need no Compatibility Packs ([dlc.md](dlc.md)).

### Modern Warfare 3

- Not supported: the port plays the disc's executables (`CMakeLists.txt`,
  [MW3-BRINGUP.md](MW3-BRINGUP.md)).
- Map packs, Survival maps and Special Ops missions work without an update.
  Chaos mode is code of a title update and is not there ([dlc.md](dlc.md)).

### Call of Duty 4

- Title update 4 is optional. The disc's version stays the default and fully
  supported: without the package nothing changes, and no setting is needed.
- **The package** is the player's own (title id `415607E6`, media id
  `15E8CF88`, content type `000B0000`). It goes into the `dlc` folder, through
  **Add DLC** in the app. No Compatibility Packs are needed. It holds
  `default.xexp`, `default_mp.xexp` and `patch_mp.ff`.
- **The package that was read** is 1,441,792 bytes (338 blocks), SHA-256
  `43c7e3e165acbcfe6ecf898df42a22c786de99091f8b580f1f2e9bd39424fd37`, under
  the name it is downloaded by, `TU_10LC1V6_0000004000000.0000000000101`. The
  name a console's hard disk gives it was not seen, so the app names the
  folder (`Content\0000000000000000\415607E6\000B0000`) and no file.
- **Which update a package is.** The header says version 1 and base version 1,
  which is the disc's version and says nothing of the update. The name the
  console shows does: "Call of Duty 4 Modern Warfare Title Update #4". A
  package whose name ends in another number is refused when it is added; one
  whose name has no number is taken, and the image's SHA-256 decides when the
  code is built (`UpdateNeeds.kt`).
- **Campaign:** the package's campaign patch makes an image identical to the
  disc's (SHA-256
  `643fb33e0daf41f13187129fa4c99700113117ce3fb265ed26f3acc1f373dfcc`), so the
  campaign stays `cod4` with or without the update (`tools/exe_report.py`).
- **Multiplayer:** `cod4mptu4`, built from `default_mp.xex` as the update makes
  it: XEX version `0x401`, entry point `0x82103B50`, image SHA-256
  `6c58f02231ca9f42107d1c31465827c0f80313f1dba1e924830c3ad4934ef4a9`
  (`config/COD4MP.tu4.toml`, the generated
  `config/cod4mp_switch_tables.tu4.toml`, `config/abi/cod4mptu4`, the
  `COD4_TU4` block of `runtime/title.h`). The app builds it on the device once
  the package is there, as Advanced Warfare's does; until then, and if the
  build fails, the disc's multiplayer plays.
- **How the addresses were found.** Each address of the disc's multiplayer
  block in `runtime/title.h` was found again in the updated image: the function
  with the same instructions, linker-filled immediates and branch targets
  aside, called by the same callers, and each datum by the instructions that
  load it there. None was carried over unchecked.
- **The update's file.** The updated multiplayer reads `update:\patch_mp.ff`,
  which the disc has not. The runtime mounts the package as `update:`
  (`runtime/kernel/content.cpp`).
- **Map packs.** The updated image has the strings `%s:\mappack1.id` and
  `%s:\mappack2.id`, which the disc's has not, so it likely reads the Variety
  Map Pack's marker itself. No real pack was at hand: untested.
- **Matches:** the TU4 multiplayer's network protocol is 153, the disc's is
  84, and the two are listed apart (`runtime/online/steam.cpp`), so TU4 and
  disc builds cannot join each other's matches.
- **On a device.** On an AYN Thor (Adreno 740, 30 December 2026) the app
  checked the package, built `cod4mptu4` in 70 seconds and played Crash with
  six bots, which join with protocol 153, for a minute at 60 frames a second.
  With the package taken out again the disc's multiplayer played the same
  match. A match between two devices was not tried.
- **The main menu.** The update puts *Download Maps* first, where the disc has
  *Xbox LIVE*. The runtime has no marketplace, so it does nothing. A scripted
  run goes one down before it confirms; without a mode entered, `map` ends in
  `EXE_LOSTCONNECTION` ([gameplay.md](gameplay.md)).
- **Not done:** the PC setup scripts (`setup/setup.sh`, `setup/setup.ps1`) do
  not prepare the update's library; only the app's build on the device does.

### Advanced Warfare

- Title update 17 is optional and is used for the multiplayer only
  (`default_mp.xexp`). The map packs and Exo Zombies need it
  ([dlc.md](dlc.md#advanced-warfare-map-packs-and-exo-zombies),
  `README-AW.md`).
- The package also has a campaign patch. The port does not apply it: the
  patcher refuses it, so the campaign and its main menu stay the disc's.
- The player's package is `tu00000010_00000000` or `tu00000015_00000000` (the
  update for two pressings of the disc), title id `41560914`. It also needs all
  six Compatibility Packs.
- The image is SHA-256
  `9112629a870d860e17f4f30abe3c1c60ae2919d9697e58ddf12552ab74efaf55`
  (`config/AWMP.tu17.toml`, `config/abi/awmp17`, `AW_TITLE_TU17`).

### Black Ops III

- A title update is required. There are no disc builds: `bo3` (multiplayer,
  `default.xex`) and `bo3zm` (Zombies, `default_zm.xex`) are both made from the
  update, version 0.0.8.5 (`config/BO3.toml`, `config/BO3ZM.toml`,
  `README-BO3.md`).
- The player's package is the newest update, `tu00000005_00000000` of exactly
  116,740,096 bytes, and Compatibility Packs 1 and 2. Older updates have the
  same file name and are refused (`UpdateNeeds.kt`,
  [BO3-BRINGUP.md](BO3-BRINGUP.md)).
- Image SHA-256: multiplayer
  `1368d16af20790dd735b82edf700fdf2dfacdbb42f4755fc55f62938fd31d454`, Zombies
  `c30f6d88a19390dea7515442289d42188b866e327098eddede1785ec536c86f8`
  (`runtime/install/install.cpp`).

### World at War

- Title update 7 is optional and changes both executables. The disc's version
  stays the default; without the package nothing changes. The map packs are for
  the updated game
  ([dlc.md](dlc.md#world-at-war-map-packs-and-the-later-zombie-maps)).
- **The package** is the player's own (title id `4156081C`, media id
  `17723718`, content type `000B0000`), through **Add DLC**. No Compatibility
  Packs are needed. It holds `default.xexp`, `default_mp.xexp`, `default.ff`,
  `patch.ff`, `patch_mp.ff`, `patch_ui.ff` and `patch_ui_mp.ff`, which the
  updated game reads through `update:` (`runtime/kernel/content.cpp`).
- **The package that was read** is 3,698,688 bytes (885 blocks), SHA-256
  `72cc828ce20141f6616c5c0c2766ca7ee21d0bd64edf0746d58a22e21f392597`, under
  the name `TU_10LC20S_0000010000000.00000000001O8`. The name a console's hard
  disk gives it was not seen.
- **Which update a package is.** The header says version 8, as the disc's does.
  The name says it: "Call of Duty: World at War Title Update #7", read as Call
  of Duty 4's is (`UpdateNeeds.kt`).
- **Image SHA-256** (`runtime/install/install.cpp`): campaign
  `ce74b2f5970ed1ed1c0a0021e880436d38c8ebbb6f1a7a3d1d8ab3c360fe6371`,
  multiplayer
  `9463e1e3b4f36e67044e3ec51c98ce2d64f67405f3167385384d194a9940d9e8`, version
  `0x1800`. The disc's executables are stored without compression and the
  updated multiplayer's image is smaller than the disc's: the patched file
  keeps the rest of the old one behind it, which `install::xex::Image` and
  `tools/exe_report.py` cut off at the header's image size.
- **The builds** are `wawtu7` and `wawmptu7` (`config/WAW.tu7.toml`,
  `config/WAWMP.tu7.toml`, `config/abi/wawtu7`, `config/abi/wawmptu7`, the
  `WAW_TU7` blocks of `runtime/title.h`).
- **How the addresses were found.** As Call of Duty 4's: each function and
  datum of the disc's blocks was found again in the updated executable by its
  instructions, callers and the code that loads it. The weakest is the
  campaign's `T_DATA_EffectLimitPixels`, which one place alone vouches for.
- **Saves.** The updated campaign writes save version 296, the disc's 294. By
  its code it reads the disc's saves; the disc's version refuses the updated
  ones. Neither was tried with a save of the other version.
- **Matches.** The network protocol is 104 in the updated multiplayer (92 on
  the disc) and 66 in the updated campaign (54), so the two versions do not
  meet.
- **What was verified**, on Windows (30 December 2026, NVIDIA GeForce RTX 5080),
  with the disc image, the real package in `MW2_DLC_DIR` and both executables
  made from it: the update's image is accepted and `update:` is mounted; the
  title screen; Nacht der Untoten started with `MW2_CONTENT_LEVEL` (round 1,
  500 points, a zombie at the barrier; no round was played); Semper Fi through
  its opening scene to where the player holds a gun on the beach, with two checkpoints
  written; a System Link match on Dome with seven bots, a class chosen, 82
  kills in 170 s at 58 to 60 presents a second.
- **What was not**: a map pack, a device, the build of the two executables on a
  phone, a match between two copies, co-op, resuming a checkpoint.

### Black Ops

- Not supported: the port plays the disc's executables (`README-BO1.md`,
  [BO1-BRINGUP.md](BO1-BRINGUP.md)).
- Missing: the update, the map packs and the later Zombies maps. The bring-up
  notes that another project's recompilation uses title update 11; this port
  does not.

### Ghosts

- Not supported: the port plays the disc's executables (`README-GHOSTS.md`).
  The app takes the discs' content only.
- Missing: the update and the map packs. No package of either was at hand
  ([GHOSTS-BRINGUP.md](GHOSTS-BRINGUP.md)). The runtime mounts the packs the
  disc's version asks for ([dlc.md](dlc.md#ghosts-map-packs)); the app does
  not offer them.

### Black Ops II

- Title update 18 is optional. It changes the campaign (`default.xexp`) and the
  multiplayer with Zombies (`default_mp.xexp`), and brings data files
  ([BO2-BRINGUP.md](BO2-BRINGUP.md), "Title update 18").
- The player's package is `tu00000002_00000000`, title id `415608C3`, media id
  `05C7492A`. No Compatibility Packs are needed. The DLC packs need the
  update's code.
- Image SHA-256: campaign
  `a87f13b196f5170e48b925a9fa0ed707de488a143a625e04860e4d70ebf70813`,
  multiplayer
  `edc4b04b2eb536718af3bf6e25704527e8971be8ac5252bd4881bc146c90d609`
  (`runtime/install/install.cpp`).
- Device testing of the updated game with packs is limited to what
  `README-BO2.md` reports.

## Adding support for another update

The list follows the files of Black Ops II's title update 18.

1. **Executables.** Apply the player's `.xexp` files to the disc's executables
   with `tools/xexpatch.cpp`, into `<game>/tuN/`. Never commit them or the
   package. Compare each patched image with the disc's: where they are
   identical, keep the disc's library.
2. **Recompiler config.** Write `config/<TITLE>.tuN.toml` for each changed
   executable and name the build in `tools/title.py`. Its switch tables,
   `config/<title>_switch_tables.tuN.toml`, are generated (XenonAnalyse, then
   `tools/intext_switch_tables.py`) and not committed: add them and the ppc
   folder to `.gitignore`. For Black Ops II, `tools/map_bo2_tu18.py` finds the
   disc build's functions and data in the updated one.
3. **Generated-code record.** Add `config/abi/<library>/`
   (`generated_code.sha256`, `kernel_imports.list`, `ppc_config.h`).
4. **Build.** In `CMakeLists.txt`, add the build's ppc folder and compile
   definition. Name the other executable's library in `cmake/android.cmake`
   (`mw2_other_library`).
5. **Addresses.** Add the update's blocks to `runtime/title.h`, with every
   address found again in the updated executable.
6. **Runtime.** In `runtime/install/install.cpp`, add the image hashes, the
   patch and update names, the missing and unfit messages and the hash that
   `MakeUpdatedExecutable` expects. Where the update's files are needed, extend
   the guards in `runtime/kernel/content.cpp`, `kernel.cpp` and `files.cpp`.
7. **Network.** Keep the builds that cannot play together apart (protocol, and
   the listing version in `runtime/online/steam.cpp`).
8. **App.** In `android/app/build.gradle.kts`, set `LIBRARY_SP_UPDATE` and
   `LIBRARY_MP_UPDATE` and add the kit titles with their `updateFolder` and no
   disc executable hash (`emptyList()`). Update `takesUpdate` and
   `COMPATIBILITY_PACKS` in `Dlc.kt`, and `UpdateNeeds.kt`.
9. **Tools.** Add the "update" rows to `tools/exe_report.py` and the libraries
   to `tools/release/release.py`.
10. **Tests.** Extend `tests/xex_hashes_test.cmake`, `KitDiscsTest.kt`,
    `PackageCheckTest.kt` and `UpdateNeedsTest.kt`.
11. **Docs.** Update this page, the game's README and [dlc.md](dlc.md).
