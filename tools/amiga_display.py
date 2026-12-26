"""Bildausgabe des Originals im 68000-Emulator: echte Lade- und Zeichenroutinen mit nachgebautem Blitter.

Nur so viel Amiga, wie der Zeichner braucht: Speicher von exec, dos.library mit Dateien im Speicher und
die Blitterregister. Bild der Ansicht: `Display.view()` (208x140 Farbnummern 0..63).
"""
import ctypes

import numpy as np
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.m68k_const import UC_M68K_REG_A5, UC_M68K_REG_A6, UC_M68K_REG_D0

from oracle import ROOT, S1, Disk, Oracle

HEAP, HEAP_SIZE, EXEC, CUSTOM = 0x200000, 0x400000, 0x148000, 0xDFF000


class Blitter:
    """Zusaetzlicher Speicher ab HEAP und die Blitterregister fuer einen Emulator"""
    def __init__(self, uc):
        self.uc = uc
        self.memory = np.zeros(HEAP_SIZE, np.uint8)
        uc.mem_map_ptr(HEAP, HEAP_SIZE, 7, self.memory.ctypes.data_as(ctypes.c_void_p))
        uc.mem_map(CUSTOM, 0x1000)
        self.free, self.regs, self.blits = HEAP + 64, np.zeros(256, np.int64), 0
        uc.hook_add(UC_HOOK_MEM_WRITE, self._custom, None, CUSTOM, CUSTOM + 0x1FF)

    def long(self, at): return int.from_bytes(self.uc.mem_read(at, 4), "big")
    def word(self, at): return int.from_bytes(self.uc.mem_read(at, 2), "big")

    def take(self, size):
        at, self.free = self.free, self.free + (size + 63 & ~63)
        assert self.free <= HEAP + HEAP_SIZE
        return at

    def _custom(self, uc, access, address, size, value, _):
        r, value = (address - CUSTOM) >> 1, value & 0xFFFFFFFF
        for i in range(size // 2):
            self.regs[r + i] = value >> 16 * (size // 2 - 1 - i) & 0xFFFF
        if r == 0x58 >> 1:
            self._blit()

    def _blit(self):
        g = lambda r: int(self.regs[r >> 1])
        con0, con1, height, width = g(0x40), g(0x42), g(0x58) >> 6 or 1024, g(0x58) & 63 or 64
        assert not con1 & 0x0FFD, f"Blittermodus {con1:04x}"
        back = -1 if con1 & 2 else 1  # rueckwaerts: Zeiger fallen, geschoben wird nach links
        rows = np.arange(height)[:, None]
        data = {}
        for name, bit, pointer, modulo, latch in (("A", 0x800, 0x50, 0x64, 0x74), ("B", 0x400, 0x4C, 0x62, 0x72),
                                                  ("C", 0x200, 0x48, 0x60, 0x70), ("D", 0x100, 0x54, 0x66, None)):
            if not con0 & bit:
                if latch:
                    data[name] = np.full((height, width), g(latch), np.uint16)
                continue
            at = (g(pointer) << 16 | g(pointer + 2)) & ~1  # die Hardware laesst das unterste Bit weg
            step = 2 * width + ((g(modulo) & ~1) ^ 0x8000) - 0x8000
            index = at - HEAP + back * (rows * step + 2 * np.arange(width))
            end = at + back * height * step
            self.regs[pointer >> 1], self.regs[(pointer >> 1) + 1] = end >> 16, end & 0xFFFF
            if latch:
                assert index.min() >= 0, f"Blitterquelle {name} {at:x} ausserhalb"
                data[name] = self.memory[index].astype(np.uint16) << 8 | self.memory[index + 1]
        a = data["A"].copy()
        a[:, 0] &= g(0x44)
        a[:, -1] &= g(0x46)

        def shift(words, n):
            flat = words.ravel().astype(np.uint32)
            before = np.concatenate(([0], flat[:-1]))
            if back < 0:
                return ((flat << 16 | before) >> 16 - n & 0xFFFF).astype(np.uint16).reshape(words.shape)
            return ((before << 16 | flat) >> n & 0xFFFF).astype(np.uint16).reshape(words.shape)
        a = shift(a, con0 >> 12)
        b = shift(data["B"], con1 >> 12) if con0 & 0x400 else data["B"]
        c, d = data["C"], np.zeros_like(a)
        for term in range(8):
            if con0 >> term & 1:
                d |= (a if term & 4 else ~a) & (b if term & 2 else ~b) & (c if term & 1 else ~c)
        self.blits += 1
        if con0 & 0x100:
            assert index.min() >= 0
            self.memory[index], self.memory[index + 1] = d >> 8, d & 0xFF


class Display(Blitter):
    def __init__(self, oracle=None):
        self.o = o = oracle or Oracle()
        super().__init__(o.uc)
        uc = self.uc
        for vector, what in ((0xC6, self._alloc), (0xD2, lambda: 0), (0x228, lambda: EXEC)):
            uc.mem_write(EXEC - vector, b"\x4e\x75")
            uc.hook_add(UC_HOOK_CODE, lambda u, a, n, f: u.reg_write(UC_M68K_REG_D0, f()), what, EXEC - vector, EXEC - vector)
        uc.mem_write(4, EXEC.to_bytes(4, "big"))
        self.disk = Disk(o, buffers=False)
        self.disk.files = {f"bcdf{c}": bytearray((ROOT / "original" / "amiga" / f"bcdf{c}").read_bytes()) for c in "abcdefghijklmnxyz"}
        o.poke(0x1E58, Disk.DOS.to_bytes(4, "big"))
        assert o.call(0x1DAE4, d0=self.take(0x12000 + 0x5550 + 0x8000)) & 0xFFFF == 0
        self.a5 = self.long(S1 + 0x2099E)
        for routine in (0x1E044, 0x20318, 0x25536):
            uc.reg_write(UC_M68K_REG_A5, self.a5)
            uc.reg_write(UC_M68K_REG_A6, CUSTOM)
            o.call(routine)
        assert o.call(0x1DBC8) & 0xFFFF == 0
        # Bildwechsel: nicht auf den Strahlruecklauf warten
        for wait in (0x203D8, 0x203F2):
            uc.hook_add(UC_HOOK_CODE, lambda *_: (uc.mem_write(self.a5 + 0x46D, b"\0"), self.on_frame()), None, S1 + wait, S1 + wait)

    def on_frame(self):
        """Nach jedem Bildwechsel; fuer den Vergleich von Bildfolgen zu ersetzen."""

    def real_time(self):
        """Auch die Schleifen, die auf den Strahl warten: Blenden (+0x514 setzt sonst der Bildwechsel) und Treppen (+0x2683E)."""
        uc = self.uc
        for wait in (0x26BDE, 0x228A0, 0x25692, 0x2572C):
            uc.hook_add(UC_HOOK_CODE, lambda *_: (uc.mem_write(self.a5 + 0x514, b"\1"), self.on_frame()), None, S1 + wait, S1 + wait)
        # Ein Monster, das links ueber den Rand ragt, zeichnet +0x227DA in die naechste Bitebene und zerstoert fremden Speicher: abbrechen
        uc.hook_add(UC_HOOK_CODE, lambda *_: uc.reg_read(UC_M68K_REG_D0) & 0x8000 and uc.emu_stop(), None, S1 + 0x22832, S1 + 0x22832)
        uc.mem_write(S1 + 0x2683E, b"\x4e\x75")
        uc.hook_add(UC_HOOK_CODE, lambda *_: self.on_frame(), None, S1 + 0x2683E, S1 + 0x2683E)

    def _alloc(self): return self.take(self.uc.reg_read(UC_M68K_REG_D0))

    def load(self, game_map):
        """Kachelsatz und Monster der Karte 1..13 wie beim Kartenwechsel laden."""
        assert self.o.call(0x21E7E, d0=game_map, limit=20_000_000) & 0xFFFF == 0
        tiles = self.word(self.a5 + 0x51A)
        assert self.o.call(0x1DD16, d0=tiles + 1, limit=20_000_000) & 0xFFFF == 0
        self.disk.open_files.clear()

    def planes(self, shown=0): return [self.long(self.long(self.a5 + (0x468 if shown else 0x464)) + 4 * p) for p in range(6)]

    def view(self, width=208, height=140, shown=0):
        """Bild der Arbeitsflaeche, mit shown das der angezeigten."""
        out = np.zeros((height, width), np.uint8)
        for p, at in enumerate(self.planes(shown)):
            rows = self.memory[at - HEAP:at - HEAP + 40 * height].reshape(height, 40)
            out |= np.unpackbits(rows, axis=1)[:, :width] << p
        return out
