"""Orakel: fuehrt Routinen des Originals im 68000-Emulator aus und haelt fest, welche Bytes sie aendern.

`python tools/oracle.py` schreibt die Pruefvorgaben fuer bc_oracle_tests nach
re/captures/oracle/ (nicht versioniert). Vorher: python tools/unpack_bcdft.py

Noch nicht nachgebaute Unterroutinen (OPEN) werden abgefangen: Sie kehren sofort zurueck, und nur ihr
Aufruf mit Argumenten wird festgehalten.

Dateiformat (Big-Endian): "BCO3", dann Schritte bis Dateiende:
  u8 Routine, u8 Anzahl Argumente, je u32; u8 Ergebnis vorhanden, u32 Ergebnis;
  u32 Laenge und Bytes der Eingabedatei; u32 Laenge und Bytes der erwarteten Ausgabedatei;
  u16 Anzahl geaenderter Bytes, je u16 Index im Variablenbereich und u8 neuer Wert;
  u16 Anzahl Aufrufe offener Routinen, je u32 Offset, u8 Anzahl Argumente, je i32.
Routine 0 setzt nur die Bytes (Ausgangslage), ohne etwas auszufuehren.
"""
import itertools
import os
import random
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from unicorn import UC_ARCH_M68K, UC_HOOK_CODE, UC_HOOK_MEM_WRITE, UC_MODE_BIG_ENDIAN, Uc, UcError
from unicorn.m68k_const import (UC_CPU_M68K_M68000, UC_M68K_REG_A0, UC_M68K_REG_A1, UC_M68K_REG_A4, UC_M68K_REG_A5, UC_M68K_REG_A6, UC_M68K_REG_A7, UC_M68K_REG_D0,
                                UC_M68K_REG_D1, UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D6, UC_M68K_REG_PC)

ROOT = Path(__file__).resolve().parent.parent
PICTURES = "BC_PICTURES" in os.environ  # zur Fehlersuche: Bilder des Originals mit in die Vorgaben schreiben
ORACLE = ROOT / "re" / "captures" / "oracle"
S1 = 0x80058
STACK, END = 0x1F0000, 0x1000
WITHOUT_ENDING = bytes.fromhex("4fef000860000074")  # lea 8(a7),a7 und bra an +0x7E46: nach dem Sieg nicht fuer den Abspann speichern
ANSWERS = 0x1FF000  # vorgegebene Antworten auf die Fragen der Zauber
CLEAN_UP = 0x1FE000
RNG_STATE = 0x26882

# Offene Routinen und ihre Argumente. Auf dem Stapel: w Wort, s Wort mit Vorzeichen, b Byte (belegt ein
# Wort), p Zeiger relativ zu A4, c Zeiger relativ zu S1, t Text (als CRC). In Registern: 0 1 2 = D0..D2 als Wort, L = D1 lang, T = Text aus A0.
OPEN = {
    0x4AE: "wwww", 0x2D46: "w", 0x3EBE: "www", 0x3FF2: "www",
    0xFD40: "ww", 0x148C8: "ww", 0x14DAC: "ww", 0x15102: "w", 0x152D8: "", 0x154C2: "w", 0x15D82: "w",
    0x15F4C: "", 0x170A8: "ww", 0x1A68A: "", 0x1DD16: "0", 0x1E02C: "0", 0x1EEB8: "0", 0x1F354: "T", 0x1F3A8: "tww",
    0x1FAC4: "0", 0x1FB1A: "0", 0x1FBA0: "01", 0x1FF90: "", 0x20110: "pwww", 0x203A0: "", 0x205D4: "www", 0x20674: "wwww", 0x2062C: "www", 0x214B4: "wwwww", 0x21E7E: "0",
    0x219B6: "012", 0x21A78: "012", 0x220F0: "wwwww", 0x227DA: "wwww", 0x233B6: "01", 0x26CEE: "www", 0x26E44: "www",
    0x230A0: "0", 0x231FC: "0", 0x237CE: "", 0x237E0: "0", 0x23958: "0", 0x23AC0: "", 0x23B28: "", 0x23CF4: "01", 0x23E9C: "01",
    0x2482A: "012", 0x249DA: "", 0x24A1A: "", 0x24A34: "", 0x255DA: "wwwww", 0x262C2: "0", 0x262CC: "0", 0x2658C: "", 0x26936: "01", 0x26BA0: "", 0x26C42: "",
    0x26900: "0", 0x26BCC: "", 0x27B92: "", 0x28012: "0L",
}
# Reine Anzeige, Farben und Zeitgeber ohne Spielzustand: fallen weg und werden nicht festgehalten.
QUIET = (0xFDD8, 0x1DED0, 0x1F462, 0x1F7F0, 0x1F82A, 0x1F8D6, 0x1FE12, 0x1FEC6, 0x1FEDC, 0x1FF7A, 0x20010, 0x20082, 0x203FC,
         0x214E2, 0x21F8, 0x233CC, 0x234BA, 0x234C8, 0x23504, 0x2362C, 0x23736, 0x2376C, 0x24092, 0x25488, 0x268E8)

# Beim Klickvergleich (click_steps) laeuft fast alles echt; das hier bleibt offen oder wartet auf den Bildschirm.
CLICK_OPEN = {k: OPEN[k] for k in (0x4AE, 0x1E02C, 0x1F354, 0x1F3A8, 0x26CEE, 0x26E44,
                                   0x1FF90, 0x255DA, 0x26900)}
CLICK_QUIET = (0x1DED0, 0x1DF7A, 0x1F7F0, 0x1F82A, 0x1F8D6, 0x1FE12, 0x1FEC6, 0x1FEDC, 0x1FF7A, 0x203FC, 0x21F8, 0x268E8, 0x26936)


class Oracle:
    def __init__(self):
        code = (ROOT / "re" / "ghidra" / "bcdft_s1.bin").read_bytes()
        data = (ROOT / "re" / "ghidra" / "bcdft_s2.bin").read_bytes()
        self.s2, self.size = S1 + len(code) + 4, len(data)
        self.a4 = self.s2 + 0x7FFE
        self.uc = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        self.uc.ctl_set_cpu_model(UC_CPU_M68K_M68000)
        self.uc.mem_map(0, 0x200000)
        self.uc.mem_write(S1, code)
        self.uc.mem_write(self.s2, bytes(self.size))
        self.last = np.zeros(self.size, np.uint8)
        self.ghosts = 0  # wie oft das Original "Monster 0" geweckt haette
        self.uc.hook_add(UC_HOOK_CODE, self._no_ghost, None, S1 + 0xB9D2, S1 + 0xB9D2)
        # Zweite Abweichung: Beim Zerquetschen (S1+0xC4D8) gibt das Original den Datensatz des Monsters frei, laesst aber dessen
        # Ereignisse stehen. Hier vorher S1+0xB25A rufen, wie es beim gewoehnlichen Tod geschieht.
        self.uc.mem_write(CLEAN_UP, b"\x3f\x2f\x00\x04\x4e\xb9" + (S1 + 0xB25A).to_bytes(4, "big") + b"\x54\x8f\x4e\xf9" + (S1 + 0x46).to_bytes(4, "big"))
        self.uc.mem_write(S1 + 0xC4DA, CLEAN_UP.to_bytes(4, "big"))
        self.initial, self.calls, self.on_call, self.inside, self.on_return = data, [], {}, 0, None

    def _no_ghost(self, uc, address, size, what):
        """Erste Abweichung vom Original: Ein Nest, dessen Feld besetzt ist, weckt kein "Monster 0" (D2 = 0). Das Original
        prueft das nicht und haengt sich deshalb kurz darauf auf (re/notes/durchspielen.md). Hinter die Stelle springen."""
        if uc.reg_read(UC_M68K_REG_D2) & 0xFFFF == 0:
            self.ghosts += 1
            uc.reg_write(UC_M68K_REG_PC, S1 + 0xBA7C)

    def open_routines(self, table, real=()):
        """Diese Routinen durch RTS ersetzen und ihre Aufrufe mitschreiben; real laeuft trotzdem, aber ohne
        die Aufrufe darin mitzuschreiben."""
        self.real, self.inside = real, 0
        code = bytes(self.uc.mem_read(S1, self.s2 - S1))
        for at in range(0, len(code) - 6, 2):  # hinter jedem jsr/bsr zu einer echten Routine wieder mitschreiben
            op, word = int.from_bytes(code[at:at + 2], "big"), int.from_bytes(code[at + 2:at + 4], "big", signed=True)
            if op in (0x4EBA, 0x6100) and at + 2 + word in real:
                after = at + 4
            elif op == 0x4EB9 and int.from_bytes(code[at + 2:at + 6], "big") - S1 in real:
                after = at + 6
            else:
                continue
            self.uc.hook_add(UC_HOOK_CODE, self._returned, None, S1 + after, S1 + after)
        for offset, spec in table.items():
            if offset not in real:
                self.uc.mem_write(S1 + offset, b"\x4e\x75")
            self.uc.hook_add(UC_HOOK_CODE, self._called, (offset, spec), S1 + offset, S1 + offset)

    def text(self, at):
        """CRC eines Textes, der mit 0 endet, als i32"""
        return (zlib.crc32(bytes(self.uc.mem_read(at, 200)).split(b"\0")[0]) + 2**31) % 2**32 - 2**31

    def _called(self, uc, address, size, what):
        offset, spec = what
        if self.inside:
            return
        stack = uc.reg_read(UC_M68K_REG_A7)
        # Der Zeichner +0x2D46 schaltet auf Wasserfeldern Farbreihe und Raster um. Im Port ist das Teil von draw_view.
        if offset in (0x26900, 0x1EEB8) and 0x2D46 <= int.from_bytes(uc.mem_read(stack, 4), "big") - S1 < 0x3620:
            return
        self.inside = stack if offset in self.real else 0
        at, args, kind_ = stack + 4, [], spec[:1]
        for kind in spec:
            if kind in "wsbpct":
                raw = bytes(uc.mem_read(at, 4 if kind in "pct" else 2))
                at += len(raw)
                args.append(self.text(int.from_bytes(raw, "big")) if kind == "t" else raw[0] if kind == "b" else int.from_bytes(raw, "big", signed=kind == "s")
                            - {"p": self.a4, "c": S1}.get(kind, 0))
                buffer = int.from_bytes(uc.mem_read(self.a4 + 0x1E7C, 4), "big")
                if kind == "p" and (STACK - 0x1000 < args[-1] + self.a4 <= STACK or args[-1] + self.a4 == buffer):  # Zahl als Text auf dem Stapel
                    args[-1] = 0x1A8C
            elif kind == "T":
                args.append(self.text(uc.reg_read(UC_M68K_REG_A0)))
            elif kind in "012":
                args.append(uc.reg_read((UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_D2)[int(kind)]) & 0xFFFF)
            else:
                args.append((uc.reg_read(UC_M68K_REG_D1) + 2**31) % 2**32 - 2**31)
        if "BC_TRACE" in os.environ and kind_ == "T":
            print(bytes(uc.mem_read(uc.reg_read(UC_M68K_REG_A0), 200)).split(b"\0")[0], flush=True)
        self.calls.append((offset, args))
        if offset in self.on_call:
            self.on_call[offset]()

    def _returned(self, uc, address, size, what):
        if self.inside and uc.reg_read(UC_M68K_REG_A7) > self.inside:
            if self.on_return:
                self.on_return(self.calls[-1][0])
            self.inside = 0

    def call(self, offset, stack=b"", d0=0, limit=2_000_000):
        """stack: Argumente so, wie sie ab 8(A5) liegen. Rueckgabe: D0."""
        self.inside = 0
        self.uc.mem_write(STACK, END.to_bytes(4, "big") + stack)
        self.uc.reg_write(UC_M68K_REG_A7, STACK)
        self.uc.reg_write(UC_M68K_REG_A4, self.a4)
        self.uc.reg_write(UC_M68K_REG_D0, d0)
        self.uc.emu_start(S1 + offset, END, count=limit)
        if self.uc.reg_read(UC_M68K_REG_PC) != END:
            raise RuntimeError(f"S1+{offset:#x} kehrt nicht zurueck")
        return self.uc.reg_read(UC_M68K_REG_D0)

    def poke(self, a4_offset, data):
        self.uc.mem_write(self.a4 + a4_offset, bytes(data))

    def changes(self):
        now = np.frombuffer(bytes(self.uc.mem_read(self.s2, self.size)), np.uint8)
        found = [(int(i), int(now[i])) for i in np.flatnonzero(now != self.last)]
        self.last = now
        return found


class Script:
    def __init__(self, oracle):
        self.oracle, self.out, self.steps = oracle, bytearray(b"BCO3"), 0

    def step(self, routine, args=(), result=None, given=b"", wanted=b""):
        changed = self.oracle.changes()
        self.out += struct.pack(">BB", routine, len(args)) + b"".join(struct.pack(">I", a) for a in args)
        self.out += struct.pack(">BI", result is not None, result or 0)
        self.out += struct.pack(">I", len(given)) + given + struct.pack(">I", len(wanted)) + wanted
        self.out += struct.pack(">H", len(changed))
        self.out += b"".join(struct.pack(">HB", *c) for c in changed)
        self.out += struct.pack(">H", len(self.oracle.calls))
        for offset, values in self.oracle.calls:
            self.out += struct.pack(">IB", offset, len(values)) + b"".join(struct.pack(">i", v) for v in values)
        self.oracle.calls.clear()
        self.steps += 1


def random_steps(o, s, rnd):
    for case in range(400):
        state = bytes(rnd.randrange(256) for _ in range(6))
        o.uc.mem_write(S1 + RNG_STATE, state)
        s.step(1, (int.from_bytes(state[:2], "big"), int.from_bytes(state[2:], "big")))
        if case & 1:
            time = rnd.getrandbits(32)
            o.call(0x26888, d0=time)
            s.step(2, (time,))
        for _ in range(10):
            n = rnd.choice((0, 1, 6, 20, 100, rnd.randrange(1, 0x10000)))
            wide = rnd.randrange(2)
            got = o.call(0x268CC if wide else 0x268BA, struct.pack(">H", n)) & 0xFFFF
            s.step(4 if wide else 3, (n,), got)


def event_steps(o, s, rnd):
    for case in range(60):
        # Ausgangslage: alle 150 Knoten frei, in gemischter Reihenfolge, mit altem Inhalt
        order = list(range(150))
        rnd.shuffle(order)
        nodes = bytearray(rnd.randrange(256) for _ in range(150 * 12))
        for a, b in zip(order, order[1:] + [0x96]):
            nodes[a * 12 + 9] = b
        o.poke(0x1036, nodes)
        o.poke(0x173E, bytes([order[0], 0x96]) + bytes(rnd.randrange(256) for _ in range(16)))
        s.step(0)
        used = 0
        few = case % 3 == 0  # wenige Werte: viele gleiche Faelligkeiten und Treffer
        for _ in range(170 if case % 4 else 400):
            what = rnd.random()
            if used < 150 and (what < 0.72 or case % 4 == 0):
                due = rnd.randrange(8) if few else rnd.choice((rnd.randrange(5000), rnd.getrandbits(32)))
                e = (rnd.randrange(4), due, *(rnd.randrange(3) for _ in range(4)), rnd.getrandbits(16))
                o.call(0x5EA, struct.pack(">BxIBxBxBxBxH", *e))
                s.step(5, e)
                used += 1
            elif case % 4 == 0:
                break
            elif what < 0.9:
                node = rnd.randrange(150)  # auch freie: dann passiert nichts
                o.call(0x55E, struct.pack(">Bx", node))
                s.step(6, (node,))
            else:
                e = (rnd.randrange(4), *(rnd.choice((0, 1, 2, 0xFF)) for _ in range(3)))
                o.call(0x714, struct.pack(">BxBxBxBx", *e))
                s.step(7, e)
        if case % 4 == 0:  # Liste voll: das 151. Ereignis ueberschreibt die Variablen dahinter
            e = (3, 0xFFFFFFFF, 1, 2, 3, 4, 0x1234)
            o.call(0x5EA, struct.pack(">BxIBxBxBxBxH", *e))
            s.step(5, e)
        else:  # Knoten 0x96 ("keiner") entfernen: das Original beschaedigt dabei seine Liste
            o.call(0x55E, struct.pack(">Bx", 0x96))
            s.step(6, (0x96,))


def tick_steps(o, s, rnd, cases=700, ticks=5):
    o.open_routines(OPEN)
    for offset in QUIET:
        o.uc.mem_write(S1 + offset, b"\x4e\x75")
    o.uc.mem_map(0x200000, 0x10000)  # Puffer: Text und Wegsuche
    lost = 0
    kinds = (0x01, 0x05, 0x0A, 0x0B, 0x14, 0x15, 0x16, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x28, 0x29, 0x02, 0x30)
    seen = {}

    def byte(at, v): image[0x7FFE + at] = v & 0xFF
    def word(at, v): byte(at, v >> 8), byte(at + 1, v)
    def long(at, v): word(at, v >> 16), word(at + 2, v)

    for case in range(cases):
        # Tabellen (Bereiche, Zauberseiten) aus dem Original, der Rest zufaellig, aber in sich stimmig
        image = bytearray(o.initial)
        for at, value in ((0x1E7C, 0x200000), (0x1E92, 0x201000), (0x1E96, 0x202000), (0x1E9A, 0x203000)):
            image[0x7FFE + at:0x7FFE + at + 4] = value.to_bytes(4, "big")
        for i in range(0x1758, 0x1758 + 4 * 0xA8):
            byte(i, rnd.choice((0, 0, 1, 2, 0x4A, 0x4B, 0x7F, 0x80, 0xFF, rnd.randrange(256))))
        ids = list(range(1, 700))
        rnd.shuffle(ids)
        for i in range(1, 700):
            at = -0x6E7A + 20 * i
            for k in range(18):
                byte(at + k, rnd.choice((0, 0, 1, rnd.randrange(256))))
            byte(at, rnd.choice((0, 0, 0, 0x80)))
            byte(at + 5, rnd.choice((0x10, 0x10, 0x2C, 0x11, rnd.randrange(0x2E))))  # ohne Nester, die prueft play_steps
            byte(at + 7, rnd.choice((0, 1, 1, 2, 3, 0xFE, 0xFF)))
            for k in (12, 14):
                word(at + k, rnd.choice((0, 1, 1, 1, 0x7F, 0x80, 0xFFFF)))
            word(at + 18, 0)
        free = [ids.pop() for _ in range(80)]
        for a, b in zip([0] + free, free):
            word(-0x6E7A + 20 * a + 18, b)
        squares = [(rnd.randrange(15, 49), rnd.randrange(15, 49)) for _ in range(12)]
        monsters = []
        for x, y in squares:
            chain = [ids.pop() for _ in range(rnd.randrange(5))]
            for a, b in zip(chain, chain[1:]):
                word(-0x6E7A + 20 * a + 18, b)
            for a in chain:
                if image[0x7FFE - 0x6E7A + 20 * a] & 0x80:  # Monster: gueltiger zweiter Datensatz, keine Beute
                    second = ids.pop()
                    at, body = -0x6E7A + 20 * a, -0x6E7A + 20 * second
                    word(at + 16, second), word(at + 10, 0), word(at + 14, script := rnd.randrange(12)), byte(at + 6, rnd.randrange(8))
                    word(body + 4, rnd.randrange(1, SCRIPTS[script])), byte(body + 0xA, rnd.randrange(2)), byte(body + 0xB, rnd.randrange(5))
                    byte(body + 0xC, rnd.randrange(4)), byte(body + 0xD, rnd.randrange(5))
                    monsters.append((a, x, y))
            long(-0x37CA + 4 * (y * 64 + x), rnd.getrandbits(20) << 12 | (chain[0] if chain else 0))
        for k in range(4):
            at = 0x1758 + k * 0xA8
            for i in range(18):
                word(at + 0x16 + 2 * i, item := ids.pop() if rnd.random() < 0.5 else 0)
                byte(-0x6E7A + 20 * item, 0)
            for i in range(5):
                word(at + 0x3A + 2 * i, 0)
            top = rnd.randrange(1, 200)
            word(at + 0x4E, rnd.choice((0, -5, 1, top, top - 1, rnd.randrange(1, top + 1))))
            word(at + 0x50, top)
            word(at + 0x52, rnd.choice((0, 1999, 2000, 5000, -2500, rnd.randrange(5000))))
            word(at + 0x54, rnd.choice((0, 1999, 2000, 5000, rnd.randrange(5000))))
            byte(at + 0x60, rnd.choice((1, 1, 2)))
            byte(at + 0x47, rnd.randrange(15))
            byte(at + 0x45, rnd.choice((0, 0, 1)))
        places = rnd.sample(range(4), 4)
        for i in range(0x1A00, 0x1A14):
            byte(i, 0)
        for k in range(4):
            word(0x19F8 + 2 * k, places[k])
            byte(0x1A07 + k, rnd.randrange(2))
        for i in range(60):
            word(-0x7FEC + 8 * i + 4, rnd.choice((0, 1, 2, 5, 900)))
        x, y = rnd.choice(squares)
        for at, v in ((0x1740, y), (0x1742, x), (0x1746, rnd.choice((0, 0, 1, 2))), (0x174A, rnd.choice((0, 1, 1, 2, 3, 4, 10))),
                      (0x174E, int(rnd.random() < 0.98)), (0x1754, rnd.randrange(5)), (0x1756, rnd.choice((0, 0, 1, 3))),
                      (0x1A14, rnd.randrange(4)), (0x1A16, rnd.randrange(4)), (0x1A18, rnd.randrange(2)),
                      (0x1A1A, rnd.choice((0, rnd.randrange(1, 700)))), (0x1A1C, rnd.choice((0, rnd.randrange(1, 700)))),
                      (0x1A1E, rnd.choice((0, 3, 4))), (0x1A20, rnd.randrange(4)), (0x1A22, rnd.choice((0, rnd.randrange(1, 700)))),
                      (0x1A24, rnd.randrange(4)), (0x1E28, rnd.choice((1, 2))), (0x1E2A, rnd.randrange(5)),
                      (0x1E2C, rnd.randrange(5)), (0x1E2E, rnd.randrange(3))):
            word(at, v)
        if case % 5 == 0:  # Gegenstand 0x2C am Mauszeiger, in der Hand mal der Schutz 0xA9
            word(-0x6E7A + 20 * 600, rnd.choice((0xA9, 0xA8)))
            word(0x1758 + 0xA8 * 0 + 0x26, 600)
            word(0x1A24, 0), word(0x1A22, 601), byte(-0x6E7A + 20 * 601 + 5, 0x2C)
        byte(0x1A26, rnd.choice((0, 0, 1, 3)))
        byte(0x83D, rnd.randrange(100))
        # Takt so waehlen, dass die seltenen Zeitpunkte (alle 16, 64, 128, 256, 512 Takte) vorkommen
        tick = rnd.randrange(1, 1000) * 16 - rnd.randrange(1, 5) if case % 3 else \
            rnd.randrange(1, 50) * 0x200 + rnd.choice((0x20, 0x40, 0x80, 0x100, 0xC0)) - rnd.randrange(1, 5)
        long(0x1750, tick)
        nodes = list(range(150))
        rnd.shuffle(nodes)
        used = nodes[:rnd.randrange(14)]
        dues = sorted(tick + rnd.choice((1, 1, 2, 3, 4, 9)) for _ in used)
        if used and case % 9 == 0:
            dues[0] = tick - 1  # ueberfaellig: blockiert alle anderen
        for i, (n, due) in enumerate(zip(used, dues)):
            at, kind = 0x1036 + 12 * n, rnd.choice(kinds)
            if case % 5 == 0 and i == 0:
                kind = 0x0B
            if kind in (0x01, 0x05) and not monsters:
                kind = 0x0A
            ready = case % 7 == 0 and i == 0  # Hand bereit bei offenem Inventar: sonst zu selten
            if ready:
                kind = 0x14
                word(0x174A, 2), byte(0x1A26, 0), word(0x1756, 0)
            place = kind in (0x01, 0x05, 0x22, 0x28, 0x29)
            px, py = rnd.choice(squares)
            long(at, due), byte(at + 4, kind), byte(at + 5, px if place else rnd.randrange(4))
            byte(at + 6, py if place else rnd.choice((0, 0, 1)))
            byte(at + 7, rnd.randrange(2) if kind in (0x14, 0x15) else rnd.choice((0x10, 0x11, rnd.randrange(256))))
            byte(at + 8, rnd.randrange(4)), word(at + 10, rnd.randrange(700))
            if kind in (0x01, 0x05):  # jedes Monster hat hoechstens ein Ereignis
                m, x, y = monsters.pop(rnd.randrange(len(monsters)))
                byte(-0x6E7A + 20 * int.from_bytes(image[0x7FFE - 0x6E7A + 20 * m + 16:][:2], "big") + 0x13, 1)
                byte(at + 5, x), byte(at + 6, y), word(at + 10, m)
            if ready:
                owner = image[0x7FFE + at + 5]
                word(0x1A16, owner), byte(0x1758 + 0xA8 * owner + 0x45, 0), word(0x1758 + 0xA8 * owner + 0x4E, 20)
            seen[kind] = seen.get(kind, 0) + (due > tick and dues[0] >= tick)
        for chain in (used, nodes[len(used):]):
            for a, b in zip(chain, chain[1:] + [0x96]):
                byte(0x1036 + 12 * a + 9, b)
        byte(0x173F, used[0] if used else 0x96), byte(0x173E, nodes[len(used)])
        o.uc.mem_write(o.s2, bytes(image))
        s.step(0)
        state = rnd.getrandbits(48).to_bytes(6, "big")
        o.uc.mem_write(S1 + RNG_STATE, state)
        s.step(1, (int.from_bytes(state[:2], "big"), int.from_bytes(state[2:], "big")))
        for _ in range(ticks):
            try:
                o.call(0x8B2)
            except (RuntimeError, UcError):  # unmoegliche Lage, das Original haengt: naechster Fall
                lost += 1
                o.calls.clear()
                break
            s.step(8, (), int.from_bytes(o.uc.mem_read(S1 + RNG_STATE, 4), "big"))
    return f"verworfen {lost}, Ereignisse je Art " + " ".join(f"{k:02X}:{v}" for k, v in sorted(seen.items()))


class Disk:
    """dos.library mit Dateien im Speicher, dazu die Puffer, auf die der Spielcode ausserhalb von S2 zeigt."""
    DOS, SCREEN, BUFFER, PORTRAITS, CONFIG = 0x150000, 0x160000, 0x170000, 0x163390, 0x168000

    def __init__(self, oracle, game=True, buffers=True):
        self.o, self.files, self.open_files = oracle, {}, []
        uc = oracle.uc
        for offset, value in ((S1 + 0x2099E, self.SCREEN), (self.SCREEN + 0x464, 0x160800), (0x160800, self.BUFFER),
                              (self.SCREEN, self.PORTRAITS - 0x1390)) if game and buffers else ():
            uc.mem_write(offset, value.to_bytes(4, "big"))
        uc.mem_write(self.CONFIG + 0x60, b"A\0")
        if game:
            uc.mem_write(S1 + 0x2066, b"\x4e\x75")  # Diskette anfordern: im Port ohne Bedeutung
        for vector, what in ((0x1E, self.open), (0x24, self.close), (0x2A, self.read), (0x30, self.write),
                             (0x42, self.seek), (0xC6, lambda *a: 0)):
            at = self.DOS - vector
            uc.mem_write(at, b"\x4e\x75")
            uc.hook_add(UC_HOOK_CODE, self._entry, what, at, at)

    def _entry(self, uc, address, size, what):
        d1, d2, d3 = (uc.reg_read(r) for r in (UC_M68K_REG_D1, UC_M68K_REG_D2, UC_M68K_REG_D3))
        uc.reg_write(UC_M68K_REG_D0, what(d1, d2, d3))

    def open(self, name, mode, _):
        name = bytes(self.o.uc.mem_read(name, 40)).split(b"\0")[0].decode()
        if mode == 0x3EE:
            self.files[name] = bytearray()
        if name not in self.files:
            return 0
        self.open_files.append([self.files[name], 0])
        return len(self.open_files)

    def close(self, handle, *_):
        self.open_files[handle - 1][0] = None
        return 0

    def seek(self, handle, position, mode):
        assert mode == 0xFFFFFFFF
        self.open_files[handle - 1][1] = position
        return 0

    def read(self, handle, to, count):
        file, at = self.open_files[handle - 1]
        data = bytes(file[at:at + count])
        self.o.uc.mem_write(to, data)
        self.open_files[handle - 1][1] += len(data)
        return len(data)

    def write(self, handle, source, count):
        file, at = self.open_files[handle - 1]
        file[at:at + count] = self.o.uc.mem_read(source, count)
        self.open_files[handle - 1][1] += count
        return count


def save_steps(o, s, rnd, rounds=40):
    """Spielstaende und Karten: echte Dateien laden, Lage zufaellig veraendern, speichern, Karten wechseln."""
    o.open_routines({k: OPEN[k] for k in (0x1DD16, 0x21E7E)})
    disk = Disk(o)
    saves = ROOT / "re" / "captures" / "saves"
    bcdfs = (ROOT / "original" / "amiga" / "bcdfs").read_bytes()
    image = bytearray(o.initial)
    for at, value in ((0x1E58, disk.DOS), (0x1E6C, disk.CONFIG)):
        image[0x7FFE + at:0x7FFE + at + 4] = value.to_bytes(4, "big")
    o.uc.mem_write(o.s2, bytes(image))
    s.step(0)

    def get(at, size=2): return int.from_bytes(o.uc.mem_read(o.a4 + at, size), "big")
    def put(at, value, size=2): o.poke(at, (value % (1 << 8 * size)).to_bytes(size, "big"))
    def thing(i): return -0x6E7A + 20 * i

    def call(offset, stack=b""):
        o.uc.reg_write(UC_M68K_REG_D6, 0)  # sonst zufaelliger Wert bei Karten "aus der Zukunft"
        result = o.call(offset, stack, limit=20_000_000) & 0xFFFF
        o.poke(0x1EDA, bytes(4))   # Zeiger in den Dateipuffer und Dateiname: im Port unbenutzt
        o.poke(0x1A28, bytes(16))
        disk.open_files.clear()
        return result

    def free_objects():
        count, i = 0, get(-0x6E68)
        while i:
            count, i = count + 1, get(thing(i) + 18)
        return count

    def dungeons(): return zlib.crc32(disk.files["TempDungeons"])

    def load(characters, maps):
        disk.files = {"CHARACTERSA": bytearray(characters), "OrigDungeonsA": bytearray(maps), "TempDungeons": bytearray()}
        s.step(9, given=bytes(maps))
        assert call(0x19E00) == 0
        s.step(10, (), dungeons(), bytes(characters), bytes(o.uc.mem_read(disk.PORTRAITS, 0x900)))

    def save():
        assert call(0x19630) == 0 and disk.files["OrigDungeonsA"] == disk.files["TempDungeons"]
        s.step(11, wanted=bytes(disk.files["CHARACTERSA"]))
        return bytes(disk.files["CHARACTERSA"])

    def store(release):
        assert call(0x1900E, struct.pack(">H", release)) == 0
        s.step(12, (release,), dungeons())

    def change(old, new):
        call(0x1A578, struct.pack(">hh", old, new))
        s.step(13, (old & 0xFFFFFFFF, new), dungeons())

    def shuffle_world():
        """Gegenstaende umverteilen, Behaelter verschachteln, Aktionsketten und Ereignisse anlegen."""
        loose, monsters, boxes = [], [], []
        for cell in range(4096):
            i = get(-0x37CA + 4 * cell, 4) & 0xFFF
            while i:
                kind, next_one = get(thing(i) + 5, 1), get(thing(i) + 18)
                if get(thing(i), 1) & 0x80:
                    monsters.append((i, cell))
                    i = next_one
                    continue
                if kind not in (0x0F, 0x16, 0x1D, 0x1E, 0x1F, 0x21) and not 0x10 <= kind <= 0x17:
                    loose.append((i, cell))
                if kind in (0x13, 0x23):
                    boxes.append(i)
                if kind in (0x0F, 0x1F) and not get(thing(i) + 12) and rnd.random() < 0.3:
                    chain = []  # neue Aktionskette, offen oder als Ring
                    for _ in range(rnd.randrange(1, 5)):
                        a = get(0x83D, 1)
                        put(0x83D, get(0x836 + 8 * a + 7, 1), 1)
                        o.poke(0x836 + 8 * a, bytes(rnd.randrange(256) for _ in range(7)))
                        chain.append(a)
                    for a, b in zip(chain, chain[1:] + [rnd.choice((0, chain[0]))]):
                        put(0x836 + 8 * a + 7, b, 1)
                    put(thing(i) + 12, chain[0])
                i = next_one
        if get(0x1A22) and rnd.random() < 0.7:  # Mauszeiger wieder frei machen
            o.call(0x46, struct.pack(">H", get(0x1A22)))
            put(0x1A22, 0)
        rnd.shuffle(loose)
        slots = [0x1758 + 0xA8 * k + at for k in range(4) for at in range(0x16, 0x44, 2)]
        for i, cell in loose[:rnd.randrange(60)]:
            o.call(0xFE, struct.pack(">HHH", i, cell & 63, cell >> 6))
            if get(thing(i) + 18):
                put(thing(i) + 18, 0)
            if rnd.random() < 0.15 and i not in boxes:
                put(thing(i) + 5, rnd.choice((0x13, 0x23)), 1), put(thing(i) + 12, 0)
                boxes.append(i)
            # Ab 0x3A liegen nur Behaelter: Das Original speichert dort immer auch den Inhalt
            free = [at for at in slots if not get(at) and ((at - 0x1758) % 0xA8 < 0x3A or i in boxes)]
            box = rnd.choice(boxes) if boxes else i
            if box != i and (rnd.random() < 0.4 or not free) and i not in boxes:
                put(thing(i) + 18, get(thing(box) + 12)), put(thing(box) + 12, i)
            elif free:
                put(0x1A22 if not get(0x1A22) and rnd.random() < 0.2 else rnd.choice(free), i)
        rnd.shuffle(monsters)
        if boxes and monsters and rnd.random() < 0.5:  # Monster in einem Behaelter
            i, cell = monsters.pop()
            o.call(0xFE, struct.pack(">HHH", i, cell & 63, cell >> 6))
            box = rnd.choice(boxes)
            put(thing(i) + 18, get(thing(box) + 12)), put(thing(box) + 12, i)
        tick = get(0x1750, 4) + rnd.randrange(5000)
        put(0x1750, tick, 4)

        def event(kind, due, a=0, b=0, c=0, d=0, word=0):
            if get(0x173E, 1) != 0x96:
                o.call(0x5EA, struct.pack(">BxIBxBxBxBxH", kind, due, a, b, c, d, word))
        for i, cell in monsters[:rnd.randrange(20)]:
            put(thing(get(thing(i) + 16)) + 19, 1, 1)
            put(thing(get(thing(i) + 16)) + 10, rnd.randrange(256), 1)
            if rnd.random() < 0.9:  # fehlt es, speichert das Original die Faelligkeit 0
                event(1, tick + rnd.randrange(50), cell & 63, cell >> 6, word=i)
        for _ in range(rnd.randrange(30)):
            event(rnd.choice((0x05, 0x0A, 0x14, 0x15, 0x22, 0x23, 0x28, 0x29, 0x30)), tick + rnd.randrange(300),
                  *(rnd.randrange(64) for _ in range(4)), rnd.getrandbits(16))
        for at in (0x1754, 0x1756, 0x1A14, 0x1A16, 0x1A1E, 0x1A24, 0x1E28, 0x1E2A, 0x1E2C, 0x1E2E, 0x1E62, 0x1E74, 0x1E78):
            put(at, rnd.getrandbits(16))
        for i in range(60):
            put(-0x7FE8 + 8 * i, rnd.randrange(1000))
        o.uc.mem_write(disk.PORTRAITS, portraits := bytes(rnd.randrange(256) for _ in range(0x900)))
        s.step(0, given=portraits)

    for slot in "AB":
        files = [(saves / f"{name}{slot}").read_bytes() for name in ("CHARACTERS", "OrigDungeons")]
        load(*files)
        if slot == "A":  # alle 13 Karten der Reihe nach
            for new in range(2, 14):
                change(new - 1, new)
            change(13, 1)
        load(*files)
        save()
        for _ in range(rounds):
            if free_objects() < 280:  # ohne freie Objekte haengt das Original beim Kartenwechsel
                load(*files)
            shuffle_world()
            store(0)
            characters = save()
            if rnd.random() < 0.6:
                load(characters, bytes(disk.files["OrigDungeonsA"]))
                save()
            for _ in range(3):
                old = get(0x1E5C)
                if rnd.random() < 0.15:  # Karte aus der Zukunft
                    put(0x1750, get(0x1750, 4) + 100, 4), s.step(0), store(1), put(0x1750, get(0x1750, 4) - 200, 4)
                    s.step(0)
                    change(-1, old)
                change(old, rnd.randrange(1, 14))
                put(0x1750, get(0x1750, 4) + rnd.randrange(100), 4)
                s.step(0)


def view_steps(o, s, rnd, number):
    """Ansichten einer Karte: Das Original zeichnet mit nachgebautem Blitter, verglichen werden Bild und Variablen."""
    from amiga_display import Display
    d = Display(o)
    disk, saves = d.disk, ROOT / "re" / "captures" / "saves"
    image = bytearray(o.initial)
    for at, value in ((0x1E58, disk.DOS), (0x1E6C, disk.CONFIG), (0x1E68, d.take(200 * 12))):
        image[0x7FFE + at:0x7FFE + at + 4] = value.to_bytes(4, "big")
    o.uc.mem_write(o.s2, bytes(image))
    disk.files |= {"CHARACTERSA": bytearray((saves / "CHARACTERSA").read_bytes()), "TempDungeons": bytearray(),
                   "OrigDungeonsA": bytearray((saves / "OrigDungeonsA").read_bytes())}
    assert o.call(0x19E00, limit=50_000_000) & 0xFFFF == 0
    bcdfs = (ROOT / "original" / "amiga" / "bcdfs").read_bytes()
    s.step(0)

    def get(at, size=2): return int.from_bytes(o.uc.mem_read(o.a4 + at, size), "big")
    def put(at, value, size=2): o.poke(at, (value % (1 << 8 * size)).to_bytes(size, "big"))
    def thing(i): return -0x6E7A + 20 * i

    def enter(number):  # neue Karte aus bcdfs, nicht aus dem Spielstand
        assert o.call(0x1900E, struct.pack(">H", 1), limit=50_000_000) & 0xFFFF == 0  # alte Karte freigeben
        disk.files["TempDungeons"] = bytearray(bcdfs[52:])
        o.poke(0x1EDE, bcdfs[:52])
        o.call(0x1A578, struct.pack(">hh", -1, number), limit=50_000_000)
        disk.open_files.clear()
        s.step(0)
        s.step(14, (number,))

    def look(x, y, facing, moved):
        for at, value in ((0x1742, x), (0x1740, y), (0x1744, facing)):
            put(at, value)
        s.step(0)
        o.call(0x2D46, struct.pack(">H", 0 if moved else 1), limit=5_000_000)
        picture = d.view().tobytes()
        s.step(15, (int(moved),), zlib.crc32(picture), given=picture if PICTURES else b"")
        return picture

    def objects(cell):
        i = get(-0x37CA + 4 * cell, 4) & 0xFFF
        while i:
            yield i
            i = get(thing(i) + 18)

    def shake(cells):
        """Zustaende verstellen: Tueren, Schalter, Platten, Scheinwaende, Brunnen, Monster, Licht."""
        for cell in cells:
            for i in list(objects(cell)):
                kind, at = get(thing(i) + 5, 1), thing(i)
                if get(at, 1) & 0x80:
                    body = thing(get(at + 16))
                    put(body + 0xB, rnd.choice((0, 1, 2, 3, 4)), 1), put(body + 0xC, rnd.randrange(4), 1)
                    put(body + 0xA, rnd.choice((0, 0, 1, 2)), 1)
                    put(at + 8, rnd.choice((0, -3, 5, 50, 50)))
                elif kind == 0x11:
                    put(at + 15, get(at + 15, 1) ^ rnd.randrange(2), 1)
                elif kind == 0x1D:
                    put(at + 8, rnd.randrange(2)), put(at + 0xB, get(at + 0xB, 1) & ~2 | rnd.choice((0, 0, 0, 2)), 1)
                elif kind == 0x1E:
                    put(at + 8, rnd.randrange(2)), put(at + 14, rnd.choice((0, 0, 1))), put(at + 7, rnd.choice((0, 0, 1)), 1)
                    put(at + 0xB, get(at + 0xB, 1) & ~2 | rnd.choice((0, 0, 0, 2)), 1)
                elif kind == 0x1F:
                    put(at + 14, rnd.choice((0, 0, get(at + 14)))), put(at + 7, rnd.randrange(8), 1), put(at + 16, rnd.randrange(4)), put(at + 2, rnd.randrange(10))
                elif kind in (0x0F, 0x22):
                    if kind == 0x0F:
                        put(at + 2, rnd.randrange(3))
                    if get(at + 4, 1) & 0xF0 in (0x50, 0xA0):
                        put(at + 7, rnd.randrange(1, 16), 1)
                elif kind in (0x10, 0x14):
                    put(at + 10, rnd.randrange(2))
                    if kind == 0x10 and rnd.random() < 0.5:  # Scheinwand, Zauberfeld oder Rune mit 4 Bildern
                        put(at + 12, what := rnd.randrange(1, 4))
                        if what == 3:
                            put(at + 16, rnd.choice((1, 2, 3, 4, 0x5A, 0x5D))), put(at + 7, rnd.randrange(4), 1)
                    if get(at + 4, 1) & 0xF0 == 0 and rnd.random() < 0.1:
                        put(at + 5, 0x2F, 1), put(at + 12, rnd.randrange(4))
        put(0x1754, rnd.choice((0, 0, 3))), put(0x1E2C, rnd.randrange(2)), put(0x1A24, rnd.randrange(4))
        put(0x1A1E, rnd.choice((0, 4))), put(0x1A20, rnd.randrange(4))

    enter(1)  # Karte 1 zuerst: Kachelsatz y laesst manche Puffer unberuehrt
    if number > 1:
        enter(number)
    cells = [c for c in range(4096) if get(-0x37CA + 4 * c, 4) not in (0, 0x0FF00000) and not get(-0x37CA + 4 * c, 1) & 0x10]
    crc = 0
    for turn, cell in enumerate(cells):  # unveraendert: alle Felder von Karte 1, sonst jedes dritte
        if number > 1 and turn % 3:
            continue
        for facing in range(4):
            crc = zlib.crc32(look(cell & 63, cell >> 6, facing, True), crc)
    near = [c for c in cells if any(True for dy in (-1, 0, 1) for dx in (-1, 0, 1)
                                    if 0 <= c + 64 * dy + dx < 4096 for _ in objects(c + 64 * dy + dx))]
    for _ in range(12 if number == 1 else 5):
        shake(range(4096))
        for cell in rnd.sample(near, min(len(near), 40)):
            look(cell & 63, cell >> 6, rnd.randrange(4), rnd.random() < 0.5)
        monsters = [(c, i) for c in cells for i in objects(c) if get(thing(i), 1) & 0x80]
        rare = [(c, i) for c in cells for i in objects(c) if get(thing(i) + 5, 1) in (0x0F, 0x10, 0x1D, 0x1F, 0x22, 0x2F)
                and not get(thing(i), 1) & 0x80]
        for cell, i in rnd.sample(monsters, min(len(monsters), 12)) + rnd.sample(rare, min(len(rare), 16)):  # direkt davor
            facing = rnd.randrange(4)
            x, y = (cell & 63) - (0, 1, 0, -1)[facing], (cell >> 6) - (1, 0, -1, 0)[facing]
            if get(thing(i), 1) & 0x80 and rnd.random() < 0.15:
                put(thing(i), 0x80C5)
            if 0 <= x < 64 and 0 <= y < 64:
                look(x, y, facing, rnd.random() < 0.5)
    print(f"Karte {number}: {len(cells)} Felder, CRC {crc:08x}", flush=True)


# Spielzuege fuer Routine 16 (tests/test_oracle.cpp, play): Nummer, Offset in S1, Aufbau der Argumente auf dem Stapel
ACTION, TRIGGER, WAKE, PATH, VITALS, DAMAGE, EQUIP, LOAD, MOVE, TURN, CLICK, TICK, AREA, RUNE, ATTACK, THROW, ACT, ANIMATE, BURY, CAST, USE = range(21)
MOVES = {ACTION: (0xC4F6, ">Bx"), TRIGGER: (0xCF34, ">hhBx"), WAKE: (0xB614, ">"), PATH: (0x866C, ">Hhhhh"),
         VITALS: (0x17EEA, ">hhhh"), DAMAGE: (0x17686, ">hHhh"), EQUIP: (0x18088, ">hhhh"), LOAD: (0x126D2, ">hHH"),
         MOVE: (0x16CC4, ">h"), TURN: (0x1702A, ">h"), CLICK: (0xDC70, ">"), TICK: (0x8B2, ">"),
         ATTACK: (0x13768, ">h"), THROW: (0x13F10, ">Hhhh"), ACT: (0xAAFC, ">Hhh"), ANIMATE: (0xB486, ">HhhBx"), BURY: (0x7ED0, ">Hhhh"),
         CAST: (0x7044, ">h"), USE: (0x12FEA, ">hH")}
ANSWERED = (ATTACK, CAST, USE)  # Zauber fragen dabei nach Person und Feld: zwei weitere Angaben
SCRIPTS = (4, 5, 6, 22, 4, 40, 10, 4, 4, 10, 5, 14)  # Zeilen der zwoelf Monsterskripte
TRIGGERS = (0x0F, 0x16, 0x1D, 0x1E, 0x1F, 0x21)


def watch_leftovers(o, drawn=True):
    """Drei Stellen im Kampf lesen Werte, die niemand gesetzt hat: was vorher zufaellig auf dem Stapel lag. Ergebnis: was
    das war (Stelle -> Wert -> Anzahl). Fuer die Schussseite gilt im Vergleich 0. Der Schaden der beiden Waffen ohne Eintrag
    bleibt vom Zeichnen der Hand uebrig; wo nicht gezeichnet wird, kommt er hier hinein."""
    found = {}
    def look(uc, address, size, what):
        offset, length, weapon = what
        a5, fixed = uc.reg_read(UC_M68K_REG_A5), bytes(length)
        at = a5 + offset
        if weapon:
            word = lambda at: int.from_bytes(uc.mem_read(at, 2), "big")
            gfx, k, hand = word(o.a4 - 0x6E7A + 20 * word(a5 + 8)), word(a5 + 10), uc.mem_read(a5 + 12, 1)[0]
            if gfx not in (0x85, 0x86):
                return
            slot = o.a4 - 0x7652 + 14 * (2 * word(o.a4 + 0x19F8 + 2 * k) + hand + 9)
            x, y = word(slot), word(slot + 2)
            fixed = struct.pack(">HH", *((y, 1) if gfx == 0x85 else (x, y)))
            if drawn:
                fixed = bytes(uc.mem_read(at, length))
        value, seen = uc.mem_read(at, length).hex(), found.setdefault(f"{address - S1:x}", {})
        seen[value] = seen.get(value, 0) + 1
        uc.mem_write(at, fixed)
    for at, *what in ((0x9EB8, -0x29, 1, False), (0xA102, -0x29, 1, False), (0x145E4, -0x12, 4, True)):
        o.uc.hook_add(UC_HOOK_CODE, look, what, S1 + at, S1 + at)
    return found


def play_steps(o, s, rnd, number, drawn, fight=False, magic=False):
    """Spielzuege auf einer echten Karte mit zufaellig verstellten Einrichtungen. drawn: Das Original zeichnet
    die Ansicht wirklich, verglichen wird auch das Bild. fight: Kampf und Monsterverhalten statt Einrichtungen; magic: Zauber und Traenke."""
    from amiga_display import Display
    d = Display(o)
    disk, saves = d.disk, ROOT / "re" / "captures" / "saves"
    image = bytearray(o.initial)
    for at, value in ((0x1E58, disk.DOS), (0x1E6C, disk.CONFIG), (0x1E68, d.take(200 * 12)), (0x1E7C, d.take(256)),
                      (0x1E92, d.take(0x1000)), (0x1E96, d.take(0x1000)), (0x1E9A, d.take(0x1000))):
        image[0x7FFE + at:0x7FFE + at + 4] = value.to_bytes(4, "big")
    o.uc.mem_write(o.s2, bytes(image))
    bcdfs = (ROOT / "original" / "amiga" / "bcdfs").read_bytes()
    seen, lost = {}, 0

    def get(at, size=2): return int.from_bytes(o.uc.mem_read(o.a4 + at, size), "big")
    def put(at, value, size=2): o.poke(at, (value % (1 << 8 * size)).to_bytes(size, "big"))
    def thing(i): return -0x6E7A + 20 * i
    def cell(c): return get(-0x37CA + 4 * c, 4)
    def tidy(): put(0x1EDA, 0, 4), o.poke(0x1A28, bytes(16)), disk.open_files.clear()

    def objects(c):
        i, count = cell(c) & 0xFFF, 0
        while i:
            yield i
            i, count = get(thing(i) + 18), count + 1
            assert count < 800, f"Objektliste von Feld {c & 63},{c >> 6} ist ein Ring"

    def begin():
        """Spielstand A laden, dann die gewuenschte Karte frisch aus bcdfs."""
        disk.files |= {"CHARACTERSA": bytearray((saves / "CHARACTERSA").read_bytes()), "TempDungeons": bytearray(),
                       "OrigDungeonsA": bytearray((saves / "OrigDungeonsA").read_bytes())}
        put(0x1E88, 0)
        assert o.call(0x19E00, limit=50_000_000) & 0xFFFF == 0
        assert o.call(0x1900E, struct.pack(">H", 1), limit=50_000_000) & 0xFFFF == 0
        disk.files["TempDungeons"] = bytearray(bcdfs[52:])
        o.poke(0x1EDE, bcdfs[:52])
        o.call(0x1A578, struct.pack(">hh", -1, number), limit=50_000_000)
        put(0x1A18, 1), put(0x1E60, 0)
        o.uc.mem_write(d.a5 + 0x4A6, b"\0")
        tidy()
        o.calls.clear()
        s.step(0)
        s.step(9, given=bcdfs[52:])
        s.step(14, (number, 1) if drawn else (number,))

    def result(value=0):
        mirror = bytes([value & 0xFF, d.uc.mem_read(d.a5 + 0x48F, 1)[0] >> 2 & 1, d.word(d.a5 + 0x496) & 0xFF])
        return zlib.crc32(mirror + bytes(o.uc.mem_read(S1 + RNG_STATE, 6)) + (picture if drawn else b""))

    def play(kind, *args):
        nonlocal picture, lost
        s.step(0)
        before, rng = bytes(o.uc.mem_read(o.s2, o.size)), bytes(o.uc.mem_read(S1 + RNG_STATE, 6))
        flip = bytes(o.uc.mem_read(d.a5 + 0x48F, 1)), bytes(o.uc.mem_read(d.a5 + 0x496, 2))
        maps, offset = bytes(disk.files["TempDungeons"]), MOVES[kind][0]
        if kind == CLICK:
            put(0x1EB4, args[0]), put(0x1EB6, 0)
        if kind in ANSWERED:
            o.uc.mem_write(ANSWERS, struct.pack(">HH", *args[-2:]))
        try:
            back = o.call(offset, struct.pack(MOVES[kind][1], *(args[:-2] if kind in ANSWERED else args)) if kind != CLICK else b"", limit=6_000_000 if drawn else 1_500_000)
        except (RuntimeError, UcError):  # Lage, in der das Original haengt oder abstuerzt
            lost += 1
            o.uc.mem_write(o.s2, before), o.uc.mem_write(S1 + RNG_STATE, rng), o.calls.clear()
            o.uc.mem_write(d.a5 + 0x48F, flip[0]), o.uc.mem_write(d.a5 + 0x496, flip[1])
            disk.files["TempDungeons"] = bytearray(maps)
            tidy()
            return
        if kind == CLICK:
            put(0x1EB4, 0)
        tidy()
        seen[kind] = seen.get(kind, 0) + 1
        for c in o.calls:
            calls[c[0]] = calls.get(c[0], 0) + 1
        s.step(16, (kind, *(a & 0xFFFFFFFF for a in args)), result(back if kind in (LOAD, THROW, USE) else 0),
               given=picture if drawn and PICTURES else b"")

    def seed():
        s.step(0)
        state = rnd.getrandbits(48).to_bytes(6, "big")
        o.uc.mem_write(S1 + RNG_STATE, state)
        s.step(1, (int.from_bytes(state[:2], "big"), int.from_bytes(state[2:], "big")))

    def free_objects():
        count, i = 0, get(-0x6E68)
        while i:
            count, i = count + 1, get(thing(i) + 18)
        return count

    def free_events():
        count, node = 0, get(0x173E, 1)
        while node != 0x96 and count < 150:
            count, node = count + 1, get(0x1036 + 12 * node + 9, 1)
        return count

    def scheduled():
        """Monster mit Ereignis. Schliefen sie, wuerden sie geweckt und haetten zwei: im Spiel unmoeglich, die Objektlisten gehen kaputt."""
        found, node = set(), get(0x173F, 1)
        while node != 0x96:
            at = 0x1036 + 12 * node
            if get(at + 4, 1) in (1, 5):
                found.add(get(at + 10))
            node = get(at + 9, 1)
        return found

    def shake(cells, floor):
        """Einrichtungen, Figuren und Umstaende verstellen."""
        busy = scheduled()
        for c in floor:
            if rnd.random() < 0.04:  # dunkel, Zauber scheitert, Wasser
                put(-0x37CA + 4 * c, get(-0x37CA + 4 * c, 1) ^ rnd.choice((0x20, 0x40, 0x80)), 1)
        for c in cells:
            for i in list(objects(c)):
                kind, at = get(thing(i) + 5, 1), thing(i)
                if rnd.random() < 0.5:
                    continue
                if get(at, 1) & 0x80:
                    body = thing(get(at + 16))
                    put(body + 0xB, rnd.choice((0, 1, 2, 3, 4)), 1), put(body + 0x13, 1 if i in busy else rnd.choice((0, 0, 0, 1)), 1)
                    put(at + 3, rnd.randrange(256), 1), put(at + 14, script := rnd.choice((1, 2, 10)))
                    put(body + 4, rnd.randrange(1, SCRIPTS[script]))
                    if rnd.random() < 0.05:
                        put(at, 0x804F)
                elif kind == 0x11:
                    put(at + 14, rnd.choice((0, 0, 1, 1, 2, 3)))
                elif kind in TRIGGERS:
                    put(at + 10, rnd.choice((0, 0, 0, 0, 1, 2)))
                    if kind == 0x16:
                        put(at + 14, rnd.randrange(5)), put(at + 7, rnd.choice((0x3D, 0xC8)), 1)
                    if kind == 0x0F:
                        put(at + 14, rnd.randrange(4))
                    if kind == 0x1E:
                        put(at + 7, rnd.randrange(2), 1)
                    if not get(at + 12) and rnd.random() < 0.6 and get(0x83D, 1):  # eigene Aktionskette
                        chain, stage = [], 1
                        for _ in range(rnd.randrange(1, 5)):
                            a = get(0x83D, 1)
                            if not a:
                                break
                            put(0x83D, get(0x836 + 8 * a + 7, 1), 1)
                            o.poke(0x836 + 8 * a, action(floor, stage))
                            chain.append(a)
                            stage += rnd.random() < 0.3
                        for a, b in zip(chain, chain[1:] + [rnd.choice((0, chain[0]))] if chain else []):
                            put(0x836 + 8 * a + 7, b, 1)
                        put(at + 12, chain[0] if chain else 0), put(at + 16, 0)
                elif kind in (0x10, 0x12, 0x14, 0x17, 0x2F):
                    put(at + 10, rnd.choice((0, 0, 1)))
                    if kind == 0x10:
                        put(at + 12, rnd.choice((1, 2, 3, 3, 3))), put(at + 16, rnd.choice((1, 1, 2, 3, 4, 4)))
                        put(at + 14, rnd.choice((0, 0, 1, 2, 3)))
                    if kind == 0x12 and get(at + 7, 1) == 0:
                        put(at + 16, rnd.choice((0, 1, 2, 3, 4))), put(at + 8, rnd.randrange(4))
                    if kind == 0x14:
                        put(at + 16, rnd.choice((0, 0, 0, 1))), put(at + 8, rnd.randrange(4))
                        to = rnd.choice(floor)
                        put(at + 12, to & 63), put(at + 14, to >> 6)
                elif kind == 0x22:
                    put(at + 14, rnd.randrange(3))
                elif kind == 0x2E:
                    put(at + 7, rnd.choice((0, 0, 0, 1, 30)), 1), put(at + 12, rnd.choice((0, 1, 5, -1))), put(at + 14, rnd.choice((0, 5, 9)))
                    if models:
                        put(at + 16, rnd.choice(models))
        for k in range(4):
            at, top = 0x1758 + 0xA8 * k, rnd.randrange(1, 200)
            put(at + 0x4E, rnd.choice((0, -3, 1, 2, top, top, top, top))), put(at + 0x50, top)
            put(at + 0x56, rnd.choice((0, 5, 998, 999, 1000, 1001, 1002, 5000, 10000)))
            put(at + 0x52, rnd.choice((0, 1, 5000, 3000))), put(at + 0x54, rnd.choice((0, 1, 5000, 3000)))
            put(at + 0xA4, rnd.choice((0, 5, 2047, 2048, 20000, 60000)), 4), put(at + 0x68, rnd.choice((3, 10, 14, 15, 16, 25)), 1)
            put(at + 0x62, rnd.choice((0, 5, 0xFE)), 1)
            for flag in (0x8A, 0x8B, 0x8C, 0x90):
                put(at + flag, rnd.random() < 0.2, 1)
            for buff in range(0x82, 0x91):
                if buff not in (0x8A, 0x8B, 0x8C, 0x90):
                    put(at + buff, rnd.choice((0, 0, 1)), 1)
        put(0x1754, rnd.choice((0, 0, 3))), put(0x1756, rnd.choice((0, 0, 0, 3))), put(0x1E28, rnd.choice((0, 0, 1)))
        put(0x1E2A, rnd.choice((0, 0, 1, 2))), put(0x1E2C, rnd.randrange(2)), put(0x1E60, rnd.choice((0, 0, 0, 1)))
        put(0x1A24, rnd.choice((0, 1, 2, 3, 4))), put(0x1A14, rnd.randrange(4)), put(0x1A16, rnd.randrange(4))
        put(0x174A, rnd.choice((1, 1, 1, 1, 10, 2, 3, 4))), put(0x1A18, rnd.random() < 0.95), put(0x1E88, 0)
        order = rnd.sample(range(4), 4)
        for k in range(4):
            put(0x1E74 + 2 * order[k], k), put(0x19F8 + 2 * k, order[k])

    def spot(kind, floor):
        """Feld mit einer Einrichtung dieses Typs, sonst irgendein Boden."""
        found = [c for c in cells for i in objects(c) if get(thing(i) + 5, 1) == kind and not get(thing(i), 1) & 0x80]
        return rnd.choice(found or floor)

    def action(floor, stage=0):
        op = rnd.choice((*range(0x25), 0x12, 0x15))
        kind = {0x03: 0x17, 0x06: 0x14, 0x09: 0x12, 0x18: 0x11, 0x20: 0x10}.get(op // 3 * 3 if op < 0x1B else op, 0)
        target, value = rnd.choice(floor), rnd.randrange(256)
        if op in (0x12, 0x15) and rnd.random() < 0.4 and around()[1] in floor_set:
            target = around()[1]
        if op in (4, 5, 7, 8, 10, 11, 0x19, 0x1A, 0x21, 0x22):
            kind = {4: 0x17, 5: 0x17, 7: 0x14, 8: 0x14, 10: 0x12, 11: 0x12, 0x19: 0x11, 0x1A: 0x11}.get(op, 0x10)
        if op in (0x0C, 0x0D, 0x0E, 0x16, 0x17):
            kind = value = rnd.choice((0x0F, 0x1D, 0x1E, 0x1F, 0x12, 0x14))
        if kind:
            target = spot(kind, floor)
        if op in (0x0F, 0x10, 0x11):
            value = rnd.choice((0, 1, 2, 3, 3, 19, 40))
        if op == 0x12:
            op, value = (op, rnd.choice(models)) if models else (0, 0)
        if op == 0x15:
            value = 0 if rnd.random() < 0.8 or stage else rnd.randrange(1, 14)
        if op in (0x1C, 0x1D):
            value = rnd.randrange(8)
        if op in (0x1E, 0x1F):
            value = rnd.randrange(5)
        if rnd.random() < 0.15:
            target = get(0x1740) * 64 + get(0x1742) if get(0x1740) < 64 else target
        return bytes((op, stage, target & 63, target >> 6, rnd.choice((255, 255, 1, 2, 0)), rnd.choice((0, 0, 0, 1, 3, 9)), value, 0))

    def carry():
        """Gegenstaende aus der Karte in Haende und an den Mauszeiger."""
        loose = [(i, c) for c in cells for i in objects(c) if not get(thing(i), 1) & 0x80
                 and get(thing(i) + 5, 1) not in (*TRIGGERS, *range(0x10, 0x13), 0x14, 0x15, 0x17, 0x20, 0x22, 0x2E, 0x2F)]
        rnd.shuffle(loose)
        slots = [0x1758 + 0xA8 * k + 0x16 + 2 * n for k in range(4) for n in range(18)] + [0x1A22] * 20
        for i, c in loose[:rnd.randrange(8)]:
            to = rnd.choice(slots)
            if get(to):
                continue
            o.call(0xFE, struct.pack(">HHH", i, c & 63, c >> 6))
            put(thing(i) + 18, 0), put(to, i)
            if to == 0x1A22 and rnd.random() < 0.4:
                locks = [j for c in cells for j in objects(c) if get(thing(j) + 5, 1) == 0x22 and not get(thing(j), 1) & 0x80]
                put(thing(i) + 5, 6, 1)
                if locks:
                    put(thing(i) + 12, get(thing(rnd.choice(locks)) + 12))
            elif rnd.random() < 0.5 and get(thing(i) + 5, 1) not in (0x13, 0x23):
                put(thing(i) + 5, rnd.choice((0, 1, 7, 8, 9, 0x0A, 0x0B, 0x0D, 0x15, 0x1C, 0x24, 0x2A)), 1)
                put(thing(i) + 14, rnd.choice((*range(10), 4, *range(0x14, 0x24)))), put(thing(i) + 16, rnd.randrange(4))
                put(thing(i) + 7, rnd.choice((0, 1, 5, 255)), 1)
                put(thing(i) + 12, rnd.randrange(3) * 10 + rnd.randrange(6))
            if rnd.random() < 0.3:
                put(thing(i) + 8, rnd.choice((299, 300, 5000)))
            if rnd.random() < 0.1:
                put(thing(i), 0x1A)

    def around():
        """Feld der Gruppe und das davor."""
        x, y, facing = get(0x1742), get(0x1740), get(0x1744)
        return y * 64 + x, (y + (1, 0, -1, 0)[facing]) * 64 + x + (0, 1, 0, -1)[facing]

    def handle():
        """Mausbereich, der zu den Einrichtungen auf dem Feld und davor passt."""
        here, ahead = around()
        fits = []
        for c in (here, ahead) if rnd.random() < 0.5 and 0 <= ahead < 4096 else ():
            things = list(objects(c))
            for i in things:
                kind, at = get(thing(i) + 5, 1), thing(i)
                if kind == 0x16 and c == here and get(at, 1) & 0x80 == 0:  # Nische, die auf genau diesen Gegenstand wartet
                    put(0x1744, {1: 0, 2: 1, 4: 2, 8: 3}.get(get(at + 4, 1) >> 4, 0))
                    if not get(at + 12):
                        put(at + 12, rnd.randrange(1, 100))
                    put(at + 14, rnd.randrange(1, 5)), put(at + 10, 0)
                    put(at + 7, get(thing(rnd.choice((get(0x1A22), *things)))) & 0xFF, 1)
                    return 0x69
                if kind == 0x11 and c == ahead and models and get(0x83D, 1):  # Monster in der offenen Tuer
                    put(at + 14, 1)
                    o.poke(0x836 + 8 * get(0x83D, 1), bytes((0x12, 0, c & 63, c >> 6, 255, 0, rnd.choice(models))))
                    play(ACTION, get(0x83D, 1))
                    return 0x64
        for c, table in ((here, {0x16: (0x69,), 0x1D: (0x6D,), 0x20: (0x6A,), 0x21: (0x6A,), 0x22: (0x6B,)}),
                         (ahead, {0x11: (0x64, 0x64), 0x22: (0x6B,)})):
            for i in objects(c) if 0 <= c < 4096 else ():
                fits += [0x67, 0x68] if get(thing(i), 1) & 0x80 else table.get(get(thing(i) + 5, 1), (0x65, 0x66, 0x67, 0x68))
        return rnd.choice(fits) if fits else 0x64

    def equip():
        """Einen getragenen Gegenstand passend zu seinem Platz machen und an- oder ablegen."""
        k, group, slot = rnd.randrange(4), rnd.randrange(3), rnd.randrange(6)
        worn = [(k, n) for k in range(4) for n in range(18) if get(0x1758 + 0xA8 * k + 0x16 + 2 * n)]
        if worn and rnd.random() < 0.9:
            k, n = rnd.choice(worn)
            group, slot, at = n // 6, n % 6, thing(get(0x1758 + 0xA8 * k + 0x16 + 2 * n))
            fits = get(-0x7FFE + n, 1)
            kinds = [kind for kind in (fits, fits, 0x08, 0x24) if kind != 0xFE]
            put(at + 5, rnd.choice(kinds), 1), put(at + 12, rnd.choice((n // 6 * 10 + n % 6, n // 6 * 10 + n % 6, 3)))
            put(at + 14, rnd.choice((4, 4, *range(0x24)))), put(at + 16, rnd.randrange(4)), put(at + 7, rnd.choice((0, 1, 5, 255)), 1)
        play(EQUIP, k, group, slot, rnd.randrange(3))

    def stand():
        """Vor oder auf ein beliebiges Feld mit Objekten."""
        full = [c for c in cells if cell(c) & 0xFFF] or cells
        doors = [c for c in full if any(get(thing(i) + 5, 1) in (0x11, 0x16, 0x20, 0x21) for i in objects(c))]
        c, facing = rnd.choice(doors if doors and rnd.random() < 0.4 else full), rnd.randrange(4)
        kinds = [get(thing(i) + 4, 1) >> 4 for i in objects(c) if get(thing(i) + 5, 1) in (0x16, 0x1D, 0x20, 0x21)]
        x, y = c & 63, c >> 6
        if kinds and rnd.random() < 0.8:  # Wandeinrichtung: auf dem Feld, Blick zur Wand
            facing = {1: 0, 2: 1, 4: 2, 8: 3}.get(kinds[0], facing)
        elif rnd.random() < 0.85:
            x, y = x - (0, 1, 0, -1)[facing], y - (1, 0, -1, 0)[facing]
            if y * 64 + x not in floor_set:
                x, y = c & 63, c >> 6
        if y * 64 + x not in floor_set:
            x, y = (c := rnd.choice(floor)) & 63, c >> 6
        put(0x1742, x), put(0x1740, y), put(0x1744, facing)

    weapons = {}
    def collect():
        """Waffen, Zauberstaebe, Geschosse und Behaelter aller Karten: Art -> Datensaetze."""
        disk.files |= {"CHARACTERSA": bytearray((saves / "CHARACTERSA").read_bytes()), "TempDungeons": bytearray(),
                       "OrigDungeonsA": bytearray((saves / "OrigDungeonsA").read_bytes())}
        assert o.call(0x19E00, limit=50_000_000) & 0xFFFF == 0
        for source in range(1, 14):
            assert o.call(0x1900E, struct.pack(">H", 1), limit=50_000_000) & 0xFFFF == 0
            disk.files["TempDungeons"] = bytearray(bcdfs[52:])
            o.poke(0x1EDE, bcdfs[:52])
            o.call(0x1A578, struct.pack(">hh", -1, source), limit=50_000_000)
            for i in range(1, 700):
                data = bytes(o.uc.mem_read(o.a4 + thing(i), 20))
                if not data[0] & 0x80 and (data[0] or data[1]) and data[5] in (0, 1, 2, 3, 4, 0x0D, 0x13, 0x24, 0x25, 0x28, 0x29):
                    weapons.setdefault(data[5], set()).add(data)
            tidy()
        weapons.update({k: sorted(v) for k, v in weapons.items()})
        for kind in (3, 0x0D, 0x29, 4):  # Arten, die keine Karte hat: Waffe umwidmen
            weapons.setdefault(kind, [w[:5] + bytes([kind]) + w[6:] for w in weapons[1]])

    def new(kind=None):
        i, data = get(-0x6E68), bytearray(rnd.choice(weapons[kind if kind is not None else rnd.choice(tuple(weapons))]))
        put(-0x6E68, get(thing(i) + 18))
        data[18:20] = b"\0\0"
        if data[5] == 0x13:
            data[12:14] = b"\0\0"
        if data[5] < 4 and rnd.random() < 0.3:  # Bilder, fuer die besondere Regeln gelten
            data[0:2] = rnd.choice((0x85, 0x86, 0x89, 0x8C, 0xBB, 0x21, 0x47, 0xA4, 0x59)).to_bytes(2, "big")
        if rnd.random() < 0.3:
            data[7] = rnd.choice((0, 1, 2))
        if data[5] in (0, 1, 2, 3, 0x29, 0x0D) and rnd.random() < 0.3:
            data[14:16] = rnd.randrange(0x7F, 0x9F).to_bytes(2, "big")
        o.poke(thing(i), bytes(data))
        return i

    def arm():
        """Waffen in die Haende, Geschosse in die Behaelter, Figuren kampffaehig."""
        for k in range(4):
            at = 0x1758 + 0xA8 * k
            left = rnd.choice((None, 0, 0x25, 0x25, 0x28))
            for slot, kind in ((2, 0x24 if left == 0x25 else rnd.choice((0, 1, 2, 3, 0x28, 0x28, 4, 0x0D, 0x29))), (3, left)):
                put(at + 0x16 + 2 * slot, new(kind) if kind is not None and rnd.random() < 0.9 else 0)
            for slot, kind, gfx in ((2, 0x25, 5), (3, 0x28, 0x1C)):
                box = new(0x13)
                put(at + 0x3A + 2 * slot, box), put(thing(box), gfx if rnd.random() < 0.8 else rnd.choice((5, 0x1C)))
                inside = [new(kind) for _ in range(rnd.randrange(4))]
                for a, b in zip([box] + inside, inside + [0]):
                    put(thing(a) + (12 if a == box else 18), b)
            put(at + 0x16 + 2 * 16, new(0) if rnd.random() < 0.4 else 0)
            if get(at + 0x36):
                put(thing(get(at + 0x36)), 0xC0)  # Ring gegen Trugbilder
            put(at + 0x5F, rnd.choice((0, 0, 0, 1, 2, 3)), 1), put(at + 0x5E, rnd.randrange(1, 25), 1)
            for stat in range(5):
                put(at + 0x64 + stat, rnd.randrange(3, 26), 1)
            put(at + 0xA0, rnd.choice((0, 200, 5000, 90000, 5000000)), 4), put(at + 0x6C, rnd.randrange(-1, 4), 1)

    def beasts(near):
        found = []
        px, py = get(0x1742), get(0x1740)
        for y in range(max(0, py - near), min(64, py + near + 1)):
            for x in range(max(0, px - near), min(64, px + near + 1)):
                found += [(i, x, y) for i in objects(64 * y + x) if get(thing(i), 1) & 0x80]
        return found

    def vary(i):
        """Ein Monster mit anderen Faehigkeiten und an einer beliebigen Stelle eines Skripts."""
        at = thing(i)
        body = thing(get(at + 16))
        if rnd.random() < 0.2:
            put(at, rnd.choice((0x80B7, 0x80B8, 0x80B9, 0x80B1, 0x80B1, 0x80C5, 0x80BE, 0x80B2, 0x80B2, 0x804B, 0x804C)))
        put(at + 2, rnd.choice((0, 5, 10, 20)), 1), put(at + 3, rnd.randrange(256), 1)
        put(at + 6, rnd.choice((2, 4, 6, 6, 7, rnd.randrange(256))), 1), put(at + 7, rnd.choice((0, 1, 5, 200)), 1)
        put(at + 8, rnd.choice((1, 3, 10, 40, 200))), put(at + 12, rnd.choice((rnd.getrandbits(16), 1 << rnd.randrange(16), get(at + 12))))
        put(at + 14, script := rnd.randrange(12)), put(body + 4, rnd.randrange(1, SCRIPTS[script]))
        put(body + 8, rnd.choice((10, 50, 200))), put(body + 0xA, rnd.choice((0, 0, 1)), 1), put(body + 0xB, rnd.choice((4, 4, 4, 0, 1, 2, 3)), 1)
        put(body + 0xC, rnd.randrange(4), 1), put(body + 0x13, 1 if i in scheduled() else rnd.choice((0, 1, 1)), 1), put(body + 0x12, rnd.choice((0, 0, 3)), 1)
        put(body, get(0x1742) + rnd.randrange(-3, 4)), put(body + 2, get(0x1740) + rnd.randrange(-3, 4))
        for counter in (0xE, 0xF, 0x10, 0x11):
            put(body + counter, rnd.randrange(4), 1)

    def gather():
        """Monster der Karte vor die Gruppe oder in ihre Naehe stellen, samt ihren Ereignissen."""
        everyone = [(i, c) for c in cells for i in objects(c) if get(thing(i), 1) & 0x80]
        here, front = around()
        px, py, facing = get(0x1742), get(0x1740), get(0x1744)
        dx, dy = ((0, 1), (1, 0), (0, -1), (-1, 0))[facing]
        spots_ = [64 * (py + n * dy) + px + n * dx for n in (1, 1, 1, 1, 2, 3)] + [64 * (py + b) + px + a for a, b in ((0, 1), (1, 0), (0, -1), (-1, 0), (1, 1), (0, 2), (2, 0), (0, -2), (-2, 0), (0, 3), (3, 0))]
        spots_ = [c for c in spots_ if c in floor_set and c != here]
        for i, c in rnd.sample(everyone, min(len(everyone), rnd.randrange(1, 6))) if spots_ else ():
            to = rnd.choice(spots_)
            o.call(0xFE, struct.pack(">HHH", i, c & 63, c >> 6))
            put(thing(i) + 18, cell(to) & 0xFFF), put(-0x37CA + 4 * to, cell(to) & ~0xFFF | i, 4)
            node = get(0x173F, 1)
            while node != 0x96:
                at = 0x1036 + 12 * node
                if get(at + 4, 1) in (1, 5) and get(at + 10) == i:
                    put(at + 5, to & 63, 1), put(at + 6, to >> 6, 1)
                node = get(at + 9, 1)
            vary(i)

    def due(monster, kind):
        """Das Ereignis dieses Monsters ist an der Reihe, also nicht mehr in der Warteschlange."""
        while True:
            node = get(0x173F, 1)
            while node != 0x96 and (get(0x1036 + 12 * node + 4, 1) != kind or get(0x1036 + 12 * node + 10) != monster[0]):
                node = get(0x1036 + 12 * node + 9, 1)
            if node == 0x96:
                return monster
            o.call(0x55E, struct.pack(">Bx", node))

    def battle():
        what, near = rnd.random(), beasts(4)
        put(0x1EB2, rnd.choice((2, 2, 4))), put(0x1E2E, rnd.choice((0, 0, 0, 5)))
        if near and rnd.random() < 0.15:
            vary(rnd.choice(near)[0])
        if what < 0.35:
            front = [i for i, x, y in near if 64 * y + x == around()[1]]
            if front and rnd.random() < 0.2:  # Monster mit eigenen Regeln fuer den Schaden, dazu die passende Waffe
                gfx, weapon = rnd.choice(((0x80B1, 1), (0x80B1, 0xA4), (0x80C5, 0xBB), (0x80C5, 0x89), (0x80BE, 0x8C), (0x80B2, 0x8C), (0x804B, 0x89)))
                for i in front:
                    put(thing(i), gfx), put(thing(i) + 2, 0, 1)
                for k in range(4):
                    if held := get(0x1758 + 0xA8 * k + 0x1A):
                        put(thing(held), weapon), put(thing(held) + 5, 1, 1)
            play(ATTACK, rnd.randrange(4), *answers())
        elif what < 0.45:
            held = [i for k in range(4) for n in (2, 3) if (i := get(0x1758 + 0xA8 * k + 0x16 + 2 * n))]
            k = rnd.randrange(4)
            if held and rnd.random() < 0.6:
                i = rnd.choice(held)
                for at in (0x1758 + 0xA8 * k + 0x16 + 2 * n for k in range(4) for n in (2, 3)):
                    if get(at) == i:
                        put(at, 0)
                put(0x1A22, i)
                play(THROW, i, k, rnd.randrange(4), rnd.choice((0, 0, 3)))
                put(0x1A22, 0)
        elif what < 0.75 and near:
            play(ACT, *due(rnd.choice(near), 1))
        elif what < 0.82 and near:
            play(ANIMATE, *due(rnd.choice(near), 5), rnd.randrange(3))
        elif what < 0.87 and near:
            i, x, y = rnd.choice(near)
            put(thing(i) + 8, rnd.choice((0, 0, -5, 1)))
            play(BURY, i, x, y, rnd.randrange(2))
        elif what < 0.92:
            play(rnd.choice((TURN, MOVE)), rnd.choice((0, 1, -1)) if rnd.random() < 0.5 else 1)
        else:
            play(TICK)

    def answers(bones=False):
        """Person (meist eine lebende) und Feld (meist freier Boden). bones: jemand mit Gebeinen in der Hand, andere stehen nicht zur Wahl"""
        alive = [p for p in range(4) if get(0x1758 + 0xA8 * get(0x1E74 + 2 * p) + 0x5F, 1) == 0]
        if bones:
            def held(p): return [i for n in (2, 3) if (i := get(0x1758 + 0xA8 * get(0x1E74 + 2 * p) + 0x16 + 2 * n))]
            alive = [p for p in alive if any(get(thing(i) + 5, 1) == 0x26 and get(thing(i) + 12) < 4 for i in held(p))]
        full = [c for c in floor if cell(c) & 0xFFF and cell(c) >> 20 & 0xFF == 0x0F]
        c = rnd.choice(full if full and rnd.random() < 0.5 else floor)
        return rnd.choice(alive * 4 + [4]), rnd.choice((0, *6 * ((c & 63) << 8 | c >> 6,)))

    def lay(c, kind, gfx, a=0, b=0, e=0, f=0, value=0):
        """Neues Objekt ans Ende der Liste eines Feldes: +10, +12, +14, +16, +7."""
        i = get(-0x6E68)
        put(-0x6E68, get(thing(i) + 18))
        o.poke(thing(i), struct.pack(">HHBBBBhHHHHH", gfx, 0, 0xF0, kind, 0, value, 0, a, b, e, f, 0))
        chain = list(objects(c))
        if chain:
            put(thing(chain[-1]) + 18, i)
        else:
            put(-0x37CA + 4 * c, cell(c) & ~0xFFF | i, 4)
        return i

    def conjure():
        """Einen Zauber sprechen oder etwas trinken, meist in einer Lage, in der er etwas bewirkt."""
        k, front = rnd.randrange(4), around()[1]
        at, usable = 0x1758 + 0xA8 * k, front in floor_set
        put(0x1A14, k), put(0x1EB2, rnd.choice((2, 2, 4)))
        if rnd.random() < 0.9:
            put(at + 0x5F, 0, 1), put(at + 0x4E, rnd.randrange(1, get(at + 0x50) + 1))
        put(at, rnd.randrange(4)), put(at + 0x5E, rnd.randrange(1, 25), 1), put(at + 0x6A, rnd.choice((0, 0, 1, 3, 0xFF)), 1)
        for stat in range(5):
            put(at + 0x64 + stat, rnd.randrange(3, 26), 1)
        for flag in (0x92, 0x96, 0x97):
            put(at + flag, rnd.randrange(2), 1)
        spell, potion = rnd.choice((*range(0x3C), 0x2B, 0x2B, 0x2B, 0x22, 0x22, 0x22, 0x12, 0x12)), rnd.choice((*range(0x80, 0xA0), 0x9E, 0x95))
        near = [i for i, x, y in beasts(1) if 64 * y + x == front]
        if final := near and rnd.random() < 0.2:  # Endgegner
            potion = rnd.randrange(0x8D, 0x91)
        if usable and rnd.random() < 0.85:
            for wanted, kind, gfx, more in (((0x16, 0x18), 0x10, 1, lambda: dict(b=2, e=rnd.randrange(12))), ((0x15,), 0x10, 1, lambda: dict(b=3, e=rnd.randrange(12))),
                                            ((0x29,), 0x1E, 1, lambda: dict(e=rnd.choice((1, 1, 0, 2))))):
                if spell in wanted or potion == 0x81 and 0x16 in wanted:
                    i = lay(front, kind, gfx, **more())
                    if kind == 0x10 and rnd.random() < 0.5:  # verkettete Felder
                        for _ in range(rnd.randrange(1, 4)):
                            to = rnd.choice(floor)
                            put(thing(i) + 16, to & 63), put(thing(i) + 7, to >> 6, 1)
                            i = lay(to, 0x10, 1, b=rnd.choice((2, 2, 2, 3)), e=rnd.randrange(12))
        if spell == 0x2C and rnd.random() < 0.7:
            free = [c for c in floor if cell(c) & 0xFFF == 0 and c + 64 in floor_set]
            if free:
                c = rnd.choice(free)
                put(0x1744, 2), put(0x1742, c & 63), put(0x1740, (c >> 6) + 1)
        for who_ in range(4):
            for slot in (2, 3):
                hand, what = 0x1758 + 0xA8 * who_ + 0x16 + 2 * slot, rnd.random()
                if (spell == 4 or potion == 0x8B) and what < 0.5:
                    put(hand, i := new(0)), put(thing(i) + 5, 0x26, 1), put(thing(i) + 12, rnd.choice((0, 1, 2, 3, 3, 4)))
                elif spell in (2, 0x33) and what < 0.6:
                    put(hand, i := new(0)), put(thing(i) + 5, 0x18, 1), put(thing(i) + 14, rnd.choice((0, 1, 1)))
        if spell == 0x12:
            put(0x1756, rnd.choice((0, 1, 1, 1)))
            for _ in range(5):  # moegliche Ziele, auf denen etwas steht
                lay(rnd.choice([c for c in floor if cell(c) >> 20 & 0xFF == 0x0F] or floor), rnd.choice((0x10, 0x11, 0x12, 0x17, 0x1F, 0x2F, 0x13, 0x0E)), 1, a=rnd.randrange(2))
        for i in range(60) if spell == 0x2E else ():
            put(-0x7FEC + 8 * i + 4, rnd.choice((0, 5, 900)))
        for i in near if spell == 0x2B else ():  # Groesse, bei der es auf das Wuerfeln ankommt
            put(thing(get(thing(i) + 16)) + 8, max(1, 10 * (get(at + 0x5E, 1) + rnd.randrange(-2, 3)) + rnd.randrange(10)))
        for i in near if spell == 0x22 else ():
            put(thing(i) + 2, rnd.randrange(3, 9), 1)
        if spell == 0x1A:
            put(-0x77B0 + 14 + 8, rnd.choice((0x6A, 0x6A, 0x65)), 1)
        if spell in (1, 0x20):
            put(0x1754, rnd.choice((0, 3, 500)))
        put(0x1A1E, rnd.choice((0, 1, 2, 3, 4)))
        if potion in range(0x8D, 0x91):
            put(0x1A1E, rnd.choice((*5 * (potion - 0x8C,), 0, 1, 2, 3, 4)))
        for i in near if rnd.random() < 0.4 else ():
            put(thing(i), rnd.choice((0x80B1, 0x80B2, 0x80BE, 0x80C5, 0x80C5, 0x80C5))), put(thing(i) + 8, rnd.choice((5, 100, 1000)))
        if final:
            put(thing(near[0]), 0x80C5)
        elif rnd.random() < 0.65:
            line = rnd.randrange(5)
            for i in range(5):
                put(at + 0x49 + i, rnd.choice((0xFF, rnd.randrange(0x3C))), 1)
            put(at + 0x49 + line, spell if rnd.random() < 0.98 else 0xFF, 1)
            play(CAST, line, *answers(spell == 4))
        if final or rnd.random() < 0.35:
            i = new(0)
            put(thing(i) + 5, 5, 1), put(thing(i) + 14, potion), put(thing(i) + 7, rnd.choice((1, 2, 0xFF)), 1), put(thing(i) + 16, rnd.choice((100, 3000)))
            put(0x1A24, rnd.randrange(4))
            play(USE, k, i, *answers(potion in (0x8B, 0x95)))

    leftovers = watch_leftovers(o, False)
    calls = {}
    def look(offset):
        nonlocal picture
        if offset == 0x2D46:
            picture = d.view().tobytes()

    # Beim Zeichnen gehoeren Bildwechsel, Loeschen und Kopieren der Ansicht dazu.
    o.open_routines(OPEN, real=(0x1DD16, 0x21E7E) + ((0x2D46, 0x203A0, 0x220F0, 0x230A0, 0x249DA) if drawn else ()))
    if drawn:
        o.on_return = look
    if not drawn:  # Grafik der Karten nicht laden, Strudel des Endgegners nicht zeichnen
        for offset in (0x1DD16, 0x21E7E, 0x2558C):
            o.uc.mem_write(S1 + offset, b"\x4e\x75")
    for offset in QUIET:
        o.uc.mem_write(S1 + offset, b"\x4e\x75")
    for offset, code in ((0x10BCE, "7000"), (0x10852, f"3039{ANSWERS:08x}"), (0x3B94, f"3039{ANSWERS + 2:08x}")):  # Zauberstab: abgebrochen
        o.uc.mem_write(S1 + offset, bytes.fromhex(code + "4e75"))
    o.uc.mem_write(S1 + 0x7E46, WITHOUT_ENDING)
    def number_text():
        """+0x28012: Zahlen, die auf dem Stapel zu Text werden, gehen in Meldungen ein."""
        at, digits = o.uc.reg_read(UC_M68K_REG_A0), o.uc.reg_read(UC_M68K_REG_D0) & 0xFF
        if STACK - 0x1000 < at < STACK:
            o.uc.mem_write(at, str(o.uc.reg_read(UC_M68K_REG_D1)).rjust(digits).encode() + b"\0")
    o.on_call[0x28012] = number_text
    picture = b""
    if fight:
        collect()
    begin()
    o.uc.mem_write(d.a5 + 0x48F, bytes([d.uc.mem_read(d.a5 + 0x48F, 1)[0] & ~4])), o.uc.mem_write(d.a5 + 0x496, b"\0\0")
    for _ in range(int(os.environ.get("BC_ROUNDS", 130)) if fight else 25 if drawn else 180):
        if get(0x1E5C) != number or free_objects() < (280 if fight else 150) or free_events() < 70:
            begin()
        cells = [c for c in range(4096) if cell(c) not in (0, 0x0FF00000)]
        floor = [c for c in cells if not cell(c) >> 28 & 1 and 0 < c & 63 < 63 and 0 < c >> 6 < 63]
        floor_set = set(floor)
        models = [c for c in range(64) if any(get(thing(i), 1) & 0x80 for i in objects(c))]
        stand(), shake(cells, floor), carry()
        if fight:
            arm(), gather()
            put(0x174A, rnd.choice((1, 1, 1, 2, 3, 4)))
            seed()
            for _ in range(20):
                if get(0x1E5C) == number and 0 < get(0x1742) < 63 and 0 < get(0x1740) < 63 and (not magic or free_objects() > 60):
                    conjure() if magic and rnd.random() < 0.7 else battle()
            continue
        seed()
        if drawn:
            put(0x174A, 1)
            play(TURN, 0)
        if rnd.random() < 0.1 and around()[1] in floor_set:  # Grube unter der Gruppe oeffnen
            pits = [i for c in cells for i in objects(c) if get(thing(i) + 5, 1) == 0x14 and not get(thing(i), 1) & 0x80]
            if pits:
                i = rnd.choice(pits)
                where = next(c for c in cells if i in objects(c))
                put(thing(i) + 10, 1), put(thing(i) + 16, 0), put(0x1742, where & 63), put(0x1740, where >> 6)
                n = get(0x83D, 1)
                if n:
                    o.poke(0x836 + 8 * n, bytes((rnd.choice((6, 8, 7)), 0, where & 63, where >> 6, 255, 0, 0)))
                    play(ACTION, n)
        for _ in range(12 if drawn else 15):
            if not (0 < get(0x1742) < 63 and 0 < get(0x1740) < 63):  # Kartenrand: im Spiel nicht erreichbar
                break
            what = rnd.random()
            if drawn and what < 0.35:  # Klick wie im Spiel, ueber die Mausbereiche
                x, y = rnd.randrange(208), rnd.randrange(140)
                views = [get(-0x77B0 + 14 * n + 2 * m) for n in range(3) for m in range(4)]
                if rnd.random() < 0.7:
                    n = rnd.randrange(3) * 4
                    x, y = views[n] + views[n + 2] // 2, views[n + 1] + views[n + 3] // 2
                area = next((get(at + 8, 1) for at in regions(o) if get(at) <= x < get(at) + get(at + 4)
                             and get(at + 2) <= y < get(at + 2) + get(at + 6) and get(at + 9, 1) & 0x20), 0)
                s.step(16, (AREA, x, y, 0), result(area))
                if area not in (0, 0x6C) and area >= 0x64:
                    play(CLICK, area)
            elif what < 0.45:
                play(MOVE, rnd.choice((0, 0, 0, 1, 2, 3)))
            elif what < 0.5:
                play(TURN, rnd.choice((-1, 1)))
            elif what < 0.65:
                play(TICK)
            elif what < 0.75 and not drawn:
                play(CLICK, handle() if rnd.random() < 0.6 else rnd.choice((0x64, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6B, 0x6D, 0x6E, 0x6F, 0x70)))
            elif what < 0.79:
                number_ = get(0x83D, 1) or 200
                keep = get(0x836 + 8 * number_ + 7, 1)
                o.poke(0x836 + 8 * number_, action(floor)[:7] + bytes([keep]))
                play(ACTION, number_)
            elif what < 0.86:
                found = [(c, get(thing(i) + 5, 1)) for c in cells for i in objects(c)
                         if get(thing(i) + 5, 1) in TRIGGERS and not get(thing(i), 1) & 0x80]
                if found:
                    c, kind = rnd.choice(found)
                    play(TRIGGER, c & 63, c >> 6, kind)
            elif what < 0.87:
                play(WAKE)
            elif what < 0.9:
                monsters = [(i, c) for c in floor for i in objects(c) if get(thing(i), 1) & 0x80]
                if monsters:
                    i, c = rnd.choice(monsters)
                    x, y = (c & 63) + rnd.randrange(-4, 5), (c >> 6) + rnd.randrange(-4, 5)
                    play(PATH, i, c & 63, c >> 6, x, y)
            elif what < 0.92:
                play(VITALS, rnd.randrange(4), rnd.randrange(-9, 200), rnd.randrange(-9, 20), rnd.randrange(-9, 20))
            elif what < 0.94:
                play(DAMAGE, rnd.randrange(4), rnd.choice((0, 1, 5, 50, 0xFFFF)), rnd.randrange(4, 7), rnd.randrange(2))
            elif what < 0.98:
                equip()
            else:
                held = [get(0x1758 + 0xA8 * k + 0x16 + 2 * n) for k in range(4) for n in range(18)] + [get(0x1A22), 0, 0]
                play(LOAD, rnd.randrange(4), rnd.choice(held), rnd.choice(held))
    return f"verworfen {lost}, Zuege {seen}, Aufrufe " + " ".join(f"{k:X}:{v}" for k, v in sorted(calls.items())) + f", Stapelreste {leftovers}"


def effect_steps(o, s, rnd, d, fill_pages, number):
    """Uebergaenge: jedes Bild der Bildfolge, zuletzt beide Flaechen und der Zufall (die Treppe verbraucht ihn)."""
    from amiga_display import HEAP
    d.real_time()
    frames = []
    def planes(shown):
        return b"".join(d.memory[at - HEAP:at - HEAP + 8000].tobytes() for at in d.planes(shown))
    d.on_frame = lambda: frames.append(zlib.crc32(planes(1)))
    def sound(uc, *_):  # +0x26C64: Nummer, Lautstaerke, Kanal
        number, volume, channel = struct.unpack(">3H", uc.mem_read(uc.reg_read(UC_M68K_REG_A7) + 4, 6))
        frames.append(0x50 << 24 | number << 16 | volume << 8 | channel)
    o.uc.hook_add(UC_HOOK_CODE, sound, None, S1 + 0x26C64, S1 + 0x26C64)
    calls = {0x237CE: (0,), 0x237E0: (0, 1), 0x23958: (0, 1), 0x23AC0: (0,), 0x23B28: (0,), 0x262C2: (0x35, 0x36), 0x262CC: (0x35, 0x36),
             0x2658C: (0,), 0x27B92: (0,), 0x26BCC: (0,), 0x26ADA: (0,), 0x26BA0: (0,)}
    longest, lost, bosses = 0, [], 0
    for number in (-number,):
        d.load(number)
        s.step(0)
        s.step(14, (number,))
        # Monster der Karte, eins ohne eigenes Bild (loest sich auf) und die Gegenstaende mit und ohne Flugbild
        models = [d.word(S1 + 0x2223E + 2 * i) for i in range(3)]
        moves = [(0x227DA, rnd.choice((*models, *models, 0xB9)) | rnd.choice((0, 0x8000)), rnd.randrange(4), rnd.randrange(5), rnd.randrange(4)) for _ in range(40)]
        moves += [(0x219B6, gfx, rnd.randrange(1, 7), rnd.randrange(2)) for gfx in range(0xD0) if o.uc.mem_read(S1 + 0x26FDE + gfx, 1) != b"\xff"]
        moves += [(0x21A78, kind, length, right) for kind in range(2) for length in range(1, 7) for right in range(2)]
        moves += [(0x255DA, image, 0, 0, 0, rnd.randrange(2)) for image in range(0x5F)]
        moves += [(0x255DA, image, 1, x, y, 0) for image, x, y in ((0, 0xCE, 0x53), (0x5B, 0xD4, 4), (0x5C, 0xD8, 0))]
        for routine, values in (*calls.items(), *((m[0], (m[1:],)) for m in moves)):
            for value in values:
                seed, state = rnd.getrandbits(16), rnd.getrandbits(48).to_bytes(6, "big")
                o.uc.mem_write(S1 + RNG_STATE, state)
                s.step(1, (int.from_bytes(state[:2], "big"), int.from_bytes(state[2:], "big")))
                fill_pages(seed)
                s.step(17, (seed,))
                frames.clear(), o.calls.clear()
                args = value if isinstance(value, tuple) else (value,)
                for register, a in zip((UC_M68K_REG_D1, UC_M68K_REG_D2), args[1:]):
                    o.uc.reg_write(register, a)
                try:
                    o.call(routine, struct.pack(f">{len(args)}H", *args), d0=args[0], limit=100_000_000)
                except (RuntimeError, UcError, IndexError, AssertionError) as e:
                    lost.append(f"{routine:x}{args}: {e}")
                    continue
                longest = max(longest, len(frames))
                last = planes(1) + planes(0) + bytes(o.uc.mem_read(S1 + RNG_STATE, 6))
                s.step(20, (routine, *args), wanted=b"".join(struct.pack(">I", v) for v in (*frames, zlib.crc32(last))))
        # Der Endgegner versinkt (Schleife in +0x7C40): Ansicht, schwarze Flaeche, Strudel, Monster
        for case in range(48) if 0xC5 in (m & 0xFF for m in models) else ():
            depth, turn, frame, seed = case // 4 % 3 + 1, case % 4, rnd.randrange(4), rnd.getrandbits(16)
            o.poke(0x1A20, struct.pack(">H", frame)), o.poke(0x1744, struct.pack(">H", rnd.randrange(4)))
            s.step(0)
            fill_pages(seed)
            s.step(17, (seed,))
            o.call(0x2D46, struct.pack(">H", 1), limit=100_000_000)
            o.call(0x214B4, struct.pack(">5H", 0x28, 9, 0x7F, 0x5E, 0))
            for register, a in ((UC_M68K_REG_D1, frame), (UC_M68K_REG_D2, 0), (UC_M68K_REG_D3, 0)):
                o.uc.reg_write(register, a)
            o.call(0x2558C, d0=0x5D)
            args = (0x80C5, depth, 0, 4, turn)
            o.call(0x220F0, struct.pack(">5H", *args), limit=100_000_000)
            last = planes(1) + planes(0) + bytes(o.uc.mem_read(S1 + RNG_STATE, 6))
            o.calls.clear()
            s.step(20, (0x220F0, *args), wanted=struct.pack(">I", zlib.crc32(last)))
            bosses += 1
    return f"laengste Folge {longest} Bilder, Endgegner {bosses}, verworfen {len(lost)} " + "; ".join(lost[:5])


def panel_steps(o, s, rnd, number=0, rounds=60):
    """Paneele: Figuren mit zufaelliger Ausruestung und Verfassung, das Original zeichnet wirklich. Verglichen
    werden beide Bildflaechen (320x200), Mausbereiche, Farbliste und Variablen.
 Mit number: die Hauptschleife des Originals auf dieser Karte, bedient mit zufaelligen Klicks und Tasten;
    negativ: die Uebergaenge mit den Bildern dieser Karte."""
    from amiga_display import Display
    d = Display(o)
    disk, saves = d.disk, ROOT / "re" / "captures" / "saves"
    image = bytearray(o.initial)
    for at, value in ((0x1E58, disk.DOS), (0x1E6C, disk.CONFIG), (0x1E68, d.take(200 * 12)), (0x1E7C, o.a4 + 0x1DAC),
                      (0x1E92, d.take(0x1000)), (0x1E96, d.take(0x1000)), (0x1E9A, d.take(0x1000))):
        image[0x7FFE + at:0x7FFE + at + 4] = value.to_bytes(4, "big")
    o.uc.mem_write(o.s2, bytes(image))
    disk.files |= {"CHARACTERSA": bytearray((saves / "CHARACTERSA").read_bytes()), "TempDungeons": bytearray(),
                   "OrigDungeonsA": bytearray((saves / "OrigDungeonsA").read_bytes())}
    bcdfs = (ROOT / "original" / "amiga" / "bcdfs").read_bytes()

    def get(at, size=2): return int.from_bytes(o.uc.mem_read(o.a4 + at, size), "big")
    def put(at, value, size=2): o.poke(at, (int(value) % (1 << 8 * size)).to_bytes(size, "big"))
    def thing(i): return -0x6E7A + 20 * i

    assert o.call(0x19E00, limit=50_000_000) & 0xFFFF == 0
    models = {}  # alle Gegenstaende des Spiels: Art -> (Datensatz)
    for source in range(1, 14):
        assert o.call(0x1900E, struct.pack(">H", 1), limit=50_000_000) & 0xFFFF == 0
        disk.files["TempDungeons"] = bytearray(bcdfs[52:])
        o.poke(0x1EDE, bcdfs[:52])
        o.call(0x1A578, struct.pack(">hh", -1, source), limit=50_000_000)
        disk.open_files.clear()
        for i in range(1, 700):
            data = bytes(o.uc.mem_read(o.a4 + thing(i), 20))
            kind = data[5]
            if not data[0] & 0x80 and int.from_bytes(data[:2], "big") and kind not in (*TRIGGERS, 0x10, 0x11, 0x12, 0x14, 0x17, 0x20, 0x21, 0x22, 0x2E, 0x2F):
                models.setdefault(kind, set()).add(data)
    models = {k: sorted(v) for k, v in sorted(models.items())}
    everything = [m for v in models.values() for m in v]
    o.poke(0x1EDA, bytes(4)), o.poke(0x1A28, bytes(16))
    portraits = d.long(d.a5) + 0x1390  # aus dem Spielstand
    s.step(0, given=bytes(o.uc.mem_read(portraits, 0x900)))
    s.step(14, (13,))
    regions, count = [0], {}
    o.uc.hook_add(UC_HOOK_CODE, lambda uc, *_: regions.__setitem__(0, uc.reg_read(UC_M68K_REG_A0) - o.a4), None, S1 + 0x1FF9C, S1 + 0x1FF9C)

    def item(kinds=None):
        """Neuer Gegenstand in den Datensaetzen ab 100."""
        nonlocal used
        fitting = [m for k in kinds or () for m in models.get(k, ())] or everything
        used += 1
        if number:  # auf der Karte liegen schon Objekte: ein freies nehmen
            used = get(thing(0) + 18)
            assert used
            put(thing(0) + 18, get(thing(used) + 18))
        o.poke(thing(used), rnd.choice(fitting))
        put(thing(used) + 18, 0)
        kind, at = get(thing(used) + 5, 1), thing(used)
        if kind == 5:
            put(at + 12, 5), put(at + 7, rnd.randrange(1, 6), 1)
            if o.uc.mem_read(S1 + 0x26EF2 + get(at), 1)[0] > 165:  # hinter den letzten Symbolen im Puffer kommen keine Bilder mehr
                put(at, 0x12)
        if kind == 0xC:  # Buchseite, zunaechst fuer niemanden
            put(at + 14, 0)
        if kind in (0x13, 0x23):  # leer, sonst zeigt der Inhalt auf beliebige andere Gegenstaende
            put(at + 12, 0)
        if kind == 0xE:
            put(at + 16, 0), put(at + 7, rnd.randrange(3), 1)
            if number:  # zum Essen: uebrige Bissen
                put(at + 16, bites := rnd.randrange(1, 3)), put(at + 7, rnd.randrange(bites, 3), 1)
        return used

    def scene():
        nonlocal used
        used = 99
        for k in range(4):
            at, top = 0x1758 + 0xA8 * k, rnd.randrange(1, 300)
            put(at + 0x4E, rnd.choice((0, 1, 2, top, top, rnd.randrange(1, top + 1)))), put(at + 0x50, top)
            for slot in range(18):
                fits = get(-0x7FFE + slot, 1)
                kinds = (0, 1, 2, 3, 0x24) if slot in (2, 3) and rnd.random() < 0.6 else (fits,)
                put(at + 0x16 + 2 * slot, item(kinds if rnd.random() < 0.8 or slot % 6 > 4 or fits == 0x2A else None) if rnd.random() < 0.6 else 0)
                if slot % 6 == 5 and get(-0x7FFE + slot, 1) not in models:
                    put(at + 0x16 + 2 * slot, 0)
            for slot in range(5):
                box = item((0x13,) if slot < 4 else (0x23,)) if rnd.random() < 0.6 else 0
                put(at + 0x3A + 2 * slot, box)
                if box:
                    inside = [item() for _ in range(rnd.randrange(5))]
                    for a, b in zip([box] + inside, inside + [0]):
                        put(thing(a) + (12 if a == box else 18), b)
                    for a, place in zip(inside, rnd.sample(range(16), len(inside))):
                        put(thing(a) + 6, place, 1)
                    put(thing(box) + 16, rnd.randrange(9))
            put(at + 0x44, rnd.choice((0xFF, 0, 1, 2, 3, 4)), 1), put(at + 0x45, rnd.randrange(3), 1)
            put(at + 0x47, rnd.randrange(15), 1), put(at + 0x48, rnd.randrange(1, 6), 1)
            for slot in range(5):
                put(at + 0x49 + slot, rnd.choice((0xFF, rnd.randrange(60))), 1)
            for field, limit in ((0x52, 2000), (0x54, 2000), (0x56, 1000)):
                put(at + field, rnd.choice((0, limit - 1, limit, 5000, 5001, 10000, 10001, -1, rnd.randrange(5000))))
            for slot in (0x58, 0x5A):
                put(at + slot, rnd.choice((0, 0, 0, 5, 27, 130)))
            put(at + 0x5C, rnd.choice((1, 23, 456, 65535))), put(at + 0x5E, rnd.randrange(1, 30), 1), put(at + 0x5F, rnd.randrange(4), 1)
            put(at + 0x60, rnd.choice((0, 0, 0, 1)), 1), put(at + 0x61, rnd.randrange(4, 8), 1), put(at + 0x62, rnd.randrange(-20, 100), 1)
            for i in range(5):
                usual = rnd.randrange(3, 26)
                put(at + 0x6E + i, usual, 1), put(at + 0x64 + i, rnd.choice((usual, usual, usual - 1, usual + 1, 0, -3, 26)), 1)
            put(at + 0x69, rnd.random() < 0.2, 1)
            for buff in range(0x82, 0x91):
                put(at + buff, rnd.random() < 0.3, 1)
            put(at + 0x97, rnd.random() < 0.4, 1), put(at + 0x9A, rnd.random() < 0.4, 1)
            put(at + 0xA0, rnd.choice((0, 7, 12345, 9999999)), 4)
        order = rnd.sample(range(4), 4)
        for k in range(4):
            put(0x1E74 + 2 * order[k], k), put(0x19F8 + 2 * k, order[k])
        for i in range(60):
            put(-0x7FEC + 8 * i + 4, rnd.choice((0, 0, 0, 3)))
        for i in range(15):
            put(-0x7E0C + 6 * i + 1, rnd.random() < 0.85, 1)
        for at, values in ((0x1744, range(4)), (0x174A, (1, 2, 3, 4, 10)), (0x1756, (0, 0, 0, 5)), (0x1A14, range(4)), (0x1A16, range(4)),
                           (0x1A1E, (0, 0, 4)), (0x1A24, range(5)), (0x1E28, (0, 0, 1)), (0x1E72, range(2))):
            put(at, rnd.choice(values))
        put(0x1A26, rnd.choice((0, 0, 0, 1, 3)), 1)

    def fill_pages(seed):
        """Beide Flaechen mit einem Muster fuellen, damit auch auffaellt, was nicht uebermalt wird."""
        i = np.arange(8000, dtype=np.uint32)
        for page in range(2):
            for p, at in enumerate(d.planes(page)):
                d.memory[at - HEAP:at - HEAP + 8000] = ((i * 0x9E37 + seed * 0x3D + page * 7919 + p * 104729) >> 5 & 0xFF).astype(np.uint8)

    from amiga_display import HEAP
    calls = {  # Routine: Argumente (ww = Stapel, r = D0 und D1), Vorbereitung
        0x148C8: ("ww", lambda: (rnd.randrange(2), rnd.randrange(2))),
        0x14DAC: ("ww", lambda: (rnd.choice((0, 0, 1)), rnd.randrange(2))),
        0x15102: ("w", lambda: (rnd.randrange(2),)),
        0x11FDC: ("", lambda: ()),
        0x152D8: ("", lambda: ()),
        0x1546C: ("ww", lambda: (rnd.randrange(2), rnd.randrange(2))),
        0x154C2: ("w", lambda: (rnd.randrange(2),)),
        0x0FDD8: ("w", lambda: (rnd.randrange(5),)),
        0x0FD40: ("ww", lambda: (rnd.randrange(4), rnd.randrange(5))),
        0x170A8: ("ww", lambda: (rnd.randrange(4), rnd.randrange(2))),
        0x3EBE: ("www", lambda: (rnd.choice((0, *range(100, used + 1))), rnd.randrange(4, 290), rnd.randrange(3, 170))),
        0x3FF2: ("www", lambda: (rnd.choice((0, *range(100, used + 1))), rnd.randrange(4, 290), rnd.randrange(3, 170))),
        0x23CF4: ("r", lambda: (rnd.randrange(5), rnd.randrange(2))),
    }
    used = 99
    if number < 0:
        return effect_steps(o, s, rnd, d, fill_pages, number)
    if number:
        return click_steps(o, s, rnd, number, d, get, put, thing, item, scene, fill_pages, regions, bcdfs)
    for _ in range(rounds):
        scene()
        s.step(0)
        seed = rnd.getrandbits(16)
        fill_pages(seed)
        o.uc.mem_write(d.a5 + 0x49E, b"\0\0\0\0\0\4")  # niemand ist als gefallen gezeichnet, kein Kompass zu sehen
        s.step(17, (seed,))
        for _ in range(12):
            routine = rnd.choice(tuple(calls))
            how, values = calls[routine]
            args = values()
            if routine in (0x1546C, 0x152D8) and rnd.random() < 0.7:
                put(0x1A14, rnd.randrange(1, 4)), put(0x1A16, get(0x1A14))
            if routine == 0x3FF2 and args[0] and rnd.random() < 0.6:  # Bildnummern mit eigenem Bild fuer "beschaeftigt"
                put(thing(args[0]), rnd.choice((8, 0x21, 0x47, 0xBB, 0x7E, 0x85, 0x86, 0x87, 0x88, 0x8A, 0x91, 0x92, 0x93)))
                put(thing(args[0]) + 5, 1, 1)
            s.step(0)
            o.uc.mem_write(d.a5 + 0x492, b"\0\0")
            if how == "r":
                o.uc.reg_write(UC_M68K_REG_D1, args[1])
                o.call(routine, d0=args[0])
            else:
                o.call(routine, b"".join(struct.pack(">h", a) for a in args), limit=20_000_000)
            count[routine] = count.get(routine, 0) + 1
            o.poke(0x1DAC, bytes(64)), o.poke(0x1A28, bytes(16))  # Textpuffer
            o.calls.clear()
            picture = d.view(320, 200, 1).tobytes() + d.view(320, 200, 0).tobytes()
            extra = struct.pack(">h", regions[0]) + bytes(o.uc.mem_read(d.a5 + 0x49E, 4)) + bytes(o.uc.mem_read(d.a5 + 0x492, 2))
            s.step(18, (routine, *(a & 0xFFFFFFFF for a in args)), zlib.crc32(picture + extra), given=picture if PICTURES else b"")
    return "Aufrufe " + " ".join(f"{k:X}:{v}" for k, v in sorted(count.items()))


def click_steps(o, s, rnd, number, d, get, put, thing, item, scene, fill_pages, regions, bcdfs, rounds=int(os.environ.get("BC_ROUNDS", 16))):
    """Die Hauptschleife +0xD6D8 laeuft wirklich, GetEvent +0x1FD06 bekommt Eingaben passend zum Bildschirm."""
    disk, saves = d.disk, ROOT / "re" / "captures" / "saves"
    TIMERS, LINK = d.a5 + 0x4F8, -0x74C0
    count, called, lost = {}, {}, []

    def areas():  # Liste, mit der das Original die Maus vergleicht: x, y, letztes x, y dahinter, Nummer, Tasten
        at, found = d.a5 + 0x158, []
        while True:
            entry = struct.unpack(">hhhhbB", o.uc.mem_read(at, 10))
            if entry[0] < 0:
                return found
            found.append(entry)
            at += 10

    def area(x, y, bit):
        return next((e[4] for e in areas() if e[5] & bit and e[0] <= x <= e[2] and e[1] <= y < e[3]), None)

    def choose():
        """Eingabe: Art, Daten, x, y. Alles, was der gezeigte Bildschirm anbietet, kommt gleich oft vor."""
        mode, what = get(0x174A), rnd.random()
        x, y = rnd.randrange(320), rnd.randrange(200)
        if get(0x1A26, 1) == 2 and what < 0.85:  # Raetsel: Antwort tippen, manchmal die richtige
            if not typing:
                riddle = next((i for i in objects(64 * get(0x1740) + get(0x1742)) if get(thing(i) + 5, 1) == 0x21), 0)
                table, answer = rnd.choice((-0x7932, -0x7932, -0x78DE)), 4 * (get(thing(riddle) + 7, 1) - 1)
                text = bytes(o.uc.mem_read(get(table + answer, 4), 20)).split(b"\0")[0] if rnd.random() < 0.3 else b""
                keys = bytes(o.uc.mem_read(o.a4 - 0x7BF1, 0x46))
                fix = [rnd.randrange(0x10, 0x1A), 0x41] * rnd.randrange(2)  # vertippt und geloescht
                typing.extend(fix + [keys.index(c) for c in text] + [0x44] if text else [rnd.choice((*range(0x10, 0x1A), *range(0x20, 0x29), 1, 0x40, 0x41, 0x44, 0x45, 0x4C))])
                if rnd.random() < 0.06:  # laenger, als hineinpasst
                    typing.extend(rnd.choices(range(0x20, 0x29), k=26))
            return 8, typing.pop(0), x, y
        if what < 0.08:
            return 1, 0, x, y
        if what < 0.13:
            return 8, rnd.choice((0x4D, 0x4C, 0x4F, 0x4E, 0x46, 0x5F, 0x4F, 0x4E, 0x50, 0x51, 0x52, 0x53, 0x54, 0x45, 0x20)), x, y
        if what < 0.16:
            timer = rnd.choice((1, 1, 2))
            o.uc.mem_write(TIMERS + 2 * timer, b"\0\0")
            return 0x800, timer, x, y
        if mode == 3 and get(0x1A18) == 0 and what < 0.6:
            return 0x400, 0, x, y
        right = what > 0.92
        bit = 0x80 if right else 0x20
        offered = [e for e in areas() if e[5] & bit]
        strikes = [e for e in offered if 0x3C <= e[4] <= 0x3F] if fighting else []
        panel = [e for e in offered if e[4] < 0x64] if rnd.random() < 0.9 else []
        wall = [e for e in offered if e[4] in (0x6A, 0x6E, 0x6F)]
        if wall and rnd.random() < 0.35:
            panel = wall
        if strikes and rnd.random() < 0.6:
            panel = strikes
        spells = [e for e in offered if 0x50 <= e[4] <= 0x54 or 0x3C <= e[4] <= 0x3F] if magical else []
        if spells and rnd.random() < 0.6:
            panel = spells
        if (panel or offered) and rnd.random() < 0.95:
            e = rnd.choice(panel or offered)
            held = get(thing(get(0x1A22)) + 5, 1) if get(0x1A22) else 0
            aim = [f for f in offered if f[4] == {0x30: 0x10, 5: 0x6E, 0x2B: 0x6E}.get(held)]
            if aim and rnd.random() < 0.6:  # Steintafel aufs Auge, Flasche und Opfergabe in den Brunnen
                e = rnd.choice(aim)
            elif final and mode == 2 and held == 5 and rnd.random() < 0.5:
                e = rnd.choice([f for f in offered if f[4] == 0x11] or [e])
            elif rnd.random() < (0.7 if mode == 10 else 0.3):  # was zum Gegenstand in der Hand oder zur Platzauswahl passt
                suits = {5: (0x11,), 0xE: (0x11,), 0x18: (0x11,), 0x30: (0x10,), 0xC: (5,), 0x13: range(0x14, 0x18), 0x23: (0x18,), 0x15: (9,), 0x1C: (0xE,), 0: ()}
                suits = range(4) if mode == 10 else suits.get(get(thing(get(0x1A22)) + 5, 1), range(0x1E, 0x2E))
                e = rnd.choice([f for f in panel if f[4] in suits] or [e])
            x, y = rnd.randint(e[0], e[2]), rnd.randrange(e[1], e[3])
        hit = area(x, y, bit)
        if right:
            return (0x80, 0, x, y) if hit is None else (4, hit, x, y)
        return (0x20, 0, x, y) if hit is None else (2, hit, x, y)

    fighting = magical = final = False
    log, left, typing, ending = [], 0, [], itertools.cycle((0x45, 0x20, 0x44))

    def objects(cell):
        i = get(-0x37CA + 4 * cell, 4) & 0xFFF
        while i:
            yield i
            i = get(thing(i) + 18)

    def event(uc, *_):
        nonlocal left
        if get(0x174A) == 10 or get(0x1A26, 1):  # Auswahltafel, Schriftrolle, Raetsel: Was jetzt zu sehen ist, ist nach der Antwort weg
            seen[0] = zlib.crc32(struct.pack(">I", seen[0]) + (choice := d.view(320, 200, 1).tobytes()))
            choices.append(choice)
        if left > 0:
            left -= 1
            kind, code, x, y = choose()
            log.append((kind, code, x, y))
        elif get(0x1A26, 1) == 2:  # Raetsel abbrechen; bei Fragen zum Handbuch geht das nur mit einer Antwort
            kind, code, x, y = 8, next(ending), 0, 0
            log.append((kind, code, x, y))
        elif get(0x174A) == 10:  # Platzauswahl abbrechen
            kind, code, x, y = 0x80, 0, 0, 0
        else:
            put(0x1E88, 1)
            kind, code, x, y = 0x200, 0, 0, 0
        uc.mem_write(uc.reg_read(UC_M68K_REG_A0), struct.pack(">HHHH", kind, code & 0xFFFF, x & 0xFFFF, y & 0xFFFF))

    def cursor():
        """Gegenstand am Mauszeiger aus den Spritedaten, Farben 16 bis 31."""
        if d.word(d.a5 + 0x128) == 0:
            return b""
        at, out = d.long(d.a5 + 0x6C) + 4, np.zeros((24, 32), np.uint8)
        for n in range(4):
            words = np.frombuffer(bytes(o.uc.mem_read(at + 0x68 * n, 96)), np.uint8).reshape(24, 2, 2)
            for p in range(2):
                out[:, 16 * (n // 2):16 * (n // 2) + 16] |= np.unpackbits(words[:, p], axis=1) << (2 * (n % 2) + p)
        return np.where(out, out + 16, 0).astype(np.uint8)[:, :24].tobytes()

    def snapshot():
        # Der Spielcode gehoert dazu: In ihm stehen Zufall und Tabellen, die beim Laden einer Karte wechseln
        return bytes(o.uc.mem_read(o.s2, o.size)), bytes(o.uc.mem_read(S1, o.s2 - S1)), d.memory.copy(), bytes(disk.files["TempDungeons"]), regions[0]

    def restore(before):
        o.uc.mem_write(o.s2, before[0]), o.uc.mem_write(S1, before[1])
        d.memory[:], disk.files["TempDungeons"], regions[0] = before[2], bytearray(before[3]), before[4]
        o.calls.clear(), log.clear(), typing.clear()

    def tidy():  # Zwischenspeicher fuer Texte, Dateinamen und den Mauszeiger (+0x27E54, 24 x 24 Bytes)
        o.poke(0x1DAC, bytes(64)), o.poke(0x1A28, bytes(0x240)), put(0x1EDA, 0, 4), disk.open_files.clear()

    def begin():
        put(0x1A26, 0, 1), put(0x1756, 0)
        disk.files |= {"CHARACTERSA": bytearray((saves / "CHARACTERSA").read_bytes()), "TempDungeons": bytearray(),
                       "OrigDungeonsA": bytearray((saves / "OrigDungeonsA").read_bytes())}
        assert o.call(0x19E00, limit=50_000_000) & 0xFFFF == 0
        assert o.call(0x1900E, struct.pack(">H", 1), limit=50_000_000) & 0xFFFF == 0
        disk.files["TempDungeons"] = bytearray(bcdfs[52:])
        o.poke(0x1EDE, bcdfs[:52])
        o.call(0x1A578, struct.pack(">hh", -1, number), limit=50_000_000)
        put(0x1A18, 1), put(0x1E60, 0), put(0x1E5E, 1), put(0x174E, 1), put(0x1E88, 0)
        o.uc.mem_write(d.a5 + 0x4A6, b"\0")
        tidy(), o.calls.clear()

    begin()
    assert get(0x1E5C) == number
    o.uc.mem_write(0xDFF006, b"\x9b\0")  # Strahl steht immer in der Zeile, auf die +0x2376C wartet
    o.uc.mem_write(d.a5 + 0x48F, bytes([d.uc.mem_read(d.a5 + 0x48F, 1)[0] & ~4])), o.uc.mem_write(d.a5 + 0x496, b"\0\0")
    o.open_routines(CLICK_OPEN)
    leftovers = watch_leftovers(o)

    d.real_time()
    choices, seen = [], [0]  # Auswahltafeln; Pruefsumme der zuletzt gezeigten Karte der Zauberersicht

    def look_at_map(uc, *_):
        """+0x1F898 fragt nach der Maustaste: Karte ansehen und irgendwo klicken."""
        if uc.reg_read(UC_M68K_REG_D0) & 0xFFFF != 1:
            return
        planes = np.frombuffer(bytes(uc.mem_read(d.long(d.a5 + 0x78), 0x18060 + 0x20D0 * 2)), np.uint8)
        front = sum(np.unpackbits(planes[0x8020 * p:0x8020 * (p + 1)]).reshape(400, 656) << p for p in range(3)).astype(np.uint8)
        stone = sum(np.unpackbits(planes[0x18060 + 0x20D0 * p:][:840]).reshape(20, 336) << p for p in range(2)).astype(np.uint8)
        assert (stone == np.tile(stone[:, :16], 21)).all()
        seen[0] = zlib.crc32(front.tobytes() + stone[:, :16].tobytes())
        x, y = rnd.randrange(320), rnd.randrange(200)
        uc.mem_write(d.a5 + 0x10A, struct.pack(">HH", x, y)), uc.mem_write(d.a5 + 0x14C, b"\1")
        log.append((2, 0, x, y))
    o.uc.mem_write(S1 + 0x7E46, WITHOUT_ENDING)
    for offset in (*CLICK_QUIET, 0x1FD06):
        o.uc.mem_write(S1 + offset, b"\x4e\x75")
    start = snapshot()
    o.uc.hook_add(UC_HOOK_CODE, event, None, S1 + 0x1FD06, S1 + 0x1FD06)
    o.uc.hook_add(UC_HOOK_CODE, look_at_map, None, S1 + 0x1F898, S1 + 0x1F898)
    wanted = {5: 0.25, 0xC: 0.06, 0xE: 0.08, 0x13: 0.1, 0x23: 0.06, 0x18: 0.08, 0x2C: 0.04, 0x30: 0.11, 0x2B: 0.06}

    def ahead():
        dx, dy = ((0, 1), (1, 0), (0, -1), (-1, 0))[get(0x1744)]
        return 64 * (get(0x1740) + dy & 63) + (get(0x1742) + dx & 63)

    def spots():
        """Felder vor Tafeln, Raetseln und Brunnen: Feld, Richtung."""
        for cell in range(4096):
            for i in objects(cell):
                kind = get(thing(i) + 5, 1)
                if get(thing(i), 1) & 0x80:
                    continue
                if kind in (0x20, 0x21):
                    yield cell, o.uc.mem_read(S1 + 0x20007 + (get(thing(i) + 4, 1) >> 4), 1)[0] - 5
                if kind == 0x1F:
                    for facing, step in enumerate((64, 1, -64, -1)):
                        if 0 <= cell - step < 4096 and get(-0x37CA + 4 * (cell - step), 4) and not get(-0x37CA + 4 * (cell - step)) >> 12 & 1:
                            yield cell - step, facing
    interesting = list(spots())

    def hold():
        if rnd.random() < 0.35:
            return put(0x1A22, 0)
        if rnd.random() < 0.04:
            put(0x1A1A, item((1,)))  # etwas, das sich dreht: sperrt die Tasten laenger
        near = [i for i in objects(ahead()) if get(thing(i) + 5, 1) == 0x1F and not get(thing(i), 1) & 0x80]
        kinds = (0x2B if get(thing(near[0]) + 14) else 5,) if near and rnd.random() < 0.7 else rnd.choices([(k,) for k in wanted] + [None], [*wanted.values(), 1 - sum(wanted.values())])[0]
        if kinds is None and rnd.random() < 0.6:  # passt an irgendeinen Platz
            kinds = (get(-0x7FFE + rnd.choice((*range(18), 16, 17, 17)), 1),)
        put(0x1A22, item(kinds))
        at = thing(get(0x1A22))
        if kinds == (get(-0x7FFE + 16, 1),) and rnd.random() < 0.5:
            put(at, 0xC0)
        if kinds == (0xC,):  # Buchseite fuer jemanden, der sie noch nicht kennt
            missing = []
            for k in range(1, 4):
                page = get(0x1758 + 0xA8 * k + 0x46, 1)
                while page != 0xFF:
                    if not get(-0x7E0C + 6 * page + 1, 1):
                        missing.append((k, get(-0x7E0C + 6 * page, 1)))
                    page = get(-0x7E0C + 6 * page + 4)
            k, page = rnd.choice(missing or [(0, 0)])
            put(at + 14, k), put(at + 12, page)
        if kinds == (0x18,):
            put(at + 12, rnd.randrange(1, 31))
        if kinds == (0x30,):  # Steintafel: Figur, Wirkung, Staerke, Text
            put(at + 7, rnd.choice((get(0x1A16), get(0x1A16), 0)), 1), put(at + 14, rnd.randrange(14)), put(at + 16, rnd.randrange(12)), put(at + 12, rnd.randrange(1, 12))
        if kinds == (0x2B,):
            if near:
                put(at + 12, get(thing(near[0]) + 14))
        if kinds == (5,):
            put(at + 14, rnd.choice((0x9E, 0x9E, *range(0x80, 0x96), *3 * tuple(range(0x95, 0xA0))))), put(at + 7, rnd.choice((0, 1, 2) if get(at) == 0x12 else (1, 2, 5)), 1), put(at, rnd.choice((get(at), 0x12, 0x12 if near else get(at))))
            put(at + 16, rnd.choice((100, 3000)))

    def fight(where):
        """Monster vor die Gruppe, Waffen in die Haende."""
        beasts = [(i, c) for c in range(4096) for i in objects(c) if get(thing(i), 1) & 0x80]
        for i, c in rnd.sample(beasts, min(len(beasts), rnd.randrange(1, 4))):
            if ahead() not in floor or ahead() == where:
                break
            o.call(0xFE, struct.pack(">HHH", i, c & 63, c >> 6))
            put(thing(i) + 18, get(-0x37CA + 4 * ahead(), 4) & 0xFFF), put(-0x37CA + 4 * ahead(), get(-0x37CA + 4 * ahead(), 4) & ~0xFFF | i, 4)
            body, node, awake = thing(get(thing(i) + 16)), get(0x173F, 1), 0
            while node != 0x96:
                at = 0x1036 + 12 * node
                if get(at + 4, 1) in (1, 5) and get(at + 10) == i:
                    put(at + 5, ahead() & 63, 1), put(at + 6, ahead() >> 6, 1)
                    awake = 1
                node = get(at + 9, 1)
            if not awake and get(0x173E, 1) != 0x96:
                o.call(0x5EA, struct.pack(">BxIBxBxBxBxH", 1, get(0x1750, 4) + rnd.randrange(1, 4), ahead() & 63, ahead() >> 6, 0, 0, i))
            put(body + 0x13, 1, 1), put(body + 0xB, rnd.choice((4, 4, 0, 1, 2, 3)), 1), put(body + 0xC, rnd.randrange(4), 1)
            put(thing(i) + 8, rnd.choice((1, 3, 20, 100))), put(thing(i) + 7, rnd.choice((0, 5)), 1)
        for k in range(4):
            at = 0x1758 + 0xA8 * k
            left = rnd.choice((0, 1, 0x25, 0x25, 0x28, 0x28))
            for slot, kind in ((2, 0x24 if left == 0x25 else rnd.choice((0, 0, 1, 2, 4, 0x28))), (3, left)):
                put(at + 0x16 + 2 * slot, i := item((kind,)))
                if kind in (0, 2) and rnd.random() < 0.2:  # zwei Waffen, die in der Schadenstabelle fehlen
                    put(thing(i), 0x86 if kind else 0x85)
            # Ab 328 Lebenspunkten rechnet das Original den Balken falsch und zerstoert Speicher
            put(at + 0x50, rnd.randrange(20, 200)), put(at + 0x5F, 0, 1), put(at + 0x4E, get(at + 0x50))
            put(at + 0x5E, level := rnd.randrange(1, 20), 1), put(at + 0xA0, int((1 << level + 7) * rnd.choice((0.2, 0.99, 1, 2.5))), 4)
            for stat in range(5):
                put(at + 0x64 + stat, rnd.randrange(3, 26), 1)

    def lay(c, kind, a=0, b=0, e=0, f=0, value=0):
        """Neues Objekt auf ein Feld, Angaben +10, +12, +14, +16 und +7."""
        i = item()
        o.poke(thing(i), struct.pack(">HHBBBBhHHHHH", 1, 0, 0xF0, kind, 0, value, 0, a, b, e, f, get(-0x37CA + 4 * c, 4) & 0xFFF))
        put(-0x37CA + 4 * c, get(-0x37CA + 4 * c, 4) & ~0xFFF | i, 4)
        return i

    def conjure(where):
        """Bereite Zauber und Zauberstaebe, dazu etwas, worauf sie wirken."""
        front = ahead()
        if front in floor and rnd.random() < 0.7:
            kind, more = rnd.choice(((0x10, dict(b=2, e=rnd.randrange(12))), (0x10, dict(b=3, e=rnd.randrange(12))), (0x1E, dict(e=1)),
                                     (0x2F, dict(a=0, e=rnd.randrange(5)))))
            lay(front, kind, **more)
        if rnd.random() < 0.6:
            put(0x1756, 1)
        spells = rnd.sample(range(0x3C), 20)
        for k in range(4):
            at = 0x1758 + 0xA8 * k
            put(at + 0x5F, 0, 1), put(at + 0x4E, get(at + 0x50)), put(at + 0x5E, rnd.randrange(1, 20), 1), put(at + 0x6A, rnd.choice((0, 0, 2, 0xFF)), 1)
            put(at + 0x50, rnd.randrange(20, 200)), put(at + 0x4E, rnd.randrange(5, get(at + 0x50) + 1))
            for i in range(5):
                put(at + 0x64 + i, rnd.randrange(3, 26), 1), put(at + 0x49 + i, spells.pop(), 1)
            for slot in (2, 3):
                hand, what = at + 0x16 + 2 * slot, rnd.random()
                if what < 0.55:  # Zauberstab mit bis zu drei Ladungen
                    put(hand, i := item((0, 1))), put(thing(i) + 5, 4, 1)
                    bits = sum(1 << b for b in rnd.sample([*range(3, 15), *range(16, 31)], rnd.randrange(1, 4)))
                    put(thing(i) + 12, bits & 0xFFFF), put(thing(i) + 14, bits >> 16), put(thing(i) + 16, rnd.randrange(1, 25))
                elif what < 0.7:
                    put(hand, i := item((0, 1))), put(thing(i) + 5, 0x26, 1), put(thing(i) + 12, rnd.randrange(5))
                elif what < 0.75:
                    put(hand, i := item((0x18,))), put(thing(i) + 14, 1)
        for c in floor:  # Ziele fuer den Teleport
            if rnd.random() < 0.5:
                put(-0x37CA + 4 * c, get(-0x37CA + 4 * c, 4) & 0xF00FFFFF | 0xF00000, 4)
        if rnd.random() < 0.4:  # Endgegner
            fight(where)
            bosses = [i for i in objects(ahead()) if get(thing(i), 1) & 0x80]
            for i in bosses:
                put(thing(i), 0x80C5), put(thing(i) + 8, 100)
            if bosses:
                stage = rnd.choice((1, 2, 3, 4, 4))
                put(0x1A1E, stage), put(0x1A22, i := item((5,))), put(thing(i) + 14, 0x8C + stage), put(thing(i) + 7, 5, 1)
                return True
        return False

    for _ in range(rounds):
        mirror = bytes(o.uc.mem_read(d.a5 + 0x48F, 1)), bytes(o.uc.mem_read(d.a5 + 0x496, 2))
        restore(start)
        o.uc.mem_write(disk.CONFIG + 0x58, bytes.fromhex("4D4C4F4E465F"))  # Tastenbelegung
        o.uc.mem_write(d.a5 + 0x48F, mirror[0]), o.uc.mem_write(d.a5 + 0x496, mirror[1])
        cells = [c for c in range(4096) if get(-0x37CA + 4 * c, 4) not in (0, 0x0FF00000)]
        floor = [c for c in cells if not get(-0x37CA + 4 * c) >> 12 & 1 and 0 < c & 63 < 63 and 0 < c >> 6 < 63]
        scene()
        for k in range(4):
            at = 0x1758 + 0xA8 * k
            if rnd.random() < 0.6:
                put(at + 0x4E, get(at + 0x50))
            if rnd.random() < 0.8:
                put(at + 0x5F, 0, 1)
            if rnd.random() < 0.7:
                put(at + 0x52, rnd.choice((rnd.randrange(1500, 5001), 2000, 2001, 4900, 4950))), put(at + 0x54, rnd.choice((rnd.randrange(1500, 5001), 2000, 2001, 4901))), put(at + 0x56, rnd.randrange(900, 10001))
            put(at + 0xA4, rnd.choice((0, 5, 2048, 20000)), 4)
            put(at + 0x49 + rnd.randrange(5), 0xFF, 1), put(at + 0x47, get(at + 0x46, 1), 1), put(at + 0x48, 1, 1)
            if k and rnd.random() < 0.5:  # eine Seite fehlt noch
                put(-0x7E0C + 6 * get(-0x7E0C + 6 * get(at + 0x46, 1) + 4) + 1, 0, 1)
        where = rnd.choice(floor)
        if interesting and rnd.random() < 0.45:
            where, facing = rnd.choice(interesting)
            put(0x1744, facing)
        put(0x1742, where & 63), put(0x1740, where >> 6), put(0x1A1E, 0), put(0x1A24, rnd.randrange(4)), put(0x1E9E, 0, 1)
        density = rnd.choice((0.1, 0.5, 0.95))  # Karte der Zauberersicht: Felder, die schon gesehen sind
        for c in {where, *(c for c in cells if rnd.random() < density)}:
            put(-0x37CA + 4 * c, get(-0x37CA + 4 * c, 4) & 0xF00FFFFF | rnd.randrange(0x18) << 20, 4)
        for i in {*objects(where), *objects(ahead())}:
            at, kind = thing(i), get(thing(i) + 5, 1)
            if get(at, 1) & 0x80:
                continue
            if kind == 0x20:
                put(at + 14, rnd.choice((0, 5, 20, 40)))
            if kind == 0x21:
                put(at + 2, rnd.randrange(3))
                if get(at + 14) != 0x2E:
                    put(at + 7, rnd.randrange(22), 1)
            if kind == 0x1F and get(at + 14) == 0:
                put(at + 7, rnd.choice((0, 1, 1, 2, 0xFF)), 1), put(at + 8, rnd.choice((0x9E, *range(0x80, 0x9E))))
        for k in range(4):
            if rnd.random() < 0.3:  # Ring, mit dem jeder Tafeln lesen kann, manchmal auf eine Figur beschraenkt
                put(0x1758 + 0xA8 * k + 0x38, i := item((get(-0x7FFE + 17, 1),))), put(thing(i), 0x5C), put(thing(i) + 16, rnd.choice((0, 0, 1, 2, 3)))
        put(0x1756, rnd.random() < 0.06), put(0x1E2A, rnd.randrange(2)), put(0x1754, rnd.choice((0, 3))), put(0x1E60, rnd.random() < 0.2)
        put(0x1E72, rnd.random() < 0.3), put(LINK, o.a4 - (0x76DE if get(0x1E72) else 0x76B4), 4)
        for at in (0x1E80, 0x1E82, 0x1E88):
            put(at, 0)
        hold()
        fighting = rnd.random() < 0.4
        if fighting:
            fight(where)
        magical = rnd.random() < 0.5
        final = magical and conjure(where)
        mode = 2 if final else rnd.choice((1, 1, 2, 2, 3, 4)) if not fighting else rnd.choice((1, 1, 1, 2, 3))
        if mode == 3:
            put(0x1A14, rnd.randrange(1, 4))
        put(0x1A16, get(0x1A14) if mode == 3 else rnd.randrange(4)), put(0x174A, mode), put(0x1A26, 0, 1)
        o.call(0x2D46, struct.pack(">h", 1), limit=20_000_000)  # legt die Mausbereiche der Ansicht fest
        state = rnd.getrandbits(48).to_bytes(6, "big")
        o.uc.mem_write(S1 + RNG_STATE, state)
        s.step(0), s.step(1, (int.from_bytes(state[:2], "big"), int.from_bytes(state[2:], "big")))
        s.step(9, given=start[3]), s.step(14, (number, 1, o.uc.mem_read(d.a5 + 0x4A6, 1)[0]))
        seed = rnd.getrandbits(16)
        fill_pages(seed)
        o.uc.mem_write(d.a5 + 0x492, b"\0\0"), o.uc.mem_write(d.a5 + 0x49E, b"\0\0\0\0\0\4"), o.uc.mem_write(d.a5 + 0x128, b"\0\0"), o.uc.mem_write(TIMERS, bytes(20))
        s.step(17, (seed,))
        routine, args = {1: (0x148C8, (0, 1)), 2: (0x14DAC, (0, 1)), 3: (0x1546C, (0, 1)), 4: (0x154C2, (0,))}[mode]
        o.call(routine, b"".join(struct.pack(">h", a) for a in args), limit=20_000_000)
        tidy(), o.calls.clear()
        s.step(18, (routine, *args))
        for turn in range(25):
            if turn:
                if rnd.random() < 0.1:
                    hold()
                if rnd.random() < 0.05:
                    put(0x1A26, rnd.choice((1, 2, 3)), 1)
                s.step(0)
            before, left = snapshot(), rnd.randrange(1, 9)
            if get(0x1A26, 1) != 2 and any(get(thing(i) + 5, 1) == 0x21 for i in objects(64 * get(0x1740) + get(0x1742))) and rnd.random() < 0.3:
                left = 40
            log.clear()
            seen[0] = 0
            try:
                o.call(0xD6D8, limit=12_000_000)
            except (RuntimeError, UcError, IndexError, AssertionError) as e:  # Lage, in der das Original haengt oder abstuerzt
                lost.append((e, [f"{k:x}/{c:x}" for k, c, *_ in log], get(0x174A)))
                restore(before)
                break
            tidy()
            for kind, *_ in log:
                count[kind] = count.get(kind, 0) + 1
            for c in o.calls:
                called[c[0]] = called.get(c[0], 0) + 1
            picture = d.view(320, 200, 1).tobytes() + d.view(320, 200, 0).tobytes()
            if choices and "BC_CHOICES" in os.environ:  # zur Fehlersuche: eine Auswahltafel statt der Endbilder
                picture = choices[min(int(os.environ["BC_CHOICES"]), len(choices) - 1)]
            choices.clear()
            extra = struct.pack(">h", regions[0]) + bytes(o.uc.mem_read(d.a5 + 0x49E, 4)) + bytes(o.uc.mem_read(d.a5 + 0x492, 2))
            o.uc.mem_write(TIMERS + 8, b"\0\0")  # Zeitgeber 4 gehoert den Luftblasen, die laufen im Port je Bild
            extra += bytes(o.uc.mem_read(TIMERS + 2, 18)) + bytes([d.uc.mem_read(d.a5 + 0x48F, 1)[0] >> 2 & 1, d.word(d.a5 + 0x496) & 0xFF])
            extra += bytes(o.uc.mem_read(S1 + RNG_STATE, 6)) + cursor() + struct.pack(">I", seen[0])
            s.step(19, tuple(v & 0xFFFFFFFF for e in log for v in e), zlib.crc32(picture), given=picture if PICTURES else b"", wanted=extra)
            put(0x1E88, 0)
    first = "\n   ".join(str(e) for e in lost[:8])
    return f"verworfen {len(lost)} {first}, Eingaben {count}, Aufrufe " + " ".join(f"{k:X}:{v}" for k, v in sorted(called.items())) + f", Stapelreste {leftovers}"


def sound_steps(o, s, rnd):
    """Tonroutinen und der Teil des Bildwechsels, der die Tonkanaele setzt (+0x1EEF0). Schritt 22: Art, Angaben."""
    from amiga_display import CUSTOM, Display
    d = Display(o)
    samples, silence, dma = d.long(d.a5 + 0x28), d.long(d.a5 + 0x74), [0]

    def control(uc, access, address, size, value, _):
        dma[0] = dma[0] | value & 15 if value & 0x8000 else dma[0] & ~value
    o.uc.hook_add(UC_HOOK_MEM_WRITE, control, None, CUSTOM + 0x96, CUSTOM + 0x97)

    def registers():
        out = b""
        for c in range(4):
            high, low, words, period, volume = (int(v) for v in d.regs[0x50 + 8 * c:0x55 + 8 * c])
            at = high << 16 | low
            at = 0xFFFFFF if at in (0, silence) else at - samples
            out += at.to_bytes(3, "big") + struct.pack(">HHBB", words, period, volume, dma[0] >> c & 1)
        return zlib.crc32(out)

    def step(*args): s.step(22, args, registers())
    code = bytes(o.uc.mem_read(S1, o.s2 - S1 - 4))
    o.uc.mem_write(o.s2, o.initial)
    s.step(0)
    for number in range(1, 14):  # Klaenge aus bcdfa und die der Monster jeder Karte
        d.load(number)
        s.step(22, (0, number), zlib.crc32(bytes(o.uc.mem_read(samples, d.long(S1 + 0x1DA02 + 0x28)))), given=code)
    # Das Original faengt mit Zustand 0 an, stellt also einmal Stille ein; der Port wartet auf den ersten Auftrag
    o.uc.mem_write(S1 + 0x1EF80, b"\xff" * 4)
    count = {}
    for case in range(3000):
        kind = rnd.randrange(1, 6) if rnd.random() < 0.6 else 1
        count[kind] = count.get(kind, 0) + 1
        if kind == 1:
            o.uc.reg_write(UC_M68K_REG_A6, CUSTOM), o.uc.reg_write(UC_M68K_REG_A5, d.a5)
            o.call(0x1EEF0)
            step(1)
        elif kind == 2:
            args = (rnd.randrange(14), rnd.randrange(65), rnd.randrange(4))
            o.call(0x26C64, struct.pack(">3H", *args))
            step(2, *args)
        elif kind in (3, 4):
            args = (rnd.choice((0x0A, *range(0x4A, 0x52), *range(0xAF, 0xC9))), rnd.randrange(65), rnd.randrange(4))
            o.call(0x26CEE if kind == 3 else 0x26E44, struct.pack(">3H", *args))
            step(kind, *args)
        else:
            for at, v in ((0x1740, rnd.randrange(20, 30)), (0x1742, rnd.randrange(20, 30)), (0x1744, rnd.randrange(4)), (0x1746, rnd.choice((0, 0, 0, 1, 2)))):
                o.poke(at, struct.pack(">H", v))
            args = (rnd.randrange(14), rnd.randrange(3) and 1, rnd.randrange(16, 34), rnd.randrange(16, 34))
            o.poke(-0x37CA + 4 * (args[3] * 64 + args[2]), struct.pack(">I", rnd.choice((0, 0, 0, 0x10000))))
            s.step(0)
            o.call(0x4AE, struct.pack(">4H", *args))
            step(5, *args)
    return f"Aufrufe {count}"


class MenuProgram:
    """Das Hauptprogramm BlackCrypt mit nachgestellten Bibliotheken: Ereignisse kommen aus einer Liste, jedes
    Warten auf den Bildwechsel haelt die Farben fest, jedes Warten auf ein Ereignis das ganze Bild."""
    PICTURE, BASES = 0x180000, {"exec": 0x140000, "dos": 0x150000, "graphics": 0x160000}
    MESSAGE, WINDOW, PORT, REPLY = 0x170000, 0x170100, 0x170200, 0x170300

    def __init__(self):
        names = [ROOT / "re" / "ghidra" / f"BlackCrypt_{part}.bin" for part in ("s1", "s2")]
        code, data = (n.read_bytes() for n in names)
        self.s2 = S1 + len(code) + 4
        self.a4 = self.s2 + 0x7FFE
        self.uc = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        self.uc.ctl_set_cpu_model(UC_CPU_M68K_M68000)
        self.uc.mem_map(0, 0x200000)
        self.uc.mem_write(S1, code)
        self.uc.mem_write(self.s2, data)
        self.uc.mem_write(0x100000, b"\x4e\x75" * 0x40000)  # jeder andere Bibliotheksaufruf kehrt sofort zurueck
        for at, value in ((-0x7F40, self.BASES["exec"]), (-0x7F3C, self.BASES["dos"]), (-0x7EFC, self.BASES["graphics"]),
                          (-0x7F8E, self.PICTURE), (-0x7F56, self.WINDOW), (-0x7F2C, self.REPLY)):
            self.long(self.a4 + at, value)
        for at, value in ((0x18C2, self.BASES["graphics"]), (0x18C6, 0), (0x18CA, self.PICTURE)):
            self.long(S1 + at, value)
        self.uc.mem_write(self.WINDOW, bytes(0x100))
        self.long(self.WINDOW + 0x56, self.PORT)
        self.uc.mem_write(self.PORT, bytes(32))
        self.uc.mem_write(self.MESSAGE, bytes(64))
        self.log, self.events, self.waiting = 0, [], False
        self.stored, self.writable, self.written = None, True, None
        for base, offset, what in (("exec", 0x13E, self.wait_port), ("exec", 0x174, self.get_message), ("graphics", 0x10E, self.wait_frame),
                                   ("graphics", 0x12C, self.clear), ("dos", 0x1E, self.open), ("dos", 0x2A, self.read), ("dos", 0x30, self.write)):
            at = self.BASES[base] - offset
            self.uc.hook_add(UC_HOOK_CODE, lambda *_, what=what: what(), None, at, at)

    def long(self, at, value): self.uc.mem_write(at, struct.pack(">I", value))
    def note(self, data): self.log = zlib.crc32(data, self.log)
    def colors(self): return bytes(self.uc.mem_read(S1 + 0x27E0, 64))
    def result(self, value): self.uc.reg_write(UC_M68K_REG_D0, value)
    def wait_frame(self): self.note(b"F" + self.colors())
    def clear(self): self.uc.mem_write(self.PICTURE, bytes(48000))

    def wait_port(self):
        self.note(b"W" + self.colors() + bytes(self.uc.mem_read(self.PICTURE, 48000)))
        self.waiting = True

    def get_message(self):
        if not self.waiting:
            return self.result(0)
        self.waiting = False
        if not self.events:
            self.uc.emu_stop()
            return
        key, x, y = self.events.pop(0)
        self.long(self.MESSAGE + 0x14, 0x400 if key else 8)
        self.uc.mem_write(self.MESSAGE + 0x18, struct.pack(">H6xhh", x if key else 0x68, x, y))
        self.result(self.MESSAGE)

    def open(self):
        self.result(int(self.writable if self.uc.reg_read(UC_M68K_REG_D2) == 0x3EE else self.stored is not None))

    def buffer(self): return self.uc.reg_read(UC_M68K_REG_D2), self.uc.reg_read(UC_M68K_REG_D3)

    def read(self):
        self.uc.mem_write(self.buffer()[0], self.stored)

    def write(self):
        self.written = bytes(self.uc.mem_read(*self.buffer()))

    def call(self, offset, stack=b""):
        self.log, self.waiting = 0, False
        self.clear()  # der vorige Lauf kann mitten im Menue geendet haben
        self.uc.mem_write(S1 + 0x27E0, bytes(64))
        self.uc.mem_write(STACK, END.to_bytes(4, "big") + stack)
        self.uc.reg_write(UC_M68K_REG_A7, STACK)
        self.uc.reg_write(UC_M68K_REG_A4, self.a4)
        self.uc.emu_start(S1 + offset, END, count=60_000_000)
        return self.uc.reg_read(UC_M68K_REG_PC) == END


def menu_steps(o, s, rnd):
    """Schritt 21: Art, dann je Ereignis eine Zahl (Bit 31 Taste, sonst x << 16 | y). Eingabe und Ausgabe: Konfiguration."""
    m = MenuProgram()
    config = m.a4 - 0x7F4A
    counts = {}

    def step(what, offset, stack, events, given=b"", argument=0):
        m.events = list(events)
        done = m.call(offset, stack)
        counts[what] = counts.get(what, 0) + 1
        after = b"" if what == 1 else bytes(m.uc.mem_read(config, 8)) + (m.written or b"")
        row = m.uc.reg_read(UC_M68K_REG_D0) & 0xFFFF if done and what == 0 else 0
        s.step(21, (what, argument, done, len(events) - len(m.events), *((1 << 31 | x) if key else x << 16 | y for key, x, y in events)),
               zlib.crc32(struct.pack(">IH", m.log, row)), given=given, wanted=after)

    def click(row=None):
        if row is not None and rnd.random() < 0.7:
            return (0, rnd.randrange(72, 256), 64 + 16 * row + rnd.randrange(8))
        return (0, rnd.randrange(320), rnd.randrange(200))

    m.uc.mem_write(config, bytes.fromhex("4d4c4f4e465f0100"))  # Festplatte: fuenf Spielstaende
    for which in (1, 2, 3, 4, 6) * 12:
        events = [click(rnd.randrange(7)) for _ in range(rnd.randrange(1, 9))]
        if which == 1:  # Zeile 5 gibt es nicht, das Original haengt danach
            events = [e for e in events if e[2] >> 3 != 16]
        given = bytes(m.uc.mem_read(config, 8))
        step(0, 0xF40, struct.pack(">H", which), events, given, which)
    for text in (b"DISK IS\0WRITE PROTECTED\0\0", b" \0 \0 \0 \0CLICK THE MOUSE\0TO BEGIN\0\0", b"PLEASE LOAD IN\0A GAME SAVE\0\0") * 4:
        m.uc.mem_write(0x178000, text)
        hint = rnd.randrange(2)
        m.uc.mem_write(m.REPLY + 0x16, struct.pack(">HI", 1 - hint, 0x178000))
        step(1, 0x14B4, bytes(4), [click(rnd.randrange(7)) for _ in range(8)], text, hint)
    for case in range(60):
        given = bytes(rnd.sample(range(0x45), 6)) + bytes([1, rnd.randrange(2)])
        m.uc.mem_write(config, given)
        m.stored = None if case % 3 else bytes(rnd.sample(range(0x45), 6)) + bytes([1, rnd.randrange(2)])
        m.writable, m.written = case % 4 != 0, None
        events = []
        for _ in range(rnd.randrange(1, 9)):
            row = rnd.randrange(5)
            events.append((0, rnd.randrange(72, 256), 64 + 16 * row + rnd.randrange(8)))
            if row == 0:  # Tasten: sechs verschiedene, mit Wiederholungen, F-Tasten und manchmal Esc
                keys = []
                while len(keys) < 6:
                    code = rnd.choice((*keys, 0x50, 0x54, 0x4F, 0x55, 0x45 if rnd.random() < 0.15 else 0x11, *(rnd.randrange(0x45) for _ in range(4))))
                    events.append((1, code, 0))
                    if code == 0x45:
                        break
                    if code not in keys and not 0x50 <= code <= 0x54:
                        keys.append(code)
            elif row in (2, 3) and (m.writable if row == 2 else m.stored is not None) or row == 4:
                break
            elif row in (2, 3):
                events.append((0, 5, 5 + 16 * 4))  # Meldung wegklicken
        step(2, 0x12E6, b"", events, given + bytes([m.writable]) + (m.stored or b""))
    return f"Laeufe {counts}"


def creation_steps(o, s, rnd, rounds=int(os.environ.get("BC_ROUNDS", 40))):
    """Schritt 23: Gruppenerstellung bcdfp. Jeder Lauf: Eingaben je Bild (Maus x << 17 | y << 9 | Taste gedrueckt << 8 | Tastennummer);
    verglichen werden je Bild Farben und Namensstrich, bei jedem Bildwechsel das Bild, am Ende beide Dateien."""
    from amiga_display import CUSTOM, EXEC, Blitter
    code, data = ((ROOT / "re" / "ghidra" / f"bcdfp_{part}.bin").read_bytes() for part in ("s1", "s2"))
    s2 = S1 + len(code) + 4
    a4 = s2 + 0x7FFE
    files = {name: (ROOT / "original" / "amiga" / name).read_bytes() for name in ("bcdfo", "bcdfs")}
    letters = [struct.unpack_from(">H", data, 0xD2 + 2 * i)[0] for i in range(26)]
    counts = {"Bilder": 0, "Laeufe": 0}
    DOS, STUB, REPLY = 0x150000, 0x170000, 0x171000

    def one(human):
        uc = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        uc.ctl_set_cpu_model(UC_CPU_M68K_M68000)
        uc.mem_map(0, 0x200000)
        uc.mem_map(0xBFD000, 0x2000)
        b = Blitter(uc)
        class Host: pass
        host = Host()
        host.uc = uc
        uc.mem_write(S1, code)
        uc.mem_write(s2, data)
        uc.mem_write(0x100000, b"\x4e\x75" * 0x40000)
        disk = Disk(host, game=False)
        disk.files = {k: bytearray(v) for k, v in files.items()}
        def put(at, value, size=4): uc.mem_write(at, (value % (1 << 8 * size)).to_bytes(size, "big"))
        uc.hook_add(UC_HOOK_CODE, lambda *_: uc.reg_write(UC_M68K_REG_D0, b.take(uc.reg_read(UC_M68K_REG_D0))), None, EXEC - 0xC6, EXEC - 0xC6)
        uc.hook_add(UC_HOOK_CODE, lambda *_: uc.reg_write(UC_M68K_REG_D0, EXEC), None, EXEC - 0x228, EXEC - 0x228)
        put(4, EXEC), put(a4 - 0x71E0, DOS), put(a4 - 0x792A, EXEC)

        def call(offset, d0=0, stack=b"", limit=200_000_000, a5=True):
            uc.mem_write(STACK, END.to_bytes(4, "big") + stack)
            uc.reg_write(UC_M68K_REG_A7, STACK), uc.reg_write(UC_M68K_REG_A4, a4), uc.reg_write(UC_M68K_REG_D0, d0)
            if a5:
                uc.reg_write(UC_M68K_REG_A5, b.long(S1 + 0x35CE)), uc.reg_write(UC_M68K_REG_A6, CUSTOM)
            try:
                uc.emu_start(S1 + offset, END, count=limit)
            except UcError as e:
                raise RuntimeError(f"{e} bei S1+{uc.reg_read(UC_M68K_REG_PC) - S1:#x}")
            assert uc.reg_read(UC_M68K_REG_PC) == END, hex(offset)
            return uc.reg_read(UC_M68K_REG_D0) & 0xFFFF

        # Bildwechsel: die Warteschleifen rufen den Interrupt +0x26EE selbst auf
        uc.mem_write(S1 + 0x2746, b"\x4e\x75")  # rts statt rte
        uc.mem_write(STUB, bytes.fromhex("4e71 4eb9") + (S1 + 0x26EE).to_bytes(4, "big") + bytes.fromhex("4e71 4e75"))
        jump = b"\x4e\xb9" + STUB.to_bytes(4, "big")
        for at in (0x35AA, 0x35C4, 0x3F4C, 0x3F9A, 0x3250):
            uc.mem_write(S1 + at, jump)
        uc.mem_write(S1 + 0x3256, b"\x60\xf2")
        assert call(0x2068, d0=b.take(0x20000)) == 0
        call(0x214C)
        a5 = b.long(S1 + 0x35CE)
        for at in (0x2D44, 0x2820, 0x2A8E, 0x237A, 0x352E):
            call(at)

        log, inputs = 0, []
        copper, lines = b.long(a5 + 0x454), b.long(a5 + 0x434)

        def rect(i): return struct.unpack_from(">HHHHB", data, 14 * i)
        mouse, plan, held = [123, 70], [], set()

        def aim(i):
            x, y, w, h, _ = rect(i)
            return rnd.randrange(x, x + w), rnd.randrange(y, y + h)

        def think():  # naechste Handlung: Liste von Eingaben je Bild
            kind = rnd.random()
            if kind < 0.25:
                return [(*aim(rnd.randrange(9)), 1, 0xFF)]
            if kind < 0.5:  # Pfeile, oft am selben
                k, i = rnd.randrange(4), rnd.randrange(10)
                ax, ay = struct.unpack_from(">HH", data, 0x11E + 4 * i)
                x, y = 0x80 + ax + rnd.randrange(-1, 15), 49 * k + 5 + ay + rnd.randrange(-1, 11)
                return [(x, y, n & 1 ^ 1, 0xFF) for n in range(2 * rnd.randrange(1, 14))]
            if kind < 0.55:
                return [(*aim(rnd.randrange(9, 14)), 1, 0xFF)]
            if kind < 0.6:
                return [(rnd.randrange(317), rnd.randrange(197), 1, 0xFF)]
            if kind < 0.75:
                return [(*mouse, 0, 0xFF)] * rnd.randrange(80)
            keys = []
            for _ in range(rnd.randrange(1, 14)):
                key = rnd.choice((*letters, *letters, 0x40, 0x40, 0x41, 0x46, rnd.randrange(0x60), rnd.choice((0x44, 0x4C, 0x4D))))
                shift = rnd.choice((0x60, 0x61)) if key in (0x41, 0x46) and rnd.random() < 0.5 else None
                keys += [shift] if shift else []
                keys += [key, key | 0x80]
                keys += [shift | 0x80] if shift else []
            return [(*mouse, 0, key) if rnd.random() < 0.8 else (*mouse, 0, 0xFF) for key in keys]

        def before(*_):
            nonlocal log, plan
            state = bytes(uc.mem_read(copper, 128))[2::4] + bytes(uc.mem_read(copper, 128))[3::4]
            if b.word(a5 + 0x42E):
                state += bytes(uc.mem_read(lines, 56))
            log = zlib.crc32(state, log)
            if "BC_TRACE" in os.environ:
                print("Bild", len(inputs), f"{log:08x}", state.hex())
            if len(inputs) < 30:
                step = (*mouse, rnd.random() < 0.2, rnd.choice((0xFF, 0xFF, 0x20, 0x44)))
            else:
                if not plan:
                    plan = [(*aim(14), 1, 0xFF)] if len(inputs) > human else think() + [(*mouse, 0, 0xFF)]
                step = plan.pop(0)
            mouse[:] = min(step[0], 316), min(step[1], 196)  # weiter kommt der Zeiger nicht
            left, key = int(step[2]), step[3]
            inputs.append(mouse[0] << 17 | mouse[1] << 9 | left << 8 | key)
            put(a5 + 0x82, mouse[0], 2), put(a5 + 0x84, mouse[1], 2)
            put(0xBFE001, 0 if left else 0x40, 1), put(CUSTOM + 0x16, 0x400, 2)
            raw = ((key << 1 | key >> 7) & 0xFF) ^ 0xFF
            put(0xBFED01, 0x88 if key != 0xFF else 0, 1), put(0xBFEC01, raw, 1)
            before.flip = bool(uc.mem_read(a5 + 0x3E5, 1)[0])

        def after(*_):
            nonlocal log
            if before.flip:
                pointers = b.long(a5 + 0x3FE)
                planes = [b.word(pointers + 8 * p + 2) << 16 | b.word(pointers + 8 * p + 6) for p in range(6)]
                page = b"".join(bytes(uc.mem_read(p, 8000)) for p in planes)
                if "BC_TRACE" in os.environ and len(inputs) == int(os.environ["BC_TRACE"]):
                    (ROOT / "build" / "seite_original.bin").write_bytes(page)
                log = zlib.crc32(page, log)
                counts["Bilder"] += 1

        uc.hook_add(UC_HOOK_CODE, before, None, STUB, STUB)
        uc.hook_add(UC_HOOK_CODE, after, None, STUB + 8, STUB + 8)
        call(0x14DA, a5=False)
        call(0x3F36, d0=1), call(0x2680, d0=1), call(0x2676), call(0x3572)
        call(0x139A, a5=False)
        call(0x2680), call(0x3F36)

        # +0x102E schreibt die Dateien; die Nachrichten an das Hauptprogramm fallen weg
        uc.mem_write(S1 + 0xF96, bytes.fromhex("70014e75"))
        for at in (0xF08, 0xECC, 0xE90):
            uc.mem_write(S1 + at, b"\x4e\x75")
        put(a4 - 0x78FA, REPLY), put(a4 - 0x78F6, b.take(0x40000)), put(REPLY + 0x5E, 1, 1)
        assert call(0x102E, a5=False) == 0
        written = {k: bytes(v) for k, v in disk.files.items() if k not in files}
        assert written["OrigDungeonsA"] == files["bcdfs"][52:], written.keys()
        counts["Laeufe"] += 1
        s.step(23, inputs, log, wanted=written["CHARACTERSA"])

    # Ein Schritt fasst 255 Zahlen, deshalb stehen die Eingaben in der Eingabedatei
    plain = s.step
    s.step = lambda routine, inputs, log, wanted: plain(routine, (), log, given=b"".join(struct.pack(">I", i) for i in inputs), wanted=wanted)
    for n in range(rounds):
        one(rnd.randrange(100, 1500))
    return f"{counts}"


def show_steps(o, s, rnd, rounds=6):
    """Schritt 24: Intro (0, bcdfq) und Abspann (1, bcdfu) ganz durch. Eingabe: Maustasten je Bild; verglichen werden je Bild Farben, Bild und
    Tonregister. Ein Bild = WaitTOF oder ein Umlauf einer Warteschleife; der Zeitgeber der Musik laeuft im Takt der Bilder mit."""
    from amiga_display import CUSTOM, EXEC, Blitter
    DOS, GFX, STUB, WAITS, FLAGS, WINDOW = 0x150000, 0x160000, 0x170000, 0x170100, 0x170200, 0x171000
    lengths = []

    def one(kind, clicks):
        name, handler, wait, module_at, start = (("bcdfq", 0xAD2, 0x834, 0x1346, 0x11EC), ("bcdfu", 0x163C, 0x139E, 0x1ED4, 0x1D7A))[kind]
        code, data = ((ROOT / "re" / "ghidra" / f"{name}_{part}.bin").read_bytes() for part in ("s1", "s2"))
        s2, low_at, high_at = S1 + len(code) + 4, module_at - 8, module_at - 4
        uc = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        uc.ctl_set_cpu_model(UC_CPU_M68K_M68000)
        uc.mem_map(0, 0x200000)
        uc.mem_map(0xBFD000, 0x2000)
        begun, shown, state = [(0, 0)] * 4, bytearray(64), {"log": 0, "timer": 0, "frames": 0, "blend": 0, "base": 0, "on": [0] * 4}

        class Machine(Blitter):
            def _custom(self, uc, access, address, size, value, extra):
                r = (address - CUSTOM) >> 1
                if size == 1:  # ein Byte steht auf beiden Haelften des Busses
                    self.regs[r] = value & 0xFF
                    return
                super()._custom(uc, access, address, size, value, extra)
                if r == 0x96 >> 1:
                    for c in range(4):
                        if value >> c & 1:
                            state["on"][c] = value >> 15 & 1
                            if value & 0x8000:
                                begun[c] = (sample(c), 2 * int(self.regs[0x52 + 8 * c]))

        b = Machine(uc)
        def sample(c):
            at = int(b.regs[0x50 + 8 * c]) << 16 | int(b.regs[0x51 + 8 * c])
            return 0 if at in (0, s2) else at - state["base"] + 4
        def put(at, value, size=4): uc.mem_write(at, (value % (1 << 8 * size)).to_bytes(size, "big"))
        def reg(r): return uc.reg_read(r)
        def hook(at, what): uc.hook_add(UC_HOOK_CODE, lambda *_: what(), None, at, at)
        def result(value): uc.reg_write(UC_M68K_REG_D0, value)
        uc.mem_write(S1, code)
        uc.mem_write(s2, data)
        uc.mem_write(0x100000, b"\x4e\x75" * 0x40000)

        class Host: pass
        host = Host()
        host.uc = uc
        disk = Disk(host, game=False)
        disk.files = {n: bytearray((ROOT / "original" / "amiga" / n).read_bytes()) for n in ("bcdfr", "bcdfv")}
        hook(EXEC - 0x228, lambda: result(DOS if bytes(uc.mem_read(reg(UC_M68K_REG_A1), 3)) == b"dos" else GFX))
        hook(EXEC - 0x1F2, lambda: result(0x168000))
        hook(0x168000 - 6, lambda: result(0))
        def load_colors():
            n = 2 * (reg(UC_M68K_REG_D0) & 0xFFFF)
            shown[:n] = uc.mem_read(reg(UC_M68K_REG_A1), n)
        hook(GFX - 0xC0, load_colors)
        hook(GFX - 0x12C, lambda: uc.mem_write(reg(UC_M68K_REG_A1), bytes(reg(UC_M68K_REG_D0))))
        put(4, EXEC), put(EXEC + 0x212, 50, 1)
        planes = b.take(0x1D000)
        uc.mem_write(WINDOW, bytes(0x100))
        put(WINDOW + 0x14, planes)

        inputs = bytearray()
        def before():
            log = zlib.crc32(bytes(shown) + bytes(uc.mem_read(planes, 48000)), state["log"])
            for c in range(4):
                length, period, volume = (int(b.regs[0x50 + 8 * c + k]) for k in (2, 3, 4))
                log = zlib.crc32(struct.pack(">IIIHHHB", *begun[c], sample(c), length, period, volume, state["on"][c]), log)
            state["log"] = log
            if "BC_TRACE" in os.environ:
                print("Bild", len(inputs), f"{log:08x}", bytes(shown[:20]).hex(), begun, state["on"], f"{zlib.crc32(uc.mem_read(planes, 48000)):08x}",
                      [int(x) for x in b.regs[0x50:0x70]])
                if os.environ["BC_TRACE"] == str(len(inputs)):
                    (ROOT / "build" / "seite_original.bin").write_bytes(uc.mem_read(planes, 48000))
            left = rnd.random() < clicks
            right = rnd.random() < clicks
            inputs.append(left | right << 1)
            put(0xBFE001, 0 if left else 0x40, 1), put(CUSTOM + 0x16, 0 if right else 0x400, 2)
            ticks = 0
            if b.long(S1 + module_at):
                latch = uc.mem_read(b.long(S1 + high_at), 1)[0] << 8 | uc.mem_read(b.long(S1 + low_at), 1)[0]
                state["timer"] += 709379
                while state["timer"] >= 50 * (latch + 1):
                    state["timer"] -= 50 * (latch + 1)
                    ticks += 1
            put(FLAGS, ticks, 2)
        def begin():
            state["base"], state["timer"] = reg(UC_M68K_REG_A0), 0
            begun[:], state["on"] = [(0, 0)] * 4, [0] * 4
            b.regs[0x50:0x70] = 0
        hook(S1 + start, begin)
        def bovp():
            put(FLAGS + 2, state["blend"] % 16 % 3 == 0, 2)
            state["blend"] += 1

        def at(address): return address.to_bytes(4, "big")
        stub = bytes.fromhex("48e7fffe 4e71") + (b"\x4e\xb9" + at(S1 + 0xEEA) if kind else b"\x4e\x71" * 3)
        stub += bytes.fromhex("4a79") + at(FLAGS) + bytes.fromhex("670e 5379") + at(FLAGS) + b"\x4e\xb9" + at(S1 + handler) + bytes.fromhex("60ea 4cdf7fff 4e75")
        uc.mem_write(STUB, stub)
        hook(STUB + 4, before)
        frame = b"\x4e\xb9" + at(STUB)
        uc.mem_write(GFX - 0x10E, b"\x4e\xf9" + at(STUB))
        uc.mem_write(STUB + 0x80, bytes.fromhex("4e71 4a79") + at(FLAGS + 2) + bytes.fromhex("6706 4ef9") + at(STUB) + b"\x4e\x75")
        hook(STUB + 0x80, bovp)
        uc.mem_write(GFX - 0x192, b"\x4e\xf9" + at(STUB + 0x80))
        # Warteschleifen: (Stelle, jsr statt jmp, Bedingungen zum Verlassen)
        loops = (((0x306, 0, "4a6d0022 6710 4a6d0024 660a"), (0xE4, 1, "4a6d0024 660a"), (0xFE, 1, "4a6d0024 660a")),
                 ((0xA72, 0, "4a6d0026 670a"), (0xA7A, 0, "4a6d0026 6710 4a6d0028 660a"), (0xAFC, 1, "0c10000f 670a"), (0x1270, 1, "4a6d0028 660a")))[kind]
        place = WAITS
        for where, call, leave in loops:
            leave = bytes.fromhex(leave)
            uc.mem_write(place, leave + frame + b"\x60" + bytes([(-len(leave) - 8) & 0xFF]) + b"\x4e\x75")
            uc.mem_write(S1 + where, (b"\x4e\xb9" if call else b"\x4e\xf9") + at(place))
            place += 0x20
        uc.mem_write(S1 + wait, b"\x4e\x75")
        if kind:
            uc.mem_write(S1 + 0xF14, b"\x4e\x75")
        uc.mem_write(STACK, END.to_bytes(4, "big"))
        uc.reg_write(UC_M68K_REG_A7, STACK), uc.reg_write(UC_M68K_REG_A0, WINDOW)
        try:
            uc.emu_start(S1, END, count=3_000_000_000)
        except UcError as e:
            raise RuntimeError(f"{name}: {e} bei S1+{reg(UC_M68K_REG_PC) - S1:#x}")
        assert reg(UC_M68K_REG_PC) == END
        lengths.append(len(inputs))
        s.step(24, (kind,), state["log"], given=bytes(inputs))

    for n in range(rounds):
        one(0, (0.003, 0.0008, 0.0004)[n % 3])
    for n in range(rounds):
        one(1, 0.0001 if n == 0 else 0.004)
    return f"Bilder {lengths}"


def regions(o):
    """Mausbereiche des Dungeonbildschirms in der Reihenfolge des Originals (A4-Offsets)."""
    at = -0x7652
    while True:
        yield at
        after = int.from_bytes(o.uc.mem_read(o.a4 + at + 10, 4), "big")
        if not after:
            return
        at = after - o.a4


def run(job):
    name, fill, extra = job
    script = Script(Oracle())
    note = fill(script.oracle, script, random.Random(name), *extra)
    (ORACLE / f"{name}.bin").write_bytes(script.out)
    return f"{name}: {script.steps} Schritte, {len(script.out)} Bytes" + (f"\n  {note}" if note else "")


def main():
    ORACLE.mkdir(parents=True, exist_ok=True)
    jobs = [("saves", save_steps, ()), ("tick", tick_steps, ()), ("random", random_steps, ()), ("events", event_steps, ())]
    jobs += [("menus", menu_steps, ()), ("sound", sound_steps, ()), ("creation", creation_steps, ()), ("show", show_steps, ())]
    jobs += [(f"panels{n:02}", panel_steps, ()) for n in range(1, 7)]
    jobs += [(f"effects{n:02}", panel_steps, (-n,)) for n in (4, 5, 8, 13)]
    jobs += [(f"clicks{n:02}", panel_steps, (n,)) for n in range(1, 14)]
    jobs += [(f"views{n:02}", view_steps, (n,)) for n in range(1, 14)]
    jobs += [(f"{name}{n:02}", play_steps, (n, name == "play")) for name in ("rules", "play") for n in range(1, 14)]
    jobs += [(f"fight{n:02}", play_steps, (n, False, True)) for n in range(1, 14)]
    jobs += [(f"magic{n:02}", play_steps, (n, False, True, True)) for n in range(1, 14)]
    wanted = sys.argv[1:]
    if wanted:
        jobs = [j for j in jobs if any(j[0].startswith(w) for w in wanted)]
    if not (ROOT / "re" / "captures" / "saves" / "CHARACTERSA").exists():
        print("saves, panels, clicks, views, rules, play: Spielstaende fehlen (re/notes/spielstand.md), uebersprungen")
        jobs = [j for j in jobs if j[1] not in (save_steps, view_steps, play_steps, panel_steps)]
    with ProcessPoolExecutor(max_workers=min((os.cpu_count() or 2) // 2, len(jobs)) or 1) as pool:
        for line in pool.map(run, jobs):
            print(line)


if __name__ == "__main__":
    main()
