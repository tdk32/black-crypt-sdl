"""Spielt eine Partie des Pruefspielers mit den Originalroutinen im Emulator nach und vergleicht die Spielzustaende.
    bc_playthrough original/amiga --seconds 0 --from BAND --states ZUSTAENDE --every 5000
    python tools/verify_playthrough.py BAND ZUSTAENDE [--every 5000] [--only k ...]
Der Pruefspieler schreibt alle n Zuege Variablenbereich, Zufallszustand und die abgelegten Karten. Jeder Abschnitt laeuft fuer sich:
Zustand am Anfang laden, Zuege mit dem Originalcode ausfuehren, mit dem Zustand am Ende vergleichen."""
import os
import struct
import sys
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import oracle as O
from amiga_display import Display

HEALTH = [(0x4E, 30000), (0x50, 30000), (0x52, 5000), (0x54, 5000), (0x56, 5000)]  # wie Player::protect
POINTERS = (0x1E58, 0x1E6C, 0x1E68, 0x1E7C, 0x1E92, 0x1E96, 0x1E9A)
# Nicht verglichen, weil hier niemand zeichnet: Mausbereiche und Zeichenliste der Ansicht; dazu die Zeiger des Emulators
SKIP = [range(p, p + 4) for p in POINTERS] + [range(-0x77B0, -0x77B0 + 42), range(0x1E64, 0x1E68)]
SIZE = 40808


def states(path):
    data, at, out = Path(path).read_bytes(), 0, []
    while at < len(data):
        n = int.from_bytes(data[at + SIZE + 6:at + SIZE + 10], "big")
        out.append((at, n))
        at += SIZE + 10 + n
    return out


def load(path, where):
    at, n = where
    with open(path, "rb") as f:
        f.seek(at)
        data = f.read(SIZE + 10 + n)
    return data[:SIZE], data[SIZE:SIZE + 6], data[SIZE + 10:]


def segment(job):
    k, moves, path, first, last = job
    o = O.Oracle()
    d = Display(o)
    disk = d.disk
    image, rng, maps = load(path, first)
    image = bytearray(image)
    for at, value in ((0x1E58, disk.DOS), (0x1E6C, disk.CONFIG), (0x1E68, d.take(200 * 12)), (0x1E7C, d.take(256)),
                      (0x1E92, d.take(0x1000)), (0x1E96, d.take(0x1000)), (0x1E9A, d.take(0x1000))):
        image[0x7FFE + at:0x7FFE + at + 4] = value.to_bytes(4, "big")
    o.open_routines(O.OPEN, real=(0x1DD16, 0x21E7E))
    for offset in (0x1DD16, 0x21E7E, 0x2558C, *O.QUIET):
        o.uc.mem_write(O.S1 + offset, b"\x4e\x75")
    o.uc.mem_write(O.S1 + 0x7E46, O.WITHOUT_ENDING)
    o.uc.mem_write(o.s2, bytes(image))
    o.uc.mem_write(O.S1 + O.RNG_STATE, rng)
    disk.files["TempDungeons"] = bytearray(maps)
    a4, write, read = o.a4, o.uc.mem_write, o.uc.mem_read
    guard = [(a4 + 0x1758 + 0xA8 * k_ + at, value.to_bytes(2, "big")) for k_ in range(4) for at, value in HEALTH]
    guard += [(a4 + 0x1758 + 0xA8 * k_ + at, b"\0") for k_ in range(4) for at in (0x9A, 0x97)]

    def thing(i): return a4 - 0x6E7A + 20 * i
    def word(at): return int.from_bytes(read(at, 2), "big")

    def protect():
        for at, value in guard:
            write(at, value)

    def draw():
        """Was der Zeichner +0x2D46 am Spielzustand aendert: Wasser und Farbreihe. Der Pruefspieler zeichnet vor solchen Klicks."""
        number, x, y = word(a4 + 0x1E5C), word(a4 + 0x1742), word(a4 + 0x1740)
        water = read(a4 - 0x37CA + 4 * (64 * y + x), 1)[0] >> 7
        if water != word(a4 + 0x1E60) and number != 3:
            write(a4 + 0x1E60, water.to_bytes(2, "big"))
            write(a4 + 0x1E62, b"\0\4" if water else bytes(read(a4 - 0x7C60 + 2 * (number - 1), 2)))

    def call(offset, stack=b""):
        o.call(offset, stack, limit=8_000_000)
        write(a4 + 0x1A28, bytes(16)), write(a4 + 0x1EDA, bytes(4))
        disk.open_files.clear(), o.calls.clear()

    for number, (code, a, b, c) in enumerate(moves):
        try:
            if code == "T":
                for _ in range(a):
                    protect(), call(0x8B2)
            elif code == "S":
                call(0x16CC4, struct.pack(">h", a))
            elif code == "D":
                call(0x1702A, struct.pack(">h", a))
            elif code == "C":
                if not 0x65 <= a <= 0x68:
                    draw()
                write(a4 + 0x1EB4, struct.pack(">HH", a, 0))
                call(0xDC70)
                write(a4 + 0x1EB4, b"\0\0")
            elif code == "H":
                write(a4 + 0x1A22, a.to_bytes(2, "big"))
            elif code == "M":
                write(thing(a) + 8, b"\0\0")
                call(0x7ED0, struct.pack(">Hhhh", a, b, c, 0))
            elif code == "Z":
                call(0x4C46, struct.pack(">h", a))
            elif code == "R":
                call(0xFE, struct.pack(">HHH", a, b, c)), call(0x46, struct.pack(">H", a))
            elif code == "L":
                call(0xCF34, struct.pack(">hhBx", b, c, 0x21))
                write(thing(a) + 7, b"\0")
            elif code == "E":  # Schutz, Bannkreis, Tor, Verbannung des Endgegners
                call((0x78DA, 0x79C2, 0x7B2E, 0x7C40)[a])
            elif code == "V":
                call(0x46, struct.pack(">H", a))
            elif code == "O":
                inside = word(thing(a) + 12)
                while inside:
                    following = word(thing(inside) + 18)
                    write(thing(inside) + 18, b"\0\0")
                    inside = following
                write(thing(a) + 12, b"\0\0")
            else:
                raise RuntimeError(f"unbekannter Zug {code}")
        except Exception as e:  # noqa: BLE001
            return k, f"Zug {number} ({code} {a} {b} {c}): {e}", o.ghosts
        protect()
    want, want_rng, want_maps = load(path, last)
    got = bytes(read(o.s2, SIZE))
    wrong = [i - 0x7FFE for i in range(SIZE) if got[i] != want[i] and not any(i - 0x7FFE in r for r in SKIP)] if got != want else []
    note = []
    if wrong:
        note.append(f"{len(wrong)} Bytes anders: " + " ".join(f"{'-' if w < 0 else ''}{abs(w):#x}:{got[w + 0x7FFE]:02x}/{want[w + 0x7FFE]:02x}" for w in wrong[:12]))
    if bytes(read(O.S1 + O.RNG_STATE, 6)) != want_rng:
        note.append("Zufall anders")
    if bytes(disk.files["TempDungeons"]) != want_maps:
        note.append("abgelegte Karten anders")
    return k, "; ".join(note), o.ghosts


def main():
    args = sys.argv[1:]
    every = int(args[args.index("--every") + 1]) if "--every" in args else 5000
    only = {int(a) for a in args[args.index("--only") + 1:]} if "--only" in args else None
    moves = [(p[0], int(p[1]), int(p[2]), int(p[3])) for p in (line.split() for line in Path(args[0]).read_text().splitlines())]
    where = states(args[1])
    jobs = [(k, moves[k * every:(k + 1) * every], args[1], where[k], where[k + 1]) for k in range(len(where) - 1) if only is None or k in only]
    good, ghosts = 0, 0
    with ProcessPoolExecutor(max_workers=min(max(1, (os.cpu_count() or 2) * 2 // 3), len(jobs))) as pool:
        for k, note, seen in pool.map(segment, jobs):
            good += not note
            ghosts += seen
            if note:
                print(f"Abschnitt {k} ab Zug {k * every}: {note}", flush=True)
    kinds = Counter(m[0] for k, m_, *_ in jobs for m in m_)
    print(f"{good} von {len(jobs)} Abschnitten gleich, {sum(kinds.values())} Zuege {dict(kinds)}, abgesicherte Nester {ghosts}")
    return good != len(jobs)


if __name__ == "__main__":
    sys.exit(main())
