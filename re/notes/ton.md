# Ton im Spiel

Adressen: Offset in S1 von `bcdft`. Port: `src/core/mixer.*` (Kanaele und Auftraege), `sound.*` (Lautstaerke nach Lage), `src/platform/audio.*`.
Im Dungeon gibt es nur Geraeusche. Musik spielen Intro (`bcdfq`) und Abspann (`bcdfu`), siehe `intro.md`.

## Daten (gesehen, Puffer am Orakel verglichen)
Klaenge: Puffer 0x28 der Anzeige, 8 Bit mit Vorzeichen. Bis 0x70AE aus `bcdfa`, dahinter die der Monster aus der Datei der Karte.
Ein Eintrag hat 6 Bytes: Stelle im Puffer, Laenge in Worten, Periode.

| Tabelle | Inhalt |
|---|---|
| +0x26C9A | 14 Geraeusche: 0 Taste/Zauber geht nicht, 1 Schritt, 2 Tuer schlaegt an, 4 Schaden, 5 Schalter, 8 Aufprall ... |
| +0x26D44 | Bildnummer & 0xFF des Monsters -> Nummer in den beiden naechsten Tabellen, Ende mit 0 |
| +0x26DAE | Monster geht; Stelle 0 = stumm |
| +0x26E56 | Monster greift an |

## Ablauf (Orakel: Teil `sound`)
- +0x4AE(Nummer, mit Ort?, x, y): auf Kanal 1 (rechts) und 0 (links), Lautstaerke 64 oder nach Entfernung und Richtung (+0x2FE).
  Kanaele mit Lautstaerke 0 bleiben unberuehrt. Beim Rasten (A4+0x1746 = 2) still.
- +0x26CEE und +0x26E44: Monster auf Kanal 2 (rechts) und 3 (links), auch mit Lautstaerke 0.
- +0x26C64 traegt nur einen Auftrag ein. Der Bildwechsel (+0x1EEF0) fuehrt ihn aus: erst Kanal anhalten, ein Bild spaeter Stelle, Laenge,
  Lautstaerke, Periode setzen und starten, noch ein Bild spaeter Stille als Wiederholung eintragen. So klingt jedes Geraeusch einmal.
- In Bildfolgen: Tuer Ton 2 beim Anschlagen (+0x263FA), Sturz Ton 8 beim ersten Aufschlag (+0x23B48), beide voll laut. Der Zeitpunkt ist an
  den Bildern geprueft (Teile `effects`).

## Port
- `Paula` rechnet mit dem Takt 3546895 Hz und mittelt je Ausgabewert (48 kHz). Danach die Filter des Amiga 500, aus den
  Bauteilwerten gerechnet (**nicht an einem echten Geraet nachgemessen**; dieselben Werte nennt pt2-clone, `src/pt2_paula.c`):
  Tiefpass 4,4 kHz, LED-Filter (zweistufig, 3,1 kHz) und im Tonfaden der Koppelkondensator (Hochpass 5,1 Hz).
- Ein angehaltener Kanal behaelt den letzten Wert am Ausgang, bis er wieder startet (**gesehen** in WinUAE).
- Der LED-Filter ist immer an: Intro und Abspann schalten ihn ein (Bit 0 in den Schaltern jedes Stuecks), `bcdft`, `bcdfp` und
  `BlackCrypt` fassen ihn nicht an (**gesehen**: nur Lesezugriffe auf 0xBFE001, fuer die Maustaste).
- Links und rechts sind wie am Amiga ganz getrennt.
- Der Mischer laeuft im Tonfaden mit 50 Bildern je Sekunde, unabhaengig vom Fenster.
- `ton = aus` in `black-crypt.cfg` schaltet ihn ab. Mit `--do`, `--smoke`, `--shot` gibt es keinen Ton.

## Pruefung
`python tools/oracle.py sound`: Puffer aller 13 Karten, dann 3000 zufaellige Auftraege und Bildwechsel; verglichen werden Stelle, Laenge, Periode,
Lautstaerke und DMA aller vier Kanaele. Wer wann einen Ton ausloest, pruefen die Teile `tick`, `rules`, `play`, `clicks`, `fight`, `magic`.

## Vergleich mit WinUAE (26.12.2026, `tools/compare_sound.py`)
WinUAE nimmt den Ton selbst auf, ungefiltert und ohne ihn auszugeben; danach laufen beide Seiten durch dieselben Tiefpaesse. Die Geraeusche
loest das Skript aus, indem es die Auftraege S1+0x1EF80 im laufenden Spiel eintraegt. Der Port rechnet mit `bc_sound_dump`.
- Alle 14 Geraeusche und die 3 Klaenge der Monster von Karte 1 (gesehen): Pegel 0,9986 bis 1,0001, Rest -39 bis -72 dB. Tonhoehe, Laenge,
  Lautstaerke (64, 32, 9) und Seite (Kanal 0 und 3 links, 1 und 2 rechts) stimmen.
- Unterbricht ein Geraeusch das andere, steht der Kanal ein Bild lang still, dann setzt das neue ein (gesehen).
- Ein Bild dauert in WinUAE 20,03 ms, im Mischer des Ports 20,00 ms.
- Der LED-Filter ist an (Bit 1 in 0xBFE001 ist 0, im Intro und im Dungeon).
- Der Filter von WinUAE daempft die Hoehen schwaecher als die Bauteile (4 kHz: -5,9 statt -8,9 dB, 8 kHz: -14 statt -23 dB). Er ist laut
  dessen Quelltext nur angenaehert. Der Port bleibt bei den Bauteilwerten; im Vergleich mit WinUAE klingt er deshalb etwas dumpfer.
- Monster der Karten 2 bis 13 (gesehen): alle 39 Klaenge je zweimal, Pegel 0,9994 bis 1,0005, Rest -42 bis -79 dB (`compare_sound.py monsters`).
  Der Spieltakt S1+0x8B2 ist dabei im Speicher des emulierten Amiga angehalten. Mit laufendem Takt kamen auf den Karten 4, 5, 9, 10, 12 und 13
  andere Klaenge dazwischen, oder es wurde still; vermutet: die Monster erschlagen die Gruppe der Stufe 1.

Stolpersteine: Ohne Einstellungsfenster haelt WinUAE den Ton beim Aufnehmen fuer 44,1 kHz mono und rechnet ihn um, wenn das Ziel anders ist.
