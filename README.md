# Zangeki no Reginleiv: ReSlashed

<a href="https://recomplauncher.com/game/zangeki-no-reginleiv-reslashed"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

A static recompilation of Sandlot's 2010 Wii game **Zangeki no Reginleiv** (known in English
through the *Blades of Reginleiv* fan translation) for Windows PC. The game's PowerPC program is
translated from your own disc into C and compiled into a native Windows program, with resolution options up
to 4K, steady 60 fps (frames per second) gameplay, gamepad and keyboard-and-mouse controls built for how the game
plays, and real Wii Remote (Wiimote) functionality through a Mayflash DolphinBar.

> **Status: playable.** Missions play and have been tested with a gamepad, keyboard and mouse, and with a real Wii
> Remote through a Mayflash DolphinBar. The big battles (mission 33 among them) hold a steady 60 fps with occasional small dips.

**This project contains no game data.** You need your own disc image of Zangeki no Reginleiv (the
Japanese disc, RZNJ01; the English fan translation works too). See [NOTICE.md](NOTICE.md).

## Screenshots

<p align="center"><img src="docs/screenshots/TitleScreen.jpg" alt="Title screen" width="720"></p>

<p align="center">
<img src="docs/screenshots/Menu.jpg" alt="Weaponry menu" width="32%">
<img src="docs/screenshots/Giant.jpg" alt="Fighting a giant" width="32%">
<img src="docs/screenshots/Battlefield.jpg" alt="A battlefield of giants" width="32%">
</p>

Screenshots of the game running in this port at 4K. Zangeki no Reginleiv and its artwork are the
property of Nintendo and Sandlot; they're shown here only to illustrate the project, which includes
none of the game's data.

## Video demonstration

<p align="center"><a href="https://youtu.be/cLGrchUYibQ"><img src="docs/screenshots/VideoThumbnail.jpg" alt="Zangeki no Reginleiv: ReSlashed, mission 33 at 4K 60 fps (YouTube)" width="720"></a></p>

<p align="center"><a href="https://youtu.be/cLGrchUYibQ">Watch on YouTube</a></p>

Gameplay recorded on my PC (AMD Ryzen 7 9800X3D and NVIDIA GeForce RTX 5080) at 4K and 60 fps,
playing mission 33 through to completion with a standard gamepad.

## What you'll need

- Windows 10 or 11, 64-bit
- A processor with AVX2 (Intel Haswell or AMD Zen and newer) and a graphics card with Vulkan 1.1
- Your disc image (`.iso`, `.rvz` or `.wbfs`)
- [Python 3](https://www.python.org/downloads/) (tick "Add python.exe to PATH" when installing).
  `Build Reginleiv.bat` installs it for you if it's missing.
- About 25 GB free while it builds

That's all. The compiler (MSYS2's clang and the libraries, about 1.5 GB) downloads by itself into
the project's `deps` folder the first time, with no administrator rights and nothing installed on
Windows. If you already have MSYS2 in `C:\msys64` with the CLANG64 packages, that one is used.

## Quick start

1. Download **`Zangeki-no-Reginleiv-ReSlashed-v…-Windows-x64.zip`** from
   [Releases](https://github.com/LUCKYnWILD/Zangeki-no-Reginleiv-ReSlashed/releases/latest) and extract it
   into a folder.
2. Put your disc image in that folder (or choose it when asked), then double-click **`Reginleiv.exe`**
   (or **`Build Reginleiv.bat`**; both do the same).
3. After the build, **`Reginleiv.exe`** starts the game. So does **`Zangeki no Reginleiv.exe`** in the
   **`Zangeki no Reginleiv`** folder, which is the whole game: it can be moved anywhere and doesn't need
   the build's tools.

What happens:

- **Takes the game from your disc image.** Your file is only read, never changed or moved.
- **Downloads the compiler** the first time.
- **Translates the game's program into C, compiles it and puts the game together.** The first build
  takes a while; later builds only redo what changed.

Run `Build Reginleiv.bat` again after playing and press Enter when it asks: it rebuilds faster code
from what you played. If something goes wrong, the window stays open and `build-log.txt` says why.

## Play with RecompLauncher

This project works with [RecompLauncher](https://recomplauncher.com/game/zangeki-no-reginleiv-reslashed): the release zip carries a
`recomplauncher.json`, so the launcher can install the game, set it up from your own disc image and
keep it up to date.

1. Install it from RecompLauncher and pick your disc image when it asks. The file is only read.
2. Wait while it builds the game on your PC (Python 3 is needed; the compiler downloads by itself).
   It takes a while the first time; updates build again from what the first build kept, without
   asking for the disc.
3. Press Play.

Your settings and saves are kept in the game's `recompdata\game` folder, and RecompLauncher backs them
up. More in [docs/recomplauncher.md](docs/recomplauncher.md).

## Updating

**With RecompLauncher:** it finds new releases by itself. Update the game there, and it builds the
new version from what the first build kept, without asking for the disc again.

**By hand:**

1. Download the latest **`Zangeki-no-Reginleiv-ReSlashed-v…-Windows-x64.zip`** from
   [Releases](https://github.com/LUCKYnWILD/Zangeki-no-Reginleiv-ReSlashed/releases/latest).
2. Extract it into the folder you already play from, and choose to **replace/overwrite** the files that
   are already there.
3. Double-click **`Reginleiv.exe`**. It sees the new version and builds the game again; this is quicker
   than the first build.

Your disc image, saves and settings aren't in the zip, so overwriting the files leaves them as they are.

## Controls

The port plays the game as a Classic Controller, with the cursor and the sword slashes worked out
for a stick or a mouse. A Wii Remote keeps the game's own controls.

| | Gamepad (Xbox names) | Keyboard and mouse |
|---|---|---|
| Move, and move the pointer in the game's menus | Left stick | W A S D, or the mouse for the pointer |
| Aim the cursor (the view turns at the screen's edges) | Right stick | Mouse |
| Slash | Hold RT and swing the right stick | Hold the left button and flick the mouse |
| Guard | LB | Right button |
| Jump | A (or a click of the left stick) | Space |
| Dodge | B, or RB (with a direction, or a step back) | Shift |
| Choose in the game's menus | A | E or Enter |
| Back in the game's menus | B | Space |
| Change weapon | LT | Q or the mouse wheel |
| + / − | Menu / View | Tab / Backspace |
| D-pad | D-pad | Arrow keys |

Swings/attacks go across the entire area you aim at and reach the whole screen, so back-and-forth swings chain
the combo meter into a big final slash. The game prefers slower, more methodical slashes, sometimes slower the better
rather than really fast swipes, but fast swipes work as well. A gamepad and the keyboard/mouse can be used together.

On the battlefield, A on the gamepad and Space on the keyboard jump, like the Nunchuk's C on a Wii
Remote. A only jumps there, so slashing is RT's alone; in the game's menus, its pause menu and its
messages, A still chooses and Space still goes back. E and Enter choose in menus too, and only there.

With the mouse, a flick with the left button held sweeps the blade from the cursor to the edge of the
screen, and the cursor stays where the slash ended, so flicking back and forth slashes across the
whole screen. In the game's menus (the title screen, Story Mode, loading and saving, the base menu)
the mouse moves the gold pointer; point at something and press E or Enter to choose it. Mouse speed
on the settings menu's Keyboard page sets how fast both move.

### Wii Remote with a Mayflash DolphinBar (W010)

Tested with a real Wii Remote and a DolphinBar: the game's own motion controls work as on a Wii.


1. Press MODE on the bar until the light by **4** is lit.
2. Pair the remote once: press SYNC on the bar, then the red SYNC button in the remote's battery bay.
3. Close Dolphin and Steam, which can take hold of the remote.
4. Start the game and press a button on the remote. It can also join while the game runs.

MotionPlus, Nunchuk, pointer, rumble and speaker go straight to the game's own code. The settings
menu's Wii Remote page shows what the remote's camera sees, for finding a good place for the bar.

## Settings

Press **F1** or **Esc** in the game, or View and Menu of a gamepad together. The settings menu fills
most of the screen, and the game waits while it's open. Alt+Enter or F11 switches full screen; F12 saves a screenshot.

| Page | Settings |
|---|---|
| Picture | Resolution (480p to 4K), edge smoothing, texture sharpness, full screen, frame rate counter |
| Gamepad | Aim speed, aim response, stick dead zone, invert up/down, gyro aiming and speed (PlayStation and Switch controllers), rumble |
| Wii Remote | Pointer speed, pointer steadying, DolphinBar position, the remote's speaker |
| Keyboard | Mouse speed, and the list of keys |
| Other | Controls (automatic, Wii Remote, gamepad, keyboard and mouse), problem finding |
| Cheats | Crystals, 3 weapons, money, dash speed, all weapons, all stones, unlimited MP, max HP (see below) |
| Quit | Closes the game |

They're kept in `settings.ini` in the game's folder, and saves in its `saves` folder. Messages go to
`log.txt` there.

### Cheats

The menu's **Cheats** page turns these on and off as you play. They're Gecko and Ocarina codes from
[GameHacking.org](https://gamehacking.org/game/133868) and
[GameFAQs](https://gamefaqs.gamespot.com/boards/954376-zangeki-no-reginleiv/53505878), built into the
port, since a recompiled game can't take codes the way a Wii or Dolphin does:

| Cheat | What it does | Code by |
|---|---|---|
| Crystals fly to you | Crystals fly toward the player | [Y.S.](https://gamehacking.org/hackers/Y.S.) |
| Frey can equip 3 weapons | Frey takes a third weapon into battle | [Y.S.](https://gamehacking.org/hackers/Y.S.) |
| Money | Keeps your money at 90,000 while it's on | [savage](https://gamehacking.org/hackers/savage) |
| Dash speed | Dashes go much faster | [ZiT](https://gamehacking.org/hackers/ZiT) |
| All 384 weapons | Every weapon is yours | conbinboy |
| All stones 9,999,999 | Keeps every kind of stone at 9,999,999 while it's on | conbinboy |
| Unlimited MP | Magic never runs out | conbinboy |
| Max HP 10,000 | Stamina goes up to 10,000 the next time the game raises it | conbinboy |

They're all off to start with. Money, stones, weapons and stamina you get with cheats on stay in
your save when you save. With both Money and All stones on, All stones wins.

### Bringing your own save

Your save from a Wii or from Dolphin can carry on here. Close the game, then drag the save onto
**`Import Save.bat`** (or double-click it and choose the file):

- **From a Wii:** in Wii Options, Data Management, Save Data, Wii, copy Zangeki no Reginleiv's save to
  an SD card. It's `private\wii\title\RZNJ\data.bin` on the card.
- **From Dolphin:** right-click the game, Export Wii Save, which makes a `data.bin`; or take
  `savedata.dat` from `Dolphin Emulator\Wii\title\00010000\525a4e4a\data`.

The save the game has now is copied to `save backups` in the game's folder first, so nothing is
lost. It works for a game set up by RecompLauncher too: the `Import Save.bat` in the game's install
folder puts the save in `recompdata\game`.

## How it works

The port is built on [wii-recomp](https://github.com/Zontex/wii-recomp), which translates a Wii
game's PowerPC program into C ahead of time (static recompilation) and runs it on a native model of
the console: graphics through Vulkan, sound, the disc, saves, Bluetooth and the Wii Remote. Code the
translation didn't find ahead of time runs through an interpreter and is noted, so the next build
compiles it too. wii-recomp's own README is [README-wii-recomp.md](README-wii-recomp.md).

Changes for this game:

- pictures up to 4K, with anisotropic filtering and edge smoothing
- a steadier 60 frames a second in large battles: a model's strips decoded and drawn together, and
  the console's paired-single instructions done inline
- a fix for frames that run just past the screen's retrace, which otherwise held the game at 30
- the cursor and the sword slashes worked out by the port for gamepads and the mouse
  (`recomp/runtime/aim.c`, `recomp/runtime/kbm.c`)
- real Wii Remotes on Windows (`recomp/runtime/remote_link_win.c`)
- full screen as a borderless window, so Alt+Tab works
- a settings menu in the game that fills most of the screen, and a game folder to play from
- the mouse moving the pointer in the game's menus (`recomp/runtime/aim.c`, `menu_cursor`)
- a jump on the gamepad's A and the keyboard's Space: the game's own question "is jump pressed?"
  gets the port's answer too (`recomp/runtime/aim.c`, `aim_jump_answer`)
- a Cheats page, its Gecko codes built into the translated code (`WII_RECOMP_EMIT_PATCH`)
- the build script, the launcher and RecompLauncher support

## What's in the project

| Folder / file | What it is |
|---|---|
| `recomp/translate/` | The PowerPC to C translator |
| `recomp/runtime/` | The console: CPU helpers, graphics, sound, disc, input, the port's menu and controls |
| `recomp/tools/` | Disc extraction, the build (`add_game.py`) and other tools |
| `reginleiv/` | This game's build steps (`setup.py`), save importer, launcher, control presets and release script |
| `Reginleiv.exe`, `Build Reginleiv.bat` | The launcher and the build (also used by RecompLauncher) |
| `Import Save.bat` | Brings in your save from a Wii or Dolphin (`reginleiv/import_save.py`) |
| `recomplauncher.json` | RecompLauncher support |
| `docs/`, `test/` | wii-recomp's documentation and tests |

## Known limits

- Windows only for now.
- Online mode isn't available.

## Contributing

Issues and pull requests are welcome. Please never attach disc images, saves or anything made from
the game.

## Licence and credits

GPL-3.0-or-later, like wii-recomp: see [LICENSE](LICENSE). Built on
[Zontex/wii-recomp](https://github.com/Zontex/wii-recomp) at commit b4ffa87. Credits for wii-recomp
and the parts it uses are in [CREDITS.md](CREDITS.md); this port's are in [NOTICE.md](NOTICE.md).
