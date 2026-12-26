# Spielstaende, Kartenspeicher, bcdft entpacken

Alles hier **gesehen** (Disassembly) und am Orakel geprueft, wenn nicht anders vermerkt.
Port: `src/core/mapstore.*`, `src/core/savegame.*`, `src/formats/hunk.*`. Offsets mit S1 = Code, A4 = Variablen.

## Quelle
Save-Disk `Black Crypt (Raven + Electronic Arts) savedisk.adf`, entpackt mit
`python tools/adf_extract.py -o re/captures/saves <ADF>` (nicht versioniert).

| Datei | Bytes | Inhalt |
|---|---:|---|
| `CHARACTERSA` / `B` | 3692 / 3872 | Figuren, Gepaeck, Uhr, Ort, Ereignisse |
| `OrigDungeonsA` / `B` | 170953 | alle 13 Karten = `bcdfs` ohne die 52 Bytes Offsettabelle |
| `TempDungeons` | 0 | Arbeitsdatei: Kartenstand des laufenden Spiels |

Ohne Save-Disk: `bc_playthrough original/amiga --new-saves re/captures/saves` (macht `tools/prepare.py` von selbst). A ist dann bytegleich
mit dem hier beschriebenen, B ein anderer Stand auf Karte 2.

Stand A: Takt 0, Karte 1, Feld 8/21, Norden; alle Karten gleich mit `bcdfs`. Das ist zugleich der Start eines neuen Spiels.
Stand B: Takt 475, Karte 1, Feld 36/27, Sueden; nur Karte 1 weicht von `bcdfs` ab.

## Ablauf
- Laden S1+0x19E00: Ausgangslage (+0x194F4, +0x272), CHARACTERS lesen, OrigDungeons nach TempDungeons kopieren,
  dann Kartenwechsel +0x1A578(-1, Karte).
- Speichern: Karte einpacken (+0x1900E, ohne Freigeben), CHARACTERS schreiben (+0x19630), TempDungeons nach OrigDungeons.
- Kartenwechsel +0x1A578(alt, neu): alte Karte einpacken und Objekte freigeben, neue auspacken. Kachelsatz +0x1DD16 nur
  bei anderem Satz (1: Karten 1-4 und 12-13, 2: Karte 5, 3: Karten 6-11), Monster +0x21E7E immer.

## CHARACTERS
1. 60 Woerter Zauber-Wartezeit, 90 Bytes Seitentabelle
2. je Figur: 0xA8 Bytes Datensatz, 0x240 Bytes Bild (liegt ausserhalb des Variablenbereichs), dann die Objekte zu 20 Bytes
   aus 18 Plaetzen ab +0x16 (Behaelter 0x13/0x23 mit Inhalt) und 5 Plaetzen ab +0x3A (**immer** mit Inhalt)
3. A4+0x1A24, Uhr 0x1750 (32 Bit), x 0x1742, y 0x1740, Richtung 0x1744, Mauszeiger 0x1A22 und dessen Objekt
4. 0x1A16, 0x1A14, Karte 0x1E5C, 0x1E62, 0x1E2A, 0x1E28, 0x1754, 0x1756, 0x1E2C, 0x1E2E, 0x1A1E, 8 Bytes 0x1E74,
   8 Bytes 0x19F8, 52 Bytes Offsettabelle 0x1EDE
5. Anzahl und Ereignisse zu 12 Bytes, ohne die Arten 1, 5, 0x22, 0x28, 0x29 (die gehoeren zur Karte)

## Karte
Aufbau wie `bcdfs.md`: Uhr beim Einpacken, letzte Zeile, Zeilen mit Feldern und Objekten, dann die Ereignisse 0x22, 0x28,
0x29. Monster (Byte 0x13 des Zweitdatensatzes ungleich 0) tragen die Zeit ihrer naechsten Handlung.
Beim Auspacken wird die vergangene Zeit auf alle Faelligkeiten addiert: Auf verlassenen Karten steht die Zeit still.

## Eigenheiten des Originals
- Objekte bekommen bei jedem Laden neue Nummern. Laden und sofort speichern aendert deshalb diese Nummern
  (A: 16 Bytes, B: 28 Bytes), sonst nichts. Der Port schreibt dieselben Bytes wie das Original.
- Jede Karte hat 4000 Bytes Reserve (200 Objekte). Es gibt **keine Pruefung**: Eine groessere Karte ueberschreibt den
  Anfang der naechsten. Der Port verhaelt sich gleich.
- Es gibt 699 Objekte fuer Karte und Gepaeck zusammen. Sind sie alle, liest das Original falsch weiter und haengt;
  der Port bricht mit einer Meldung ab.
- Liegt die Uhr einer Karte in der Zukunft, addiert das Original einen zufaelligen Registerwert und laesst die
  Kartenereignisse weg. Der Port addiert 0. Kommt im normalen Spiel nicht vor (**vermutet**).

## Pruefung
`python tools/oracle.py saves`: 1037 Schritte (beide Spielstaende, alle Karten der Reihe nach, 80 zufaellig veraenderte
Lagen mit verschachtelten Behaeltern, Aktionsringen, Ereignissen). Verglichen: Variablenbereich, geschriebene Dateien,
TempDungeons, Bilder, Aufrufe. Nicht durchlaufen sind nur die Fehlerwege der Diskette und das Lesen von
`Configuration.Dat` (S1+0x19E4E). Sechs absichtlich eingebaute Fehler wurden erkannt.

## bcdft entpacken (`src/formats/hunk.*`)
7 Hunks; Hunk 4 (496 Bytes) ist die Entpackroutine, Hunk 5 die Daten. LZ77, rueckwaerts gelesen ab +0x14BED, Fenster
0x48FC. Die Bittabellen liest der Port aus Hunk 4 (+0x126, +0x12A, +0x178, +0x188, Startwerte +0x1D6). Der entpackte Strom
besteht je Abschnitt (S1, S2, S3) aus Datenblock, Adresslisten zum Anpassen und einer negativen Endemarke.
Ergebnis bytegleich mit `tools/unpack_bcdft.py`, das die Originalroutine im Emulator ausfuehrt.
