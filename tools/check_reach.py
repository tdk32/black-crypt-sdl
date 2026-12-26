"""Sucht vom Startfeld aus alle erreichbaren Felder auf allen Karten (Tueren offen, Saeulen weg, Gruben offen) und meldet, wo
eine Karte nach aussen offen ist. Nur Laufen, Treppen, Gruben, Teleporter und versetzende Aktionen; Raetsel gelten als geloest."""
import struct
from collections import deque
from pathlib import Path

from render_maps import ROOT, Map

START = (1, 8, 21)
STEP = ((0, 1), (1, 0), (0, -1), (-1, 0))  # Nord, Ost, Sued, West; Zeile 0 liegt im Sueden


class Level(Map):
    """Wie Map, dazu die Aktionen, die Wege oeffnen."""
    def __init__(self, data, start, end):
        self.moves, self.open = [], set()  # versetzende Aktionen, Wandseiten, die verschwinden koennen
        super().__init__(data, start, end)

    def chain(self, u):
        word = lambda r, o: r[o] << 8 | r[o + 1]
        while u:
            r = self.take(20)
            monster = bool(r[0] & 0x80)
            if monster:
                self.take(20)
            self.objects.append(r)
            if monster:
                self.chain(word(r, 10))
            elif r[5] in (0x13, 0x23):
                self.chain(word(r, 12))
            elif r[5] in (0x0F, 0x16, 0x1D, 0x1E, 0x1F, 0x21) and r[13]:
                while True:
                    a = self.take(8)
                    if a[0] in (0x15, 0x1E):
                        self.moves.append((a[6] if a[0] == 0x15 else 0, a[2], a[3]))
                    if a[0] in (0x0F, 0x11):
                        self.open.add((a[2], a[3], a[6] & 63))
                    if a[7] in (0, r[13]):
                        break
            u = word(r, 18)


def search():
    """Karten 1 bis 13 (ab Stelle 1), erreichte (Karte, x, y), je Karte erreichte Felder ausserhalb."""
    data = (ROOT / "original" / "amiga" / "bcdfs").read_bytes()
    starts = list(struct.unpack(">13I", data[:52])) + [len(data) - 52]
    levels = [None] + [Level(data, starts[i], starts[i + 1] + 52) for i in range(13)]
    seen, queue, outside = {START}, deque([START]), {}
    while queue:
        m, x, y = place = queue.popleft()
        level = levels[m]
        square = level.squares.get((x, y))
        if square is None:
            outside.setdefault(m, []).append((x, y))
            continue
        reach = [(m, x + dx, y + dy) for side, (dx, dy) in enumerate(STEP) if not square[2] >> side & 1 or (x, y, side) in level.open]
        if square[3]:
            keys = sorted(level.first.items(), key=lambda k: k[1])
            begin = level.first[x, y]
            finish = min((v for _, v in keys if v > begin), default=len(level.objects))
            for r in level.objects[begin:finish]:
                if r[0] & 0x80 or r[5] not in (0x12, 0x14):
                    continue
                kind, to = r[16] << 8 | r[17], (r[12] << 8 | r[13], r[14] << 8 | r[15])
                if r[5] == 0x14 and kind == 1 or kind == 4:
                    continue
                reach.append((r[7] if r[5] == 0x12 and kind in (2, 3) and r[7] else m, *to))
        for target in reach:
            if target not in seen:
                seen.add(target), queue.append(target)
        if not getattr(level, "entered", False):  # versetzende Aktionen gelten, sobald man auf der Karte ist
            level.entered = True
            for to, tx, ty in level.moves:
                target = (to or m, tx, ty)
                if target not in seen:
                    seen.add(target), queue.append(target)
    return levels, seen, outside


def main():
    levels, seen, outside = search()
    for m in range(1, 14):
        free = {k for k, v in levels[m].squares.items() if not v[0] & 1}
        got = {(x, y) for n, x, y in seen if n == m}
        print(f"Karte {m:2}: {len(got & free):4} von {len(free):4} Feldern erreichbar, nach aussen offen: {sorted(outside.get(m, []))[:6]}")


if __name__ == "__main__":
    main()
