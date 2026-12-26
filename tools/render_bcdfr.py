#!/usr/bin/env python3
"""Unabhaengige Gegenprobe zum C++-Lader: bcdfr -> PNG in re/captures/bcdfr (braucht Pillow)."""
import struct
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
AMIGA = ROOT / "original" / "amiga"
OUT = ROOT / "re" / "captures" / "bcdfr"
# Name, Offset in bcdfr, Hoehe, Ebenen, Palettenoffset in bcdfq, Farben
SCREENS = [("raven", 0, 200, 4, 0x266, 16), ("title", 32000, 200, 6, 0x286, 32),
           ("logo", 80000, 44, 6, 0x286, 32), ("plot", 90560, 200, 6, 0x2C6, 32)]


def main():
    img, exe = (AMIGA / "bcdfr").read_bytes(), (AMIGA / "bcdfq").read_bytes()
    OUT.mkdir(parents=True, exist_ok=True)
    for name, off, h, planes, pal_off, n in SCREENS:
        cols = struct.unpack_from(f">{n}H", exe, pal_off)
        pal = [tuple(((c >> s) & 15) * 17 for s in (8, 4, 0)) for c in cols]
        pal += [tuple(((c >> s) & 15) // 2 * 17 for s in (8, 4, 0)) for c in cols]
        size = 40 * h
        px = []
        for i in range(size):
            row = [img[off + p * size + i] for p in range(planes)]
            for bit in range(7, -1, -1):
                px.append(pal[sum(((b >> bit) & 1) << p for p, b in enumerate(row))])
        im = Image.new("RGB", (320, h))
        im.putdata(px)
        im.save(OUT / f"{name}.png")
        print(name, " ".join(f"{c:03x}" for c in cols))


if __name__ == "__main__":
    main()
