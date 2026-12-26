"""Steuert das Originalspiel in WinUAE (A500, Kickstart 1.3) ueber dessen Befehlsleitung: Mausklicks, Speicher lesen, Bilder.

Echte Maus und Tastatur bleiben unberuehrt, der Ton ist aus. Arbeitet nur mit Kopien in re/captures/winuae, original/ bleibt
unveraendert. Beispiel: tools/compare_game.py
"""
import atexit
import ctypes
import msvcrt
import os
import shutil
import struct
import subprocess
import time
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
# Mehrere Amigas nebeneinander: jeder Prozess bekommt mit BC_SLOT=1, 2 ... eigene Ordner
SLOT = int(os.environ.get("BC_SLOT", 0))
NAME = f"_{SLOT}" if SLOT else ""
OUT, EXE = ROOT / "re" / "captures" / f"winuae{NAME}", ROOT / ".tools" / f"winuae{NAME}"
if not EXE.exists():
    shutil.copytree(ROOT / ".tools" / "winuae", EXE)
OUT.mkdir(parents=True, exist_ok=True)


def pipes(): return ["\\\\.\\pipe\\" + name for name in os.listdir("\\\\.\\pipe\\") if name.startswith("WinUAE")]


def owner(pipe):
    """Prozessnummer hinter einer Befehlsleitung; 0, wenn sie gerade besetzt ist."""
    try:
        with open(pipe, "r+b", buffering=0) as file:
            file.write("\ufeffCFG chipset\0".encode("utf-16le")), file.read(1 << 20)  # ohne Befehl bliebe die Leitung danach zu
            number = ctypes.c_ulong()
            ctypes.windll.kernel32.GetNamedPipeServerProcessId(ctypes.c_void_p(msvcrt.get_osfhandle(file.fileno())), ctypes.byref(number))
            return number.value
    except OSError:
        return 0


CONFIG = """use_gui=no
kickstart_rom_file={out}\\kick13.rom
floppy0={out}\\disk1.adf
floppy1={out}\\disk2.adf
floppy2={out}\\disk3.adf
floppy3={out}\\save.adf
floppy2type=0
floppy3type=0
nr_floppies=4
floppy_speed=800
cpu_model=68000
cpu_speed=real
cpu_compatible=true
cycle_exact=true
chipset=ocs
chipset_compatible=A500
chipmem_size=1
bogomem_size=2
fastmem_size=4
ntsc=false
sound_output=interrupts
input.mouse_speed=1
win32.start_not_captured=true
gfx_width_windowed=720
gfx_height_windowed=568
"""

class Amiga:
    def __init__(self, extra="", save_disk=None, first_disk=None):
        shutil.copyfile(next((ROOT / "original" / "bios").glob("*.rom")), OUT / "kick13.rom")
        for n in (1, 2, 3):
            shutil.copyfile(ROOT / "original" / "adf" / f"Black Crypt {n} of 3.adf", OUT / f"disk{n}.adf")
        if first_disk:
            (OUT / "disk1.adf").write_bytes(first_disk)
        shutil.copyfile(save_disk or ROOT / "original" / "adf" / "Black Crypt (Raven + Electronic Arts) savedisk.adf", OUT / "save.adf")
        (EXE / "winuae.ini").touch()  # Einstellungen nicht in die Registry
        config = OUT / "steuerung.uae"
        config.write_text(CONFIG.format(out=OUT) + extra)
        if SLOT == 0 and pipes():
            raise RuntimeError("Es laeuft schon ein WinUAE")
        # WinUAE stuerzt ab, wenn der Arbeitsordner nicht sein eigener ist
        self.process = subprocess.Popen([EXE / "winuae64.exe", "-f", config], cwd=EXE)
        self.intuition = None
        atexit.register(self.close)
        for _ in range(300):
            self.pipe = next((p for p in pipes() if owner(p) == self.process.pid), None)
            if self.pipe:
                break
            time.sleep(0.1)
        else:
            raise RuntimeError("WinUAE oeffnet keine Befehlsleitung")

    def __enter__(self): return self
    def __exit__(self, *_): self.close()

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait()

    def send(self, text):
        """Ein Befehl an WinUAE; liefert dessen Antwort."""
        for _ in range(100):
            try:
                with open(self.pipe, "r+b", buffering=0) as pipe:
                    pipe.write(b"\xff\xfe" + (text + "\0").encode("utf-16le"))
                    answer = pipe.read(1 << 20)
                return answer.decode("utf-16le", "replace").strip("\ufeff\0")
            except OSError:
                if self.process.poll() is not None:
                    raise RuntimeError("WinUAE ist beendet")
                time.sleep(0.05)
        raise RuntimeError("WinUAE antwortet nicht")

    def event(self, name, value): return self.send(f"EVT {name} {value}")

    def memory(self, address, count):
        path = OUT / "speicher.bin"
        path.unlink(missing_ok=True)
        self.send(f"DBG S {path} {address:x} {count:x}")
        for _ in range(100):
            if path.exists() and path.stat().st_size == count:
                return path.read_bytes()
            time.sleep(0.02)
        raise RuntimeError(f"Speicher {address:#x} nicht lesbar")

    def long(self, address): return int.from_bytes(self.memory(address, 4), "big")

    def library(self, name):
        node = self.long(self.long(4) + 0x17A)  # ExecBase, LibList
        while next_node := self.long(node):
            if self.memory(self.long(node + 10), len(name) + 1) == name.encode() + b"\0":
                return node
            node = next_node
        raise RuntimeError(f"{name} fehlt")

    def mouse(self):
        """Mausposition laut Intuition auf dem Bildschirm mit 320x200 Punkten, (x, y)."""
        if self.intuition is None:
            self.intuition = self.library("intuition.library")
        y, x = struct.unpack(">hh", self.memory(self.intuition + 0x44, 4))
        return x // 2, y // 2

    def move_to(self, x, y):
        """Zeiger an eine Stelle bringen: Position in Intuition setzen; eine Bewegung davor zieht das Zeigerbild nach."""
        before = self.mouse()
        self.event("MOUSE1_HORIZ", 1), time.sleep(0.02), self.event("MOUSE1_HORIZ", 0), time.sleep(0.1)
        jump = self.mouse()[0] - before[0]
        for at in (x - jump, x):
            self.send(f"DBG W {self.intuition + 0x44:x} {2 * y:04x}.w {2 * max(at, 0):04x}.w")
            if at != x and at >= 0:
                self.event("MOUSE1_HORIZ", 1), time.sleep(0.02), self.event("MOUSE1_HORIZ", 0), time.sleep(0.1)

    def button(self, down, right=False): self.event("JOY1_2ND_BUTTON" if right else "JOY1_FIRE_BUTTON", int(down))

    def click(self, x=None, y=None, right=False):
        if x is not None:
            self.move_to(x, y)
        self.button(True, right), time.sleep(0.12), self.button(False, right), time.sleep(0.12)

    def shot(self):
        """Das ganze Amiga-Bild als Feld (Hoehe, Breite, RGB), Punkte doppelt; aufgenommen von WinUAE selbst."""
        before = set(EXE.glob("disk1_*.png"))
        self.event("SPC_SCREENSHOT", 1)
        for _ in range(200):
            for path in set(EXE.glob("disk1_*.png")) - before:
                try:
                    picture = np.asarray(Image.open(path).convert("RGB")).copy()
                except (OSError, SyntaxError):
                    continue  # noch nicht fertig geschrieben
                path.unlink()
                return picture
            time.sleep(0.02)
        raise RuntimeError("WinUAE hat kein Bild gespeichert")
