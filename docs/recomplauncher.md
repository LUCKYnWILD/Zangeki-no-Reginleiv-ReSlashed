# RecompLauncher support

[RecompLauncher](https://recomplauncher.com) installs, sets up and updates recomps from their GitHub releases.
Nothing here changes how `Build Reginleiv.bat` works.

## What players see

1. They install the game and pick their own disc image.
2. The launcher runs the setup step, which builds the game from that disc on their PC. It needs Python 3;
   the compiler downloads by itself into the game's folder. If something is missing, the last lines of the
   setup log say what and where to get it.
3. Play starts the game.

## How it fits together

| File | What it does |
|---|---|
| `recomplauncher.json` | What to ask for, what to run, what to back up. At the top of the release zip. |
| `reginleiv\app\Reginleiv.c` (`Reginleiv.exe`) | `Reginleiv.exe --prepare --game=<disc> --data=<folder>` is the setup step; `Reginleiv.exe --data=<folder>` plays and waits for the game to close. Double-clicked, it builds the game the first time and then starts it. Not set up: exit code 3. |
| `reginleiv\setup.py --prepare` | The setup step itself. It asks nothing, prints `progress <0..1> <text>` lines, and `wrong-input game <reason>` for a file that isn't this game's disc. |

The compiler (`deps\msys64`, unless a complete MSYS2 is in `C:\msys64`) and the build (`recomp\build`,
`recomp\build-RZNJ01`, `games`) live in the install folder. The finished game is put together in
`<data>\game`: `Zangeki no Reginleiv.exe`, its `app` and `game` folders, `build.ok`, and what the game
writes: `settings.ini`, `saves\`, `log.txt` and the shader cache. The manifest backs up `saves` and
`settings.ini`. Nothing is written anywhere else, and nothing needs administrator rights.

`build.ok` holds the version in `reginleiv\setup.py` (`VERSION`). The setup step does nothing when it
matches; a new release changes it, and the step builds again from the disc it took apart the first time
(`keeps_copy`), so players aren't asked for their disc again.

## Making a release

1. Change `VERSION` in `reginleiv\setup.py` and the four version lines in `reginleiv\app\Reginleiv.rc`.
2. Run `python reginleiv\make_release.py 0.1.0` (with the new version). It compiles `Reginleiv.exe`,
   gathers the project's files and writes `release\Zangeki-no-Reginleiv-ReSlashed-v0.1.0-Windows-x64.zip`,
   and the same files in `release\Zangeki-no-Reginleiv-ReSlashed\` for the repository. It refuses to
   package anything made from the disc or anything personal (saves, settings, logs, the menu's picture).
3. Put those files in the repository and push.
4. On GitHub create a release tagged `v0.1.0` and attach the zip.
