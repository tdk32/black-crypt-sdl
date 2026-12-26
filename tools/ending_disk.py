"""Kopie der ersten Diskette, auf der das Hauptprogramm statt des Intros (bcdfq) den Abspann (bcdfu von GAMEDISK2) startet.

Geaendert werden nur zwei Sprungweiten in BlackCrypt: S1+0x80 und +0x84 laden die Zeiger auf "bcdfu" und "GAMEDISK2:".
"""
from adf_extract import Adf
from compare_game import put_file
from winuae import ROOT

CODE = (ROOT / "re" / "ghidra" / "BlackCrypt_s1.bin").read_bytes()


def ending_disk():
    disk = bytearray((ROOT / "original" / "adf" / "Black Crypt 1 of 3.adf").read_bytes())
    program = bytearray((ROOT / "original" / "amiga" / "BlackCrypt").read_bytes())
    start = program.find(CODE[0x80:0x90])
    assert start >= 0 and program.count(CODE[0x80:0x90]) == 1
    for at, name in ((0x80, b"bcdfu\0"), (0x84, b"GAMEDISK2:\0")):
        assert CODE[at:at + 2] == b"\x48\x7A"  # pea d16(PC)
        program[start + at - 0x80 + 2:start + at - 0x80 + 4] = (CODE.index(name) - at - 2).to_bytes(2, "big")
    put_file(disk, "BlackCrypt", bytes(program))
    check = Adf(bytes(disk))
    assert check.read(next(n for path, n in check.walk() if path == ("BlackCrypt",))) == program
    return bytes(disk)
