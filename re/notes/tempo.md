# Tempo: Wie lange ein Spieltakt wirklich dauert

Port: `Work` (`src/core/canvas.*`), `GameState::Search` (`src/core/monsters.cpp`), `Game::spend` (`src/platform/game.cpp`).
Gemessen im Original in WinUAE (A500, 68000 im Echtzeittakt, Kickstart 1.3, Spielcode im Speicher ab 0xC00000) am 26.12.2026.

## Befund
- Der Zeitgeber zaehlt 8 Bilder = 160 ms und wird **erst nach der Arbeit eines Takts** neu gestellt (+0x1FF90, letzter Aufruf in S1+0x8B2,
  **gesehen**). Zeichnen und Rechnen verlaengern den Takt also. Die 161,9 ms aus `ansicht.md` gelten nur, wenn nichts zu zeichnen ist.
- Alle Regeln zaehlen in Takten. Monster schlagen, laufen und zaubern im Kampf darum viel langsamer, als 160 ms erwarten lassen.
  Anfangs lief der Port immer mit 160 ms, im Nahkampf mehr als doppelt so schnell wie das Original (beim Probespielen aufgefallen).

| Ort (Karte, Feld, Richtung) | Original | Port bisher | Port jetzt |
|---|---:|---:|---:|
| 2, 36/2, 3: ruhig | 164 ms | 160 | 163 |
| 1, 37/1, 0: Monster in Sicht | 219 ms | 160 | 221 |
| 1, 52/4, 1: Fernkampf | 270 ms | 160 | 259 |
| 4, 14/5, 0: drei Monster greifen an | 385 ms | 160 | 379 |

Je 60 Sekunden ohne Eingaben, `tools/measure_tick.py` und `black-crypt --pace 60`; bei "Port bisher" wurde nur der letzte Ort gemessen, die anderen
folgen aus dem festen Takt. Der Zufall verlaeuft in beiden verschieden, daher bleibt im Kampf eine Streuung.

## Zeichnen (S1+0x2D46)
Eine Ansicht dauert 46 bis 425 ms. `tools/measure_draw.py messen` laesst die Originalroutine im Emulator an vielen Orten in einer Schleife laufen,
`bc_draw_work` zaehlt am selben Speicherstand den Aufwand im Port. 191 Ansichten auf 7 Karten, beide Spiegelungen, auch tote Monster:

| Arbeit | Zeit |
|---|---:|
| Bild mit Maske (Blitter, 6 Ebenen) | 1,38 ms + 1,66 us je Wort |
| Wand oder Tafel ohne Maske (CPU) | 3,0 ms + 4,46 us je Wort |
| Bild spiegeln (CPU, +0x24B7C) | 6,93 us je Byte |
| totes Monster umfaerben (CPU, +0x22B8A) | 201 us je Byte einer Ebene |
| Flaechen und Punkte | 24 us je 16 Punkte |
| fester Anteil | -11 ms (nur Ausgleich der Rechnung) |
| Bildflaechen kopieren (Blitter, +0x2494A) | 0,97 us je Wort: Ansicht 10,5, rechts 6, unten 6,5 ms |

Fehler im Mittel 1,6 ms, hoechstens 10. Karten, die nicht in die Rechnung eingingen: im Mittel 0,3 bis 5,5 ms.
Dazu wartet jeder Bildwechsel auf den Strahl (+0x203A0).

## Wegsuche der Monster (S1+0x866C)
15,2 ms je Suche (sie loescht jedes Mal 4096 Bytes, +0x280D4) + 0,21 ms je Feld + 0,28 ms je Nachbarfeld. 60 Suchen auf Karte 1 und 4, Fehler im
Mittel unter 1 ms. Im Nahkampf mit drei Monstern macht das rund 70 ms je Takt aus.

## Nachbau
Der Port zaehlt diese Arbeit mit und wartet sie ab, auf ganze Bilder gerundet: vor jedem Bildwechsel und bevor der Zeitgeber neu gestellt wird.
Das gilt auch fuer Schritte und Klicks der Gruppe, wie im Original. In Bildfolgen wird die Zeit mit deren Pausen verrechnet.
`tempo = schnell` in `black-crypt.cfg` schaltet es ab. Bei `--do` wird nie gewartet.

Nicht nachgebildet: uebrige Rechenzeit (Skripte, Zeichenketten, Mischen der Klaenge, nach einer Stichprobe wenige ms je Takt), der Rasterschleier unter
Wasser und Bildschirme ausserhalb der Ansicht wurden nicht einzeln gemessen. Ein Amiga mit schnellerer CPU spielt sich auch im Original schneller.
