#!/usr/bin/env python3
"""Entpackt den Spielcode aus bcdft nach re/ghidra (braucht das Paket "unicorn").

bcdft enthaelt eine eigene Entpackroutine (Hunk 4). Sie laeuft hier unveraendert in einem
68000-Emulator. Ergebnis: bcdft_s1.bin (Code und Tabellen) und bcdft_s2.bin (Variablen).
Absolute Adressen im Code sind 0x80058 + Offset in s1, weil die Hunks ab 0x80000 liegen.
"""
import struct
from pathlib import Path

from unicorn import UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, Uc
from unicorn.m68k_const import UC_CPU_M68K_M68000, UC_M68K_REG_A7, UC_M68K_REG_PC

ROOT = Path(__file__).resolve().parent.parent
BASE, STACK, STOP = 0x80000, 0x20000, 0x10000


def read_hunks(d):
    u = lambda p: struct.unpack_from(">I", d, p)[0]
    assert u(0) == 0x3F3
    n = u(8)
    sizes = [(u(20 + 4 * i) & 0x3FFFFFFF) * 4 for i in range(n)]
    p, out = 20 + 4 * n, []
    for size in sizes:
        data = b""
        while (t := u(p) & 0x3FFFFFFF) != 0x3F2:
            if t in (0x3E9, 0x3EA):
                length = u(p + 4) * 4
                data = d[p + 8:p + 8 + length]
                p += 8 + length
            elif t == 0x3EB:
                p += 8
            else:
                raise ValueError(f"unerwarteter Hunk {t:#x}")
        p += 4
        out.append((size, data))
    assert p == len(d)
    return out


def main():
    hunks = read_hunks((ROOT / "original" / "amiga" / "bcdft").read_bytes())
    uc = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
    uc.ctl_set_cpu_model(UC_CPU_M68K_M68000)
    uc.mem_map(0, 0x200000)
    starts, at = [], BASE
    for size, _ in hunks:
        starts.append(at)
        at += size + 4
    for i, (size, data) in enumerate(hunks):
        following = starts[i + 1] >> 2 if i + 1 < len(hunks) else 0
        uc.mem_write(starts[i], struct.pack(">I", following) + data)
    # Einsprung in Hunk 0; nach "jsr (a1)" (Offset 0x10) ist alles entpackt
    done = starts[0] + 4 + 0x10
    uc.reg_write(UC_M68K_REG_A7, STACK)
    uc.emu_start(starts[0] + 4, done, timeout=50_000_000)
    assert uc.reg_read(UC_M68K_REG_PC) == done, "Entpacken nicht fertig geworden"
    out = ROOT / "re" / "ghidra"
    for i in (1, 2):
        data = bytes(uc.mem_read(starts[i] + 4, hunks[i][0]))
        (out / f"bcdft_s{i}.bin").write_bytes(data)
        print(f"bcdft_s{i}.bin: {len(data)} Bytes, Basis {starts[i] + 4:#x}")


if __name__ == "__main__":
    main()
