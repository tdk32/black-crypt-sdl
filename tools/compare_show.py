"""Vergleicht Intro und Abspann Bild fuer Bild mit einem Mitschnitt des Originals aus WinUAE (50 Bilder je Sekunde, unkomprimiert).

Aufruf: python tools/compare_show.py intro|abspann <mitschnitt.avi> ... [--klick bild ...]
Der Mitschnitt muss mit kleinem Fenster entstanden sein (SMALL). Der Port rechnet dieselbe Folge mit bc_sound_dump.
Verglichen wird die Reihe der Bilder: gleicher Inhalt in gleicher Folge, dazu wie lange jedes steht.
"""
import subprocess
import sys
import zlib
from difflib import SequenceMatcher
from pathlib import Path

import numpy as np

from winuae import ROOT

OUT = ROOT / "re" / "captures" / "klang"
SMALL = "gfx_resolution=lores\ngfx_lores=true\ngfx_linemode=none\ngfx_width_windowed=360\ngfx_height_windowed=284\ngfx_filter_autoscale=none\n"
WIDTH, HEIGHT, LEFT, TOP, ROWS = 368, 284, 30, 17, 200


def recorded(paths):
    """Die Bilder eines Mitschnitts, je 200x320 RGB."""
    size = WIDTH * HEIGHT * 3
    for path in paths:
        with open(path, "rb") as f:
            f.seek(2048)
            while len(head := f.read(8)) == 8:
                n = int.from_bytes(head[4:], "little")
                if head[:4] in (b"LIST", b"RIFF"):
                    f.seek(4, 1)
                elif head[2:4] == b"db" and n == size:
                    if len(data := f.read(n)) < n:
                        return  # am Ende abgeschnitten
                    picture = np.frombuffer(data, np.uint8).reshape(HEIGHT, WIDTH, 3)[::-1, :, ::-1]
                    yield picture[TOP:TOP + ROWS, LEFT:LEFT + 320]
                else:
                    f.seek(n + (n & 1), 1)


def port(path):
    """Die Bilder des Ports: (Nummer, 200x320 RGB)."""
    data = path.read_bytes()
    for at in range(0, len(data), 4 + 64 + 48000):
        colors = np.frombuffer(data, ">u2", 32, at + 4).astype(np.uint16)
        colors = np.concatenate([colors, colors >> 1 & 0x777])  # Extra-Half-Brite
        rgb = (np.stack([colors >> 8 & 15, colors >> 4 & 15, colors & 15], 1) * 17).astype(np.uint8)
        planes = np.unpackbits(np.frombuffer(data, np.uint8, 48000, at + 68).reshape(6, 200, 40), axis=2)
        yield int.from_bytes(data[at:at + 4], "big"), rgb[sum(planes[p].astype(np.uint8) << p for p in range(6))]


def runs(pictures):
    """Gleiche Bilder hintereinander zusammenfassen: [Pruefsumme, erstes Bild, Anzahl]."""
    out = []
    for i, picture in enumerate(pictures):
        crc = zlib.crc32(np.ascontiguousarray(picture))
        if out and out[-1][0] == crc:
            out[-1][2] += 1
        else:
            out.append([crc, i, 1])
    return out


def compare(name, films, clicks):
    path = OUT / f"{name}.f32"
    theirs = runs(recorded(films))
    total = theirs[-1][1] + theirs[-1][2]
    subprocess.run([ROOT / "build" / "release" / "bc_sound_dump.exe", ROOT / "original" / "amiga", path, str(total / 50 + 5), "bilder", name,
                    *map(str, clicks)], check=True)
    ours, pictures = [], {}
    for at, picture in port(Path(f"{path}.bilder")):
        crc = zlib.crc32(np.ascontiguousarray(picture))
        pictures.setdefault(crc, picture)
        if ours and ours[-1][0] == crc:
            continue  # andere Farben oder Ebenen, gleiches Bild
        if ours:
            ours[-1][2] = at - ours[-1][1]
        ours.append([crc, at, 0])
    match = SequenceMatcher(None, [r[0] for r in theirs], [r[0] for r in ours], autojunk=False)
    print(f"{name}: Original {len(theirs)} verschiedene Bilder in {total}, Port {len(ours)}")
    lead = None
    for kind, a, b, c, d in match.get_opcodes():
        first, last = theirs[a:b], ours[c:d]
        if kind == "equal":
            if lead is None:
                lead = first[0][1] - last[0][1]
            apart = [t[1] - o[1] - lead for t, o in zip(first, last)]
            print(f"  gleich: {b - a:5} Bilder ab {first[0][1]:6} (Port {last[0][1]:6}), Abstand zum Port {apart[0]:+} bis {apart[-1]:+}")
        else:
            print(f"  nur Original: {sum(r[2] for r in first):4} in {b - a:4} Bildern ab {first[0][1] if first else '-'}; "
                  f"nur Port: {d - c:4} Bilder ab {last[0][1] if last else '-'}")
    return theirs, ours, pictures


if __name__ == "__main__":
    words = sys.argv[1:]
    cut = words.index("--klick") if "--klick" in words else len(words)
    compare(words[0], words[1:cut], [int(w) for w in words[cut + 1:]])
