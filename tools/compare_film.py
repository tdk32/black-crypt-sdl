"""Vergleicht Bildfolgen im Dungeon (Tuer, Sturz, Treppe, Teleporter, Wurf) Bild fuer Bild mit einem Mitschnitt aus WinUAE.

Aufruf: python tools/compare_film.py record [szene ...]    (je Szene etwa 3 Minuten)
        python tools/compare_film.py compare [szene ...]
Der Port schreibt seine Bilder mit --film. Verglichen wird die Reihe verschiedener Bilder; Farbwechsel und Spieltakt laufen im
Original in Echtzeit weiter und liefern zusaetzliche Bilder.
"""
import json
import os
import subprocess
import sys
import time
import zlib
from difflib import SequenceMatcher

import numpy as np

import compare_show
import compare_sound
from compare_game import Game, saves_at
from winuae import ROOT

OUT, ROWS = compare_show.OUT, 210
# Ort (Karte, x, y, Richtung) und Klicks: links @x,y, rechts !x,y
SCENES = {"tuer": ("1,11,19,1", "@167,60 @107,152 @104,30"),  # Hebel, dann die Axt nehmen und werfen
          "sturz": ("1,9,9,0", "@262,117"), "treppe": ("1,37,27,0", "@262,117"), "teleporter": ("1,18,4,2", "@262,117")}


class Camera(Game):
    """Das Original im kleinen Fenster; Bilder kommen doppelt so gross zurueck, wie sonst."""
    def shot(self): return super().shot().repeat(2, 0).repeat(2, 1)

    def click(self, *a, **k):
        if (a[:2] == (100, 100)) and not getattr(self, "filming", False):  # "Klicken zum Beginnen": ab hier mitschneiden
            self.filming = True
            self.event("SPC_VIDEORECORD", 1), time.sleep(0.5)
        super().click(*a, **k)


def record(names):
    compare_sound.prepare(video=True)
    for name in names:
        place, script = SCENES[name]
        _, disk = saves_at("A", place)
        before = set(OUT.glob("output_*"))
        with Camera("A", extra=compare_sound.SILENT + compare_show.SMALL, save_disk=disk) as game:
            time.sleep(12)  # beim Mitschneiden laeuft WinUAE langsamer; der Bildaufbau muss fertig sein
            for command in script.split():
                game.do(command), time.sleep(6)
            game.event("SPC_VIDEORECORD", 0), time.sleep(2)
        films = sorted(p.name for p in set(OUT.glob("output_*")) - before)
        (OUT / f"film_{name}.json").write_text(json.dumps(films))
        print(name, films, flush=True)


def port(name):
    place, script = SCENES[name]
    path = OUT / f"film_{name}.rgb"
    subprocess.run([ROOT / "build" / "release" / "black-crypt.exe", "--load", ROOT / "re" / "captures" / "saves" / "CHARACTERSA", "--view", place,
                    "--do", script, "--film", path, "--shot", OUT / "film.bmp"], cwd=ROOT, check=True, env=os.environ | {"SDL_VIDEO_DRIVER": "dummy"})
    return np.fromfile(path, np.uint8).reshape(-1, ROWS, 320, 3)


def original(name):
    compare_show.TOP, compare_show.ROWS = 13, ROWS
    return list(compare_show.recorded([OUT / p for p in json.loads((OUT / f"film_{name}.json").read_text())]))


def compare(name, rows=200):  # ohne die Textzeile: ihre Laufschrift haengt an der Zeit zwischen den Klicks
    ours, theirs = [], []
    for source, out in ((port(name), ours), (original(name), theirs)):
        for i, picture in enumerate(p[:rows] for p in source):
            if out and np.array_equal(out[-1][1], picture):
                out[-1][2] += 1
            else:
                out.append([i, picture, 1])
    key = lambda p: zlib.crc32(np.ascontiguousarray(p))
    a, b = [key(p) for _, p, _ in theirs], [key(p) for _, p, _ in ours]
    print(f"{name}: Original {len(a)} verschiedene Bilder, Port {len(b)}")
    lost = []
    for kind, i, j, k, m in SequenceMatcher(None, a, b, autojunk=False).get_opcodes():
        if kind == "equal":
            print(f"  gleich {j - i:3}: Original ab {theirs[i][0]:4}, Port ab {k:3}, Dauer {[t[2] for t in theirs[i:j]][:24]}")
        else:
            print(f"  anders: Original {j - i:3} ab {theirs[i][0] if i < len(a) else '-'}, Port {m - k:3} ab {k}")
            lost += range(k, m)
    for k in lost[:60]:  # das aehnlichste Bild des Originals
        near = min(range(len(theirs)), key=lambda i: (theirs[i][1] != ours[k][1]).any(2).sum())
        wrong = (theirs[near][1] != ours[k][1]).any(2)
        ys, xs = np.nonzero(wrong)
        print(f"    Port {k}: am naechsten Original {theirs[near][0]}, {wrong.sum()} Pixel anders, x {xs.min()}-{xs.max()}, y {ys.min()}-{ys.max()}")


if __name__ == "__main__":
    names = sys.argv[2:] or list(SCENES)
    if sys.argv[1] == "record":
        record(names)
    else:
        for name in names:
            compare(name, 140 if name in ("sturz", "treppe") else 200)  # der Schaden beim Sturz ist ausgewuerfelt
