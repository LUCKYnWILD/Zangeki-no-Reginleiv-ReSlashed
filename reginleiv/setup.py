#!/usr/bin/env python3
r"""Builds the Zangeki no Reginleiv port from your own disc image: the "Build Reginleiv.bat" steps.

It gets the compiler and libraries (MSYS2) if they aren't there, asks for the disc image,
and hands it to recomp/tools/add_game.py, which translates the game's program to C and
compiles it on this computer. The finished game goes in the "Zangeki no Reginleiv" folder,
which needs none of the build's tools. Run it again after playing for a faster build that
includes what you played.

  setup.py [disc image]                          the steps above, asking what it needs
  setup.py --prepare --game=<disc> --data=<dir>  RecompLauncher's setup step: asks nothing,
      builds the game into <dir>\game and prints "progress <0..1> <what>" lines, and
      "wrong-input game <why>" for a disc image that isn't this game. Without --game it
      builds from the disc it took apart before. It does nothing when the game in <dir>
      is already built by this version.

Nothing is installed on the computer and nothing needs administrator rights: an MSYS2
that's already complete in C:\msys64 is used, and otherwise a copy of MSYS2 of its own is
downloaded into this folder's deps\msys64.
"""
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GAME_PREFIX = "RZN"  # Zangeki no Reginleiv. The Japanese disc is RZNJ01.
# Bumped when what a build makes changes, so RecompLauncher's setup step builds again.
VERSION = "0.1.0"
SYSTEM_MSYS2 = Path(os.environ.get("MSYS2_ROOT", "C:/msys64"))
OWN_MSYS2 = ROOT / "deps/msys64"
MSYS2 = SYSTEM_MSYS2
MSYS2_DOWNLOADS = ("https://repo.msys2.org/distrib/msys2-x86_64-latest.sfx.exe",
                   "https://github.com/msys2/msys2-installer/releases/download/nightly-x86_64/msys2-base-x86_64-latest.sfx.exe")
PACKAGES = [f"mingw-w64-clang-x86_64-{name}" for name in ("clang", "lld", "ninja", "glfw", "sdl3", "vulkan-headers", "vulkan-loader", "shaderc")]
DISC_SUFFIXES = {".iso", ".rvz", ".wbfs", ".ciso", ".gcz", ".wia"}
APP = ROOT / "Zangeki no Reginleiv"
LAUNCHED = False  # RecompLauncher's setup step: no questions, progress lines.
APP_NAME = "Zangeki no Reginleiv.exe"
# The game ends every frame by waiting for the screen's next retrace, also when the frame
# has just run past one: 17 ms of work is then shown after 33. The next frame has two
# steps of play to do for that, so it's late too, and 30 a second is where it stays. 804c7aa4 shows the frame, with r3 saying
# whether to wait, and r29 is still its caller's loop, which keeps the retrace count its
# frame began at. A frame that has seen a retrace go by doesn't wait for another.
PROLOGUE = ("804c7aa4 { extern int late_frames_go_on(void); "
            "if (cpu.r[3] && rd32(cpu.r[13] - 11764) != rd32(cpu.r[29] + 8) && late_frames_go_on()) cpu.r[3] = 0; }"
            # With a Classic Controller the right stick moves the game's cursor at a few fixed
            # speeds, and ten times as fast just after it's pushed. 80327ee8 has just worked out
            # the cursor's next place when it calls 80199758: the port works it out instead,
            # from the gamepad's own stick (recomp/runtime/aim.c).
            "|||80199758 { extern void aim_cursor(void); if (cpu.lr == 0x803283f4u) aim_cursor(); }")
# Files of earlier versions of this port. The build compiles whatever is in the folder.
RETIRED = ("recomp/runtime/gx_between.c", "recomp/runtime/gx_between.h")
FREE_BYTES = 15 * 1024 ** 3


def stop(message):
    raise SystemExit(f"\nSTOPPED: {message}")


def progress(part, text):
    """A line RecompLauncher shows as its progress bar; a plain heading otherwise."""
    print(f"progress {part:.2f} {text}" if LAUNCHED else f"\n{text}", flush=True)


def tools_ready(msys2=None):
    """True when everything the build reads from MSYS2 is in place."""
    folder = (msys2 or MSYS2) / "clang64"
    return all((folder / name).exists() for name in ("bin/clang.exe", "bin/ninja.exe", "bin/ld.lld.exe", "include/SDL3/SDL.h", "include/GLFW/glfw3.h",
                                                     "include/vulkan/vulkan.h", "include/shaderc/shaderc.h", "lib/libvulkan-1.dll.a"))


def download(addresses, to):
    for address in addresses:
        try:
            print(f"Downloading {address}", flush=True)
            with urllib.request.urlopen(address, timeout=60) as answer, open(to, "wb") as file:
                shutil.copyfileobj(answer, file, 1 << 20)
            return
        except OSError as problem:
            print(f"  that didn't work: {problem}", flush=True)
    stop("MSYS2 couldn't be downloaded. Check the internet connection, then try again.")


def install_tools():
    """Uses a complete MSYS2 in C:\\msys64 (or MSYS2_ROOT), or else one of this folder's own in
    deps\\msys64, downloading and filling it the first time. Nothing outside this folder changes."""
    global MSYS2
    for msys2 in (SYSTEM_MSYS2, OWN_MSYS2):
        if tools_ready(msys2):
            MSYS2 = msys2
            print(f"Compiler and libraries: ready in {msys2}", flush=True)
            return
    MSYS2 = OWN_MSYS2
    bash = MSYS2 / "usr/bin/bash.exe"
    if not bash.exists():
        progress(0.04, "Downloading the compiler's home, MSYS2 (about 100 MB)")
        OWN_MSYS2.parent.mkdir(parents=True, exist_ok=True)
        archive = OWN_MSYS2.parent / "msys2-base.sfx.exe"
        download(MSYS2_DOWNLOADS, archive)
        progress(0.06, "Unpacking MSYS2")
        # A self-extracting 7-Zip archive holding an msys64 folder.
        subprocess.run([str(archive), "-y", f"-o{OWN_MSYS2.parent}"], stdout=subprocess.DEVNULL)
        archive.unlink(missing_ok=True)
        if not bash.exists():
            stop(f"MSYS2 didn't unpack into {OWN_MSYS2}.")
    progress(0.08, "Getting the compiler and libraries (about 1.5 GB, once)")
    environment = {**os.environ, "MSYSTEM": "CLANG64", "CHERE_INVOKING": "1", "MSYS2_PATH_TYPE": "minimal"}
    pacman = [str(bash), "-lc"]
    subprocess.run(pacman + ["true"], env=environment)  # MSYS2's own first-run setup.
    for _ in range(2):  # The first pass may update MSYS2's core alone and stop.
        subprocess.run(pacman + ["pacman -Syuu --noconfirm"], env=environment)
    subprocess.run(pacman + ["pacman -S --needed --noconfirm " + " ".join(PACKAGES)], env=environment)
    if not tools_ready():
        stop("the compiler's packages didn't all install. The messages above say why.")


def read_id(path):
    """The game ID in a plain .iso or a .wbfs, or None for a compressed image."""
    offset = {".iso": 0, ".wbfs": 0x200}.get(path.suffix.lower())
    if offset is None:
        return None
    with open(path, "rb") as file:
        file.seek(offset)
        code = file.read(6)
    return code.decode("ascii") if len(code) == 6 and code.isalnum() else ""


def built():
    """IDs of Reginleiv builds already here."""
    return sorted(path.parent.name.removeprefix("build-") for path in (ROOT / "recomp").glob(f"build-{GAME_PREFIX}*/settings.json"))


def choose_disc():
    if len(sys.argv) > 1:
        return Path(sys.argv[1])
    found = [path for path in sorted(ROOT.iterdir()) if path.suffix.lower() in DISC_SUFFIXES]
    if len(found) == 1:
        return found[0]
    print("Choose your Zangeki no Reginleiv disc image in the window that opened.")
    try:
        import tkinter
        from tkinter import filedialog
        window = tkinter.Tk()
        window.withdraw()
        window.attributes("-topmost", True)
        name = filedialog.askopenfilename(title="Your Zangeki no Reginleiv disc image", initialdir=str(ROOT),
                                          filetypes=[("Wii disc images", " ".join("*" + suffix for suffix in sorted(DISC_SUFFIXES)))])
        window.destroy()
    except Exception:
        name = input("Its full path: ").strip().strip('"')
    if not name:
        stop("no disc image was chosen.")
    return Path(name)


# The build's steps (add_game.py's "== step" lines), and the part of the progress bar each
# starts at, then where it ends: ninja's "[done/all]" lines fill the compiling steps.
STEPS = {"extract the disc": (0.15, "Taking the game's files from your disc"), "unpack the recompiled disc image": (0.15, "Unpacking the game"),
         "build the console": (0.25, "Preparing the console's build"), "compile the console": (0.26, "Compiling the console"),
         "translate the program": (0.40, "Translating the game's program to C"), "write the build file": (0.49, "Preparing the game's build"),
         "compile the title": (0.50, "Compiling the game")}
ENDS = {"compile the console": 0.40, "compile the title": 0.92}


def run_logged(command):
    """Runs a command, showing its messages and keeping them in build-log.txt. The thousands
    of lines naming each file taken from the disc go to the log alone. Returns its exit code."""
    step = None
    with open(ROOT / "build-log.txt", "w", encoding="utf-8", errors="replace") as log:
        process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   env={**os.environ, "PYTHONUNBUFFERED": "1", "WII_RECOMP_EMIT_PROLOGUE": PROLOGUE, "MSYS2_ROOT": str(MSYS2)})
        for raw in process.stdout:
            line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
            log.write(line + "\n")
            if line.startswith("Extracting "):
                continue
            if LAUNCHED:
                heading = re.match(r"== (.+)", line)
                counted = re.match(r"\[(\d+)/(\d+)\]", line)
                if heading and heading.group(1) in STEPS:
                    step = heading.group(1)
                    progress(*STEPS[step])
                    continue
                if counted and step in ENDS and int(counted.group(2)):
                    done, every = int(counted.group(1)), int(counted.group(2))
                    if done == every or done % 50 == 0:
                        start = STEPS[step][0]
                        progress(start + (ENDS[step] - start) * done / every, f"{STEPS[step][1]} ({done} of {every})")
                    continue
            print(line.encode(sys.stdout.encoding or "ascii", errors="replace").decode(sys.stdout.encoding or "ascii"), flush=True)
        return process.wait()


def imported_by(program):
    """The DLLs a program or DLL names in its import table."""
    data = program.read_bytes()
    header = struct.unpack_from("<I", data, 0x3C)[0]
    count, optional_bytes = struct.unpack_from("<H", data, header + 6)[0], struct.unpack_from("<H", data, header + 20)[0]
    imports = struct.unpack_from("<I", data, header + 24 + 112 + 8)[0]
    sections = [struct.unpack_from("<4I", data, header + 24 + optional_bytes + 40 * i + 8) for i in range(count)]

    def place(address):
        for size, start, raw_bytes, raw in sections:
            if start <= address < start + max(size, raw_bytes):
                return address - start + raw
        return None

    names, at = [], place(imports) if imports else None
    while at is not None:
        name = struct.unpack_from("<I", data, at + 12)[0]
        if not name:
            break
        start = place(name)
        names.append(data[start:data.index(b"\0", start)].decode("ascii"))
        at += 20
    return names


def libraries_for(program, folder):
    """The DLLs from the compiler's folder that a program needs, and those that they need."""
    found, waiting = {}, [program]
    while waiting:
        for name in imported_by(waiting.pop()):
            path = folder / name
            if name.lower() not in found and path.exists():
                found[name.lower()] = path
                waiting.append(path)
    return list(found.values())


def put_game(game):
    """The game's file is over 4 GB, so the app's is the same one by another name (a hard
    link) where the drive can, and a copy where it can't."""
    folder = APP / "game"
    folder.mkdir(exist_ok=True)
    for old in folder.glob("*.wrd"):
        old.unlink()
    try:
        os.link(game, folder / game.name)
    except OSError:
        print("Copying the game's file (4 GB)")
        shutil.copyfile(game, folder / game.name)


def make_app(game):
    """The game in a folder of its own, to start by one program and to move anywhere."""
    program, built_with = ROOT / "recomp/build/wii-recomp.exe", MSYS2 / "clang64/bin"
    inside = APP / "app"
    inside.mkdir(parents=True, exist_ok=True)
    try:
        for old in inside.glob("*.dll"):
            old.unlink()
        shutil.copy2(program, inside / program.name)
        libraries = libraries_for(program, built_with)
        for library in libraries:
            shutil.copy2(library, inside / library.name)
        subprocess.run([str(built_with / "clang.exe"), "-O2", str(ROOT / "reginleiv/app/launcher.c"), str(ROOT / "reginleiv/app/icon.res"), "-o", str(APP / APP_NAME), "-mwindows"],
                       check=True, env={**os.environ, "PATH": f"{built_with};{os.environ.get('PATH', '')}"})
        put_game(game)
    except PermissionError as problem:
        stop(f"{problem.filename} is in use. Close the game, then run this again.")
    # What was there before the app was: saves above all, and only the first time.
    for name, to in (("saves", APP / "saves"), ("shader-cache", inside / "shader-cache"), ("title-data", inside / "title-data")):
        if (ROOT / "recomp/build" / name).is_dir() and not to.exists():
            shutil.copytree(ROOT / "recomp/build" / name, to)
    background = ROOT / "reginleiv/app/menu-background.bmp"  # The picture behind the menu. Releases leave it out.
    if background.exists():
        shutil.copy2(background, inside / background.name)
    for name in ("LICENSE", "CREDITS.md", "NOTICE.md", "recomp/runtime/data/menu-font-license.txt"):
        if (ROOT / name).exists():
            shutil.copy2(ROOT / name, inside / Path(name).name)
    print(f"The app: {APP / APP_NAME}, with {len(libraries)} libraries beside it")


def take_played():
    """What the app noted while playing, where the build looks for it."""
    if (APP / "app/title-data").is_dir():
        shutil.copytree(APP / "app/title-data", ROOT / "recomp/build/title-data", dirs_exist_ok=True)


def stamp(disc):
    """What build.ok says: this version, and the disc the game was built from."""
    return {"version": VERSION, "game": disc}


def prepare(arguments):
    """RecompLauncher's setup step. Its exit code says how it went: 0 built, 1 not."""
    global LAUNCHED, APP
    LAUNCHED = True
    options = dict(argument[2:].split("=", 1) for argument in arguments if argument.startswith("--") and "=" in argument)
    if not options.get("data"):
        stop("--prepare needs --data=<folder>.")
    APP = Path(options["data"]).resolve() / "game"
    APP.mkdir(parents=True, exist_ok=True)
    os.chdir(ROOT)
    for name in RETIRED:
        (ROOT / name).unlink(missing_ok=True)
    progress(0.01, "Checking your disc image")
    disc, before = options.get("game"), built()
    if disc:
        disc = Path(disc)
        if not disc.is_file():
            print(f"wrong-input game There's no file at {disc}.", flush=True)
            return 1
        if disc.suffix.lower() not in DISC_SUFFIXES:
            print(f"wrong-input game {disc.name} isn't a Wii disc image. Choose your Zangeki no Reginleiv .iso, .wbfs or .rvz.", flush=True)
            return 1
        code = read_id(disc)
        if code is not None and not code.startswith(GAME_PREFIX):
            print(f"wrong-input game {disc.name} isn't Zangeki no Reginleiv: its game ID is {code or 'unreadable'}, not {GAME_PREFIX}J01.", flush=True)
            return 1
    ok = APP / "build.ok"
    try:
        current = json.loads(ok.read_text())["version"] == VERSION and (APP / APP_NAME).exists()
    except (OSError, ValueError, KeyError):
        current = False
    if current and before:
        progress(1.0, "Ready")
        return 0
    ok.unlink(missing_ok=True)
    # A disc taken apart before is built from again: the same game needs no second copy.
    if before and (ROOT / f"recomp/build-{before[0]}/disc/sys/main.dol").exists():
        source = before[0]
    elif disc:
        if shutil.disk_usage(ROOT).free < FREE_BYTES:
            stop("the drive the game is on needs 15 GB free for the build.")
        source = str(disc.resolve())
    else:
        print("wrong-input game Choose your Zangeki no Reginleiv disc image: the game hasn't been taken from it yet.", flush=True)
        return 1
    progress(0.02, "Checking the compiler")
    install_tools()
    take_played()
    progress(0.14, "Building the game")
    if run_logged([sys.executable, str(ROOT / "recomp/tools/add_game.py"), source]):
        stop(f"the build failed. build-log.txt in {ROOT} says why.")
    games = sorted((ROOT / "games").glob(f"{GAME_PREFIX}*.wrd"))
    if not games:
        stop("the build finished, but the disc image wasn't Zangeki no Reginleiv.")
    progress(0.95, "Putting the game together")
    make_app(games[0])
    ok.write_text(json.dumps(stamp(str(disc) if disc else source)) + "\n")
    progress(1.0, "Ready")
    return 0


def main():
    if "--prepare" in sys.argv[1:]:
        sys.exit(prepare(sys.argv[1:]))
    os.chdir(ROOT)
    for name in RETIRED:
        (ROOT / name).unlink(missing_ok=True)
    before = built()
    source = None
    if before and len(sys.argv) < 2:
        if (ROOT / f"games/{before[0]}.wrd").exists():
            question = f"{before[0]} is built already. Press Enter to rebuild it with what you've played"
        else:
            question = f"{before[0]} is taken from your disc image already. Press Enter to carry on building it"
        answer = input(question + ", or type D to choose a disc image: ")
        if answer.strip().lower() != "d":
            source = before[0]
    if source is None:
        disc = choose_disc()
        if not disc.is_file():
            stop(f"there's no file {disc}")
        code = read_id(disc)
        if code is not None and not code.startswith(GAME_PREFIX):
            stop(f"{disc.name} isn't Zangeki no Reginleiv: its game ID is {code or 'unreadable'}, not {GAME_PREFIX}J01.")
        if shutil.disk_usage(ROOT).free < FREE_BYTES:
            stop("the drive this folder is on needs 15 GB free for the build.")
        source = str(disc.resolve())
    install_tools()
    take_played()
    if run_logged([sys.executable, str(ROOT / "recomp/tools/add_game.py"), source]):
        stop("the build failed. Send build-log.txt, in this folder, to Claude.")
    games = sorted((ROOT / "games").glob(f"{GAME_PREFIX}*.wrd"))
    if not games:
        stop("the build finished, but the disc image wasn't Zangeki no Reginleiv.")
    make_app(games[0])
    (APP / "build.ok").write_text(json.dumps(stamp(source)) + "\n")
    print(f'\nDone. Start the game with "{APP_NAME}" in the "{APP.name}" folder, or "Play Reginleiv.bat".')


if __name__ == "__main__":
    main()
