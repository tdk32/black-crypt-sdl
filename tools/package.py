"""Packs the finished game for players: python tools/package.py <version> -> dist/black-crypt-sdl-<version>-windows.zip

Only the files listed here go in, never game data. Needs the release build from tools/setup.ps1.
"""
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FILES = {
    "black-crypt.exe": "build/release/black-crypt.exe",
    "SDL3.dll": "build/release/SDL3.dll",
    "START.txt": "docs/release.txt",
    "README.md": "README.md",
    "README.de.md": "README.de.md",
    "LICENSE.txt": "LICENSE",
    "THIRD-PARTY.md": "THIRD-PARTY.md",
}
HINT = "Put the images of your three Black Crypt disks (*.adf) here.\r\nHier die Abbilder deiner drei Black-Crypt-Disketten (*.adf) ablegen.\r\n"


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    name = f"black-crypt-sdl-{sys.argv[1].removeprefix('v')}"
    target = ROOT / "dist" / f"{name}-windows.zip"
    target.parent.mkdir(exist_ok=True)
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as out:
        for inside, source in FILES.items():
            data = (ROOT / source).read_bytes()
            if not inside.endswith((".exe", ".dll")):
                data = data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
            out.writestr(f"{name}/{inside}", data)
        out.writestr(f"{name}/disks/put-your-disks-here.txt", HINT)
    print(target, target.stat().st_size, "Bytes")


if __name__ == "__main__":
    main()
