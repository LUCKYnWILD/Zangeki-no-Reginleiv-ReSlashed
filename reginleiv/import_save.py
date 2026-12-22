#!/usr/bin/env python3
"""Imports a Zangeki no Reginleiv save from a Wii or Dolphin into the port: "Import Save.bat".

  import_save.py [save] [--game=<game folder>]

The save can be:
  - data.bin: the file a Wii copies to an SD card (Data Management, Save Data, Wii, Copy),
    which is in private\\wii\\title\\RZNJ on the card, or the file Dolphin's Export Wii Save makes.
  - savedata.dat: the save itself, as a Wii's storage keeps it. Dolphin has it in
    Dolphin Emulator\\Wii\\title\\00010000\\525a4e4a\\data.
  - a folder holding either one.

Without a save it opens a window to choose one. The game's folder is found by itself: the
"Zangeki no Reginleiv" folder beside this project, or RecompLauncher's recompdata\\game. The save
there now is copied to "save backups" in the game's folder first, so nothing is lost. Close the
game before importing.
"""
import datetime
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TITLE = "00010000/525a4e4a"  # Zangeki no Reginleiv: RZNJ.
TITLE_ID = bytes.fromhex("00010000525a4e4a")
SAVE_SIZE = 125184  # The game's savedata.dat is always this size.
GAME_PROGRAM = "Zangeki no Reginleiv.exe"

# The key and IV every Wii uses for saves on SD cards; Dolphin and every save tool carry them.
SD_KEY = bytes.fromhex("ab01b9d8e1622b08afbad84dbfc2a55d")
SD_IV = bytes.fromhex("216712e6aa1f689f95c5a22324dc6a98")
HEADER_BYTES, BK_BYTES, FILE_HEADER_BYTES = 0xF0C0, 0x80, 0x80
BK_MAGIC, FILE_MAGIC = 0x426B0001, 0x03ADF17E


def stop(message):
    raise SystemExit(f"\nSTOPPED: {message}")


# AES-128, decryption only, so the importer needs nothing beyond Python itself. A save is a few
# hundred kilobytes: well under a second.
def _tables():
    sbox, x = [0] * 256, 1
    inverse_of = [0] * 256
    log, exp = [0] * 256, [0] * 256
    for i in range(255):
        exp[i], log[x] = x, i
        x ^= (x << 1) ^ (0x11B if x & 0x80 else 0)
        x &= 0xFF
    for i in range(256):
        inverse = 0 if i == 0 else exp[(255 - log[i]) % 255]
        s = inverse
        for _ in range(4):
            inverse = ((inverse << 1) | (inverse >> 7)) & 0xFF
            s ^= inverse
        sbox[i] = s ^ 0x63
    for i in range(256):
        inverse_of[sbox[i]] = i

    def times(a, b):
        return 0 if not a or not b else exp[(log[a] + log[b]) % 255]
    return sbox, inverse_of, times


SBOX, INVERSE_SBOX, TIMES = _tables()


def _round_keys(key):
    words = [list(key[i:i + 4]) for i in range(0, 16, 4)]
    rcon = 1
    for i in range(4, 44):
        word = list(words[i - 1])
        if i % 4 == 0:
            word = [SBOX[b] for b in word[1:] + word[:1]]
            word[0] ^= rcon
            rcon = (rcon << 1) ^ (0x11B if rcon & 0x80 else 0)
        words.append([a ^ b for a, b in zip(words[i - 4], word)])
    return [sum(words[r * 4:r * 4 + 4], []) for r in range(11)]


def _decrypt_block(block, keys):
    state = [b ^ k for b, k in zip(block, keys[10])]
    for round_ in range(9, -1, -1):
        state = [state[(i - 4 * (i % 4)) % 16] for i in range(16)]  # Inverse ShiftRows.
        state = [INVERSE_SBOX[b] ^ k for b, k in zip(state, keys[round_])]
        if round_:
            mixed = []
            for c in range(4):
                a = state[4 * c:4 * c + 4]
                mixed += [TIMES(a[0], 14) ^ TIMES(a[1], 11) ^ TIMES(a[2], 13) ^ TIMES(a[3], 9),
                          TIMES(a[0], 9) ^ TIMES(a[1], 14) ^ TIMES(a[2], 11) ^ TIMES(a[3], 13),
                          TIMES(a[0], 13) ^ TIMES(a[1], 9) ^ TIMES(a[2], 14) ^ TIMES(a[3], 11),
                          TIMES(a[0], 11) ^ TIMES(a[1], 13) ^ TIMES(a[2], 9) ^ TIMES(a[3], 14)]
            state = mixed
    return state


def decrypt(data, key, iv):
    """AES-128-CBC."""
    keys, out, previous = _round_keys(key), bytearray(), iv
    for at in range(0, len(data) - len(data) % 16, 16):
        block = data[at:at + 16]
        out += bytes(a ^ b for a, b in zip(_decrypt_block(block, keys), previous))
        previous = block
    return bytes(out)


def read_data_bin(data):
    """The files in a Wii SD save: {name: (bytes, permissions)}, with the banner as banner.bin."""
    if len(data) < HEADER_BYTES + BK_BYTES or int.from_bytes(data[HEADER_BYTES + 4:HEADER_BYTES + 8], "big") != BK_MAGIC:
        return None
    header = decrypt(data[:HEADER_BYTES], SD_KEY, SD_IV)
    if header[:8] != TITLE_ID:
        game = header[4:8].decode("ascii", "replace")
        stop(f"that save is another game's (its ID is {game}), not Zangeki no Reginleiv's (RZNJ).")
    files = {}
    banner_size, banner_permissions = int.from_bytes(header[8:12], "big"), header[12]
    if 0 < banner_size <= HEADER_BYTES - 0x20:
        files["banner.bin"] = (header[0x20:0x20 + banner_size], banner_permissions)
    count = int.from_bytes(data[HEADER_BYTES + 0x0C:HEADER_BYTES + 0x10], "big")
    at = HEADER_BYTES + BK_BYTES
    for _ in range(count):
        entry = data[at:at + FILE_HEADER_BYTES]
        if len(entry) < FILE_HEADER_BYTES or int.from_bytes(entry[0:4], "big") != FILE_MAGIC:
            stop("that data.bin is damaged: a file in it can't be read.")
        size, permissions, kind = int.from_bytes(entry[4:8], "big"), entry[8], entry[10]
        name = entry[11:11 + 0x45].split(b"\0")[0].decode("ascii", "replace")
        iv = entry[0x50:0x60]
        at += FILE_HEADER_BYTES
        if kind == 1:  # A file; 2 is a folder.
            stored = (size + 63) // 64 * 64
            if at + stored > len(data) or "/" in name or "\\" in name or name in ("", ".", ".."):
                stop("that data.bin is damaged: a file in it runs past its end.")
            files[name] = (decrypt(data[at:at + stored], SD_KEY, iv)[:size], permissions)
            at += stored
    return files


def read_save(path):
    """{name: (bytes, permissions)} from a data.bin, a savedata.dat, or a folder holding one."""
    if path.is_dir():
        for name in ("data.bin", "savedata.dat"):
            found = sorted(path.rglob(name))
            if found:
                return read_save(found[0])
        stop(f"there's no data.bin or savedata.dat in {path}.")
    data = path.read_bytes()
    files = read_data_bin(data)
    if files is not None:
        if "savedata.dat" not in files:
            stop("that data.bin has no savedata.dat in it, so it isn't a Zangeki no Reginleiv save.")
        return files
    if len(data) == SAVE_SIZE:
        return {"savedata.dat": (data, 0x30)}  # Read and write for the game alone, as the game makes it.
    stop(f"{path.name} isn't a Zangeki no Reginleiv save: it's neither a Wii SD save (data.bin) "
         f"nor the game's savedata.dat ({SAVE_SIZE} bytes).")


def find_game(given):
    """The game's folder: given, RecompLauncher's, or the build's."""
    places = [Path(given)] if given else [ROOT / "recompdata" / "game", ROOT / "Zangeki no Reginleiv"]
    for place in places:
        if (place / GAME_PROGRAM).exists():
            return place
    if given:
        stop(f"{given} isn't the game's folder: it has no {GAME_PROGRAM}.")
    stop('the game isn\'t built yet. Build it first ("Build Reginleiv.bat"), start it once, then import.')


def game_running():
    if os.name != "nt":
        return False
    listing = subprocess.run(["tasklist", "/FI", "IMAGENAME eq wii-recomp.exe", "/NH"], capture_output=True, text=True)
    return "wii-recomp.exe" in listing.stdout


def choose():
    print("Choose your save (data.bin or savedata.dat) in the window that opened.")
    try:
        import tkinter
        from tkinter import filedialog
        window = tkinter.Tk()
        window.withdraw()
        window.attributes("-topmost", True)
        name = filedialog.askopenfilename(title="Your Zangeki no Reginleiv save",
                                          filetypes=[("Wii saves", "data.bin savedata.dat *.bin *.dat"), ("All files", "*.*")])
        window.destroy()
    except Exception:
        name = input("Its full path: ").strip().strip('"')
    if not name:
        stop("no save was chosen.")
    return Path(name)


def set_permissions(saves, files):
    """The game's storage keeps each file's Wii permissions in saves\\.attributes, a line a file."""
    attributes = saves / ".attributes"
    paths = {f"/title/{TITLE}/data/{name}" for name in files}
    lines = attributes.read_text().splitlines() if attributes.exists() else []
    kept = [line for line in lines if line.split(" ", 6)[-1] not in paths]
    for name, (_, permissions) in sorted(files.items()):
        owner, group, other = (permissions >> 4) & 3, (permissions >> 2) & 3, permissions & 3
        kept.append(f"00000000 0000 00 {owner or 3} {group} {other} /title/{TITLE}/data/{name}")
    attributes.write_text("\n".join(kept) + "\n")


def main():
    arguments = [argument for argument in sys.argv[1:] if not argument.startswith("--game=")]
    given = next((argument.split("=", 1)[1] for argument in sys.argv[1:] if argument.startswith("--game=")), None)
    game = find_game(given)
    source = Path(arguments[0].strip('"')) if arguments else choose()
    if not source.exists():
        stop(f"there's no file at {source}.")
    files = read_save(source)
    if game_running():
        stop("the game is running. Close it, then import again.")

    saves = game / "saves"
    data = saves / "title" / TITLE.replace("/", os.sep) / "data"
    if data.is_dir() and any(data.iterdir()):
        stamp = datetime.datetime.now().strftime("%Y-%m-%d %H-%M-%S")
        backup, number = game / "save backups" / stamp, 2
        while backup.exists():
            backup, number = game / "save backups" / f"{stamp} ({number})", number + 1
        shutil.copytree(data, backup)
        if (saves / ".attributes").exists():
            shutil.copy2(saves / ".attributes", backup / ".attributes")
        print(f"The save that was there is kept in {backup}")
    data.mkdir(parents=True, exist_ok=True)
    for name, (content, _) in files.items():
        temporary = data / f"{name}.importing"
        temporary.write_bytes(content)
        os.replace(temporary, data / name)
    set_permissions(saves, files)
    print(f"Imported {', '.join(sorted(files))} into {data}")
    print("Start the game and load your save as usual.")


if __name__ == "__main__":
    main()
