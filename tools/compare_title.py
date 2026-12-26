"""Vergleicht das Titelbild des Ports mit einem WinUAE-Bild des Originals, Pixel fuer Pixel.

Vorher: tools/render_bcdfr.py und tools/winuae_shot.ps1 -Times 45
Das Logo ersetzt im Spiel 44 Zeilen des Titelbilds vollstaendig; die Startzeile wird gesucht.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

CAPTURES = Path(__file__).resolve().parent.parent / "re" / "captures"


def load(path):
    return np.asarray(Image.open(path).convert("RGB")).astype(int)


def main():
    shot = load(sys.argv[1] if len(sys.argv) > 1 else CAPTURES / "winuae" / "shot45.png")
    title, logo = load(CAPTURES / "bcdfr" / "title.png"), load(CAPTURES / "bcdfr" / "logo.png")
    top = title[:130].repeat(2, 0).repeat(2, 1)
    h, w = top.shape[:2]
    # Fenster 2x vergroessert: Lage ueber den logofreien oberen Teil bestimmen
    _, y, x = min((np.abs(shot[y:y + h:7, x:x + w:11] - top[::7, ::11]).sum(), y, x)
                  for y in range(shot.shape[0] - 400 + 1) for x in range(shot.shape[1] - w + 1))
    picture = shot[y:y + 400, x:x + 640]
    small = picture[::2, ::2]
    print(f"Lage im Fenster: {x},{y}; 2x sauber: {(picture == small.repeat(2, 0).repeat(2, 1)).all()}")
    print("ohne Logo, Zeilen 0-129: abweichende Pixel", (small[:130] != title[:130]).any(2).sum())
    best = None
    for row in range(200 - len(logo) + 1):
        want = title.copy()
        want[row:row + len(logo)] = logo
        diff = (small != want).any(2)
        if best is None or diff.sum() < best[0]:
            best = diff.sum(), row, diff
    print(f"mit Logo ab Zeile {best[1]}: abweichende Pixel {best[0]} von 64000")
    ys, xs = np.nonzero(best[2])
    if len(ys):
        print(f"Bereich x {xs.min()}-{xs.max()}, y {ys.min()}-{ys.max()}")


if __name__ == "__main__":
    main()
