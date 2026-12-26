"""Creates everything the tests need from your own disk images in original/adf. Nothing of it may be published.

    .tools/venv/Scripts/python tools/prepare.py                 unpack the disks, extract the game code, build the oracle data
    .tools/venv/Scripts/python tools/prepare.py --playthrough   also let the test player play and check that game with the original code

The test player searches its way through the game for --seconds. Each further call with --playthrough continues where the last one stopped.

Needs the release build (tools/setup.ps1). Existing files are kept, except the oracle data, which is always written anew.
"""
import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PLAYER = ROOT / "build" / "release" / "bc_playthrough.exe"
AMIGA, SAVES, GHIDRA = ROOT / "original" / "amiga", ROOT / "re" / "captures" / "saves", ROOT / "re" / "ghidra"
RECORD = ROOT / "re" / "captures" / "playthrough"


def step(title, *command):
    print(f"\n== {title}", flush=True)
    if code := subprocess.run([str(c) for c in command], cwd=ROOT).returncode:
        raise SystemExit(f"{title}: failed ({code})")


def tool(title, name, *args): step(title, sys.executable, ROOT / "tools" / name, *args)


def disks():
    """The three disks among all images: the ones whose files belong to the unmodified game (re/notes/disketten.md)."""
    sys.path.insert(0, str(ROOT / "tools"))
    from adf_extract import Adf, AdfError, load
    found = {}
    for path in sorted((ROOT / "original" / "adf").glob("*")):
        if path.suffix.lower() not in (".adf", ".adz"):
            continue
        try:
            disk = Adf(load(path))
            files = {where[-1]: (disk.read(entry), path) for where, entry in disk.walk() if len(where) == 1 and not isinstance(entry, AdfError)}
        except (AdfError, OSError, EOFError) as problem:
            print(f"{path.name}: {problem}")
            continue
        for number, marker in enumerate(("bcdft", "bcdfb", "bcdff"), 1):
            if marker in files and (number > 1 or fnv(files[marker][0]) == 0xE14AAC7A):
                found.setdefault(number, path)
    if len(found) != 3:
        raise SystemExit("original/adf must contain the three disks of the unmodified original (see re/notes/disketten.md)")
    return [found[n] for n in (1, 2, 3)]


def fnv(data):
    value = 2166136261
    for byte in data:
        value = (value ^ byte) * 16777619 & 0xFFFFFFFF
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--playthrough", action="store_true", help="also record a game and verify it with the original code")
    parser.add_argument("--seconds", type=int, default=120, help="time for the test player to search")
    options = parser.parse_args()
    if not PLAYER.exists():
        raise SystemExit("build/release is missing, run tools/setup.ps1 first")
    if not all((AMIGA / f"bcdf{c}").exists() for c in "abcdefghijklmnopqrstuvwxyz"):
        tool("Unpacking the disks", "adf_extract.py", *disks())
    tool("Unpacking the game code", "unpack_bcdft.py")
    tool("Unpacking the other programs", "load_hunks.py", "BlackCrypt", "bcdfp", "bcdfq", "bcdfu")
    if not (SAVES / "CHARACTERSA").exists():
        step("Creating two saved games", PLAYER, AMIGA, "--new-saves", SAVES)
    tool("Running the original routines in the emulator", "oracle.py")
    if options.playthrough:
        RECORD.mkdir(parents=True, exist_ok=True)
        tape, states, pool = RECORD / "tape", RECORD / "states", RECORD / "pool"
        before = ["--load", pool] if pool.exists() else []
        step("Playing", PLAYER, AMIGA, "--seconds", options.seconds, "--threads", 16, *before, "--save", pool, "--tape", tape)
        step("Writing the states", PLAYER, AMIGA, "--seconds", 0, "--from", tape, "--states", states)
        tool("Replaying with the original code", "verify_playthrough.py", tape, states)
    print("\nDone. Now: ctest --test-dir build/release -j 8 --output-on-failure")


if __name__ == "__main__":
    main()
