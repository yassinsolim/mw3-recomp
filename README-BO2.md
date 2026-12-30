[![Latest release](https://img.shields.io/github/v/release/yassinsolim/bo2-recomp?label=release)](https://github.com/yassinsolim/bo2-recomp/releases/latest) [![Downloads](https://img.shields.io/github/downloads/yassinsolim/bo2-recomp/total?label=downloads)](https://github.com/yassinsolim/bo2-recomp/releases) [![Join our Discord](https://img.shields.io/badge/Discord-join%20our%20server-5865F2?logo=discord&logoColor=white)](https://yassin.app/discord) **Help, news and requests: [join our Discord](https://yassin.app/discord).**

![BO2 Recompiled: an original drawing of the app's emblem, no game art](docs/images/readme/bo2-preview.svg)

# BO2 Recompiled: Call of Duty: Black Ops II on Android

[![BO2 running natively on an AYN Thor: the convoy](docs/media/bo2-cutscene.avif)](https://github.com/yassinsolim/bo2-recomp/releases/latest)

*Recorded on an AYN Thor, played from the author's own disc: the convoy after the opening scene of Pyrrhic Victory, 89 FPS on average (the app's own counter, top left).*

A native Android port of *Call of Duty: Black Ops II* (2012), recompiled from
**your own Xbox 360 disc**: the campaign, the multiplayer with bots and
Zombies in one app. It is not an emulator and nothing is streamed: the
console's code is translated ahead of time by
[XenonRecomp](https://github.com/hedge-dev/XenonRecomp) and compiled for your
device, with a small runtime standing in for the console (Vulkan graphics,
audio, controllers). It is a first release and little played: **read
[Known limits](#known-limits) before you start**.

> **Unofficial fan project.** Not affiliated with or endorsed by Activision,
> Treyarch or Microsoft. This repository contains no game data, no
> executables and no code made from them. You bring your own disc image;
> everything built from it stays on your own devices. **Never upload or
> share the game code package, the extracted files or the generated code**:
> they contain the game.

**If it runs well for you, a star on GitHub helps others find it.** Questions, device reports and news: [our Discord](https://yassin.app/discord).

Other games: [Modern Warfare 3](https://github.com/yassinsolim/mw3-recomp)
(also builds for Windows) · [Modern Warfare 2](https://github.com/yassinsolim/mw2-recomp) ·
[Call of Duty 4](https://github.com/yassinsolim/cod4-recomp) ·
[Advanced Warfare](https://github.com/yassinsolim/aw-recomp) ·
[Black Ops III](https://github.com/yassinsolim/bo3-recomp) ·
[World at War](https://github.com/yassinsolim/waw-recomp) ·
[Black Ops](https://github.com/yassinsolim/bo1-recomp) ·
[Ghosts](https://github.com/yassinsolim/ghosts-recomp)

**Supported devices** (tested = run by the project; nothing else is):

|Device|Chip, GPU|Tested|Measured FPS in Black Ops II|
|---|---|---|---|
|AYN Thor (120 Hz)|Snapdragon 8 Gen 2, Adreno 740|**yes**|96 to 111 over whole runs, 60 when held to 60|
|Retroid Pocket Flip 2 (60 Hz)|Snapdragon 865, Adreno 650|**yes**|56 to 59, held to the screen's 60|
|Skyth K56 (60 Hz)|Unisoc T620, Mali-G57 MC1|**yes**, too slow to play|8 to 10 (7 in the menus); 4 to 6 with Best looking|
|Any other device|any|no|none measured|

Per mode: [Supported devices and what to expect](#supported-devices-and-what-to-expect).

## Quick start

No PC is needed. You need your *Black Ops II* disc as an `.iso` file on the
device (the Downloads folder is fine) or on its SD card: 8.7 GB as dumped,
less if the image was trimmed.

1. **Install the app** from [Releases](https://github.com/yassinsolim/bo2-recomp/releases/latest)
   and open it. It opens on **Set up the game**.
2. **Pick your disc image.** An `.iso` in Downloads is usually found by
   itself: tap **USE THIS FILE**. Otherwise tap **CHOOSE THE .ISO FILE** and
   tap it. The app checks that it is the right game, and only reads it.
3. **Build the game.** Tap **BUILD THE GAME** and wait (5 min 38 s on an AYN
   Thor, 10 min on a Retroid Pocket Flip 2, 28 min on a Skyth K56). The
   campaign and the multiplayer (with Zombies) are built together. The first
   time, Android asks to allow notifications and to install the app's build
   tools: the screen says what to tap. Keep the charger in; you can leave the
   app, and a notification shows how far it is.
4. **Play.** Tap **PLAY** for the campaign. **MULTIPLAYER**, **BOTS** and
   **ZOMBIES** are under *Play options*.

The app updates itself from this repository's releases. The game plays from
the `.iso` file where it is: keep it there.

## Official downloads

- The only official APKs are on this project's [GitHub releases page](https://github.com/yassinsolim/bo2-recomp/releases).
- APKs re-uploaded elsewhere (file hosts, Reddit, Discord mirrors) are not ours. They may be modified or out of date, so we can't help with problems they cause.
- The game is never provided. Build it from your own disc image, dumped from a disc you own. We don't link to download sites, and we can't help with downloaded copies.
- Reporting a problem: [open an issue](https://github.com/yassinsolim/bo2-recomp/issues/new/choose) and attach the log (LOG -> SHARE in the app).
- Help, news and requests: our Discord [yassin.app/discord](https://yassin.app/discord). For bugs, attach your log (LOG -> SHARE).
- Privacy: nothing about you or your phone is sent anywhere. This game's app sends no performance reports at all yet ([PRIVACY.md](PRIVACY.md) says what the other ports' opt-in reports hold).

## FAQ

**Where is my .iso file?** The app contains no game and downloads none. The
`.iso` file is the copy you made of your own Xbox 360 disc. Put it on the
device, in Downloads or on the SD card, and keep it there: the game reads it
every time you play. If the app says a file is another game or a version it
does not support, it is not the disc this app is for (see
[What you need](#what-you-need)).

**Is multiplayer included?** Yes: one build makes the campaign and the
multiplayer. **PLAY** starts the campaign; **MULTIPLAYER**, **BOTS** and
**ZOMBIES** are under *Play options*.

**Where are Zombies?** Tap **ZOMBIES**: the multiplayer starts in its Zombies
mode, and the game's own menu offers a Local or System Link game (TranZit on
the disc).

**Do I need the title update or the map packs?** No. The disc plays on its
own. If you have title update 18 and map packs from your own console, the
app's **ADD DLC** entry takes them and builds the updated game on the device;
see [Known limits](#known-limits) for what was tried.

**It's slow, or the screen is black.** Open the app, tap **LOG**, then
**SHARE**, and choose **Share the log file**. Then tap **REPORT A PROBLEM**
(or [open an issue](https://github.com/yassinsolim/bo2-recomp/issues/new/choose))
and attach that file.

## What you need

- **Your own *Call of Duty: Black Ops II* Xbox 360 disc as an `.iso` file**:
  the region-free release of 2012 as it is on the disc (no title update
  needed), 8,738,846,720 bytes as dumped. Normal PC disc drives can't read
  Xbox 360 discs, so the dump has to come from a drive that can. Any other
  disc is refused rather than built wrong.
- **An Android 10 or newer device.** It has run on an AYN Thor (Snapdragon
  8 Gen 2), a Retroid Pocket Flip 2 (Snapdragon 865) and a Skyth K56
  (Unisoc T620, Mali-G57 MC1), where it is too slow to play: expect to need
  a Snapdragon 865 or better. About 9 GB free for the image (or a memory
  card).
- **Languages.** The app follows the phone's language (fourteen languages);
  the game was run in English only.

## Supported devices and what to expect

Measured on an AYN Thor (Adreno 740, 120 Hz) on 5 December 2026 with the
app's default graphics preset (70% resolution, frame limit Automatic),
driven by a scripted controller; the figure in brackets is the slowest
second of the run.

| | AYN Thor (Adreno 740, 120 Hz) |
|---|---|
| Campaign: Pyrrhic Victory (angola) | 96.1 over 358 s of play (77) |
| Multiplayer: Raid with six bots | 103.2 over 187 s (59) |
| Zombies: TranZit, alone | 104.0 over 64 s (42) |
| Campaign held to 60 | 59.9 to 60.2 (50) |

At 120 Hz the campaign and Zombies draw their 3D scene smaller in most
frames to keep the rate up (the HUD stays sharp); held to 60 the whole
scene is drawn. The frame limits 30, 45, 60 and 90 hold.

Measured on 8 December 2026 from a fresh setup (the disc image picked, the
game built on the device), with the default preset and a scripted
controller; the figure in brackets is the slowest two seconds:

| | Retroid Pocket Flip 2 (Adreno 650, 60 Hz) | Skyth K56 (Mali-G57 MC1, 60 Hz) |
|---|---|---|
| Campaign: Pyrrhic Victory (angola) | 55.7 over 245 s (43.7) | 7.7 over 242 s (0.6) |
| Multiplayer: Raid with six bots | 58.8 over 175 s (50.7) | 10.0 over 149 s (1.7) |
| Zombies: TranZit, alone | 57.5 over 54 s (42.7) | 8.5 over 91 s (0.1) |

The Flip 2 runs close to its screen's 60; in the campaign it draws the 3D
scene at 58 to 92% with the sun's shadows off. On the K56 the graphics chip
takes 80 to 125 ms a frame: the game runs and draws right but is not
playable, and a level's first visit waits up to 20 s while its graphics are
prepared. The Thor the same day: Raid with six bots at 108.8 over 126 s
(57.0), TranZit at 111.2 over 60 s (58.7).

The K56 again on 9 December, with a release-signed build for the first
release (the game built on the phone in 27 min 53 s): Pyrrhic Victory 7.7 over 183 s, Raid
with six bots 9.1 over 183 s, TranZit 7.6 over 61 s, the menus 7.1 to 7.5;
with Best looking 3.6, 6.2, 5.2 and 4.3 to 4.4. These figures include the
first visits' waits for graphics.

## What works

| | | Seen |
|---|---|---|
| Setup from the disc image | ✅ | Thor: the game built on the phone in 5 min 38 s and played from the image; Flip 2: 10 min 2 s; K56: 26 min 39 s, and 27 min 53 s on 9 December |
| Campaign: the menus, Pyrrhic Victory | ✅ | Thor: the opening and the first fight played, checkpoints written; **Resume Story** loads them |
| Multiplayer with bots (from **BOTS**) | ✅ | Thor: Raid with six bots, the bots fight and score |
| Zombies (from **ZOMBIES**) | ✅ | Thor: TranZit alone, from the bus depot to the end of a game |
| Touch controls | ✅ | Thor: looking by dragging turns the view exactly as far as the finger moved; the move stick, fire and aim (a toggle) |
| Title update 18 and map packs (your own) | ⚠️ | Thor: added with **ADD DLC**, the updated game built on the phone in 6 min 1 s; Hydro (Revolution) and Nuketown 2025 with bots at about 100 FPS. No other pack tried |
| Frame limits 30, 45, 60, 90 | ✅ | Thor: each holds |

## Known limits

This is a first release. What is **not** right, or has not been shown:

- **Three devices have run it**: an AYN Thor and a Retroid Pocket Flip 2
  play it; on a Skyth K56 (Mali-G57 MC1) it runs at 8 to 10 FPS (4 to 6 with
  Best looking), too slow to play. Other Mali phones are untried: anything
  slower than a
  Snapdragon 865 may run slowly or not start.
- **Online play was seen on a PC only.** Two copies met through a relay
  (**Settings**, **Network**, **Online**) in the multiplayer's Find Match and
  in Zombies' Public Match, never on a phone. Custom games online, League
  Play and System Link with a second player were not tried.
- **No level was played from start to finish.** Only the first campaign
  level's opening, one multiplayer map and TranZit's first rounds were
  played; most of the game was never opened.
- **Sound was never judged by ear**: the mixer runs and drops nothing, and
  that is all that was measured.
- **Map packs**: only Revolution's Hydro and Nuketown 2025 were played; the
  other packs and the Zombies maps of the packs were not tried.
- **The Console box** offers only the field of view: `god`, `give all`,
  `cg_drawFPS`, `r_fullbright` and `cg_drawGun` did nothing in a test run.
- **Nothing is unlocked by the app** for this game: what you unlock, you
  earn.
- **No performance reports** from this game yet, opt-in or otherwise.

## Graphics settings and touch controls

**Settings → Graphics** has the same five presets as the other ports
(Automatic, Battery saver, Balanced, Best looking, Custom) and an
**Advanced…** page; in a game, **Menu → Graphics** has the same. No
controller is needed: the stick at the bottom left moves, dragging on the
right half of the screen looks, and **Menu → Edit controls** moves, resizes
or hides any button ([docs/android.md](docs/android.md#looking-by-touch)).
**Menu button: shown / hidden** (**Settings → Controls** and the game's menu)
hides the Menu button; then press ◀◀ and ▶ together on the screen (Select +
Start together on a controller) or use Android's Back to open the menu.

## Troubleshooting

| Problem | What to do |
|---|---|
| "This is …, but not a version of the disc this app supports" | The `.iso` is not the disc this port was made for |
| "Your .iso file is not where it was" | The SD card is out, or the `.iso` was moved: put it back, or tap the large button and pick it again |
| "The game could not read your disc image" | The image is cut short or damaged; the message names the file. Copy the image again |
| The build stopped or failed | Tap **Retry**: what was done is kept. If it fails again, tap **Share log** and attach the file to an issue |
| Black screen | Within half a minute the app says why: try the other driver it offers and send **Share log** |

<details>
<summary><b>For developers</b></summary>

This is the same code as [mw3-recomp](https://github.com/yassinsolim/mw3-recomp);
the repositories differ only in which app their releases carry.

- How it works: [docs/BO2-BRINGUP.md](docs/BO2-BRINGUP.md),
  [docs/ANDROID-ARCHITECTURE.md](docs/ANDROID-ARCHITECTURE.md),
  [docs/runtime.md](docs/runtime.md), [docs/rendering.md](docs/rendering.md).
  The game is built as Black Ops is: both are Treyarch's engine.
- The app and the game code are two packages, checked against each other when
  the game starts: [docs/game-library.md](docs/game-library.md). The app
  carries no game code; `tools/check_runtime_apk.py` refuses one that does.
- Releasing: [docs/android-releases.md](docs/android-releases.md). Changes:
  [CHANGELOG.md](CHANGELOG.md).
- `tools/check_no_game_files.py` refuses commits that carry game data. Never
  commit or publish anything from `bo2/`, `ppc_*/`, `out/` or a build folder.
- The Windows game: `bo2-windows-setup.exe` from the
  [releases page](https://github.com/yassinsolim/bo2-recomp/releases)
  (releases after v0.1.1) builds it from your `.iso`
  ([docs/windows-setup.md](docs/windows-setup.md)); from a clone,
  `setup\setup.cmd -Game bo2 -Build pc -Iso <disc>`.

</details>

## Credits

The same as [mw3-recomp's](https://github.com/yassinsolim/mw3-recomp#credits):
[mw2-recompiled](https://github.com/PaulCombal/mw2-recompiled),
mw2-android and [flavinxs0/mw2-android](https://github.com/flavinxs0/mw2-android),
[XenonRecomp](https://github.com/hedge-dev/XenonRecomp),
[Xenia](https://github.com/xenia-project/xenia), [LLVM](https://github.com/llvm/llvm-project),
[libadrenotools](https://github.com/bylaws/libadrenotools) and
[Mesa Turnip](https://gitlab.freedesktop.org/mesa/mesa). Licences:
[THIRD_PARTY.md](THIRD_PARTY.md).

## Licence

The code in this repository is licensed under the
[GNU General Public License v3.0 only](LICENSE), as the projects it derives
from are. Third-party components keep their own licences
([THIRD_PARTY.md](THIRD_PARTY.md)).

The copyright lines and a request to credit the project are in
[NOTICE](NOTICE).

## Disclaimer

This is an unofficial fan project. It is not affiliated with, endorsed by or
sponsored by Activision, Treyarch or Microsoft. *Call of Duty* and *Call of
Duty: Black Ops II* are trademarks of Activision Publishing, Inc.; *Xbox 360*
and *Xbox LIVE* are trademarks of Microsoft. No game content is distributed
here: you need your own legally obtained copy of the game, and what you build
from it is for your own use only.
