# The Windows setup program

`<game>-windows-setup.exe` makes the Windows game from your own disc image,
with no Git, no command window and nothing else to install first. It is one
file of about half a megabyte, with no game file and no game code in it. Your
PC makes the game from your disc, as `setup\setup.cmd -Build pc` does: the
program runs that same script.

| game | program | also needed beside disc 1 |
|---|---|---|
| Modern Warfare 3 | `mw3-windows-setup.exe` | |
| Modern Warfare 2 | `mw2-windows-setup.exe` | |
| Call of Duty 4: Modern Warfare | `cod4-windows-setup.exe` | |
| Advanced Warfare | `aw-windows-setup.exe` | disc 2 (the install disc) |
| Black Ops III | `bo3-windows-setup.exe` | title update 5 |
| World at War | `waw-windows-setup.exe` | |
| Black Ops | `bo1-windows-setup.exe` | |
| Ghosts | `ghosts-windows-setup.exe` | disc 2 (the install disc) |
| Black Ops II | `bo2-windows-setup.exe` | |

Each is on its game's releases page, from the first release made after 30
December 2026. Title updates and map packs are your own too: the folder from
your console's storage, as in [dlc.md](dlc.md).

## Using it

You need Windows 10 or 11 (64-bit), a graphics card with a Vulkan driver, an
internet connection, and the free space the second page names (15 GB more
than the disc images). On a Core i9-14900KF four games took 9 to 14 minutes
each; a slower PC takes longer.

1. **Your disc.** Choose the `.iso`. It is checked at once: the game, the
   disc, the size and the SHA-256 of the game's two executables. A wrong or
   incomplete one is named as what it is.
2. **Where to install.** `C:\Games\<game>` unless you choose another folder.
   The build tools need a short path (40 characters at most) without spaces.
3. **Build.** The bar and the line above it say what is happening; **Show
   details** has every line. If Microsoft's C++ Build Tools are missing they
   are installed, and Windows asks once for permission. **Stop**, or closing
   the window, ends the build; the next run goes on from what was finished.

Then **Play** buttons, and **Create desktop shortcut**. Start the program
again to play or to update: it goes straight to that page when the game is
built.

The program is not signed, so Windows may say that it "protected your PC":
**More info**, then **Run anyway**.

### When something goes wrong

The page says what failed. Everything that was printed is in
`<folder>\setup-log.txt`, each step's own log in `<folder>\src\out\logs`.
Pressing **Try again** continues.

To remove a game, delete its folder and its shortcut. The saves are inside
that folder (`src\out\pc*`), so copy them first if you want them.

## What it does

1. Downloads the port's source for its release (`<folder>\src`). An update
   replaces only the files that changed.
2. Runs `setup\setup.ps1 -Game <game> -Build pc -Yes` there, with no window.
   The tools it downloads are checked and stay inside that folder.
3. Deletes the tools and the build's own files, unless you untick that. The
   next update then downloads and compiles them again.

## Without the window

    cod-setup-gui.exe --check   --game aw --iso "D:\AW 1.iso" --install-iso "D:\AW 2.iso"
    cod-setup-gui.exe --dry-run --game mw3 --iso "D:\MW3.iso" --folder C:\Games\mw3
    cod-setup-gui.exe --build   --game bo3 --iso "D:\BO3.iso" --dlc "D:\4156091D"

`--check` looks at the files, `--dry-run` also prints the command that would
run, and `--build` runs it. `--source <zip>` builds from an archive of the
source and not from a release; `--keep-build-files` is the unticked box. The
exit code is 0 when all is well, 1 when not and 2 when it was stopped.
`--help` has the whole list.

## Building the program

    powershell -ExecutionPolicy Bypass -File setup\gui\build.ps1
    powershell -ExecutionPolicy Bypass -File setup\gui\build.ps1 -Game mw2 -Tag v0.1.23

The first makes `out\setup-gui\cod-setup-gui.exe`, which asks for the game and
builds that game's newest release; the second `mw2-windows-setup.exe`, for one
game and one release. It needs Visual Studio or its Build Tools with C++. The
script also runs the tests and refuses a program that needs a DLL that is not
Windows' own.

- `core.cpp`: the games, the disc and package checks, paths, quoting, progress
  and the pages' rules. No window in it; `tests.cpp` tests it with made-up
  discs.
- `engine.cpp`: the download, the build and the shortcut.
- `app.cpp`: the window and the command line. `--self-test` makes every page
  for every game and fails when a text does not fit.

A new disc hash, title or `out\pc-*` folder in `setup/setup.ps1` has to be put
in `core.cpp`'s table as well. The release workflows add each game's program
to its drafted release (`.github/workflows/windows-setup.yml`).
