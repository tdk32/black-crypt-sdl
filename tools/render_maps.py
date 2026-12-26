#!/usr/bin/env python3
"""Unabhaengige Gegenprobe zum C++-Kartenlader: bcdfs -> PNG in re/captures/bcdfs (braucht Pillow).

Gibt je Karte Felder, Objekte, Aktionen und eine Pruefsumme aus (siehe tests/test_original.cpp).
"""
import struct
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "re" / "captures" / "bcdfs"
WITH_ACTIONS = {0x0F, 0x16, 0x1D, 0x1E, 0x1F, 0x21}
CONTAINERS = {0x13, 0x23}


def fnv(h, data):
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


class Map:
    def __init__(self, data, start, end):
        self.d, self.p = data, start + 52
        self.squares, self.objects, self.first, self.actions = {}, [], {}, 0
        assert self.take(4) == b"\0\0\0\0"
        for row in range(self.take(1)[0] + 1):
            first, last = struct.unpack("bb", self.take(2))
            for x in range(first, last + 1):
                a, b, c, e = self.take(4)
                assert a & 15 == 15 and b >> 4 == 15, (row, x)
                unique = (c & 15) << 8 | e
                self.squares[x, row] = (a >> 4, b & 15, c >> 4, unique)
                if unique:
                    self.first[x, row] = len(self.objects)
                self.chain(unique)
        self.rest = data[self.p:end]

    def take(self, n):
        self.p += n
        return self.d[self.p - n:self.p]

    def chain(self, u):
        while u:
            r = self.take(20)
            monster = bool(r[0] & 0x80)
            r2 = self.take(20) if monster else b""
            assert not monster or r2[19] == 0
            self.objects.append(r + r2)  # Nummern sind in Karte 4 nicht eindeutig
            word = lambda o: r[o] << 8 | r[o + 1]
            if monster:
                self.chain(word(10))
            elif r[5] in CONTAINERS:
                self.chain(word(12))
            elif r[5] in WITH_ACTIONS and r[13]:
                while True:
                    self.actions += 1
                    n = self.take(8)[7]
                    if n in (0, r[13]):
                        break
            u = word(18)

    def checksum(self):
        h = 2166136261
        for (x, y), (t, lv, w, u) in sorted(self.squares.items(), key=lambda s: (s[0][1], s[0][0])):
            h = fnv(h, (x, y, t, lv, w, u >> 8, u & 255))
        for r in self.objects:
            h = fnv(h, r)
        return h

    def draw(self, s=14):
        im = Image.new("RGB", (64 * s, 64 * s), (0, 0, 0))
        g = ImageDraw.Draw(im)
        for (x, y), (t, lv, w, u) in self.squares.items():
            col = (70, 70, 80) if t & 1 else (40, 70, 150) if t & 8 else (190, 170, 130)
            if t & 2:
                col = tuple(c // 2 for c in col)
            X, Y = x * s, (63 - y) * s  # Zeile 0 liegt im Sueden
            g.rectangle((X, Y, X + s - 1, Y + s - 1), fill=col)
            if u and not t & 1:
                r = self.objects[self.first[x, y]]
                g.rectangle((X + 4, Y + 4, X + s - 5, Y + s - 5),
                            fill=(210, 30, 30) if r[0] & 128 else (150, 90, 20) if r[5] == 0x11 else (30, 130, 60))
        return im


def main():
    data = (ROOT / "original" / "amiga" / "bcdfs").read_bytes()
    starts = list(struct.unpack_from(">13I", data)) + [len(data)]
    OUT.mkdir(parents=True, exist_ok=True)
    for i in range(13):
        m = Map(data, starts[i], starts[i + 1])
        assert not any(m.rest) and len(m.rest) in (3950, 4002)
        m.draw().save(OUT / f"map{i + 1:02}.png")
        print(f"{{{len(m.squares)}, {len(m.objects)}, {m.actions}, 0x{m.checksum():08x}u}},  // Karte {i + 1}")


if __name__ == "__main__":
    main()
