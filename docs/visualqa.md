# Visual QA: recording a run and checking every frame

`tools/visualqa/visualqa.py` plays a scenario on a phone (or a Windows
build), records the screen while it does, reads every frame of the recording
and the run's own log, and prints `PASS` or `FAIL` with the faults it found
and a picture of each. It exists because flicker, missing ground and frozen
pictures were being found by players: a run that "reached the level at 60
frames a second" by its log says nothing of what was on the screen.

Every change that can touch the picture or the pacing is run through it
before it is merged, and the whole suite is a release gate
([android-releases.md](android-releases.md#each-release)).

    pip install --user numpy opencv-python

    # every standard scenario on both phones
    python tools/visualqa/visualqa.py --out <folder> suite --apks <folder of test apps> --lock-dir <device-locks>

    # one scenario on one phone
    python tools/visualqa/visualqa.py --out <folder> run mw3-bots --device thor --apks <folder> --lock-dir <device-locks>

    # a Windows build, from the frames it writes itself
    python tools/visualqa/visualqa.py --out <folder> windows mw2-campaign -- build-win\mw2.exe mw2\default.pe mw2\game

    # a recording somebody sent, with or without its log
    python tools/visualqa/visualqa.py --out <folder> analyse screen.mp4 --mask touch [--log game.log]

A recording made by hand has menus and fights in it. With a log that has a
line a second (`MW2_REPORT=1`, `MW2_REPORT_SECONDS=1`, `MW2_STUTTERS=1` in
the run) `analyse` knows which seconds were play; without one it only
remarks on patches that differ for a single frame, unless `--play` says the
recording is calm play throughout or `--menu` that it is menus, and a log
that ends without its closing report is a run somebody closed, not a
failure. Whole-frame flicker, blocks and black frames are judged either way.

The exit status is 1 when a run failed. `ADB`, `VISUALQA_APKS`,
`VISUALQA_LOCK_DIR`, `VISUALQA_OWNER` and `VISUALQA_OUT` stand in for the
options. Reports are text and JSON; the recordings and pictures beside them
are frames of the game and stay out of the repository (`--out` is a private
folder; `visualqa-out/` is ignored).

## What a run on a phone does

1. Takes the phone's lock (`mkdir <lock-dir>/<thor|flip>.lock`, its owner and
   time in `owner.txt`), waiting two minutes at a time while somebody else
   has it, and holds it for the whole run. A suite gives the slot up after
   28 minutes and queues again. A phone kept for somebody else
   (`<thor|flip>.next` naming another owner than `--owner`) is not taken
   even when it is free; the one it names takes it and removes the file.
2. Installs the test app and its game code under the package suffix `.vq`
   (`<game>.vq.apk`, `<game>-game.vq.apk`: the debug build, which reads
   `options.txt`), fresh, beside the owner's app. The owner's app and its
   folders are never read: each game's two executables are pushed once to
   `/sdcard/Download/visualqa-<game>` (`scenarios.TEST_FILES`; from a
   set-up checkout: `<game>/tu0/default.xex` and `default_mp.xex`), and the
   game is played from the disc image in the phone's Download folder. A
   run whose game has no executables there stops with a message that says
   what to push where; `--owner-files` copies them from the owner's
   installed game instead (read only), for a run the owner asked for.
   Advanced Warfare's folder also has its install disc's two packages (its
   install is eleven gigabytes): the files under `aw/install/content/`,
   and it is played from the Game Disc's image in
   Download like the others. The two packages are lent to the test
   app's `dlc` folder for the run and put back when the app is removed: the
   launcher starts a game only when its setup is whole, which for Advanced
   Warfare means the install disc's packages beside the game folder. The lend
   is a copy that is checked, not a `mv`: Download and the app's folder are
   two mounts, so a `mv` between them is a copy and unlink, and on the Flip 2
   (3 December 2026, a 2 GB file of random bytes of our own) it ended 1.3 GB
   long with exit status 0 and the old date when the phone had less free space
   than the file, and a copy cut after 3 s left 1.3 GB in `dlc` that the `mv`
   back put over the whole file. That is the signature of the Flip 2's short
   packages of `visualqa-aw` (the game's log: "is incomplete: 1853.0 of
   2133.8 MB are there; it is not used"). `Device.lend` writes the sha-256 and
   size of each package in the marker, needs its size and 256 MB free, copies
   through a `.part` file, renames it only when size and sha-256 are right and
   removes the original only then; `Device.restore_lent` (at `remove` and
   before the next `provision`) keeps a whole file in Download and only
   deletes the copy in `dlc`, puts back the copy from `dlc` where Download's is
   missing or short, and stops with the package's name (leaving both) when
   neither is whole; the app is not removed over it. A lend takes 40 s to 2
   minutes longer than the `mv` did (two sha-256 reads and a copy for each
   package). A game whose disc image is not on the phone is skipped and said.
3. Writes the scenario's switches (`MW2_CONSOLE`, `MW2_INPUT_SCRIPT`,
   `MW2_RUN_SECONDS`, `MW2_REPORT`, `MW2_REPORT_SECONDS`, `MW2_STUTTERS`,
   `MW2_DUMP_FRAMES`) and starts the title.
4. Records the screen with `adb shell screenrecord` (H.264, 12 Mbit/s) from
   twelve seconds before play to the end of the run, in segments of at most
   170 seconds that overlap by three. The phone's own log (`logcat`) has
   every line of the game's with the phone's time on it; the lines that name
   their second of the run ("in play at 30.339 s", every `STUTTER`) place
   the run's clock, and so each segment, to a tenth of a second.
5. Pulls the recording, `game.log` and the frames the game wrote itself, and
   removes the test app and everything it wrote.
6. Checks them (below) and writes `report.txt`, `report.json` and
   `pictures/` under `<out>/<device>/<scenario>/`.

A first visit is what is tested: the app is fresh, so its caches are the
ones a new player has.

An app that is set up by hand is not installed fresh: Black Ops III builds its
game code on the phone from the disc and its map packs, which takes minutes. Its
scenarios are `prepared` and name the app by `--suffix` (never the owner's own
app): the run sets only the preferences that put the
first-run help, the touch controls and the statistics line out of the picture
(`device.RUN_PREFS`; the help dims and covers the picture, and every Black Ops III
gate run until 1 December 2026 was judged through it), keeps everything else the
app has learnt, and leaves it installed. A scenario that needs a map pack
(`needs_pack`: The Giant) is skipped, not failed, on a phone without a package of
that name (read from the package header).

A menu path is a list of steps that each wait for what the screen shows, not for a time: the title's menus
open when they open (the Flip 2 takes seconds longer than the Thor to load Black Ops III's multiplayer lobby,
and a script by the clock pressed into the loading and sat in the lobby). The harness takes a picture of the
screen (`adb screencap`), reads its words with Windows' own text recognition (`screen.py`, `ocr.ps1`: built
into Windows 10 and 11, nothing to install, so these scenarios run from a Windows PC) and matches them loosely,
as the recognition mistakes letters. A `Step` waits for a phrase (`!phrase` for one that is gone, `a|b` for
either), sends its presses live, and lets the menu answer; `only_if` makes a step of a menu that only some
profiles meet (Choose Specialist, the tutorial a profile that has not chosen one gets: RB, the left stick to
the right, A, A; the screen decides, not the files of the profile). A wait that runs out fails the run at that
step, with its name and what the screen read (`step`), and `steps.txt` of the run lists the steps made;
`reads.txt` beside it has a line for each read of the screen (the seconds since the file's first line, then the words; it is
whatever was on the screen, so it stays with the run's files and is not pasted into a PR, an issue or the CHANGELOG). Two
kinds of line in it are not reads and begin `--`, which no read's words do: `-- sent for the step "<name>": <script>`
when a step's live script had been written to the phone (its first 80 characters), so the reads have a place among
the presses, and `-- not read: <reason>` for a read that failed, at the time it failed. The reason of a failed
screenshot is what the call gave (`screencap returned <code>, <n> bytes of output, error text: <adb's own, 200
characters at most>`, or `screencap did not end in 60 s`). In a reason the phone's serial is written `<serial>`,
the temp folder `<temp>` and the user's folder `<home>`; a path that a cut or a line break of the text divides is
not found, so a line is read before it is quoted. The report's `step` finding has the first part of the reason
only: it keeps 160 characters of `the screen could not be read: <reason>`, and the whole is in `reads.txt`.
A failed screenshot or a failed recognition ends the menu script at that step, at the first one: the seconds in
the finding are those the step had run until then, not its time limit. A read that fails with an error of the PC's
files (adb not found, the picture not written) is not caught by the script: its thread ends, `reads.txt` has the
`-- not read` line and the report has no `step` finding for it. The step
that starts a level (`starts_level`) fixes which `in play at` of the log is the level's: the one after it (the
zombies' title does not log its own lobby as one on a Flip 2, its opening film is skipped by a step that waits
for "Press A to skip", and the run is judged from the level).

A step can also check that its menu was left: `passed` is the phrase the screen must show once the step is made
(`a|b` either, `a&b` both, `&` binding closer than `|`: `choose class|!choose team&!yes no` is a class menu, or a
screen with neither the team menu nor a dialog), within `passed_timeout` seconds. The press is made again only if
it did not come, at most `repeat` presses in all, and a menu that is still there then stops the script with the
step's `fail` name in the report (`never left team select`), not as a scene of another kind. A line of a step's
`send` that starts with `!` is a console command (`!bots 6`), written as a line of the live script of its own.
`mw3-bots` is made so (`_MW3_MATCH_STEPS`, built by `_match_menus`): the title, the lobby and Start Game are by the
clock (they come before the level loads), then the team menu, the class menu and the match are steps; nothing is
sent before the match is on screen. The first visit of the level holds the title for 15 s on a Mali (the picture
frozen, the presses kept and made when it ends), and the fixed script's stick holds, meant as walking, then moved the
menu's cursor onto END GAME on three of three after-side K56 runs of 3 December 2026: the run was a menu scene
at 4,600 draws a frame and read as a 20% slower renderer. The other scenarios that go through a match's menus are
made the same way, with the words each title's screens read on the Flip 2 (probe runs of 3 December 2026, every
screen read logged with its time; the recognition's noise is in the tests, `tests/visualqa_test.py`, which check each
phrase against every read of the run):

| scenario | menus (steps) | words a menu is known by (any one shows it; it is gone when none of them and none of the dialog's is on screen) | by the clock |
|---|---|---|---|
| `mw2-bots` | team select, class select | `choose team`, `auto assign` (the recognition loses `choose team` in some reads and garbles `auto assign` in others, never both); `choose class`, `riot control` | the title (A at 18 s), `map` at 16 s |
| `cod4-bots` | team select, class select | `choose team`, `auto assign`, `opfor marines`; `choose class`, `pointman marksman` (the class menu's perks, STOPPING POWER and MARTYRDOM, come back on a death screen of the match) | the title, the local match (`onlinegame 0`, `systemlink 1`, `map` at 30 to 33 s) |
| `waw-bots` | team select, class select | `change team`, `wehrmacht red army`, `auto assign`; `choose class`, `demolitionist infiltrator` (its perks are still in the read of the frame after the menu) | the title, the local match |
| `aw-match` | team select, class select | `change team`, `spectator`, `sentinel atlas` (`auto assign` reads `assi n`); `change loadout`, `wildcard`; the lobby's `start game` is the dialog | the main menu, System Link, Create Game, Start Game (A at 20 to 54 s) |
| `ghosts-bots` | team select, class select | `change team`, `auto assign`, `ghosts federation`; `change loadout`, `strike package`; the lobby's `start the match` is the dialog | the main menu down, Local Play, Join Game, Continue, Start Match (A at 20 to 34 s) |
| `bo1-bots` | class select only: the match opens on CHOOSE CLASS, there is no team menu | `choose class`, `custom 1 custom 2`, `select equipment` | nothing |

Bots come 36 s after the walk begins in the matches that are empty at first (`mw2-bots`, `cod4-bots`, `waw-bots`); in
`aw-match` the player never fires; in `ghosts-bots` and `bo1-bots` the title's own bots are in the match from its
start. Still by the clock is what comes before the match loads: the title screen, the main menu and lobby presses of
Advanced Warfare and Ghosts (their screens read well: MAIN MENU, LOCAL PLAY, START MATCH, SYSTEM LINK, START GAME;
not made steps yet) and the console lines that load the map. A press there that is lost leaves the match unstarted,
and the run then fails as `team select` (its wait runs out), not as play; the walk's stick, which a menu cannot take, is
written only once the match is on screen. `aw-shadows` and
`ghosts-extinction` have the same menus as `aw-match` and `ghosts-bots` and still press by the clock too. The menus
had stood long on screen before the clock's first A (Advanced Warfare's team menu 38 s, Black Ops' class menu 50 s on
the Flip 2).

One read of a frame is not a verdict: the recognition loses a menu's words now and then, and on two of six Thor runs
of `mw3-bots` (`mb-f1`, `mb-f3`, Thor120Sweep's gate) one read without the menu's words (a garbled or a transitional frame; the recordings show CHOOSE TEAM on screen) right after CHOOSE TEAM was taken for a screen already past it, nothing
was pressed, and the walk's stick moved the cursor of the team menu for 20 s of what was judged as play (both runs
PASSED; `steps.txt` lacked "team select" and "class select", the recordings showed the menu). Words that are not read
do not show a menu gone either, however many reads agree: in run `m3o5` CHOOSE TEAM was up for the whole run, four
reads in a row after the wait's did not say so, and the frames of its recording, one a second, lose the menu's words in
69 of 170, six in a row at most, with nothing in those reads that says what else is there. A step with `only_if` and
`passed` that has not pressed its menu therefore reads the screen for its `passed_timeout` (`menu_or_next`, a read
every 0.7 s): when the menu's words are read it is pressed like any other; when the next menu's words are read
(`next_menu`: the class menu's, for the team menu) it is passed without a press; when neither is read in that time
the run stops at the step under its `fail` name with the last read, and nothing more is sent, so it is never walked
in. One menu is passed that no read showed: the menu before it was pressed twice (a press that falls in the
first-visit hold is kept and made later, so the second can take the next menu) and the step's whole time of reads
showed no menu's words at all; the walk then begins up to 30 s later than it did before. A match's last menu has no
menu after it and nothing that stands for the match: the match's screen reads as noise, the log's `in play` lines come
while the team menu is still up (27 `mw3-bots` runs that played and `m3o5` have them before the team menu's press),
and an `input: live` line says only that the game read a script the run wrote. So a last menu that is gone with no
press of the run's is a stop, not a pass. What is not covered: after a step's own press its menu still counts as left
when its words are gone on three agreeing reads, so a press the title never takes, followed by three reads in a row
that lose the menu, passes it. For the team menu the class step then stops the run (the team menu's words are read
again, the class menu's never); for the last menu no step stops the run then, and the walk goes into the menu. Such a
run is failed after it instead, by the check `menu` (`menu_in_play`), which is made at the end of a phone run only:
`analyse` on a kept recording does not read for a menu, and neither does a `windows` run. Up to ten frames of
the judged play (`MENU_PICTURES`; the middle of ten equal parts of it, and never closer together than
`MENU_PICTURES_APART`, 7 s, so a shorter play gives fewer) are read for the words of every step that has `only_if` and
`passed`, and one frame that reads a menu's words fails the run: the finding names the step, the frames' seconds and
what the first one read, and that frame is kept in `pictures/`. `report.txt` has a line `menus:` with how many of the
frames could be read. Ten, because one is not enough: of the frames of `m3o5`'s recording any single one loses the
menu four times in ten, five frames 7 s apart lose it in all five from some seconds, and ten 7 s apart read it in at
least one from each of the 107 seconds they can begin at. On `m3o5` itself the check reads CHOOSE TEAM in 8 of its 10
frames (83 s to 316 s). On the 39 runs that passed and kept a recording (Black Ops 11, Call of Duty 4 7, Modern
Warfare 3 15, World at War 6; 25 campaign runs among them, read for their title's match menus) it reads a menu's
words in 0 of 374 frames, and 323 of the 374 could be read, 6 of 8 in the worst run. How many frames can be read is
not repeatable: the same ten frames of a Black Ops match with bots (`b1b1`) gave 5 of 10 on one pass and 6 of 10 on
the next, so these are the counts of one pass over the kept recordings on this PC. On the two end pictures of the
226 gate runs that kept them it reads a menu's words in 0 of the 426 of the 213 that passed, in both of `m3o5`'s and
in 0 of the 24 of the 12 other failed runs. A run of which no frame could be read fails too, as "not known": no
recording above had fewer than 4 frames read, while both end pictures read as nothing in 5 of the 226 runs, which is
why the check reads the recording and not those two. What it does not do: it reads after the run, so it stops
nothing earlier and the walk is still written into the menu; a run with no recording of its play is judged as before
and `menus:` says it was not read; and it is counted on no recording of Ghosts or Advanced Warfare (none is kept)
and, for Modern Warfare 2, only on two failed runs (0 of 20 frames).
A `passed` screen counts only when it stays on the next two reads (`wait_stable`). The `passed` phrase of a menu known
by several words (`a|b|c`, any of them shows it) names each one: `!a&!b&!c`; `!a|b|c` reads "no a, or b, or c", which
a read of the menu itself satisfies through `b`.
A menu that really was gone
is listed in `steps.txt` as "team select (passed without a press)", so every PASS lists the same steps. The play
window of a scenario whose menus are steps begins at the second the game read the live script of the step marked
`begins_play` ("in the match": the walk; the game logs it as `input: live at <second> s`), if that is later than the
scenario's `play_from`: a slow phone's menu seconds are not measured as play. The second is the log line's own time,
not the `<second>` in it: the title's input clock started 14.58 s after the log's in a Black Ops III run on the Thor
(`input: live at 90.90 s` was written at 105.478 s, after the first world frame at 94.849 s), and `bo3-bots` was judged
from the first world frame, which is the team intro's standstill of 5.2 s (`no world frame for 5.2 s`). `bo3-bots`
now waits for the screen to read "choose class" after Start Game (the map loads, the team intro stands still, then
the class menu) and plays from the A that takes the class.

### Building the test apps

From a worktree with both things `android/fetch_deps.sh` fetches (the Turnip
driver asset and `third_party/libadrenotools`):

    cd android
    ./gradlew -PappSuffix=.vq :app:assembleMw3Tu0Debug          # and Mw2Tu0, Cod4Tu0, AwTu0
    ./gradlew -PappSuffix=.vq -Pgame=mw3 -PgameLibraries=<built game libraries> :game:assembleDebug

named `<game>.vq.apk` and `<game>-game.vq.apk` in one folder. A build
without those two falls back to the phone's own Vulkan driver, whose picture
on an Adreno is not the one a release shows; the run then fails its `driver`
check (`--driver system` is for a run that means to test that driver).

## The two sources of frames

| source | what it is | used for |
|---|---|---|
| the screen recording | every picture the display showed, through H.264 | flicker (frame against both neighbours), frozen pictures, blocks, black and white frames, missing geometry |
| the game's own frames (`MW2_DUMP_FRAMES`, one in 240) | exact to the bit and without the encoder, but four seconds apart | blocks and black, white and one-colour frames again, on a picture nothing has touched |
| the log (`MW2_REPORT_SECONDS`, `MW2_STUTTERS`) | each second's frames and longest frame, every stutter and stall, from the game's side | pacing, stalls, pop-in, which seconds were play, which driver |

At 120 Hz `screenrecord` drops frames of its own, so no pacing is read from
the recording: a dropped frame there can hide a flash but cannot make one.
On Windows there is no recording: the game writes one frame in six
(`--dump-every`) and they are checked as a recording a tenth of a second a
frame, so a flash of one frame is seen one time in six, and exactly. The
frames are deleted after the run (a thousand are gigabytes); the pictures
of the faults are kept. A build older than `MW2_REPORT_SECONDS` has no line
a second in its log, and its pacing is then not judged.

## The checks

Each check's numbers are in `tools/visualqa/detectors.py` (`Thresholds`)
with what they were measured against.

| check | fails when | measured |
|---|---|---|
| `flicker` | the whole frame's brightness steps 5 levels or more away from both neighbours for one frame, every region with it (the tenth that stepped least by 0.4 of the middle one's step); a `note`, not a failure, when it is one of a train of light alternating over the whole scene (below) | Advanced Warfare's gamma fault: 13.4 levels on each of 33 flashes, the least region 0.56 to 0.79 of the middle; with Brightness four steps down 0.4 levels; the largest clean step 2.4; a weapon's flash, sparks and explosions step 6 to 40 levels with the least region at 0.00 to 0.25; Black Ops' light alternating over the whole scene, 7 bursts in 0.6 to 0.7 s, whole-frame steps of 20 to 50 levels (a note) |
| `solid-patch` | where the scenario is calm, or within 1 s of the log's "adaptive: the sun's shadows on" or "off", a patch of 0.6% of the frame or more turns pure black (no colour over 12 of 255) or pure white (none under 245) in one frame, stays so for three different frames or more and at most 0.5 s with its shape kept, and the picture is then what it was; elsewhere in a fight a `note` | World at War on Dome as the sun's shadows come on, two runs that passed before: sunlit ground white (1.3% of the frame, 6 different frames) and whole objects black (5.6%, 3 frames); more below |
| `local-flicker` | where the scenario is calm, a patch at least 20 screen pixels thick and 0.4% of the frame (more in a turn: +12% of the share of the picture that is moving, measured between the two neighbours and against the frame before, whichever is larger) differs from both neighbours for one frame and is in neither of them at another place, and is not an upright band (at most 0.25 of the width, from the top of what is seen down 0.7 of the height or more, with 0.2 of the picture moving: a post passed too close to be in a neighbouring frame); once in a run | the sun shadow's wedge 3 to 29% of the frame; lit patches through a doorway 0.8 to 0.9% (65 in 9 s at one place, many 0.02 to 0.1 s apart: still failed); Dome's shadow lost for a frame in a turn 8.0% with 43% moving; Rust with half its draws missing for a frame 7.5%; clean play standing still at most 0.14%; a beam crossing a dark shed in a jump at 120 Hz 2.6% with 20% moving; Modern Warfare 2's hangar, a soft glow at a soldier in front of a vehicle, 0.7% for one frame at 204.37 s in one recording (the same line-up in a second recording shows none, and no repetition could be measured): failed, as a lone patch of 2.9% in that second recording (a camouflage net's texture on a crate stack, at 198.08 s) is |
| `blocks` | eight or more squares of one size (26 to 38 px a side, as wide as high to within 3 px, the middle one filling 0.86 of the box round it) stand in rows and columns on one lattice, in three frames | the lattices of Call of Duty 4's Bog, Modern Warfare 3's Dome and Modern Warfare 2's S.S.D.D. on the phone's own driver: 9 to 59 blocks 30 to 36 px a side, regularity 0.94 to 1.00, filling 0.87 to 1.00 of their boxes (Dome's 0.86 or more in 436 of 477 frames); clean play at most 5 alike and not in rows; Solar's honeycomb wall and a grille's slots stand in rows and are 46 by 42 and 26 by 18, and the honeycomb from further off and a rack of pipes are a block's size and round, filling 0.81 to 0.85; a perforated screen on Riot, Rust's wire fence and Dome's window grilles are square and in rows, 16 to 22 px |
| `black`, `white`, `uniform` | in play, 97% of the frame is black, or 60% white or nothing in it darker than level 150, or its spread is under 3 levels, for five seconds; black that lies wholly between 2 s before and 15 s after a level came into play (each `in play at` of the log) is that level's opening fade and only a `note` | a level's own fades are under five seconds (Black Tuesday's: four); Black Ops III's Shadows of Evil opens on 5.4 s of black from 1.0 s before its `in play at` |
| `missing` | where the scenario is calm, four or more neighbouring regions (of 16 by 9) go from textured to one flat colour between two frames while no more than a fifth of the rest of the picture changes and no region beside them was that colour without texture the frame before, twice in a run; a single column of them all one colour (to 8 levels) does not count | the wedge does, with a tenth of the rest changing; a walk up to a dark wall goes flat with 0.45 to 0.58 of the rest changing; a bare wall sliding in as an edge slides out in a turn is the colour of the region beside it to 1 to 4 levels; a pillar strafed past close by fills one column of five or six regions with its one colour, 0 to 4 levels apart |
| `frozen` | in play, the picture does not change for two seconds while the log says frames were made; a `note` when the still picture is black in a level's opening fade (above), or comes after a Black Ops III zombies game ended (below) | |
| `stall` | the log has a `STALL` (a second or more without a world frame) in play; a `note` after a Black Ops III zombies game ended | Call of Duty 4's first visit to The Bog: 9.9 s |
| `unfinished` | the log has no closing report: the game stopped or was killed | |
| `device-lost` | the log's `exiting:` line says the Vulkan device was lost (the driver reset the graphics chip after a GPU hang or fault); the closing report is still written, so `unfinished` does not see it; a failure in a run by hand as well | Modern Warfare 3's campaign on the Flip 2, 30 Dec 2026: 3 of 14 runs ended so at 54.7, 130.3 and 165.9 s and had passed |
| `pacing` | after the first 30 seconds of play, more than 5% of the seconds have under half the frames the run is held to or a frame of 250 ms | |
| `pop-in` | after the first 30 seconds of play, the renderer still stops to read new textures in more than half the seconds | a fresh install reads them in about a tenth |
| `driver` | the run was not on the driver asked for (the Turnip the build carries, unless `--driver system`) | |
| `no-level` | a scenario that names its level (Black Ops III's) has fewer `in play at` lines in the log than the level needs: a menu kept the script in the lobby, whose frames count as play | a fresh profile's Choose Specialist held a run for 190 s and `bo3-bots` passed it with "nothing found" |
| `menu` | in a scenario whose menus are steps, one of up to ten frames of the judged play, at least 7 s apart, reads the words of a menu's step (above); also when none of the frames could be read | `m3o5`: CHOOSE TEAM in 8 of 10 frames of a run the steps had passed; 0 of 374 frames of 39 passed runs |

Where a scenario says it rains (`bo3-soe`) a drop close to the camera is a bright
bar for one frame, in neither neighbour: a patch brighter than the frames either side,
at most 6% of the width and five times higher than wide, is a `note` from
`local-flicker` and not a failure (`Thresholds.streak_wide`, `Context.rain`). The one
measured was 19 by 175 pixels of 480 by 270 (1.6% of the frame) with the view standing,
and thin ones of 7 by 27 to 39 in the same second, in the pictures round it too. A broad,
squat or darker patch on that map is judged as before.

`solid-patch` (`tools/visualqa/solid.py`) is for what `local-flicker` cannot see, a fault
that lasts longer than one frame. Both faults it was made on are World at War on the
Flip 2, 22 and 23 December 2026, at the moment the sun's shadows come on. On 108 other
recordings of the Flip 2 (about 836,000 frames of 19 scenarios) it fails none; the
nearest was a dark gap behind a rock walked past, three frames with 0.29 of it moved.
What it does not see:

- a fault of two frames (a muzzle's flash is as long), or one that stays over 0.5 s;
- what is black at another place in every frame because the view turns: in another run on
  23 December a banner was missing for five frames and part of a floor for two as the
  view turned, seen by eye, and the check says nothing;
- a patch that comes or goes while more of its colour, a quarter of its size or more, stands within reach (72 by 40
  pixels of the 480 by 270 picture): it is taken to have moved there;
- a fault that is dark or pale and not pure black or white;
- a patch whose surroundings change while it is there, by more than the view's turn.

In a fight, away from a switch of the sun's shadows, it only says a `note`: there it
finds explosions' white middles and rooms a muzzle's flash lights. Three frames is
exactly what the black fault lasted, so there is no margin on that side.

Where a scenario says its map has a wall built of blocks a block's size
(`Context.block_wall`), a lattice the block check finds there is that wall when it
moves with the picture. The renderer's blocks stand on the frame's own grid, or come
and go on it, however the view moves; a wall's blocks go with the view, and so does
what is round them. `frames.lattice_moved` looks for a frame's blocks in the frame
before, at every shift up to 16 pixels of the 960-wide picture the block check reads:
where at least 80% of them stood out the same way at one shift, and what is round
them (one block's side, their own pixels left out) is as alike there as a
correlation of 0.85, they moved that far, with the picture. A run of lattice frames
whose blocks moved so, 2 pixels of a frame 1920 wide or more, in at least half of its
frames is a `note` (`Thresholds.block_wall_moved`, `block_wall_share`). Blocks that
were not in the frame before (drawn alone or left out in that frame), that stood, or
that are found a whole block along (`frames.BLOCK_STEP_SLACK`: the grid's own blocks
coming back where others were) are judged there as anywhere else, and so is a wall
passed in a turn faster than the reach. With the exception on, the lattices recorded
on the phone's own driver fail as they do without it: Modern Warfare 3's Dome's 246
lattice frames had 5 whose blocks were found in the frame before with what was round
them, all standing or a block along; Call of Duty 4's Bog's none. Single pictures
have no frame before. The drawn cases are in `tests/visualqa_test.py`.

`bo2-zombies` says it (TranZit): the bus depot has walls of glass blocks 26 to 38
pixels a side where the walk passes them, the renderer's block size. On the Retroid
Pocket Flip 2 (8 December 2026) the check counted them lattices in 1 to 18 frames at
a time, which failed the run. In two more runs there, with the exception, their
lattices of 11 and 4 frames in one and 7 in the other were found moving 2 to 18
pixels a frame with what was round them (in 19 of those 22 frames) and are notes;
one frame seen alone in a fast turn is a `warn` (fewer than three frames). Both
passed. Their game ended 60.5 s after the level came into play (the first run's
47.4 s), and nothing is judged from 40 s of play (`over_after`). Both recordings
are in the labelled set.

`first-visit` (slow seconds in the first 30 of play) and `pop-in` below its
limit are said and do not fail: a fresh install compiles and reads what it
has never seen.

**Black Ops III's zombies end by design.** A scripted player who only walks
goes down about 40 s after the spawn, and alone that ends the game: the picture
turns red (the last-stand view), the Game Over screen stands over it, then come
the After Action Report and the lobby, which draw no world. The log says when:
the first `dw: kept stats_zm` line in play (after an `in play at`, outside a
stall) is the title keeping the player's zombies stats as the game ends
(`GameLog.game_over_at`; in six runs on the Thor and the Flip 2 it came 0.6 to
3.4 s after the picture turned red). From then a `frozen` picture and a `stall`
are notes, and from `Thresholds.down_lead` (3.5 s) before it `local-flicker` and
`missing` only remark, as in a fight (`combat_from`): the picture is the
last-stand view, a Game Over screen drawn over it, and menus, not a world a
flash can be judged in. `flicker` still judges the whole frame there, and everything
before that second is judged as before.

What is left out, and why:

- **Light alternating over the whole scene.** A whole-frame step that is one frame
  long is a fault (`flicker`), unless it is inside a train of such steps whose
  alternation is not of the one-frame kind that the known slot faults are (the
  renderer keeps three frame slots; the faults known are one frame long): then the
  train is one `note`, said and not judged, and a one-frame patch of 0.4 of the frame or
  more (`Thresholds.strobe_patch`: that is the whole scene's own step as `local-flicker`
  sees it) is not judged either, on the frames the train names: its peaks, its one
  state of one frame and its one frame that steps away and back (below), not over the
  train's whole span. In the three recordings the patches on such frames are 44.6 to
  70.3% of the frame. Any other patch inside a train, a smaller one or one of any size
  on another frame, is judged like any other. A train is at least six
  whole-frame steps (`Thresholds.strobe_jumps`, `Thresholds.strobe_share`: at least half of the regions stepping with each, by 0.4 of the whole frame's step; `flicker` asks for nine tenths, but dark parts of a room stay dark: 0.54 to 0.95 of the regions were measured in the big steps), each within 0.25 s of the one before (`strobe_gap`), the whole
  train within 1 s (`strobe_seconds`; the longest measured is 0.67 s), counting frames that differ from the one
  before (a game at 30 a second, recorded twice a frame, counts its own).
  The picture is split into lit and dark states at the middle of the train's two
  levels; the median lit state and the median dark state must each last 2 frames
  or more (`strobe_frames`), the period, onset to onset, must be 4 frames or more,
  and at most one state of the train may be shorter than 2 frames: one state of one
  frame is excused, and the note then says "one state of one frame inside" and gives
  the shortest state inside. A frame that steps away from both its neighbours and
  back without leaving its state (by `whole_flash_levels`, the two neighbours within
  half the step of each other), inside the train or in a state cut by its end, is
  counted with the states of one frame: one in all is excused (the note: "one frame
  that steps away and back inside") and two fail. One kind is not counted: a lit
  frame brighter than both its neighbours, in a lit state of 2 frames or more that
  the train counts (not one cut by its end: no burst is there), taken as the burst's
  own peak, one in each burst at most (the 169.6 s trains have two, one and one); the
  note gives the number ("N lit frames brighter than both their neighbours, not
  counted"). A second one in the same burst is counted like a frame that steps away
  and back. The train's first and last bursts are counted like the
  others; only a state that goes on past the train's first or last step is not (the
  dark frame before the first burst a little lighter than the ones before it: that
  step leaves the picture dark, and the dark state is as long as the dark before it;
  b1c4's train of that moment, below, begins so). A train with two or more such states is not said, and the
  one-frame rule fails it (a light on for 1 frame in 5 at a fixed period fails). A
  train that is too long (over 1 s) or has too few steps is not said either, and
  nothing fails by that: its steps are judged one by one as before. Where it was
  seen: Black Ops, Operation 40
  (Flip 2, 21 December 2026), run 169.6 to 170.3 s, the same scripted moment in
  three recordings that look at the same wall (b1c3, b1c4, b1c6): 7 lit bursts of 2
  to 6 frames, one every 5 to 6 frames, the HUD and the ammunition unchanged at that
  moment (each of the three holds exactly one state of one frame inside). On later
  trains the ammunition counter falls while the picture alternates (frames cropped
  and labelled lit or dark by the rule's own split). b1c6, 189.6 s: 23 to 20, three
  drops 5 frames apart, each two frames before a rise: a weak one under the split,
  then the first two lit bursts; the third lit burst with none, the fourth not looked
  at. b1c4, 189.7 s: 24 to 20, four drops 5 frames apart, the first during a weak
  rise under the split, the other three one frame after the first lit frame of a
  burst. b1c4, 225.7 s: 09 to 05, four drops 5 frames apart, the first on the first
  frame of a weak rise under the split, the other three on the first lit frame of a
  burst; no drop is seen at the train's first lit burst, and the sheet says little of
  it: the counter is not on screen in the three frames before that burst (it appears
  on the burst's first frame, at 09). The other trains (b1c3 at
  297.7 s, b1c4 at 297.6, 333.6 and
  345.6 s) were not looked at, and the cause of the 169.6 s train is not shown. The
  note says: light alternating over the whole scene, seen with gunfire in Black Ops
  (b1c3, b1c4, b1c6); the cause of this train is not shown; not compared with a
  console. All three recordings get it at 169.6 s. What that
  costs, said plainly: a real fault that alternates the whole picture in states of
  two frames or more, six steps in 1 s at a period of four frames or more, with one
  state of one frame, or one frame that steps away and back, inside at most, is a
  note, not a failure; so is one that only makes one lit frame in each burst brighter
  than both its neighbours (in any number of bursts), and so are both together; and so is a brighter patch of
  half the frame, one frame long, on such a peak frame, once in each burst: neither
  check judges it (a patch of 0.3 of the frame there fails). The gamma fault, and every
  fault the labelled set has, is one frame long and alone, and is still caught. The
  picture is the only evidence: no line of the log, no shadow switch and no
  pipeline built near a frame excuses a step (World at War's lone white floor at
  93.4 s fails, with the sun's shadows switching on in that very frame).
- **A glow seen once.** A local patch that appears once (Modern Warfare 2's
  hangar, a soft glow at a soldier at 204.37 s, 0.7% of the frame for one frame)
  fails. No rule excuses it: the second recording of that line-up shows none,
  nothing in the logs or the pictures says the game draws it, and no repetition
  could be measured.
- **The HUD and the touch controls** are masked (`frames.py`, `MASKS`): the
  minimap, the score, the weapon and the compass change every frame and say
  nothing of the world. A run's own app has its touch controls and
  statistics line off; `--mask touch` is for a recording that has them.
- **Loading screens and menus.** The log has a line for every second of
  play; the play-only checks (everything but `flicker`) judge those seconds
  alone, a second in from each end, and nothing before the scenario's own
  start of play. A menu may flash by design (Modern Warfare 3's does).
- **Fights.** A weapon's flash, sparks, an explosion and the jolt of a hit
  are single frames that differ from both neighbours, by design, and no
  number tells them from a shadow that flickers. A scenario says from which
  second it has a fight on screen (`combat_from`): before it
  `local-flicker` and `missing` judge, from it they only remark (a `note`
  with the count and the largest patch's picture). So a match is walked
  through empty first and its bots join afterwards, and the player fires in
  the fight alone. A match's fight begins no later than its first bot
  spawns: the log's first `bots: Bot ... spawned` line moves the second
  forward when it comes before the scenario's own (World at War's bots
  spawned 5 to 10 s before it in eight runs on the Flip 2, and in one run
  shot the player 4 s after they spawned). What that costs, in the Flip 2
  runs kept at 132c3f15 (the first spawn's second, by title): Modern
  Warfare 2 79.9 to 84.5 s (about 28 s of the 40 that were judged are
  remarked now), Call of Duty 4 95.3 to 96.8 s (about 14 s), World at War
  99.9 to 104.7 s (about 8 s), Modern Warfare 3 108.5 to 121.5 s (none,
  but in one run 1.5 s). A fault that lasts one frame and falls in those
  seconds is a note now, not a failure; the other titles' bots do not
  write the line and are judged as before. The player's own first burst
  can come before the first bot spawns, and is judged there.
  `flicker` judges throughout: an effect lights the
  regions near it, the gamma fault every region.
- **Things that move.** A post, a shadow's band or a ribbed wall passing
  close in a fast turn moves further in a frame than it is thick, and where
  it stands in a frame neither neighbour has it; the whole view does the
  same at the frame a turn reverses in and at a hit's jolt. Such a patch is
  looked for in both neighbours up to 72 pixels across and 40 down (of a
  frame 480 wide) from where it is, and is not counted when one of them has
  it: with it there the difference falls to 0.13 to 0.60 of what it was
  (under 0.7 is taken; what the HUD covers is left out of the comparison) and the two pictures agree in shape (a correlation
  of 0.35 or more). The two faults found in runs fell to 0.93 and 0.96:
  what flashed is nowhere in the neighbours.
- **A game at 30 frames a second** is recorded twice a frame; repeated
  frames are dropped before a frame is compared with its neighbours.

## The scenarios

`visualqa.py list` prints them; they are in `tools/visualqa/scenarios.py`.
Each loads a level or a match from the console and walks the player through
it by a pad script (forward, turns, a sidestep, a jump, and in a fight a
burst of fire every twelve seconds).

| scenario | what | single-frame checks judge |
|---|---|---|
| `mw2-campaign` | Modern Warfare 2, S.S.D.D.: the camp in sunlight | the whole run |
| `mw2-bots` | Modern Warfare 2, Rust: empty for 40 s, then six bots | the empty part |
| `mw3-campaign` | Modern Warfare 3, Black Tuesday: the street fight | nothing: a fight throughout |
| `mw3-bots` | Modern Warfare 3, Dome: empty for 40 s, then six bots | the empty part |
| `mw3-survival` | Modern Warfare 3, Survival on Dome, the first 35 s of play: the first wave kills a player who only walks (`god` does nothing in Special Ops), and the results screen that stands after it is not judged | nothing |
| `cod4-campaign` | Call of Duty 4, The Bog (the first visit that stalled) | nothing |
| `cod4-bots` | Call of Duty 4, Crash: empty for 40 s, then six bots | the empty part |
| `aw-campaign` | Advanced Warfare, Induction | nothing |
| `aw-match` | Advanced Warfare, Riot in a private match, empty | the whole run |
| `aw-shadows` | Advanced Warfare, Solar in a private match, empty, with the sun's shadows on (`MW2_SHADOWS=1`; they are off by default where a phone runs above 60 frames a second or has an Adreno 6xx) and the player standing still twelve seconds in every twenty-four | the whole run |
| `bo3-soe` | Black Ops III, Shadows of Evil, in the app that is set up (`--suffix`): the street from the spawn to the player going down; the walk is written live when the log says the level is in play, and zombies are on screen 20 s after it | the 20 s after the level is in play |
| `bo3-giant` | Black Ops III, The Giant (a map pack's: skipped on a phone without the package named "The Giant"), the same way | the same |
| `bo3-bots` | Black Ops III, Combine, Team Deathmatch, local, with three bots a side: Play Local, Multiplayer, Setup Game, Setup Bots, Start Game, written live from the lobby; the match is the log's third level and opens on Choose Class | nothing: a fight throughout |

Every other check (`flicker`, `blocks`, black and white frames, `frozen`,
stalls, pacing, the driver) judges every scenario from its start of play to
its end.

## Where the suite stands

On 26 November 2026, on the release's commit `821d28f`, every run on the
bundled Turnip; the figures are the frames a second in play and the longest
frame.

| scenario | AYN Thor (120 Hz) | Retroid Pocket Flip 2 (60 Hz) |
|---|---|---|
| `mw2-campaign` | PASS, 118.7, 59 ms | PASS, 60.1, 67 ms |
| `mw2-bots` | PASS, 119.0, 41 ms | PASS, 60.1, 58 ms |
| `mw3-campaign` | PASS, 117.2, 46 ms | PASS, 59.8, 83 ms |
| `mw3-bots` | PASS, 117.4, 77 ms | FAIL, 59.9, 62 ms: `local-flicker` at 93.5 s, the check's mistake (posts on a container passing in a fast turn) |
| `mw3-survival` | PASS, 117.9, 44 ms | PASS, 60.1, 77 ms |
| `cod4-campaign` | PASS, 118.0, 56 ms | PASS, 59.9, 90 ms |
| `cod4-bots` | PASS, 119.2, 74 ms | PASS, 60.1, 145 ms |
| `aw-campaign` | PASS, 118.3, 50 ms | PASS, 60.4, 47 ms |
| `aw-match` | PASS, 118.4, 73 ms | PASS, 60.4, 92 ms |
| `aw-shadows` | FAIL, 118.6, 74 ms: `blocks` at 185.6 s, the check's mistake (a rack of round pipes on Solar) | PASS, 60.3, 155 ms |

No fault of the game's in the twenty runs. The two single-frame faults
earlier runs found are not in them: Rust's frame with half its draws
missing (the Flip 2 on `82c579e`, one frame in 40 s of calm play; mended
in `7468331`) and the sun's shadow lost for a frame, which on Solar with
the shadows on was 291 frames in 100 s on the Flip 2 before `f2311ad` and
none after it (none in 100 s on the Thor before it either).

The check's own mistakes found on the way are mended and in the labelled
set or the tests: posts, a shadow's band and a ribbed wall passing in fast
turns, a view reversing its turn, a beam crossing a dark shed in a jump and
a pillar passing behind the minimap (`local-flicker`); Survival's results
screen (`frozen`); Solar's honeycomb wall, its grille and its round pipes
(`blocks`) and its bare walls sliding past (`missing`). A run that fails is
looked at in its pictures before it is called a fault.

Solar's `blocks` on the Thor was the last of them (27 November 2026). Four
runs of `aw-shadows` there, two on `fff0519` and two on the release's
`8b7d1a6`, counted the honeycomb wall or the pipes as a lattice in 0 and 5
frames and in 1 and 1 (three frames fail a run), and a run before them in
23: the same wall on both builds, so the check's mistake and nothing the
merge of Black Ops III changed. None of the four had a single-frame patch
over 0.45 of what `local-flicker` asks; the patches at the picture's edge
that three earlier runs were failed for (a post or a wall's edge in a fast
turn) did not come again, and no recording of them was kept to measure.

On 27 November 2026, with the apps built at `fff0519` and the checks as
they are here (`94045b8`, merged since, is not in these runs):

| scenario | AYN Thor (120 Hz) | Retroid Pocket Flip 2 (60 Hz) |
|---|---|---|
| `mw2-campaign` | PASS, 118.5, 44 ms (run again: the first run's recording was not pulled, its folder gone from the PC) | FAIL, 60.1, 58 ms: `local-flicker` at 103.8 s, a rifle's flash at the firing range behind the squad, which the scenario calls calm |
| `mw2-bots` | FAIL, 118.6, 52 ms: `local-flicker` at 89.5 s, the check's mistake (the ribbed wall of a dark shed in a turn) | PASS, 60.2, 58 ms |
| `mw3-campaign` | PASS, 117.0, 97 ms | PASS, 59.9, 85 ms |
| `mw3-bots` | PASS, 117.2, 77 ms | PASS, 59.7, 73 ms |
| `mw3-survival` | PASS, 118.2, 41 ms | PASS, 60.0, 77 ms |
| `cod4-campaign` | PASS, 117.5, 58 ms | PASS, 59.9, 75 ms |
| `cod4-bots` | PASS, 118.6, 62 ms | PASS, 60.1, 133 ms |
| `aw-campaign` | PASS, 118.3, 52 ms | PASS, 60.4, 56 ms |
| `aw-match` | PASS, 118.4, 61 ms | FAIL, 60.1, 274 ms: `local-flicker` at 183.4 s, the check's mistake (pillars at the picture's right edge in a fast turn) |
| `aw-shadows` | FAIL, 118.3, 102 ms: `local-flicker` at 131.9 s, the glow under a strip light brighter for single frames six times in a third of a second, the view standing; it looks like the lamp's own flicker and is not proven to be | PASS, 60.2, 168 ms |

Sixteen of the twenty pass. Three of the four that fail are looked at in
their pictures and are not the game's; Solar's strip light is open. The pillars at the picture's edge are the
mistake three earlier runs of `aw-shadows` were failed for, and this time
its recording is kept (`private-captures\releaseready`), for the check to
be mended against.

On 27 November 2026, with the apps built at `1d97933` (every texture the
title rewrites read where a frame first binds it) and the checks as they
are here:

| scenario | AYN Thor (120 Hz) | Retroid Pocket Flip 2 (60 Hz) |
|---|---|---|
| `mw2-campaign` | PASS, 115.3, 47 ms | PASS, 60.0, 68 ms |
| `mw2-bots` | PASS, 118.8, 43 ms | PASS, 60.1, 64 ms |
| `mw3-campaign` | PASS, 115.0, 71 ms | PASS, 59.8, 83 ms |
| `mw3-bots` | PASS, 116.9, 77 ms | PASS, 59.8, 77 ms |
| `mw3-survival` | PASS, 117.7, 73 ms | PASS, 59.9, 70 ms |
| `cod4-campaign` | PASS, 118.0, 70 ms | PASS, 59.6, 84 ms |
| `cod4-bots` | PASS, 118.8, 54 ms | PASS, 60.0, 83 ms |
| `aw-campaign` | PASS, 118.4, 61 ms | PASS, 60.4, 50 ms |
| `aw-match` | PASS, 117.8, 84 ms (run again: the first run, 117.6, failed `blocks` at 165.5 s on a perforated screen, the check's mistake, mended and labelled) | PASS, 60.2, 92 ms |
| `aw-shadows` | PASS, 118.2, 96 ms | PASS, 60.2, 149 ms |

All twenty pass. The single-frame patches the fights of Modern Warfare 2,
Modern Warfare 3 and Call of Duty 4 have (not judged there) were looked at:
muzzle flashes, sparks and explosions, no lighting or texture of one frame.
Induction's drop pod, counted as frames 40 levels or more brighter than
both neighbours in the whole recording: none in three runs on the Thor (117
frames a second recorded) and none in one on the Flip 2, where a run before
`7ef5f79` had three, one of them the pod's 202 levels against 23.

On 27 November 2026, with the apps built at `c41a440` (graphics presets,
performance reports, looking by touch) and the checks as they are here:

| scenario | AYN Thor (120 Hz) | Retroid Pocket Flip 2 (60 Hz) |
|---|---|---|
| `mw2-campaign` | PASS, 117.1, 43 ms | PASS, 60.0, 69 ms |
| `mw2-bots` | PASS, 118.9, 45 ms | PASS, 60.2, 57 ms |
| `mw3-campaign` | PASS, 116.2, 97 ms | PASS, 59.8, 88 ms |
| `mw3-bots` | PASS, 117.4, 70 ms | PASS, 59.8, 67 ms |
| `mw3-survival` | PASS, 117.9, 42 ms | PASS, 59.9, 71 ms |
| `cod4-campaign` | PASS, 118.0, 57 ms | PASS, 59.6, 76 ms |
| `cod4-bots` | PASS, 119.0, 49 ms | PASS, 60.0, 76 ms |
| `aw-campaign` | PASS, 118.3, 52 ms | PASS, 60.4, 50 ms |
| `aw-match` | PASS, 117.7, 76 ms | PASS, 60.2, 301 ms (a first visit's hitch at 198.3 s: 71 shaders and 160 textures new) |
| `aw-shadows` | PASS, 117.9, 98 ms (third run; the first, 118.2, failed `local-flicker` at 134.7 s, a real fault, and the second, 118.2, failed `missing` at 152.4 and 153.8 s, the check's mistake, mended) | PASS, 60.2, 168 ms |

No frame rate fell from the `7c8a5f1` runs by more than 0.3 a second;
the Thor's S.S.D.D. and Black Tuesday, 115.3 and 115.0 then, are 117.1 and
116.2. The fights' single-frame patches are muzzle flashes, explosions and,
on Crash, chips of a wall shot at close range.

The fault: in the first Thor run of `aw-shadows` the held weapon and arms
are gone for one frame but for a sight and a magazine. Seven pipelines for
them were new at once on the fresh install's first visit, more than the six
workers, so their draws were skipped. That rule and its skip counts are
the same at `7c8a5f1`. It is a known fault of a first visit, written up in
[rendering.md](rendering.md#pipelines), and its recording is in the
labelled set. The second run's `missing` was a dark pillar, strafed past
close by, filling one column of regions with its own colour. The check
now lets a single column of one colour pass.

On 27 November 2026, with the apps built at `f39fd7b` (translations,
invert switches, driver fixes, aim when firing, floating stick, the pad's
slot, CPU clusters by capacity) and the checks as they are here:

| scenario | AYN Thor (120 Hz) | Retroid Pocket Flip 2 (60 Hz) |
|---|---|---|
| `mw2-campaign` | PASS, 114.8, 48 ms | PASS, 60.0, 64 ms |
| `mw2-bots` | PASS, 118.1, 48 ms | PASS, 60.1, 58 ms |
| `mw3-campaign` | PASS, 114.9, 53 ms (failed `black` at 150 s, the check's mistake, mended) | PASS, 59.9, 84 ms (the same at 151 s) |
| `mw3-bots` | PASS, 116.1, 53 ms | PASS, 59.9, 62 ms |
| `mw3-survival` | PASS, 117.3, 52 ms | PASS, 60.0, 68 ms |
| `cod4-campaign` | PASS, 116.4, 69 ms | PASS, 59.7, 77 ms |
| `cod4-bots` | PASS, 118.5, 56 ms | PASS, 60.0, 77 ms |
| `aw-campaign` | PASS, 117.3, 227 ms | PASS, 60.3, 55 ms |
| `aw-match` | PASS, 117.7, 70 ms | PASS, 60.3, 95 ms |
| `aw-shadows` | PASS, 118.2, 103 ms (second run; the first ended at 57 s, the debug build's `STALL` stack dump faulting in the unwinder, as in BO3-BRINGUP.md) | PASS, 60.2, 163 ms (second run; the first failed `local-flicker` at 209 s, a fault) |

Black Tuesday's walk on this build ends, on both phones alike, in an unlit
doorway at 149 to 161 s: walls at levels 3 to 8, textured (they vary by 1.9
to 3.0 levels among the pixels under 16). `black` now wants the black to be
flat as well (`black_flat`); a frame drawn black varies by none. The Flip's
first `aw-shadows` run went into a dark room on Solar and a flat pale blue
band swept the view near 206 s and from 208.5 to 209.1 s while the room
stood still: taken for the known sun-shadow flicker (AW-BRINGUP.md, the
cause open, with the sun's shadows on), not compared at that spot on
`c41a440`'s apps, whose rerun did not walk there; its recording is in the
labelled set as a fault. The Thor ran 0.5 to 2.3 frames a second below the
`c41a440` tables in every scenario, with the same CPU clusters (`cpu:
cores 80 the fastest, 78 the title's, 07 the background's` on the Thor,
`80, 70, 0F` on the Flip 2, by capacity: as by clock before) and the same
graphics chip and renderer times a frame. Run back to back on the Thor
that evening, S.S.D.D. made 114.8 with `c41a440`'s apps and 114.4 with
these: the phone's state that day, not the code.

The rest of that release's gate, the same evening, on the same apps
(`81cf718` changes no app code):

- **The update** (Thor, as a player has it, docs/android-releases.md):
  the v0.1.12 (`27754dc`) release-signed `.ru` app built Modern Warfare 3's
  game code on the phone in 262 s; the v0.1.13 (`f39fd7b`) app went over it
  by `pm install -r` from `/data/local/tmp`. No rebuild, the build report and
  `saves/` byte for byte the same, the profile read back, both libraries
  "built on this device ... which this app takes", a campaign game started.
- **Controller save** (Thor, MW3, the built-in pad): slot 0 (player 1), the
  save written, and after a restart Resume Game, Yes loaded
  `sp_ny_manhattan`. The Flip 2 had shown it in CoD4.
- **Aim when firing** (`tools/aim_fire.py`): Thor in MW3, LT 6 to 24 ms
  after the finger and RT 199 to 200 ms after LT, the sights up in the
  picture; Flip 2 in MW2, RT 200 to 205 ms after LT. A tap still shoots, Aim
  held makes Fire a plain RT, and with the setting off Fire is RT alone, on
  both. No sight timing was read: MW3 writes no `look: yaw` lines (it turns
  by the stick) and MW2's opening player holds no weapon yet (zoom stays 1).
- **Floating stick and auto-sprint** (`tools/move_stick.py`): Thor in MW3,
  Flip 2 in MW2: the stick under the finger to the pixel, sprint 299 to
  300 ms after the edge and let go on the way back, nothing with both off.
- **Invert horizontal and vertical** (Thor, MW3, `tools/invert_look.py`):
  the turns the app hands the game (`look: turn`) were +26.04 right and
  +12.98 down with neither, -26.04 and +12.98 with horizontal, +26.04 and
  -12.98 with vertical. The script itself reports `WRONG` (0.00) because it
  reads the view's angles from `look: yaw` lines, which only titles whose
  touch look goes into the view directly write; MW3's campaign turns by the
  stick (`android/input.cpp`, `Turn`).
- **Another language**: the app set to German by its own language
  (`cmd locale set-app-locales`, the system left at en-US): the start hint
  and the in-game menu in German.
- **The blue band** on Solar: two more Flip 2 runs of `aw-shadows` passed
  with no `local-flicker`; at 206 to 209 s one was elsewhere on the map, the
  other in a dark interior with no band. Not seen again, so not compared
  with `c41a440`.

On 28 November 2026, the release's suite on `c677978` (MW3/MW2 v0.1.14,
CoD4 v0.1.9, AW v0.1.7) passed every row but the Thor's `mw2-bots`, which
failed `local-flicker` twice in the empty part, and neither is the
release's doing:

- **89.7 s**, the ribbed wall of the dark shed in a turn: the check's
  mistake the `fff0519` run was failed for at 89.5 s (the table above).
- **85.4 s**, a lit patch on a container's wall for one frame (and a second
  one 50 ms later, under the check's size). The sun's shadows came on by the
  adaptive rule at 84.4 s (`sm_enable 1`), and 14 pipelines were found
  missing at once in that second, more than the six workers: the known case
  of [rendering.md](rendering.md#pipelines) where no wait is begun and a
  colour draw goes for a frame. Every Thor run of this scenario has that
  burst (10 to 24 misses) when the shadows come on; whether a frame shows it
  depends on what is in view.

Modern Warfare 2's code is the same on `1f5326a`, whose runs passed: its
game library is byte for byte the same in both apps, `runtime/mods.cpp` is
built only where `MW2_GSC` is (Modern Warfare 3 and Advanced Warfare's
multiplayer), and the two apps' libraries differ only in the build's paths
and the addresses they move. Six runs on the Thor, interleaved, `1f5326a`
against `0c28bfb` (= `c677978` + a CI fix): all six pass, the shadows
coming on at 84.4 s in four of them (the other two at 108 and 110 s). Known
and not blocking; the reports and the failing run's recording are in
`private-captures\release0114\mw2bots_ab`.

On 28 November 2026, Black Ops III's work toward 120 on the Thor
(`bo3-thor120`, BO3-BRINGUP.md) against android before it merged: apps
built from the branch (`.bm`) and from `1f5326a` (`.bmh`), the same game
libraries in both, each scenario run with both apps back to back, the order
alternating. Of its shared runtime changes, the poll's yield, the spinning
yield's sleep and Advanced Warfare's core layout are Black Ops III's alone
(`T_POLL_YIELD`, `T_YIELD_SLEEP_US`, `T_FRAME_PROCESSORS`); the rest reach
every title: a wait keeps the objects it names on the stack, the scene is
drawn smaller only while the chip is at work 85% of the window or more and
steps back up against the frames' own period, the performance line gives
the 1% low, `KeSetAffinityThread` is logged, and the main thread is given
the title's cores again at the 1200th frame (no title but Black Ops III
moves its main thread, by those log lines, so for the four games the mask
is the one it already has).

| scenario | Thor, branch | Thor, android | Flip 2, branch | Flip 2, android |
|---|---|---|---|---|
| `mw2-campaign` | PASS, 115.7, 44 ms | PASS, 114.4, 45 ms | PASS, 60.0, 69 ms | PASS, 60.0, 67 ms |
| `mw2-bots` | PASS, 118.5, 46 ms | PASS, 118.7, 53 ms | PASS, 60.2, 58 ms | PASS, 60.1, 64 ms |
| `mw3-campaign` | PASS, 115.1, 49 ms | PASS, 115.4, 47 ms | PASS, 59.7, 84 ms | PASS, 59.8, 105 ms |
| `mw3-bots` | PASS, 116.8, 81 ms | PASS, 116.7, 60 ms | PASS, 59.9, 83 ms | PASS, 59.7, 69 ms |
| `mw3-survival` | PASS, 118.2, 52 ms | PASS, 117.9, 42 ms | PASS, 60.1, 76 ms | PASS, 59.9, 76 ms |
| `cod4-campaign` | PASS, 117.0, 71 ms | PASS, 117.6, 78 ms | PASS, 59.5, 199 ms; again 59.3, 205 ms | PASS, 59.4, 106 ms; again 59.2, 740 ms |
| `cod4-bots` | PASS, 118.6, 61 ms | PASS, 118.6, 81 ms | PASS, 60.1, 132 ms | FAIL, 60.1, 71 ms: `flicker` at 159.3 s (a muzzle flash on a wall at arm's length) and `local-flicker` at 85.0 s (the held rifle drawn unlit for one frame) |
| `aw-campaign` | PASS, 118.0, 50 ms | PASS, 118.1, 51 ms | PASS, 60.4, 61 ms | PASS, 60.3, 64 ms |
| `aw-match` | PASS, 118.2, 74 ms | PASS, 118.0, 74 ms | PASS, 60.1, 285 ms; again 60.3, 88 ms | PASS, 60.3, 92 ms; again 60.2, 85 ms |
| `aw-shadows` | PASS, 118.3, 110 ms | PASS, 118.3, 102 ms | PASS, 60.0, 158 ms | PASS, 60.2, 152 ms |

No frame rate differs by more than 1.3 a second, and that one (Thor
S.S.D.D.) is the branch's ahead. The Flip 2's long frames are first visits: The Bog's is in its first second of
play on both apps (the title late, 199 to 740 ms), and Riot's 285 ms was 66
shaders and 156 textures new at once, not there on the run after it. The
unlit rifle on Crash is android's app, the branch's run of it clean.
Black Ops III on the Thor at 120 with the rebased app, a warm-up run per map
then one measured (mean, the log's 1% low): Shadows of Evil 109.8 (51.6),
The Giant 116.6 (70.7), Combine 119.0 (63.6), against 101.4, 113.7 and
119.0 on the branch before (BO3-BRINGUP.md): the gains are kept.

**A frame of the title's own that the suite's frame dumps bring out.** On
`59be6cb` one Flip 2 run of `mw3-survival` failed `flicker` at 69.1 s: one
frame 10.8 levels darker, blurred, the held pistol crushed to black. It is
the title's own pass over the picture for a hurt player (pixel shader
`470103E4DC332390`: the scene through three tone curves, tinted, darkened
and blurred), which every run of the scenario shows for about 0.83 s after
a hit (44 to 52 frames at 60, 77 to 103 at 120) and to the end once the player is
down, on v0.1.14 as on `59be6cb`. In that run the title drew it for one
frame, two frames after the game wrote frame 4080 itself (`MW2_DUMP_FRAMES`:
a hitch of 50 to 70 ms, the title's next present late). With the frame log
counting that shader's draws (`--frame-log 470103E4DC332390`) 26 runs on the
two phones gave 109 runs of frames with the pass and one of a single frame:
the Thor's frame 8164, four frames after frame 8160 was written, asked for
once and recorded once, and one dark blurred frame in the recording (21.8
levels). Of 46,406 draws asked for with the shader five were not recorded,
each in the first two frames it was used in, its pipeline compiling. v0.1.14's test app with a
frame written every 30 (`--dump-every 30`) showed the same single frame in
two runs of three on the Flip 2 (67.7 s and 69.5 s, each within two frames
of a written frame). Nothing of the renderer's is missing in such a frame;
a player's app writes no frames. `D:\recomp\FlickerFix` has the runs,
`episodes.py`, `short.py` and `oneframe.py`.

## Black Ops III: what each failure of the release gates was

Every Black Ops III gate before 2 December 2026 failed some of its three scenarios
(`bo3-soe`, `bo3-giant`, `bo3-bots`) and was passed on "the same classes as last
time". They were not in the repository (the gate ran a copy of a script), were
judged through the app's first-run help on the apps set up by hand for them, and
timed their walk by fixed seconds against a map that loads in 53 to 105 s. Each
failure, looked at in its frames and the frames beside them:

| failure | class | evidence | action |
|---|---|---|---|
| Thor `soe`: `frozen` 2.5 s at 106.4 s (v0.1.4 gate) | checker | the picture is the level's opening black (the log's `in play at` 104.5 s) under the app's "Before you play" dialog, so not black to the check; every second of the run's recording has the dialog | the run sets `seenGameHelp`; the opening fade is a note on the clean run (the v0.1.3 gate's black and frozen at 103.5 s are notes with the present rules) |
| Thor `soe`: `local-flicker` at 149.2 s | checker | After Action Report and the lobby behind the dialog, 5 s after the player went down (`kept stats_zm` at 144 s) | single-frame checks only remark from 3.5 s before the game ended (`down_lead`) |
| Flip `soe`: `local-flicker` 3.8% at 113.6 s | checker, not proven | the recording is under the dialog and the touch controls; the frame difference is the whole view turning in the rain; the clean Thor run's flicker of the same kind is a rain drop | not rerun on the Flip; the rain rule and the clean picture apply to its next run |
| Flip `giant`: `no-play` | checker | the Flip's app has two map packages, not the four of the Thor's: no "The Giant" among them, so the log never opens `zm_factory` (the Thor's does) and the lobby never leaves the menu | `needs_pack`: skipped on a phone without the pack; the Flip's app now has the Giant's packages too (`2CCE…` The Giant, `D028…` Awakening, beside the two compatibility packs), and `bo3-giant` runs there: in play at 77.6 s, the game over at 135.8 s, 57.6 frames a second |
| Thor `giant` (v0.1.3): `local-flicker` 125.8 s and `stall` 151.1 s | stall: checker; flicker: open | the stall is the game ended (`kept stats_zm` at 127.3 s); the flicker is one frame of a pale polygon at the bottom of the last-stand view (the player was down, the picture red), 1.5 s before the game ended, not at a stutter, not seen again in the Thor's runs of 0.1.4 | a note now (`down_lead`); a real one-frame draw in the last-stand view cannot be told from here, and no later run has it |
| K56 `bots`: stuck at Choose Specialist | checker | a fresh profile's tutorial waits for RB, then the left stick, then A twice; the scripted A presses did nothing for 190 s | the Choose Specialist steps, made when the screen shows it, and the `no-level` check |
| Thor and Flip `bots`: "PASS" (v0.1.3 and v0.1.4 gates) | checker, and they never tested a match | every one of those runs, Thor and Flip, sat on Choose Specialist for the 90 s it was recorded (v0.1.3's with no dialog over it): the log's second `in play at` is that menu. The console `lobbyLaunchGame` does not start a match: A from the lobby reaches Public Match ("Searching for game", nobody to find). A Combine match with bots is the local one: main menu Play Local, its dialog, Multiplayer, Setup Game, Setup Bots (three a side, with the right arrow on Black Ops and CDP), back, Start Game. On the Flip 2 a script by the clock then failed in its turn: the lobby loads 12 s later there, and the A at 51 s and the steps after it landed in the loading | `bo3-bots` is that path as steps that wait for the screen (above), the match the log's third `in play at`, 260 s long; a Flip 2 got to Start Game at about 170 s and into the match at 183 s. Look at the recording of a first run of a new menu path: a Freerun and a Store menu once passed as "nothing found" |
| Thor `giant`: `flicker` 10.6 to 16.3 levels at 60.1 s | checker | the Giant's opening film (the level's `in play at` 60.4 s, "Press A to skip") cuts: one picture between two black ones | a note: a whole-frame flash between two black frames in a level's opening is said, not failed |
| Thor `giant`: `local-flicker` 62.5% at 73.8 s | checker (the title's own, on the PC build too) | the whole view is another one for a single frame (the camera a little off; the frames either side alike), 13 s after the level began and before any shot, no pipeline missing and no draw skipped in the second. The Windows build (`bo3zm.exe`, the same disc, packs and walk, every frame written after the level came into play, 2029 frames) has three such frames: 5762 (the view looking elsewhere), 6596 and 6928 | `view_jumps` (`bo3-giant`): a patch of 30% of the frame or more is a note |
| Thor `giant`: `local-flicker` 1.5% at 72.2 s | open | a puff of white particles by a wall, in the next frame too; looks like an emitter, not proven (no such frame in the PC run's 2029) | not hidden: the run fails on it |
| every scenario: judged from fixed seconds | checker | `soe` on a warm app came into play at 60.5 s, the player went down at 101.9 s and the judged part (from 100 s) was the Game Over screen: a pass of nothing | the walk is live and the judging starts at the level's `in play at` |
| Thor `soe` (new run): one `local-flicker` 1.6% at 68.6 s | checker | a rain drop close to the lamp, 4% of the width and 65% of the height, brighter than both neighbours; thin ones in the pictures round it | the rain rule (`bo3-soe` only) |

The one fault left is the Giant's 72.2 s particle puff, and the last-stand frame of v0.1.3 is unexplained. Neither is a bug the pictures prove.

## Calibration

`tools/visualqa/calibration.json` lists the labelled recordings: which
checks must fail each, or that it must pass. The recordings are private
captures; `visualqa.py calibrate --root <folder>` runs the checks over them
and prints the precision and recall. Change a number in `Thresholds` only
with that run beside it, and add a recording of every new fault a player
finds.

On 27 November 2026, with the numbers in `Thresholds` and `frames.py`:

| labelled | recordings | result |
|---|---|---|
| whole-frame flicker (Advanced Warfare's gamma fault: the owner's recording, three reproductions in the lobby, one in a match) | 5 | 5 caught |
| local flicker (a tester's three recordings of the sun shadow on Solar and through a doorway) | 3 | 3 caught |
| single frames of a run that were wrong, in an empty match (Rust with half its draws missing, Dome's sun shadow lost, Solar's held weapon gone while its pipelines compiled) | 3 | 3 caught |
| block lattices on the phone's own driver (two recordings, two single frames) | 4 | 4 caught |
| clean menus and first screens of the four titles, before and after the gamma fix where it changed nothing | 11 | 11 passed |
| a clean match with the player turning fast | 1 | passed |
| fresh runs on the bundled Turnip (S.S.D.D. twice, Rust with bots, Black Tuesday, Survival, The Bog) | 6 | 6 passed |
| empty matches whose posts, ribbed walls and jumps the check once took for flashes (Rust at 120 Hz, Dome at 60 and 120 Hz) | 3 | 3 passed |
| Solar with the sun's shadows on, whose honeycomb wall, grille, pipes and bare walls two checks once took for blocks and missing ground | 2 | 2 passed |
| Riot on the Flip 2, where a pillar passing behind the minimap in a turn was taken for a flash | 1 | passed |
| a post or a pillar passed too close to be in either neighbouring frame (Riot strafed past on the Flip 2 twice, Solar on the Thor) | 3 | 3 passed |
| Riot on the Thor, whose perforated screen of square holes 16 to 18 px a side the block check took for a lattice | 1 | passed |
| Solar on the Thor, where a pillar strafed past close by filled a column of regions with its colour and the missing check took it for ground gone | 1 | passed |
| a zombies map on the Flip 2 whose walls of glass blocks of the renderer's block size the block check counts as lattices, the scenario saying the map has such walls (`block_wall`) | 2 | 2 passed |

16 of 16 faulty recordings caught (the Flip 2's blue band on Solar, `f39fd7b`, added) and 31 of 31 clean ones passed (the
two runs with walls of glass blocks added on 8 December 2026, when the whole set was measured again for
`lattice_moved`: the other 45 gave what they gave before): recall
1.00, precision 1.00, by recording. The set is small, and nothing in it is
a black world, a washed frame, a frozen picture or missing ground in a
recording of a real run: those checks are tested on drawn pictures alone
(below) until a recording of each is added. The measurements of a
recording are kept beside its report (`measurements_*.npz`, and under
`calibrate/` for the labelled set): delete them after changing
`frames.py`, which measures.

## Tests

`python tests/visualqa_test.py` draws its own pictures (a flash, a wedge, a
lattice, a black screen, a fast turn) and its own log lines, and checks
that each check fails what it should and nothing else.
