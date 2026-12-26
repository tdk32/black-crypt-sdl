#!/usr/bin/env python3
"""Entpackt Amiga-Disketten (ADF, OFS und FFS). Nur Python-Standardbibliothek.

  python tools/adf_extract.py                     original/adf -> original/amiga
  python tools/adf_extract.py disk1.adf -o ziel   einzelne Dateien
  python tools/adf_extract.py --list              nur anzeigen

Die ADF-Dateien werden nur gelesen. Vorhandene Dateien mit anderem Inhalt
werden nicht ueberschrieben, ausser mit --force.
"""
import argparse
import gzip
import hashlib
import struct
import sys
from pathlib import Path

BS = 512
ROOT = Path(__file__).resolve().parent.parent
RESERVED = {"con", "prn", "aux", "nul", *(f"com{i}" for i in range(1, 10)),
            *(f"lpt{i}" for i in range(1, 10))}


class AdfError(Exception):
    pass


def be32(b, off):
    return struct.unpack_from(">I", b, off)[0]


def safe_name(raw):
    """Amiga-Name -> gueltiger Windows-Dateiname."""
    name = "".join("_" if c in '<>:"/\\|?*' or ord(c) < 32 or 127 <= ord(c) < 160
                   else c for c in raw)
    name = name.rstrip(". ") or "_"
    if name.split(".")[0].lower() in RESERVED:
        name = "_" + name
    return name


class Adf:
    def __init__(self, data):
        if len(data) not in (901120, 1802240):
            raise AdfError(f"unerwartete Groesse {len(data)} Bytes (normal: 901120)")
        if data[:3] != b"DOS":
            raise AdfError("kein AmigaDOS-Dateisystem (Bootblock beginnt mit "
                           f"{data[:4]!r}); evtl. eigenes Format oder Kopierschutz")
        self.data = data
        self.nblocks = len(data) // BS
        self.ffs = bool(data[3] & 1)
        if data[3] > 5:
            raise AdfError(f"Dateisystem DOS\\{data[3]} wird nicht unterstuetzt")
        self.root = self.nblocks // 2
        rb = self.header(self.root)
        if be32(rb, 0) != 2 or be32(rb, 508) != 1:
            raise AdfError("Root-Block ist ungueltig")
        self.volume = self.name(rb)

    def block(self, n):
        if not 0 < n < self.nblocks:
            raise AdfError(f"Blocknummer {n} liegt ausserhalb der Diskette")
        return self.data[n * BS:(n + 1) * BS]

    def header(self, n):
        b = self.block(n)
        if sum(struct.unpack(">128I", b)) & 0xFFFFFFFF:
            raise AdfError(f"Pruefsumme von Block {n} ist falsch")
        return b

    @staticmethod
    def name(b):
        return b[433:433 + min(b[432], 30)].decode("latin-1")

    def walk(self, n=None, path=()):
        """Liefert (pfad, headerblock) und bei kaputten Eintraegen (pfad, AdfError)."""
        seen = set()
        yield from self._walk(self.root if n is None else n, path, seen)

    def _walk(self, n, path, seen):
        table = struct.unpack_from(">72I", self.header(n), 24)
        for entry in table:
            while entry:
                if entry in seen:
                    yield path + (f"Block {entry}",), AdfError("Schleife im Verzeichnis")
                    break
                seen.add(entry)
                try:
                    b = self.header(entry)
                except AdfError as e:
                    yield path + (f"Block {entry}",), e
                    break
                full = path + (self.name(b),)
                kind = struct.unpack_from(">i", b, 508)[0]
                if kind == 2:
                    try:
                        yield from self._walk(entry, full, seen)
                    except AdfError as e:
                        yield full, e
                elif kind == -3:
                    yield full, entry
                entry = be32(b, 496)

    def read(self, n):
        b = self.header(n)
        size = be32(b, 324)
        out = bytearray()
        seen = set()
        seq = 0
        while True:
            if n in seen:
                raise AdfError("Schleife in der Blockliste")
            seen.add(n)
            count = be32(b, 8)
            if count > 72:
                raise AdfError(f"Block {n}: unplausible Blockliste")
            for i in range(count):
                dn = be32(b, 24 + 4 * (71 - i))
                if self.ffs:
                    out += self.block(dn)
                else:
                    d = self.header(dn)
                    seq += 1
                    length = be32(d, 12)
                    if be32(d, 0) != 8 or be32(d, 8) != seq or length > 488:
                        raise AdfError(f"Datenblock {dn} ist beschaedigt")
                    out += d[24:24 + length]
            n = be32(b, 504)
            if not n:
                break
            b = self.header(n)
        if len(out) < size:
            raise AdfError(f"Datei ist unvollstaendig ({len(out)} von {size} Bytes)")
        return bytes(out[:size])


def load(path):
    data = path.read_bytes()
    return gzip.decompress(data) if data[:2] == b"\x1f\x8b" else data


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(errors="replace")
    ap = argparse.ArgumentParser(description="Amiga-ADF entpacken")
    ap.add_argument("adf", nargs="*", type=Path)
    ap.add_argument("-o", "--out", type=Path, default=ROOT / "original" / "amiga")
    ap.add_argument("--list", action="store_true", help="nur anzeigen")
    ap.add_argument("--force", action="store_true", help="vorhandene Dateien ersetzen")
    a = ap.parse_args()

    src = ROOT / "original" / "adf"
    disks = a.adf or sorted(p for p in src.glob("*")
                            if p.suffix.lower() in (".adf", ".adz"))
    if not disks:
        print(f"Keine ADF-Dateien in {src} gefunden.")
        return 1

    errors = 0
    names = set()
    for disk in disks:
        print(f"\n== {disk.name}")
        try:
            adf = Adf(load(disk))
        except (AdfError, OSError, EOFError) as e:
            print(f"   FEHLER: {e}")
            errors += 1
            continue
        print(f"   Volume {adf.volume}, {'FFS' if adf.ffs else 'OFS'}")
        for path, entry in adf.walk():
            shown = "/".join(path)
            try:
                if isinstance(entry, AdfError):
                    raise entry
                content = adf.read(entry)
                names.add(path[-1].lower())
                note = ""
                if not a.list:
                    target = a.out.joinpath(*map(safe_name, path))
                    if target.exists() and target.read_bytes() == content:
                        note = "  (schon vorhanden)"
                    elif target.exists() and not a.force:
                        raise AdfError(f"{target} existiert mit anderem Inhalt; "
                                       "--force ersetzt sie")
                    else:
                        target.parent.mkdir(parents=True, exist_ok=True)
                        target.write_bytes(content)
                sha = hashlib.sha1(content).hexdigest()[:12]
                print(f"   {len(content):>8}  {sha}  {shown}{note}")
            except (AdfError, OSError) as e:
                print(f"   FEHLER: {shown}: {e}")
                errors += 1

    want = [f"bcdf{c}" for c in "abcdefghijklmnopqrstuvwxyz"] + ["blackcrypt"]
    missing = [w for w in want if w not in names]
    print("\nBlack Crypt: " + ("alle 27 erwarteten Dateien gefunden."
          if not missing else f"es fehlen {', '.join(missing)}"))
    print(f"Fehler: {errors}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
