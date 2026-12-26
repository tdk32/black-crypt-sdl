# Werkzeuge

Alles liegt oertlich in `.tools/` (nicht versioniert, rund 2 GB), nichts davon ist systemweit installiert.
Pruefsummen von Ghidra und Java stimmten mit den Angaben der Hersteller ueberein, WinUAE ist gueltig signiert.

| Werkzeug | Version | Lizenz | Wozu | Quelle |
|---|---|---|---|---|
| Ghidra | 12.2 | Apache-2.0 | Spielcode als lesbares C | github.com/NationalSecurityAgency/ghidra |
| Temurin JDK | 25.0.5.1 | GPLv2 mit CE | braucht Ghidra (mindestens Java 25) | adoptium.net |
| WinUAE | 6.1.0 | GPL-2.0 | Referenz: das echte Spiel | winuae.net |
| Amiga RE Kit (`arek`) | 1.28.0 | MIT | HUNK-Dateien, Codeverweise, Hardwarezugriffe | github.com/smikes75/amiga-re-kit |
| Unicorn, Capstone | `tools/requirements.txt` | GPL-2.0, BSD | Originalroutinen ausfuehren, disassemblieren | PyPI |
| zig, CMake, Ninja | `tools/requirements.txt` | MIT, BSD, Apache-2.0 | Bauen ohne Visual Studio | PyPI |
| SDL (mingw-Paket) | 3.4.22 | Zlib | Fenster | github.com/libsdl-org/SDL |

Unicorn (GPL) ist nur Pruefwerkzeug und darf nicht ins Spiel gelinkt werden.

## Einrichten
    powershell -ExecutionPolicy Bypass -File tools\setup.ps1 [-Ghidra] [-WinUAE]
holt alles nach `.tools/`, prueft die Pruefsummen und baut `build/release` und `build/zig`. Danach die drei Disketten nach `original/adf` legen und
    .tools/venv/Scripts/python tools/prepare.py [--playthrough]
entpackt sie und erzeugt alle Pruefdaten.

WinUAE braucht dazu ein Kickstart 1.3 in `original/bios/`. Die Vergleichswerkzeuge erwarten ausserdem eine Save-Disk mit den Spielstaenden A und B
als `original/adf/Black Crypt (Raven + Electronic Arts) savedisk.adf` (im Originalspiel anlegen).

## Benutzen
    .tools/venv/Scripts/python tools/unpack_bcdft.py      # Spielcode entpacken
    .tools/venv/Scripts/python tools/decompile_bcdft.py   # -> re/ghidra/bcdft.c, unter 1 Minute
    .tools/venv/Scripts/python tools/oracle.py            # Pruefvorgaben fuer den Test "orakel"
    .tools/venv/Scripts/arek hunk info original/amiga/bcdfu

Bauen ohne Visual Studio (`.tools/venv/Scripts` muss im PATH stehen):

    cmake -S . -B build/zig -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_TOOLCHAIN_FILE=tools/zig-toolchain.cmake
    cmake --build build/zig
    ctest --test-dir build/zig --output-on-failure

## Hinweise
- In `bcdft.c` stehen die Offsets wie in unseren Notizen (`S1+0x...`). Ghidra-Adresse = Offset + 0x80058.
- Bei Sprungtabellen sind die `case`-Werte teils verdoppelt (`add.w d0,d0`): `case 6` = Aktion 3.
- 16 von 459 Funktionen scheitern noch, darunter Monster- und Zauberroutinen (z. B. S1+0x9D28, S1+0x5070).
  Dort die Disassembly lesen. Parameter und Typen sind Vermutungen des Programms, kein Beleg.
- Dieselben Klicks im Original (WinUAE) und im Port, jedes Bild pixelgenau verglichen: `python tools/compare_game.py A "@280,117" "@262,117"`
  (ohne Befehle eine feste Reihe). `tools/winuae.py` steuert WinUAE ueber seine Befehlsleitung: Maus, Speicher, Bilder. Echte Maus und
  Lautsprecher bleiben unberuehrt. Es darf nur ein WinUAE laufen, sonst kommen die Befehle beim falschen an.
- Referenzbilder des Originals: `powershell -ExecutionPolicy Bypass -Command "& tools/winuae_shot.ps1 -Times 45"`.
  Braucht ein Kickstart-1.3-ROM in `original/bios/` (geprueft: 34.5, CRC32 c4f0f55f). Titelbild erscheint nach etwa 45 s.
  Vergleich: `tools/compare_title.py`.
- WinUAE nur aus seinem eigenen Ordner starten, sonst stuerzt es beim Start ab. Disketten nur als Kopie einlegen.
- Die Erweiterung ghidra-amiga passt nur zu Ghidra 12.0.1 und ist deshalb nicht installiert.
