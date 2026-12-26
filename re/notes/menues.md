# Menues, Speichern und Laden im Spiel

Port: `src/core/menu.*` (Bild, Menues), `src/platform/shell.*` (Spielstandordner), `src/platform/game.cpp` (Ablauf).
Zwei Programme: `BlackCrypt` = Hauptprogramm mit allen Menues (Offsets **H+**, Code S1 aus `tools/load_hunks.py BlackCrypt`),
`bcdft` = Spiel (Offsets **S1+**). Sie reden ueber Nachrichten; das Hauptprogramm laeuft die ganze Zeit im Hintergrund.

## Nachrichten (gesehen)
`bcdft` schreibt ab A4+0x1E4C Nummer, Zahl (+2) und Zeiger (+4) und wartet auf Antwort 6. Verteiler im Hauptprogramm: H+0x04.

| Nr. | Sender | Bedeutung |
|---:|---|---|
| 0 | S1+0x202C | Ende |
| 1 / 2 | S1+0x213E | neue Gruppe (`bcdfp`) / Spiel (`bcdft`) starten |
| 3 | S1+0x2066 | Diskette anfordern; bei Festplatte (Konfiguration Byte 6) nichts |
| 7 | S1+0x20F6 | Menue zeigen, Antwort = Zeile ab 1 |
| 8 / 9 | S1+0x217C / 0x21BA | Hauptmenue / Abspann (`bcdfu`), danach Hauptmenue |
| 10 | S1+0x21F8 | Textseite; Zahl 1 = ohne "CLICK TO CONTINUE" |

## Bild (Orakel: Teil `menus`)
- Zeichen 8x8 in 6 Ebenen ab H+0x18CE, 48 Bytes je Zeichen, ab Leerzeichen; Zeichner H+0x23DE. Ueberschrift mittig (H+0xBCC),
  Menuezeile mit zwei Zeichen 0x1C davor ab Spalte 9 (H+0xB56). Rahmen H+0x2442 aus den Listen +0x24A8 (gespiegelt) und +0x25D4.
- Farben: 32 ab H+0x2820. Ein- und Ausblenden (H+0x274A, +0x26D2): 16 Schritte zu 2 Bildern, je Farbanteil 1.
- Klick H+0xE4A: Spalte 9 bis 31, Zeile 8, 10, 12 ... Bei Zahl 10 (Textseiten, Tod) gilt jeder Klick, ausser im Feld der
  Menuezeilen oberhalb von Zeile 8 auf geraden Zeilen.

## Menues (Orakel)
1 Hauptmenue (H+0xC64), 2 Spielmenue (+0xCAE), 3 Speichern (+0xD10), 4 Laden (+0xD8E), 6 Tod (+0xE0C), Konfiguration (+0x12E6).
Mit Festplatte fuenf Spielstaende A bis E, sonst zwei. Der Port zeigt immer fuenf.

`Configuration.dat`, 8 Bytes: sechs Tasten (zurueck, vor, links, rechts, links drehen, rechts drehen; Amiga-Nummern, Vorgabe `MLONF_`),
Festplatte, Gegenstand als Zeiger. Verboten sind Esc (bricht ab), F1 bis F5 und doppelte Tasten.

**Gegenstand am Mauszeiger** (S1+0x1F6C2, +0x1F718, gesehen): Vorgabe ist "SEPARATE": Der Pfeil bleibt sichtbar, der Gegenstand
folgt ihm mit 3 Bildern Abstand, Mitte auf der Pfeilspitze. "AS POINTER": Der Gegenstand ersetzt den Pfeil ohne Verzoegerung.
Bis hierher zeigte der Port faelschlich immer das zweite. Der Zeiger bleibt in 0..316, 0..196 (S1+0x1F4E2).

## Ablauf im Spiel (S1+0xD40C, gesehen; Port mit `--menu --do` durchgespielt)
Laden, "CLICK THE MOUSE TO BEGIN", Aufbau +0x1A710, Hauptschleife +0xD6D8, Abbau +0x1A68A. Danach nach A4+0x1E88:
1 = Spielmenue (Esc oder Diskette), 2 = Gruppe tot: Menue 6, dann Hauptmenue, 3 = Sieg: Textseite S1+0x1D3B0 ("SHOWING THE END
OF GAME SEQUENCE WILL ERASE YOUR GAME ..."), Speichermenue (Abbruch = ohne), Abspann, Hauptmenue (S1+0x7E46). Im Port mit
kuenstlich gesetztem Sieg angesehen.
Nach dem Spielmenue steht rechts das Lagerfeld statt der Pfeile (A4+0x1E72 = 1).
Speichern: Karte einpacken (+0x18D00), Figuren und Karten schreiben (+0x1957A); misslingt es, Meldung und wieder das Speichermenue.

## Abweichungen des Ports
- Kein Diskettenwechsel, fuenf Plaetze. Spielstaende liegen in `spielstaende/` neben der EXE (`--saves` aendert das), gleiches Format
  wie auf der Save-Disk. Erst werden Dateien `.neu` geschrieben, dann umbenannt.
- **Laden misslingt:** Das Original raeumt das laufende Spiel vor dem Lesen ab. Danach geht "RESUME GAME" nicht mehr ("PLEASE LOAD
  IN A GAME SAVE", bleibt auch nach spaeterem erfolgreichen Laden so, S1+0x1EB0 wird nur beim Start geloescht), und "SAVE AND PLAY" wuerde den
  leeren Stand speichern. Der Port behaelt das laufende Spiel.
- Nach den Textseiten wartet das Original 2 bis 6 Sekunden im Dunkeln (Laufwerk, **vermutet**). Der Port nicht.
- Hauptmenue: Das Original zaehlt 5 Zeilen, es gibt aber nur 4. Ein Klick auf die leere fuenfte wuerde es haengen lassen (gesehen,
  nicht in WinUAE probiert). Der Port beachtet ihn nicht.
- Mauszeiger der Menues ist im Original der des Betriebssystems, im Port der Pfeil des Spiels.
- Vorgabe der Tasten: Pfeil links und rechts drehen im Port, im Original gehen sie seitwaerts (drehen: Entf, Help). Sobald eigene
  Tasten eingestellt sind, gelten nur diese und w a s d q e. Help liegt auf Einfg und Ende.
- "CREATE NEW PARTY": `re/notes/gruppe.md`.

## Pruefung
`python tools/oracle.py menus`: 132 Laeufe von H+0xF40, +0x14B4 und +0x12E6 mit nachgestellten Systembibliotheken; verglichen werden die Farben vor
jedem Bildwechsel, das ganze Bild vor jedem Ereignis, die Antwort und die Konfiguration samt geschriebener Datei.
