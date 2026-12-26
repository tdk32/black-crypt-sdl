# Uebergaenge, Karte der Zauberersicht, Luftblasen

Datei `bcdft`, S1 (Basis 0x80058, Offsets als +0x...). Port: `src/core/transitions.*`, `wizard_map.*`, `automap.*`, `controls_map.cpp`.
**Orakel** = im Emulator verglichen, **gesehen** = im Code gelesen.

## Bildfolgen (**Orakel**, Tests `orakel_effects04/05/08`: Pruefsumme jedes gezeigten Bildes)
+0x203A0 (Flaechen tauschen) wartet auf den Bildwechsel, ein Schritt dauert also 1/50 s.

| Routine | Was | Bilder |
|---|---|---|
| +0x237E0 (0) | Ansicht Punkt fuer Punkt ersetzen, Muster +0x23908, Zeilen +0x238C8 | 32 |
| +0x237E0 (1) | schnell: Muster +0x23948, Zeilen +0x23928; bei Monstern | 16 |
| +0x219B6 | geworfener Gegenstand: Form +0x26FDE, Bilder +0x271B6 (3 Groessen), Bahn +0x21A48 | 4 je Laenge |
| +0x21A78 | Pfeil (doppelt so schnell) und Wurfpfeil, Bilder +0x21B1C links, +0x21BC4 rechts | 2 oder 4 je Laenge |
| +0x227DA | besiegtes Monster sinkt zusammen: je Bild 8 Zeilen niedriger; Bild 0xB9 loest sich auf wie +0x237E0 (1) | Hoehe / 8 |
| +0x255DA | Zaubereffekt: bis 20 Teilchen, Listen Puffer 0xE8, Bewegung Puffer 0xEC, Bilder Puffer 0x2C; alle 95 Folgen gleich | bis 94 |
| +0x237CE | ebenso beim Teleport, dazu flimmert Farbe 0x13 bis zum naechsten Zeichnen der Ansicht (0x4DF/0x4E0) | 32 |
| +0x23958 | seitliches Ruetteln, Listen +0x239A8 (0) und +0x239F4 (1, Zauberfeld), Wert - 15 = Versatz | |
| +0x23AC0 / +0x23B28 | Sturz: altes Bild nach oben weg, neues faellt herein und federt, Listen +0x23B00 / +0x23B8E | |
| +0x262CC / +0x262C2 | Tuer auf / zu, Hoehen +0x26432 / +0x26456, Rahmen deckt nur die obersten 23 Zeilen | |
| +0x2658C | Treppe: Zeilen in zufaelliger Folge, je acht Musterschritte | 78 |
| +0x27B92 | Wasser: erst schwarz, dann wie Treppe | 78 |
| +0x26ADA / +0x26BCC | 100 Kacheln 32x20 (Reihenfolge +0x26B3C, rueckwaerts): mit Steinen zudecken / aufdecken | 25 |
| +0x26936 | Farben in 16 Stufen aus- und einblenden, je zwei Bilder. Die Textzeile schliesst und oeffnet sich dabei (**gesehen**) | 32 |

- **Die Treppe verbraucht Zufall des Spiels**: 135 verschiedene Zeilen werden mit +0x26854 gezogen, Wiederholungen verworfen.
- **Mauszeiger**: +0x1F7F0 (D0: 0 = aus, 1 = an, -1 = Karte rollt) schaltet ihn vor den Steinkacheln aus (+0x1A6C4, +0x3BCC) und erst wieder ein,
  wenn der Bildschirm aufgedeckt ist (+0x1A7C0), auf der Karte der Zauberersicht schon vor dem Einblenden (+0x3C10). **gesehen**, im Mitschnitt
  aus WinUAE aufgefallen. Port: `Screen::pointer_off`.
- Toene in den Folgen (Tuer schlaegt an, Aufprall): `ton.md`.

Gegen Mitschnitte aus WinUAE (26.12.2026, `tools/compare_film.py`, gesehen), jeweils alle Bilder der Bewegung:
- Steine, Farbblende, Aufdecken: gleich. 12 der 25 Aufdeckbilder zeigen im Original eine halb kopierte Kachel, weil der Strahl gerade dort ist.
- Tuer, geworfener Hammer (Flug und Aufschlag), Sturz (41 Bilder): gleich. Der Schaden beim Sturz ist ausgewuerfelt.
- Treppe: 76 Zwischenbilder in beiden; in allen 140 Zeilen dieselbe Folge von Zwischenstaenden, nur die Zeilenfolge ist ausgewuerfelt.
- Teleporter: 31 Bilder gleich bis auf den Stand der Feldwelle, die in Echtzeit laeuft.

## Karte der Zauberersicht
- +0x382A traegt mit Zauberersicht das eigene Feld und die vier Nachbarn ein: Zeichennummer in den Bits 0x0FF00000 der Felder,
  0xFF = ungesehen. Zeichen: `automap.cpp`. +0x369E ergaenzt die Waende um auffaellige Felder. **Orakel** (alle Regel- und Klicktests)
- Eigenheit: Dunkle Felder (Bit 0x20000000) traegt das Original auch hinter Waenden ein. **Orakel**
- Fehler des Originals: Vor Treppen, Gruben und Teleportern ruft +0x27C52 diese Routine mit falschem A4 auf (0xAD3A4). Sie liest dann
  fremde Werte und tut praktisch nichts; der Port laesst den Aufruf weg. **gesehen**, an clicks03 aufgefallen
- Kartenrand: +0x369E prueft ihn im Original nicht; der Port schreibt dort nichts.
- +0x3B94 (F5): zwei Spielfelder uebereinander. Vorn 656x400 in 3 Ebenen (A5+0x78), 82 Bytes je Zeile, Zeichen 8x8 aus Puffer 0xB4 ab
  0x73A0; hinten Stein 16x20 ab 0x7350 in 2 Ebenen. **Orakel**: Punkte der Karte und des Steins, angeklicktes Feld.
  Ausschnitt rollt mit der Maus (+0x1F482, Stein halb so schnell), Farben +0x1E886: **gesehen**.
- Hat die Ebene kein gesehenes Feld, haengt das Original; der Port zeigt nur die Gruppe.
- Abweichung: Das Original setzt den Zeiger in die Mitte und verlangsamt ihn. Der Port laesst die Maus in Ruhe.

## Luftblasen (+0x1EEB8, +0x1EE12)
- Unter Wasser steigt eine Blase (zwei gekoppelte Sprites, Puffer 0xB4 ab 0x7230 und 0x7290) von Zeile 0x84 auf und schwankt nach +0x1EEA0.
  Jeder Start zieht Zufallszahlen des Spiels, auch das Ein- und Ausschalten beim Wechsel ins Wasser. Schalten: **Orakel**, Bewegung: **gesehen**.
