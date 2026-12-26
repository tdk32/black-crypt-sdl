"""Dekompiliert den entpackten Spielcode mit Ghidra nach re/ghidra/bcdft.c (nicht versioniert).

Vorher: python tools/unpack_bcdft.py
Andere Programme des Spiels: python tools/load_hunks.py bcdfp; python tools/decompile_bcdft.py bcdfp
Braucht Ghidra und Java in .tools (docs/werkzeuge.md). Die Ausgabe ist Lesehilfe, kein Beleg:
bei Zweifeln zaehlt die Disassembly bzw. der Lauf der Originalroutine.
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NAME = sys.argv[1] if len(sys.argv) > 1 else "bcdft"
S1, S1_BASE = ROOT / "re" / "ghidra" / f"{NAME}_s1.bin", 0x80058


def main():
    s2_base = S1_BASE + S1.stat().st_size + 4
    tools = ROOT / ".tools"
    java = next((tools / "jdk").glob("jdk-*"))
    ghidra = next((tools / "ghidra").glob("ghidra_*"))
    env = dict(os.environ, JAVA_HOME=str(java), PATH=f"{java / 'bin'}{os.pathsep}{os.environ['PATH']}")
    out = ROOT / "re" / "ghidra" / f"{NAME}.c"
    with tempfile.TemporaryDirectory() as project:
        run = subprocess.run([
            str(ghidra / "support" / "analyzeHeadless.bat"), project, "bcdft",
            "-import", str(S1), "-loader", "BinaryLoader", "-loader-baseAddr", f"{S1_BASE:x}",
            "-processor", "68000:BE:32:default", "-scriptPath", str(ROOT / "tools" / "ghidra"),
            "-preScript", "BcVorbereiten.java", str(S1.with_name(f"{NAME}_s2.bin")), f"{s2_base:x}",
            "-postScript", "BcAusgeben.java", str(out), f"{S1_BASE:x}",
        ], env=env, stdin=subprocess.DEVNULL, timeout=600,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    # Ghidra meldet kaputte Skripte nur im Text, nicht im Rueckgabewert
    if run.returncode or "SCRIPT ERROR" in run.stdout or "Dekompiliert:" not in run.stdout:
        raise SystemExit(run.stdout[-6000:])
    print(*(z for z in run.stdout.splitlines() if "GhidraScript)" in z), sep="\n")
    print(out, out.stat().st_size, "Bytes")


if __name__ == "__main__":
    main()
