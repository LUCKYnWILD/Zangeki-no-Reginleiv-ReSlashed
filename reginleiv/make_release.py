#!/usr/bin/env python3
"""Makes the release:  python reginleiv\\make_release.py 0.1.0

Gathers the project's own files (its source, the build steps and Reginleiv.exe) from this
folder, leaving everything else where it is: your disc image, the built game, saves,
settings, logs, the compiler and the build folders stay here and are never packed. Writes

  release\\Zangeki-no-Reginleiv-ReSlashed-v<version>-Windows-x64.zip   for the GitHub release
  release\\Zangeki-no-Reginleiv-ReSlashed\\                               the same files, for the repository

It refuses to finish if anything made from the disc or anything personal got in, and if the
version isn't the one in reginleiv\\setup.py (RecompLauncher builds again when it changes).
Reginleiv.exe is compiled again when a compiler is found (MSYS2's clang, or MinGW's gcc);
otherwise the one in the folder is packed.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NAME = "Zangeki-no-Reginleiv-ReSlashed"

# What a release is made of. Folders are taken whole, less what LEFT_OUT and REFUSED say.
TOP_FILES = [".gitignore", "LICENSE", "CREDITS.md", "NOTICE.md", "ROADMAP.md", "ruff.toml", "recomplauncher.json",
             "Build Reginleiv.bat", "Play Reginleiv.bat", "Import Save.bat", "Reginleiv.exe"]
RENAMED = {"README-Reginleiv.md": "README.md",            # This port's, shown first on GitHub.
           "README.md": "README-wii-recomp.md"}           # wii-recomp's own, beside it so its links work.
FOLDERS = ["recomp/runtime", "recomp/translate", "recomp/tools", "reginleiv", "docs", "test"]
LOOSE = ["recomp/README.md", "wii/README.md"]
# Left out quietly: made while building or playing, or for this PC alone.
LEFT_OUT_DIRS = {"__pycache__", ".ruff_cache", "release", "build", "deps", "saves", "recompdata",
                 "Zangeki no Reginleiv", "shader-cache", "title-data", "generated", "obj"}
LEFT_OUT_FILES = {"menu-background.bmp"}  # Key art of the game, Nintendo's and Sandlot's: only on the PC it was put on.
LEFT_OUT_SUFFIXES = (".pyc", ".o", ".obj", ".exe.tmp")
# Never in a release, wherever they turn up: the game, things made from it, and personal files.
REFUSED_SUFFIXES = (".iso", ".rvz", ".wbfs", ".gcz", ".wia", ".ciso", ".wrd", ".dff", ".wad", ".sav", ".dol", ".rel",
                    ".brstm", ".arc", ".tpl", ".ppm", ".so", ".dll")
REFUSED_NAMES = {"savedata.dat", "savedata-before-import.dat", "data.bin", "nand.bin", "keys.bin", "settings.ini",
                 "log.txt", "log-b.txt", "build-log.txt", "build.ok", "crash-memory.bin", "Test B Reginleiv.bat",
                 "settings.json", "profile.txt", "discovered.txt", "shaders.bin", "menu-background.bmp"}
REFUSED_START = ("BEFORE RELEASE", "screenshot-")
BIGGEST = 4 * 1024 * 1024  # Nothing of the project's own is near this; a bigger file is likely the game's.


def stop(message):
    raise SystemExit(f"\nSTOPPED: {message}")


def gather():
    """The release's files: (path here, path in the release)."""
    files = []
    for name in TOP_FILES + LOOSE:
        if (ROOT / name).is_file():
            files.append((ROOT / name, name))
    for name, to in RENAMED.items():
        if (ROOT / name).is_file():
            files.append((ROOT / name, to))
    for folder in FOLDERS:
        for base, folders, names in os.walk(ROOT / folder):
            folders[:] = sorted(d for d in folders if d not in LEFT_OUT_DIRS and not d.startswith("build-"))
            for name in sorted(names):
                if name in LEFT_OUT_FILES or name.endswith(LEFT_OUT_SUFFIXES):
                    continue
                path = Path(base) / name
                files.append((path, path.relative_to(ROOT).as_posix()))
    return files


def check(files):
    """Stops at anything that mustn't go out."""
    for path, to in files:
        name = Path(to).name
        if (to.lower().endswith(REFUSED_SUFFIXES) or name in REFUSED_NAMES or name.startswith(REFUSED_START)
                or "savedata" in name.lower()):
            stop(f"{to} can't go in a release: it's the game's, made from it, or personal.")
        if path.stat().st_size > BIGGEST and to != "Reginleiv.exe":
            stop(f"{to} is {path.stat().st_size >> 20} MB, which is too big to be the project's own. Leave it out.")
    names = {to for _, to in files}
    for needed in ("recomplauncher.json", "Reginleiv.exe", "README.md", "LICENSE", "reginleiv/setup.py", "Build Reginleiv.bat"):
        if needed not in names:
            stop(f"{needed} is missing.")


def compile_launcher():
    """Reginleiv.exe from reginleiv/app/Reginleiv.c, with its icon and version details."""
    app = ROOT / "reginleiv/app"
    msys2 = Path(os.environ.get("MSYS2_ROOT", "C:/msys64")) / "clang64/bin"
    if not (msys2 / "clang.exe").exists():
        msys2 = ROOT / "deps/msys64/clang64/bin"
    with tempfile.TemporaryDirectory() as work:
        if (msys2 / "clang.exe").exists():
            environment = {**os.environ, "PATH": f"{msys2}{os.pathsep}{os.environ.get('PATH', '')}"}
            version = Path(work) / "version.res"
            subprocess.run([str(msys2 / "llvm-windres.exe"), str(app / "Reginleiv.rc"), "-O", "res", "-o", str(version)], check=True, env=environment)
            subprocess.run([str(msys2 / "clang.exe"), "-O2", "-mwindows", "-static", str(app / "Reginleiv.c"), str(version), str(app / "icon.res"),
                            "-o", str(ROOT / "Reginleiv.exe")], check=True, env=environment)
        elif shutil.which("x86_64-w64-mingw32-gcc"):
            version, icon = Path(work) / "version.o", Path(work) / "icon.o"
            subprocess.run(["x86_64-w64-mingw32-windres", str(app / "Reginleiv.rc"), "-O", "coff", "-o", str(version)], check=True)
            subprocess.run(["x86_64-w64-mingw32-windres", str(app / "icon.res"), "-O", "coff", "-o", str(icon)], check=True)
            subprocess.run(["x86_64-w64-mingw32-gcc", "-O2", "-mwindows", "-static", str(app / "Reginleiv.c"), str(version), str(icon),
                            "-o", str(ROOT / "Reginleiv.exe")], check=True)
        elif (ROOT / "Reginleiv.exe").exists():
            print("No compiler found: packing the Reginleiv.exe that's here.")
            return
        else:
            stop("Reginleiv.exe isn't here and no compiler was found to make it (MSYS2's clang, C:\\msys64).")
    print("Compiled Reginleiv.exe")


def main():
    if len(sys.argv) != 2 or not re.fullmatch(r"v?\d+\.\d+\.\d+", sys.argv[1]):
        print(__doc__)
        return 1
    version = sys.argv[1].lstrip("v")
    setup_version = re.search(r'^VERSION = "([^"]+)"', (ROOT / "reginleiv/setup.py").read_text(), re.M).group(1)
    if setup_version != version:
        stop(f'reginleiv\\setup.py says VERSION = "{setup_version}". Make it "{version}" first, so RecompLauncher builds the new release.')
    rc = (ROOT / "reginleiv/app/Reginleiv.rc").read_text()
    if f'"FileVersion", "{version}"' not in rc:
        stop(f"reginleiv\\app\\Reginleiv.rc doesn't say version {version}: change its four version lines first.")
    compile_launcher()
    files = gather()
    check(files)

    out = ROOT / "release"
    out.mkdir(exist_ok=True)
    package = out / f"{NAME}-v{version}-Windows-x64.zip"
    top = f"{NAME}-v{version}/"
    with zipfile.ZipFile(package, "w", zipfile.ZIP_DEFLATED) as archive:
        for path, to in files:
            archive.write(path, top + to)
    repository = out / NAME
    if repository.exists():
        shutil.rmtree(repository)
    for path, to in files:
        (repository / to).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, repository / to)
    print(f"Wrote {package.relative_to(ROOT)} ({package.stat().st_size >> 10} KB, {len(files)} files)")
    print(f"and {repository.relative_to(ROOT)}\\, the same files for the GitHub repository.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
