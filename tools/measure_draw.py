"""Misst im Original (WinUAE, A500), wie lange das Zeichnen der Ansicht dauert, und vergleicht mit dem Aufwand, den der Port zaehlt.

Aufruf: python tools/measure_draw.py messen <Karte,x,y,Richtung> [Anzahl]   (etwa 3 Minuten; mehrere gleichzeitig mit BC_SLOT=1, 2 ...)
        python tools/measure_draw.py wege <Karte,x,y,Richtung> [Anzahl]     (ebenso fuer die Wegsuche der Monster)
        python tools/measure_draw.py rechnen                               (Gewichte fuer src/core/pace.h aus allen Messungen)
Anstelle des Spieltakts laeuft im Speicher des emulierten Amiga eine kleine Schleife: Sie ruft eine Originalroutine N-mal auf und liest an
$150(A5) ab, wie viele Bilder zu 20 ms dabei vergangen sind. bc_draw_work zeichnet denselben Speicherstand im Port und zaehlt mit.
"""
import json
import random
import struct
import subprocess
import sys
import time

import numpy as np

from compare_game import Game
from measure_tick import disk_with
from winuae import OUT, ROOT

STORE = ROOT / "re" / "captures" / "takt"
STUB, FLAG, LEFT, RESULT = 0x5F0000, 0x5F0100, 0x5F0104, 0x5F0108  # oberes Ende des Zusatzspeichers
VIEW, FLIP = 0x2D46, 0x203A0
OTHERS = {"kopie_ansicht": 0x249DA, "kopie_rechts": 0x24A1A, "kopie_unten": 0x24A34}
A4, SIZE, CELLS, OBJECTS = 0x7FFE, 40808, -0x37CA, -0x6E7A
STEPS = ((0, 1), (1, 0), (0, -1), (-1, 0))
NAMES = ("Bilder", "Woerter", "Kopien", "Woerter", "gespiegelt", "umgefaerbt", "Zeilen")


class Bench(Game):
    def poke(self, address, data):
        words = " ".join(f"{w:04x}.w" for w in struct.unpack(f">{len(data) // 2}H", data))
        self.send(f"DBG W {address:x} {words}")

    def install(self):
        assert not any(self.memory(STUB, 0x200)), "Speicher am oberen Ende ist belegt"
        long = lambda v: struct.pack(">I", v)
        timer = long(self.a5 + 0x150)
        stub = (b"\x48\xe7\xff\xfe" + b"\x4a\xb9" + long(FLAG) + b"\x67\xf8" + b"\x23\xf9" + long(FLAG) + long(LEFT) + b"\x13\xfc\x00\x7f" + timer
                + b"\x3f\x3c\x00\x01\x4e\xb9" + long(self.code + VIEW) + b"\x54\x4f\x53\xb9" + long(LEFT) + b"\x66\xec"
                + b"\x70\x00\x10\x39" + timer + b"\x23\xc0" + long(RESULT) + b"\x42\xb9" + long(FLAG))
        self.target = STUB + stub.index(b"\x3f\x3c\x00\x01\x4e\xb9") + 6
        stub += b"\x60" + bytes([(4 - len(stub) - 2) & 0xFF])
        self.poke(STUB, stub)
        assert self.memory(STUB, len(stub)) == stub
        self.poke(self.code + 0x8B2, b"\x4e\xf9" + long(STUB))
        time.sleep(1)

    def measure(self, routine, times):
        """Millisekunden je Aufruf."""
        self.poke(self.target, struct.pack(">I", self.code + routine))
        return self.run(times)

    def run(self, times):
        self.poke(FLAG, struct.pack(">I", times))
        for _ in range(400):
            time.sleep(0.03)
            if self.long(FLAG) == 0:
                left = self.long(RESULT)
                if left == 0:
                    return float("nan")  # zu lange gemessen
                return 20 * (127 - left) / times
        raise RuntimeError("Die Messung endet nicht")

    def view(self): return self.measure(VIEW, max(2, min(10, int(2000 / self.measure(VIEW, 2)))))  # hoechstens 127 Bilder

    def search(self, monster, x, y, to_x, to_y):
        """Wegsuche S1+0x866C(monster, x, y, nach x, nach y) statt der Ansicht: 5 Woerter auf den Stapel."""
        long = lambda v: struct.pack(">I", v)
        push = b"".join(b"\x3f\x3c" + struct.pack(">H", v) for v in (to_y, to_x, y, x, monster))
        call = push + b"\x4e\xb9" + long(self.code + 0x866C) + b"\x4f\xef\x00\x0a\x4e\x75"
        self.poke(STUB + 0x120, call)
        self.poke(self.target, long(STUB + 0x120))
        return self.run(max(2, min(50, int(1600 / max(20, self.run(2))))))

    def variables(self): return self.memory(self.a4 - A4, SIZE)


def scenes(data, number):
    """Orte im Dungeon: die Haelfte vor Monstern, die anderen beliebig. Dazu das Monster davor, wenn es eins gibt."""
    word = lambda at: struct.unpack_from(">H", data, A4 + at)[0]
    cell = lambda x, y: struct.unpack_from(">I", data, A4 + CELLS + 256 * y + 4 * x)[0] if 0 <= x < 64 and 0 <= y < 64 else 0x10000000
    free = lambda x, y: cell(x, y) >> 28 & 0xB == 0
    level = lambda x, y: cell(x, y) >> 16 & 15
    near, far = [], []
    for y in range(2, 62):
        for x in range(2, 62):
            if not free(x, y) or cell(x, y) & 0xFFF:
                continue
            for f, (dx, dy) in enumerate(STEPS):
                if cell(x + dx, y + dy) >> 28 & 1 or level(x + dx, y + dy) != level(x, y):
                    continue
                far.append(((x, y, f), 0))
                for n in (1, 2):
                    thing = cell(x + n * dx, y + n * dy) & 0xFFF
                    if thing and word(OBJECTS + 20 * thing) & 0x8000:
                        near.append(((x, y, f), thing))
                        break
    rnd = random.Random(number)
    rnd.shuffle(near), rnd.shuffle(far)
    return near[:number // 2] + far[:number - min(len(near), number // 2)]


def work(data, mirrored, places):
    path = OUT / "variablen.bin"
    path.write_bytes(data)
    out = subprocess.run([ROOT / "build" / "release" / "bc_draw_work.exe", ROOT / "original" / "amiga", path, str(int(mirrored)),
                          *(f"{x},{y},{f}" for x, y, f in places)], check=True, capture_output=True, text=True).stdout
    return [list(map(int, line.split())) for line in out.splitlines()]


def measure(place, number):
    disk = disk_with(ROOT / "re" / "captures" / "saves", place)
    STORE.mkdir(parents=True, exist_ok=True)
    rows = []
    with Bench("A", save_disk=disk) as game:
        game.install()
        card = int(place.split(",")[0])
        others = {name: game.measure(at, 40) for name, at in OTHERS.items()}
        data = bytearray(game.variables())
        for dead in (False, True):
            chosen = scenes(data, number) if not dead else [s for s in scenes(data, number) if s[1]][:4]
            for _, thing in chosen if dead else ():
                at = OBJECTS + 20 * thing + 8  # Lebenspunkte: 0 = tot, wird umgefaerbt
                game.poke(game.a4 + at, b"\0\0")
                data[A4 + at:A4 + at + 2] = b"\0\0"
            flags = game.memory(game.a5 + 0x48E, 2)
            mirrored = not flags[1] & 4  # beide Seiten messen: Tote (und bei ungerader Anzahl alle) gespiegelt
            if number % 2 == 0 and not dead:
                mirrored = not mirrored
            if mirrored != bool(flags[1] & 4):
                game.poke(game.a5 + 0x48E, bytes([flags[0], flags[1] ^ 4]))
            for (x, y, f), costs in zip((s[0] for s in chosen), work(data, mirrored, [s[0] for s in chosen])):
                game.poke(game.a4 + 0x1740, struct.pack(">HHH", y, x, f))
                rows.append({"karte": card, "ort": [x, y, f], "gespiegelt": mirrored, "aufwand": costs, "ms": game.view()})
    (STORE / f"zeichnen_{place.replace(',', '_')}.json").write_text(json.dumps({"andere": others, "ansichten": rows}, indent=1))
    print(place, others, len(rows), "Ansichten,", f"{min(r['ms'] for r in rows):.0f} bis {max(r['ms'] for r in rows):.0f} ms")


def paths(place, number):
    """Wegsuchen: Dauer je Aufruf gegen die Zahl der Felder, die der Port dabei ansieht."""
    disk = disk_with(ROOT / "re" / "captures" / "saves", place)
    with Bench("A", save_disk=disk) as game:
        game.install()
        data = game.variables()
        (OUT / "variablen.bin").write_bytes(data)
        word = lambda at: struct.unpack_from(">H", data, A4 + at)[0]
        found = []
        for y in range(1, 63):
            for x in range(1, 63):
                thing = struct.unpack_from(">I", data, A4 + CELLS + 256 * y + 4 * x)[0] & 0xFFF
                if thing and word(OBJECTS + 20 * thing) & 0x8000:
                    found.append((thing, x, y))
        rnd = random.Random(1)
        jobs = []
        for _ in range(number):
            thing, x, y = rnd.choice(found)
            reach = rnd.choice((1, 2, 3, 5, 8, 12))
            jobs.append((thing, x, y, max(0, min(63, x + rnd.randint(-reach, reach))), max(0, min(63, y + rnd.randint(-reach, reach)))))
        out = subprocess.run([ROOT / "build" / "release" / "bc_draw_work.exe", ROOT / "original" / "amiga", OUT / "variablen.bin", "weg",
                              *(",".join(map(str, j)) for j in jobs)], check=True, capture_output=True, text=True).stdout
        rows = [[1, *map(int, line.split()), game.search(*job)] for line, job in zip(out.splitlines(), jobs)]
        rows = [r for r in rows if r[3] == r[3]]
    STORE.mkdir(parents=True, exist_ok=True)
    (STORE / f"wege_{place.replace(',', '_')}.json").write_text(json.dumps(rows))
    for row in rows:
        print(row)
    a = np.array(rows, float)
    x = np.linalg.lstsq(a[:, :3], a[:, 3], rcond=None)[0]
    off = a[:, :3] @ x - a[:, 3]
    print(f"Suche {1000 * x[0]:.0f}, Feld {1000 * x[1]:.0f}, Nachbar {1000 * x[2]:.0f} us; Fehler im Mittel {np.abs(off).mean():.1f}, hoechstens {np.abs(off).max():.1f} ms")


def fit():
    files = [json.loads(p.read_text()) for p in sorted(STORE.glob("zeichnen_*.json"))]
    rows = [r for one in files for r in one["ansichten"]]
    # Volle Kopien lassen sich einzeln messen: 26 x 140, 14 x 144 und 40 x 58 Bytes in 6 Ebenen
    words = np.array([3 * 26 * 140, 3 * 14 * 144, 3 * 40 * 58])
    copy = np.mean([np.array(list(one["andere"].values())) / words for one in files])
    a = np.array([[1, *r["aufwand"]] for r in rows], float)
    ms = np.array([r["ms"] for r in rows])
    free = list(range(8))
    cards = np.array([r["karte"] for r in rows])
    # Jede Karte aus den Messungen der anderen vorhersagen
    for card in sorted(set(cards)):
        x = np.linalg.lstsq(a[cards != card][:, free], ms[cards != card], rcond=None)[0]
        off = (a[:, free] @ x - ms)[cards == card]
        print(f"Karte {card:2} vorhergesagt: {len(off)} Ansichten, Mittel {ms[cards == card].mean():.1f} ms, Fehler im Mittel {np.abs(off).mean():.1f}, hoechstens {np.abs(off).max():.1f} ms")
    x = np.linalg.lstsq(a[:, free], ms, rcond=None)[0]
    off = a[:, free] @ x - ms
    print(f"alle {len(rows)}: Fehler im Mittel {np.abs(off).mean():.1f}, hoechstens {np.abs(off).max():.1f} ms; Bildflaechen {1000 * copy:.3f} us je Wort")
    print(", ".join(f"{(('Grund',) + NAMES)[i]} {1000 * v:.2f}" for i, v in zip(free, x)), "us")
    for flag in (False, True):
        some = np.array([r["gespiegelt"] == flag for r in rows])
        print("  gespiegelt" if flag else "  gerade", some.sum(), f"{np.abs(off[some]).mean():.1f} ms" if some.any() else "")
    for r, e in sorted(zip(rows, off), key=lambda p: -abs(p[1]))[:6]:
        print("   ", r["karte"], r["ort"], r["aufwand"], f"{r['ms']:.1f} ms, Fehler {e:+.1f}")


if __name__ == "__main__":
    fit() if sys.argv[1] == "rechnen" else (paths if sys.argv[1] == "wege" else measure)(sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 24)
