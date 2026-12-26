# Spielregeln (bcdft)

Adressen: Offset in S1 (`re/ghidra/bcdft_s1.bin`, Basis 0x80058), Variablen relativ zu A4.
**Orakel** = Originalroutine im 68000-Emulator gelaufen, nach jedem Aufruf der ganze Variablenbereich
(40808 Bytes) gleich mit dem Port. Erzeugen: `tools/oracle.py`, pruefen: Tests `orakel_*`.

## Zufall (`src/core/random.*`): Orakel, 4000 Zahlen, 200 Startwerte
- Zustand 6 Bytes bei S1+0x26882, Start `2D 14 CA 66 59 AF`. Schritt S1+0x26854:
  `t = s1 + s4 + 1; neu = t + s5 + Uebertrag(t)`, dann alles ein Byte weiter, neuer Wert an Stelle 0 und 1.
- S1+0x268BA: Byte % n. S1+0x268CC: zwei Bytes, das erste ist das niedrige, % n. Bei n = 0 kein Schritt.
- Startwert S1+0x26888 (Uhrzeit in D0): **unterstes Byte + 1 Schritte**. Die Routine schiebt mit `lsr.b #8`
  (E008), die oberen drei Bytes zaehlen also nicht. crawl (game-rules.md, Kap. 8) nennt die Summe aller vier
  Bytes: **falsch**, am Emulator widerlegt. Es gibt damit nur 256 verschiedene Spielstarts.

## Ereigniswarteschlange (`src/core/events.*`): Orakel, rund 10000 Aufrufe
- 150 Knoten zu 12 Bytes ab A4+0x1036: Faelligkeit (32 Bit), Typ, a1 bis a4, naechster Knoten (Byte 9), Wort.
  Erster freier Knoten A4+0x173E, naechstes Ereignis A4+0x173F, 0x96 = keiner.
- Einfuegen S1+0x5EA: hinter alle mit gleicher oder frueherer Faelligkeit (ohne Vorzeichen).
- Entfernen S1+0x55E (Knotennummer). S1+0x714: alle mit gleichem Typ und passenden a1 bis a3, 0xFF passt immer.
- Fehler des Originals, nachgebildet: Das 151. Ereignis wird nicht abgewiesen, es ueberschreibt die Variablen
  ab A4+0x173E. Entfernen von 0x96 beschaedigt die Liste.

## Spieltakt S1+0x8B2 (`src/core/tick.*`): Orakel, 3500 Takte, bis auf Sprungtabellen (48 Bytes) alles durchlaufen
Verglichen werden der ganze Variablenbereich, der Zufallszustand sowie Reihenfolge und Argumente aller Aufrufe
noch offener Unterroutinen (`Open` in `src/core/world.h`). Deren eigene Wirkung ist **nicht** nachgebaut.
Taktlaenge **gesehen**: S1+0x1A7D8 ruft 0x1FF7A mit 10 auf, dort 10 x 50 / 60 = 8 Bilder = 160 ms (PAL). Zeichnen und Rechnen kommen dazu: `tempo.md`.

Reihenfolge: Taktzaehler A4+0x1750 +1; Licht- und Laehmungszaehler; alle 16 Takte Monster-Durchlauf; alle 16 Takte
(beim Rasten alle 8) Vitalwerte, Krankheit, Gift, Hunger; Zauber-Wartezeiten; Animationen; Ereignisse; Neuzeichnen.

| Takt | Wirkung |
|---|---|
| & 0x0F = 0 | Energie, Nahrung, Wasser anpassen; Regeneration; Wasserfeld: Zufall(5) + 1 Schaden, Art 4 |
| & 0x3F = 0x20, nicht beim Rasten | befristete Verzauberungen verlieren eine Ladung |
| & 0x7F = 0x40 | Nahrung oder Wasser unter 2000: 2 - Wert / 2000 Schaden, Art 4 |
| & 0xFF = 0x80 (Rasten: & 0x0F = 8) | Gift: Zufall(10 x Staerke) + 1 Schaden, Art 5 |
| & 0x1FF = 0x100 (Rasten: & 0x1F = 0x10) | Krankheit: Schaden = Staerke, Art 6 |

Ereignisse: 01 Monster handelt, 05 Monster-Bild, 0A Ton, 0B Gegenstand 0x2C am Mauszeiger verletzt den Traeger,
14 Hand bereit, 15 Schlag vorbei, 16 Trefferanzeige vorbei, 1E Ruestungszauber endet, 1F Werte-Zauber endet,
20 Kompass, 21 Wizard Sight, 22 erschaffene Wand, 23 Fallen erkennen, 24 Zaehler A4+0x1E2E, 25 Bonus 0x4B endet,
28 verzoegerte Aktion, 29 Sperre eines Schalters endet. Andere Arten verfallen ohne Wirkung.

Eigenheiten des Originals, nachgebildet:
- Es feuern nur Ereignisse mit Faelligkeit **gleich** Takt. Ein ueberfaelliges haelt alle folgenden auf.
- Der Listenanfang wird vor dem Monster-Durchlauf gelesen. Was dieser neu an den Anfang stellt, geht verloren,
  wenn im selben Takt ein Ereignis faellig ist.
- Zauber-Wartezeiten beim Rasten: Seitennummer wird als Figurnummer benutzt.
- Hunger beim Rasten (& 7 = 5) ist unerreichbar.

Namen in `Open` und `var` sind teils aus crawl, teils aus dem Zusammenhang: **vermutet**, bis die Routine gelesen ist.

## Dungeon reagiert (`actions`, `party`, `characters`, `monsters` in `src/core`): Orakel, rund 40000 Zuege
`play_steps` in `tools/oracle.py`: zufaellige Zuege auf allen 13 Karten mit verstellten Einrichtungen. `rules..` nur
Regeln, `play..` mit gezeichnetem Bild (Bild und Mausbereiche verglichen). Nicht durchlaufen sind nur Sprungtabellen,
unerreichbare Zweige und das Werfen (M4). 13 absichtliche Fehler im Port wurden alle erkannt.

| Offset S1 | Was |
|---|---|
| 0x16CC4, 0x1702A, 0x27BAA | Schritt, Drehung, Wirkung des betretenen Feldes |
| 0xDC70, 0x1F028 | Klick in die Ansicht, Mausbereich unter dem Zeiger |
| 0x1110A, 0x16AA8 | Tuerhebel, Schluessel am Schloss |
| 0x11502, 0x11ADA, 0x11BE6 | Gegenstand nehmen oder ablegen, Bodenviertel, Nische |
| 0xCF34, 0xC4F6 | Ausloeser mit Aktionskette, einzelne Aktion |
| 0x4662, 0xC236, 0xC288, 0x1734A, 0x4600 | Runen, Fallen, Sturzschaden, Schaden fuer alle |
| 0x17686, 0x17EEA, 0x18088, 0x126D2 | Schaden mit Tod, Vitalwerte, Gegenstand wirkt, Last |
| 0xB614, 0xBAA6, 0x866C, 0x8532 | Monster aufwecken, erzeugen, Wegsuche, Feld gesperrt |
| 0x16C62 | andere Karte betreten |

Aktion (8 Bytes ab A4+0x836): Art, Stufe, x, y, Anzahl (negativ = beliebig oft), Verzoegerung in Takten, Wert, naechste.
Ausloeser: 0x0F Tuerhebel, 0x16 Nische, 0x1D Schalter, 0x1E Bodenplatte, 0x1F Brunnen, 0x21 Raetseltafel.

| Art | Wirkung (je drei: umschalten, erster, zweiter Zustand) |
|---|---|
| 00-02 | Zauber scheitern auf dem Feld |
| 03-05, 06-08, 20-22 | Saeule (0x17), Grube (0x14), Scheinwand/Feld/Rune (0x10): da oder weg; was entsteht, zerquetscht Monster |
| 09-0B | Teleporter oder Treppe (0x12) wirksam |
| 0C-0E, 16, 17 | Ausloeser vom Typ Wert umschalten, freigeben, sperren |
| 0F-11 | Wandseiten |
| 12, 23 | Monster erzeugen, Monster auf dem Feld entfernen |
| 13, 14 | Gruppe festhalten, Haende leeren |
| 15, 1E, 1F | Gruppe versetzen (Wert = Karte), versetzen mit Farbreihe, nur Farbreihe |
| 18-1A | Tuer; schliessen zerquetscht Monster |
| 1C, 1D | Fallen |

Eigenheiten des Originals, nachgebildet:
- Aktion 0x14 entlastet immer die erste Figur, auch wenn eine andere den Gegenstand verliert (+0xC052).
- Das Punktraster "unter Wasser" (+0x4A6 im Bildbereich) schaltet nur der Zeichner um. Ein Kartenwechsel loescht zwar
  A4+0x1E60, nicht aber das Raster: Wer von einem Wasserfeld aus wechselt, behaelt es bis zum naechsten Wasserfeld.
- Nach einem Kartenwechsel durch Aktion 0x15 entscheidet die Aktion **der neuen Karte** ueber den Ton.
- Gegenstaende vom Typ 0x0D haben in +0x18088 einen eigenen Zweig, aber kein Platz nimmt sie an.

Abweichung: Fehlt am Kartenrand eine Wand, liest die Wegsuche des Originals fremden Speicher; im Port endet der Weg.

## Karten im Ganzen (`tools/check_reach.py`, 26.12.2026)
Vom Startfeld aus sind alle 13 Karten erreichbar, wenn Tueren, Saeulen und verschwindende Wandseiten als offen gelten. Kein erreichbares Feld ist
nach aussen offen. Ob ein Raetsel loesbar ist, prueft das Werkzeug nicht. Auf Feldern, die man nicht erreichen kann (zum Beispiel Karte 11, 32/3),
kommt man ins Leere; dort liest das Original fremden Speicher, der Port bricht mit "Feld ausserhalb" ab.

Dauerlauf mit dem ganzen Programm: 2100 zufaellige Verlaeufe zu 1200 bis 1500 Eingaben (Klicks, Tasten, Takte) von erreichbaren Feldern
aller Karten, dazu Menues, Speichern, Laden und Gruppenerstellung: kein Absturz.
