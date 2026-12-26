# 3D-Ansicht und Bewegung

Alle Adressen: Offset in `bcdft_s1.bin` (aus `tools/unpack_bcdft.py`), absolut = Offset + 0x80058.
**gesehen** = von uns im Code oder in den Daten gelesen. Ausgangspunkt waren die Notizen von
github.com/Shaid/crawl (keine Lizenz, kein Code uebernommen).

## Kachelsaetze (**gesehen**)
- `bcdfx/y/z` sind Bloecke ohne Kopf. Verzeichnis im Code: +0x1DE10, +0x1DE5A, +0x1DE86
  (Groesse, gepackt?, Ziel). Alle drei enden genau am Dateiende.
- RLE: 0 = Ende; Bit 0 = 1: n = Byte/2 Bytes kopieren; sonst naechstes Byte n-mal.
- Bilder: 6 Bitebenen nacheinander, mit Maske 7 (Maske zuerst).
- Kachelsatz je Karte +0x21FCE: Karten 1-4, 12, 13 = x; 5 = y; 6-11 = z.
- Farben: 26 feste + 6 Steinfarben (+0x27AC0, +0x27B00), gleich in `bcdfu` ab 0x3EC (je 64 Bytes).
  Farbreihe je Karte: `bcdft_s2.bin` +0x39E. Auf Wasser Reihe 4, ausser Karte 3 (+0x02D7E).

## Zeichnen: Orakel, rund 14000 Ansichten auf allen 13 Karten
**Orakel** hier: Die echten Lade- und Zeichenroutinen laufen im 68000-Emulator, der Blitter ist nachgebaut
(`tools/amiga_display.py`). Verglichen werden alle 208x140 Farbnummern und der ganze Variablenbereich. Alle Felder von
Karte 1 und jedes dritte der uebrigen Karten in 4 Richtungen, dazu verstellte Tueren, Schalter, Platten, Brunnen, Schloesser,
Monster (Lage, Angriff, tot), Endgegner, Runen, Dunkelheit. Vom Zeichencode bleibt nur +0x24E82 unerreicht (Randbeschnitt
mit getrennter Maske) und die Wahl der Mausbereichsliste je Bildschirm (+0x3644). 13 eingebaute Fehler wurden erkannt.
Das Blitter-Modell selbst ist nach dem bekannten Verhalten der Hardware gebaut und durch die Vergleiche mit WinUAE bestaetigt (unten).

Der Port (`src/core/viewport.*`, `src/core/canvas.*`) liest dieselben Tabellen aus dem Spielcode wie das Original.

- DrawViewport +0x02D46: 4 Tiefen x 3 Felder (Mitte, rechts, links), 208x140 Punkte. Je Fund ein Eintrag zu 12 Bytes in
  der Zeichenliste (Zeiger A4+0x1E68, Kopf 0x1E64, Anzahl 0x1E66): Art, Schluessel (11 nah .. 0 fern), Prioritaet, Tiefe,
  Seite, Objekt. Einfuegen +0x27D7A: fern vor nah, je Feld hohe Prioritaet zuerst, Bit 7 = ganz an den Anfang.
- Arten (Sprungtabelle +0x3570): 0-3 Feldecke +0x2A0E, 4 und 0xC Feldmitte +0x224C, 5-7 Waende +0x22C78,
  8 und 9 an der Wand +0x2806, 0xA im Tuerrahmen +0x2627A, 0xB Tuer +0x25CAE und +0x2613E, 0xD Monster +0x25B0.
- Eine gezeichnete Wand direkt vor der Gruppe loescht die Mausbereiche wieder (+0x34A0).
- Blit-Beschreibung, 28 Bytes: +0 Puffer (Offset in A5), +2 Bildanfang, +6 Ebenenabstand, +0xA Maskenanfang, +0xE BLTSIZE,
  +0x10 Zielmodulo, +0x12 x, +0x14 y, +0x16 Merker als **Byte** (1 am Rand beschneiden, 2 getrennte Maske, 4 erst spiegeln),
  +0x18 Breite, +0x1A Hoehe. Zeichner +0x24C6E, mit Spiegeln +0x24BF8, beschnitten +0x24D46.
- Der Blitter ignoriert das unterste Adressbit: x = 8 heisst Adresse 0, Verschiebung 8.
- Waende ohne Maske +0x2300A, gespiegelt +0x2304A. Treppen, Nischen, Tafeln +0x24F0A (18 Bytes, ab +0x1D9E6).
- Schalter +0x2040E: Grafik 0x3D Kette (nur direkt davor), 0x3E Hebel (bis Tiefe 1), sonst Druckschalter, auch seitlich.
- Gegenstaende: Grafiknummer -> Form (+0x26FDE), Form -> Bild (+0x271B6) und Mitte (+0x27774). Jeder weitere an derselben
  Ecke wird um hoechstens einen Punkt versetzt (+0x220CC), damit Stapel zu sehen sind.
- Monster: je Karte 3 Arten (Nummern +0x2223E), je 3 Tiefen und 4 Richtungen; Angriff nur direkt davor (+0x221C0), das
  Zeichnen loescht das Angriffsbild. Tot = umgefaerbt nach +0x27FCE. Grafik 0xB9 sieht aus wie eine Wand.
  Grafik 0x80B1 (nur Karte 2, mittlere Ebenen, 13 Stueck) ist unsichtbar (+0x25D6, **gesehen**), ausser der Anfuehrer (A4+0x1A24) traegt
  die MASK OF TRUE SIGHT (Bild 0xC0, Platz +0x36) oder ist der MAGIC USER (Klasse 2). Die Maske liegt in der Nische Karte 2, Feld 28/3
  (Loesungsbuch (27,3,3)). Im Port mit allen vier Anfuehrern angesehen.
- Effekte +0x2558C: Folgen in `bcdfa` (Zeiger +0x2598A), Bilder 16x16 mit Maske.
- Scheinwand (Typ 0x10, Wort 0x0C = 1, Wort 0x0A = 0) +0x03186: gezeichnet wie normale Waende.
- Dunkles Feld ohne Licht: alles schwarz, nachdem gezeichnet wurde. Wasser: Punktraster in Farbe 0x13 (+0x212EC).

### Farbe 0x13 je Bildzeile (**gesehen**, nicht am Orakel; Wasser, Himmel und Zauberfeld mit WinUAE verglichen, unten)
Copperliste ab 0x4E2(A5), eine Aenderung gilt bis zur naechsten. Im Takt von 50 Hz bewegt:
- Zauberfeld (Typ 0x10) und Typ 0x12 mit Wort 0x10 = 1, +0x1ECC2: 25 Farben, Anfang 0x33/0x3D/0x42, Schritt 4/3/2 Zeilen je Tiefe; Welle +0x1ED04 (112 Werte),
  Farben +0x1E178, bei Typ 0x12 +0x1E240.
- Wasser +0x25436 und +0x1ED78: 20 Farben +0x1E308, Zeilen schwanken nach +0x1EDC8 (74 Werte).
- Himmel auf Karte 5 +0x25488: 20 Farben +0x254D2, eine je Zeile; darunter bleibt Farbe 0x13 schwarz.

### Spiegeln
- **Spiegeln**: Bit in 0x48F(A5). DrawViewport kippt es selbst, wenn sein Argument 0 ist (+0x02E78).
  Argument 0 kommt nur aus Bewegung: Schritt +0x16F70, Drehen +0x1707C, Fallen +0x16DD8,
  dazu +0x1063A und +0x1079A (nicht gelesen). Die Ansicht wechselt also bei jedem Schritt.
  Die crawl-Notizen nennen nur dunkle Felder als Ausloeser; das stimmt so nicht.
- Bei Flag 0 sind Vorderwaende und Boden gespiegelt, Decke und Seiten nicht; bei 1 umgekehrt.
- Karte 5: Decke ist eine Flaeche in Farbe 19 (+0x230AE), Himmel = 20 Farben je Bildzeile (+0x25488).

## Grafikdateien laden (`src/formats/graphics.*`)
- Puffergroessen +0x1DA02 und +0x1DA7E, Oberflaeche `bcdfa` nach Verzeichnis +0x1DC54, Kachelsatz +0x1DD16.
- Monster `bcdfb` bis `bcdfn` (Karte 1 bis 13) +0x21E7E: 0x57A Bytes Tabelle, gepackte Bilder, 0x78C Bytes, bei Karten mit
  Zauberbrunnen (+0x21FE8) drei Bloecke, dann Toene (+0x22002). Die Laengen gehen in allen 13 Dateien genau auf.
- Kachelsatz y (Karte 5) fuellt nicht alle Puffer; darin bleibt der Inhalt des vorigen Satzes stehen.

## Bewegung (**gesehen**)
- Start: Karte 1, Feld 8/21, Norden (`bcdfp` 0x122C). Erste Ansicht ungespiegelt (+0x1A782).
- MoveParty +0x16CC4: Wandflag des eigenen Feldes, dann Objekte des Zielfeldes (+0x27BAA).
- Tuer offen = Bit 0 in Byte 0x0F. Treppe: Ziel in Wort 0x0C/0x0E, Drehung Wort 8, Karte Byte 7.
- Vom Start aus fuehrt kein erreichbares Feld in Fels (Ebene 1, alle Tueren offen, ohne Treppen).

## Vergleich mit dem Original in WinUAE (26.12.2026, A500, Kickstart 1.3, `tools/compare_game.py`)
Spielstaende A und B der Save-Disk, gleiche Klicks in beiden, das ganze Bild 320x200 samt Mauszeiger. 0 abweichende Pixel in 39 von 40
Szenen: Drehen, Gehen, Tuer oeffnen, Gang mit Dunkelheit (Farben je Zeile), Gegenstaende am Boden und in der Nische, Gegenstand am Zeiger,
Inventar, Charakterbogen, Zauberbuch, Lagerfeld. In der einen steht der Oger im Original schon naeher, weil dort die Zeit weiterlief.
Ein Spieltakt dauert dort gemessen 161,9 ms (372 Takte), im Port 160 ms und die Rechenzeit. Das gilt nur in Ruhe, siehe `tempo.md`.
Dabei gefunden: Die Farbreihe steht in A4+0x1E62, ist Teil des Spielstands und wird von den Aktionen 0x1E und 0x1F gewechselt (Karten 3 und 11,
Reihen 6 bis 11 der Tabelle +0x27B00, 12 Reihen zu 6 Farben). Der Port hatte sie aus der Kartennummer abgeleitet; die Wechsel blieben unsichtbar.
Mit einem Ort (`compare_game.py A 11,28,26,3 ...`) speichert der Port dort und das Original laedt diesen Spielstand. So verglichen: Karten 3, 5, 11,
Farbwechsel beim Betreten der Platten, Zauber vorbereiten und Licht.
Karten 5 (mit Himmel) und 7: je 3 Szenen, 0 abweichende Pixel. Karte 9 unter Wasser: Das Wellenmuster passt in allen 140 Zeilen zu ein und
demselben Zeitpunkt der Schwankung; die Luftblasen stehen woanders, weil sie sich in Echtzeit bewegen. Karte 13: Unterschied nur durch Estoroth,
der im Original in der Zwischenzeit naeher gekommen ist.
Karten 6 und 8: je 5 Szenen, 0 abweichende Pixel. Karte 2 (54/8): 0, wo kein Zauberfeld zu sehen ist; im Zauberfeld (Typ 0x10, Tiefe 1) passen alle
100 Zeilen zu genau einem Stand der Farbwelle, nur der Zeitpunkt ist ein anderer. Karten 4, 10 und 12: Unterschiede durch Monster, die sich im
Original in Echtzeit bewegen und zuschlagen (Lebensbalken, Portraits, Tote), auf Karte 10 dazu Wellen und Luftblasen. Auf Karte 12 stirbt die
Gruppe der Stufe 1 in beiden, im Port mit laufendem Takt; danach kommt der Text zum verlorenen Spiel.
Damit ist jede der 13 Karten mindestens an einem Ort verglichen.
Bildfolgen mitten in der Bewegung: `uebergaenge.md`. Nicht verglichen: Bewegung der Luftblasen, Farbwelle bei Typ 0x12 und in Tiefe 2 und 3.
