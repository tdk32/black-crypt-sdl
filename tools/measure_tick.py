"""Misst im Original (WinUAE, A500 im Echtzeittakt), wie lange ein Spieltakt wirklich dauert.

Aufruf: python tools/measure_tick.py <Ordner mit CHARACTERSA> <ruhe|drehen|kampf> [Sekunden] [Karte,x,y,Richtung]
Das Original stellt seinen Zeitgeber erst nach der Arbeit eines Takts neu (S1+0x1FF90): Zeichenzeit verlaengert den Takt.
Gegenstueck im Port: black-crypt --pace n. Ergebnisse: re/notes/tempo.md. Die Lebenspunkte werden waehrend der Messung aufgefuellt, damit niemand stirbt. Mehrere gleichzeitig: BC_SLOT=1, 2 ...
"""
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

from PIL import Image

from compare_game import SAVE_DISK, Game, picture, put_file
from winuae import OUT, ROOT

TICK, CHARACTERS, STRIDE, PLACE = 0x1750, 0x1758, 0xA8, (0x1E5C, 0x1742, 0x1740, 0x1744)


def disk_with(source, place):
    folder = OUT / "gespeichert"
    shutil.rmtree(folder, ignore_errors=True), folder.mkdir()
    view = ["--view", place] if place else []
    subprocess.run([ROOT / "build" / "release" / "black-crypt.exe", "--saves", folder, "--load", source / "CHARACTERSA", *view,
                    "--do", "x @100,81 @100,65", "--shot", OUT / "port.bmp"], cwd=ROOT, check=True,
                   env=os.environ | {"SDL_VIDEO_DRIVER": "dummy", "SDL_AUDIO_DRIVER": "dummy"})
    disk = bytearray(SAVE_DISK.read_bytes())
    for name in ("CHARACTERSA", "OrigDungeonsA"):
        put_file(disk, name, (folder / name).read_bytes())
    (OUT / "ort.adf").write_bytes(disk)
    return OUT / "ort.adf"


def main():
    source, mode = Path(sys.argv[1]).resolve(), sys.argv[2]
    seconds = float(sys.argv[3]) if len(sys.argv) > 3 else 40
    disk = disk_with(source, sys.argv[4] if len(sys.argv) > 4 else None)
    with Game("A", save_disk=disk) as game:
        label = f"{source.name} {mode}"
        Image.fromarray(picture(game.shot())).save(OUT / "takt_start.png")
        health = [game.a4 + CHARACTERS + STRIDE * k + HEALTH for k in range(4)]
        for at in health:
            game.send(f"DBG W {at:x} {FULL:04x}.w {FULL:04x}.w")  # Leben und Hoechstwert
        full = [FULL] * 4
        print(f"{label}: Code {game.code:#x}, A4 {game.a4:#x}, Karte/x/y/Richtung {[game.variable(v) for v in PLACE]}, Leben {full}", flush=True)
        begin, first, lost, n = time.perf_counter(), game.variable(TICK, 4), 0, 0
        last_time, last = begin, first
        rows = []
        while time.perf_counter() - begin < seconds:
            if mode == "ruhe":
                time.sleep(1)
            elif mode == "drehen":
                game.click(237 if n % 2 else 280, 117 if n % 2 else 117), time.sleep(0.4)
            else:
                game.click(*((143, 165), (170, 165), (143, 185), (170, 185))[n % 4]), time.sleep(0.2)
            n += 1
            if n % 4 == 0:
                now, tick = time.perf_counter(), game.variable(TICK, 4)
                rows.append(1000 * (now - last_time) / max(1, tick - last))
                last_time, last = now, tick
                for at, value in zip(health, full):
                    left = int.from_bytes(game.memory(at, 2), "big")
                    lost += max(0, value - left)
                    game.send(f"DBG W {at:x} {value:04x}.w")
        now, tick = time.perf_counter(), game.variable(TICK, 4)
        Image.fromarray(picture(game.shot())).save(OUT / "takt_ende.png")
        print(f"{label}: {tick - first} Takte in {now - begin:.1f} s = {1000 * (now - begin) / max(1, tick - first):.1f} ms je Takt, "
              f"Schaden {lost}, Ort {[game.variable(v) for v in PLACE]}\n   Abschnitte: {' '.join(f'{r:.0f}' for r in rows)}", flush=True)


HEALTH, FULL = 0x4E, 300
if __name__ == "__main__":
    main()
