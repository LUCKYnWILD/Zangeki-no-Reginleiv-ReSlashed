# Credits and licences

This project stands on other people's work. Please keep these notices with any copy.

| Part | From | Licence |
|---|---|---|
| The recompiler, the console model and nearly all of `recomp/` | [wii-recomp](https://github.com/Zontex/wii-recomp) by Zontex and its contributors, at commit b4ffa87 | GPL-3.0-or-later: `LICENSE`. Its own credits, for Dolphin's documentation, free boot ROM fonts and audio ROM, and other parts, are in `CREDITS.md` |
| The settings menu's font (`recomp/runtime/data/menu_font.bin`) | Drawn from Inter Medium by the Inter Project Authors | SIL Open Font License 1.1: `recomp/runtime/data/menu-font-license.txt` |
| This port's changes: aiming and slashes, keyboard and mouse, the settings menu, the build steps, the launcher and RecompLauncher support | Written for this project | GPL-3.0-or-later, as the rest |

MSYS2 and its CLANG64 packages (clang, lld, ninja, GLFW, SDL3, the Vulkan loader and headers,
shaderc) are not part of this repository. The build uses an MSYS2 that's already installed, or
downloads one into `deps\msys64`; the built game carries the libraries it needs beside it, each under
its own licence.

## Not included, on purpose

This repository contains **no game data**: no disc image, no code or data taken from it, no program
built from it, and no saves. The menu's picture of the game's art that a local build may show isn't
included either. To use the project you need your own legally obtained copy of Zangeki no Reginleiv.

Zangeki no Reginleiv belongs to Nintendo and Sandlot. This project is unofficial and has no
connection with Nintendo, Sandlot, Dolphin or the Blades of Reginleiv translation.
