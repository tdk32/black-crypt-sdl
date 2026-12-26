"""Legt ein Programm des Spiels (BlackCrypt, bcdfp, bcdfq, bcdfu) so ab wie unpack_bcdft.py den Spielcode:
Code nach re/ghidra/<Name>_s1.bin (Basis 0x80058), Daten samt leerem Speicher direkt dahinter (4 Bytes Abstand)
nach <Name>_s2.bin, Verweise schon eingesetzt. Danach: python tools/decompile_bcdft.py <Name>

Aufruf: python tools/load_hunks.py BlackCrypt bcdfp
"""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
S1_BASE = 0x80058


def load(data):
    """Ergebnis: Code und Daten als Bytes. Hunk 0 ist der Code, alle anderen liegen hintereinander."""
    at = 0

    def long():
        nonlocal at
        if at + 4 > len(data):
            raise ValueError("Datei zu kurz")
        at += 4
        return struct.unpack_from(">I", data, at - 4)[0]

    if long() != 0x3F3 or long() != 0:
        raise ValueError("kein ausfuehrbares Programm")
    count = long()
    at += 8
    hunks = [bytearray((long() & 0x3FFFFFFF) * 4) for _ in range(count)]
    bases = [S1_BASE]
    for i, hunk in enumerate(hunks[:-1]):
        bases.append(bases[-1] + len(hunk) + (4 if i == 0 else 0))
    index = 0
    while index < count:
        kind = long() & 0x3FFFFFFF
        if kind in (0x3E9, 0x3EA):  # Code, Daten
            size = long() * 4
            if size > len(hunks[index]) or at + size > len(data):
                raise ValueError("Hunk zu gross")
            hunks[index][:size] = data[at:at + size]
            at += size
        elif kind == 0x3EB:  # leerer Speicher
            long()
        elif kind == 0x3EC:  # Verweise
            while number := long():
                target = long()
                for _ in range(number):
                    where = long()
                    value = struct.unpack_from(">I", hunks[index], where)[0]
                    struct.pack_into(">I", hunks[index], where, value + bases[target])
        elif kind == 0x3F2:  # Ende
            index += 1
        else:
            raise ValueError(f"unbekannter Abschnitt {kind:#x}")
    return bytes(hunks[0]), b"".join(hunks[1:])


def main():
    for name in sys.argv[1:]:
        code, rest = load((ROOT / "original" / "amiga" / name).read_bytes())
        for part, content in (("s1", code), ("s2", rest)):
            path = ROOT / "re" / "ghidra" / f"{name}_{part}.bin"
            path.write_bytes(content)
            print(path.name, len(content), "Bytes")


if __name__ == "__main__":
    main()
