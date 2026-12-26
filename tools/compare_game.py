"""Spielt dieselben Klicks im Original (WinUAE) und im Port und vergleicht jedes Bild Pixel fuer Pixel.

Aufruf: python tools/compare_game.py [Spielstand A oder B] [Karte,x,y,Richtung] [Befehle wie bei --do ...]
Mit einem Ort speichert der Port dort, und das Original laedt diesen Spielstand (Kopie der Save-Disk).
Jeder Befehl ist eine Szene; "@x,y" Linksklick, "!x,y" Rechtsklick, "F1" bis "F5" Tasten, "=3" 3 Sekunden warten.
Bilder kommen nach re/captures/winuae/vergleich: Original, Port, Unterschied. WinUAE braucht bis zum Spiel etwa 2 Minuten.
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import time

import numpy as np
from PIL import Image

from adf_extract import Adf, be32
from winuae import OUT, ROOT, Amiga

CODE = (ROOT / "re" / "ghidra" / "bcdft_s1.bin").read_bytes()
SCENES = ("@280,117 @262,117 @262,117 @245,117 @237,17 @100,100 !230,150 @298,88 !100,100 !100,100").split()


SAVE_DISK = ROOT / "original" / "adf" / "Black Crypt (Raven + Electronic Arts) savedisk.adf"


def put_file(disk, name, content):
    """Ersetzt eine Datei auf einer OFS-Diskette an Ort und Stelle; disk ist ein bytearray."""
    adf = Adf(bytes(disk))
    header = next(n for path, n in adf.walk() if path == (name,) and not isinstance(n, Exception))
    blocks, n = [], header
    while n:
        b = adf.header(n)
        blocks += [be32(b, 24 + 4 * (71 - i)) for i in range(be32(b, 8))]
        n = be32(b, 504)
    if len(content) > 488 * len(blocks):
        raise RuntimeError(f"{name} ist mit {len(content)} Bytes zu gross fuer seinen Platz")

    def seal(n):
        disk[n * 512 + 20:n * 512 + 24] = bytes(4)
        total = sum(struct.unpack(">128I", disk[n * 512:n * 512 + 512]))
        disk[n * 512 + 20:n * 512 + 24] = (-total & 0xFFFFFFFF).to_bytes(4, "big")
    for i, n in enumerate(blocks):
        piece = content[488 * i:488 * (i + 1)]
        disk[n * 512 + 12:n * 512 + 16] = len(piece).to_bytes(4, "big")
        disk[n * 512 + 24:n * 512 + 512] = piece.ljust(488, b"\0")
        seal(n)
    disk[header * 512 + 324:header * 512 + 328] = len(content).to_bytes(4, "big")
    seal(header)


def saves_at(slot, place):
    """Der Port laedt den Spielstand, geht an den Ort und speichert dort. Liefert den Ordner und eine Diskette damit."""
    folder, source = OUT / "gespeichert", ROOT / "re" / "captures" / "saves"
    shutil.rmtree(folder, ignore_errors=True), folder.mkdir()
    row = 65 + 16 * (ord(slot) - ord("A"))
    subprocess.run([ROOT / "build" / "zig" / "black-crypt.exe", "--saves", folder, "--load", source / f"CHARACTERS{slot}", "--view", place,
                    "--do", f"x @100,81 @100,{row}", "--shot", OUT / "port.bmp"], cwd=ROOT, check=True, env=os.environ | {"SDL_VIDEO_DRIVER": "dummy"})
    disk = bytearray(SAVE_DISK.read_bytes())
    for name in (f"CHARACTERS{slot}", f"OrigDungeons{slot}"):
        put_file(disk, name, (folder / name).read_bytes())
        assert Adf(bytes(disk)).read(next(n for path, n in Adf(bytes(disk)).walk() if path == (name,))) == (folder / name).read_bytes()
    (OUT / "ort.adf").write_bytes(disk)
    return folder, OUT / "ort.adf"


class Game(Amiga):
    """Das Original, geladen und im Dungeon."""
    def __init__(self, slot="A", **more):
        super().__init__(**more)
        self.skip_intro()
        self.click(100, 65), time.sleep(3), self.click(100, 65 + 16 * (ord(slot) - ord("A")))
        for _ in range(60):
            time.sleep(3)
            if self.waits_to_begin():
                break
            if self.in_menu():  # der Klick kam mitten in der Ueberblendung
                self.click(100, 65 + 16 * (ord(slot) - ord("A")))
        self.find()
        self.click(100, 100)
        for last in [False] * 5 + [True]:  # ohne Zusatzspeicher ist der Amiga langsamer
            time.sleep(9)
            try:
                return self.find_pointer()
            except RuntimeError:
                if last:
                    Image.fromarray(self.shot()).save(OUT / "kein_spiel.png")
                    raise

    def skip_intro(self): time.sleep(30), self.click(), time.sleep(12)   # Raven-Bild wegklicken

    def waits_to_begin(self):
        shot = self.shot()
        red = (shot[..., 0] > 150) & (shot[..., 1] < 60) & (shot[..., 2] < 60)
        return red[34 + 180:34 + 230, 260:500].sum() > 800

    def in_menu(self):
        shot = self.shot()[160:176, 250:360]  # erste Menuezeile
        return ((shot[..., 0] > 150) & (shot[..., 1] < 60) & (shot[..., 2] < 60)).sum() > 100

    def find(self):
        for start, size in ((0xC00000, 0x80000), (0x200000, 0x400000), (0, 0x80000)):
            at = self.memory(start, size).find(CODE[0x3000:0x3020])
            if at >= 0:
                self.code = start + at - 0x3000
                self.a4 = self.long(self.code + 0x2819A)
                return
        Image.fromarray(self.shot()).save(OUT / "kein_spiel.png")
        raise RuntimeError("Spielcode nicht im Speicher gefunden")

    def find_pointer(self):
        """Anzeige-Struktur (A5) an den Grenzen des Zeigers erkennen, S1+0x1F4E2."""
        for start, size in ((0xC00000, 0x80000), (0x200000, 0x400000), (0, 0x80000)):
            at = self.memory(start, size).find(struct.pack(">4H", 0, 0, 0x13C, 0xC4))
            if at >= 0:
                self.a5 = start + at - 0x130
                return
        raise RuntimeError("Anzeige nicht im Speicher gefunden")

    def variable(self, offset, size=2): return int.from_bytes(self.memory(self.a4 + offset, size), "big")

    def move_to(self, x, y):
        if not hasattr(self, "a5"):
            return super().move_to(x, y)
        self.send(f"DBG W {self.a5 + 0x10A:x} {x:04x}.w {y:04x}.w"), time.sleep(0.15)

    def do(self, command):
        if command[0] == "=":
            time.sleep(float(command[1:]))
        elif command[0] == "F":
            self.event(f"KEY_{command}", 1), time.sleep(0.1), self.event(f"KEY_{command}", 0)
        else:
            x, y = map(int, command[1:].split(","))
            self.click(x, y, right=command[0] == "!")
        time.sleep(1.2)


def picture(shot):
    """Der Spielbildschirm im Fensterbild, 320x200."""
    return shot[26:426:2, 60:700:2]


def port(folder, slot, commands, path):
    keys = {f"F{n}": str(n) for n in range(1, 6)}
    script = " ".join("t " * round(float(c[1:]) / 0.162) if c[0] == "=" else keys.get(c, c) for c in commands)
    subprocess.run([ROOT / "build" / "zig" / "black-crypt.exe", "--load", folder / f"CHARACTERS{slot}", "--do", script, "--shot", path],
                   cwd=ROOT, check=True, env=os.environ | {"SDL_VIDEO_DRIVER": "dummy"})
    p = np.asarray(Image.open(path).convert("RGB"))
    step = p.shape[1] // 320
    return p[::step, ::step][:200]


def main():
    args = sys.argv[1:]
    slot = args.pop(0) if args and re.fullmatch("[A-E]", args[0]) else "A"
    folder, disk = ROOT / "re" / "captures" / "saves", None
    if args and re.fullmatch(r"\d+,\d+,\d+,\d", args[0]):
        folder, disk = saves_at(slot, args.pop(0))
    scenes = " ".join(args).split() or ([] if disk else SCENES)
    out = OUT / "vergleich"
    out.mkdir(exist_ok=True)
    shots = []
    with Game(slot, save_disk=disk) as game:
        for n in range(len(scenes) + 1):
            if n:
                game.do(scenes[n - 1])
            shots.append((picture(game.shot()), [game.variable(v) for v in (0x1E5C, 0x1742, 0x1740, 0x1744)]))
    for n, (original, place) in enumerate(shots):
        name = "Start" if n == 0 else scenes[n - 1]
        ours = port(folder, slot, scenes[:n], out / "port.bmp")
        differ = (original != ours).any(2)
        ys, xs = np.nonzero(differ)
        where = f"x {xs.min()}-{xs.max()}, y {ys.min()}-{ys.max()}" if len(ys) else ""
        print(f"{n:2} {name:10} Karte {place[0]} Feld {place[1]}/{place[2]} Richtung {place[3]}: {differ.sum():5} Pixel anders {where}")
        both = np.concatenate([original, ours, np.where(differ[..., None], 255, 0).repeat(3, 2)], 1).astype(np.uint8)
        Image.fromarray(both).save(out / f"{n:02}.png")


if __name__ == "__main__":
    main()
