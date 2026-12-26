# Spielbildschirm und Paneele

Alle Adressen: Offset in `bcdft_s1.bin`, absolut = Offset + 0x80058. A4 = Variablenbereich, A5 = Anzeigestruktur
(Zeiger bei +0x2099E). **gesehen** = im Code oder in den Daten gelesen, **Orakel** = gegen die laufende Originalroutine
geprueft (`tools/oracle.py panels`, Tests `orakel_panels01` bis `06`).

## Zwei Bildflaechen (**Orakel**)
- 320x200, 6 Ebenen. A5+0x464 = Arbeitsflaeche, A5+0x468 = angezeigte. +0x203A0 tauscht, +0x231FC tauscht und waehlt die
  Farbliste (A5+0x492: 1 Gruppe, 2 Figur, 3 Zauberbuch).
- Danach wird das Gezeigte zurueckkopiert (+0x2494A: x, y, Breite, Hoehe): Ansicht 0,0,208,140 (+0x249DA), rechts
  208,0,112,144 (+0x24A1A), unten 0,142,320,58 (+0x24A34), rechts und unten +0x249F4, alles +0x24A4E.
- Port: `src/core/screen.*` (Flaechen und Bausteine), `src/core/panels.*` (was gezeichnet wird).

## Bausteine (**Orakel**)
- Fast alle Bilder sind 28-Byte-Beschreibungen (siehe `ansicht.md`); Listen +0x23212 {Offset ab +0x1D9E6, x, y}, Ende 0.
- Kasten +0x2139E {x, y, Breite, Hoehe, Farbe}; Listen +0x21388 bis x negativ. Grundflaechen Farbe 0x36: +0x24ADE rechts
  (x 208 und 209 bleiben 0), +0x24B2E unten.
- Kleine Schrift 4x5 (Puffer 0xE0 + 0x200, 8 Bytes je Zeichen ab 0x20): +0x20010 baut auf, +0x20082 zeichnet in einer Farbe.
  Grosse Schrift 8x8 mehrfarbig: Maske + 0x3D8, 6 Ebenen + 0x5B0 (+0x20218). Zahl als Text +0x28012 (0 Stellen = so lang wie noetig).
- Symbole 24x24: Puffer 0xD4, 0x1B0 Bytes je Bild, Zuordnung Bildnummer -> Symbol Tabelle +0x26EF2, gemeinsame Maske Puffer 0 + 0x3F44.
  Leere Haende und Beutel Puffer 0xD8. Grosse Bilder 32x29: Puffer 0xDC, 0x2B8 Bytes, Tabelle +0x270CA, Maske Puffer 0 + 0x48D8.
  Schluessel = Symbol 0x26 mit Bart aus Puffer 0xB4 + 0x7CA0 (+0x2069E).
- Portraets +0x2484A: 0 bis 3 Figuren (Puffer 0 + 0x1390, kommen aus dem Spielstand), 4 bis 6 Schaden, 7 tot.

## Bildschirme (**Orakel**)
| Routine | Inhalt |
|---|---|
| +0x148C8 (nur unten?, zeigen?) | Gruppe: Kennzeichen, Portraets, Haende, Balken, Stufe, Ruestung; tote Figuren +0x233CC |
| +0x0FDD8 (Figur, 4 = neu zeichnen) | Feld rechts: Name, Knoepfe, 5 bereite Zauber |
| +0x0FD40, +0x245E2 | 6 Statuszeichen: Bytes 0x82 bis 0x87 der Figur, 0x8F, 0x69 |
| +0x170A8 | Lebensbalken 21 Punkte; im Inventar drei Balken zu 40 Zeilen: Leben, Energie, Nahrung + Wasser |
| +0x03EBE, +0x03FF2 | Gegenstand in der Hand nach Typ; beschaeftigt: durchgestrichen oder zweites Bild |
| +0x14DAC, +0x15102, +0x11FDC | Inventar: 3 Gruppen zu 6 Plaetzen (Byte 0x45), 5 Behaelter (Byte 0x44 offen), 16 Faecher |
| +0x152D8, +0x1546C | Zauberbuch: linke Seite ist die gespiegelte rechte; unlesbare Zauber verschluesselt (Buchstabe + Nummer mod 26) |
| +0x154C2 | Charakterbogen; ein Wert von genau 0 erscheint als 25 (Fehler des Originals, uebernommen) |

- Mausbereiche: +0x1FF9C uebernimmt eine verkettete Liste zu 14 Bytes {x, y, Breite, Hoehe, Kennung, Tasten, Zeiger}:
  Gruppe A4-0x7652, Inventar -0x74BC, Zauberbuch -0x72C4, Bogen -0x720E.
- Klicks auf diese Bereiche: `bedienung.md`.
- Pruefung: 360 Szenen mit zufaelligen Figuren und allen Gegenstaenden der 13 Karten, 4.320 Aufrufe. Beide Flaechen sind mit
  einem Muster vorgefuellt, damit auch auffaellt, was nicht uebermalt wird.

## Farben mitten im Bild (**gesehen**, Port `src/core/colors.*`, nicht am Orakel geprueft)
- Copperliste +0x1E066: 32 Farben, 25 Wechsel der Farbe 0x13 in der Ansicht, dann Sprung in eine zweite Liste je Bildschirm.
- Bildzeile = Copperzeile - 0x28. Gruppe +0x1E33A: ab 0xBA und 0xD5 je 24 Zeilen Farbe 0x1A und 0x1B, 6 Zeilen Farbe 0x13.
  Inventar +0x1E43A: je 26 Zeilen Farbe 0x1A. Zauberbuch +0x1E4CE: ab 0xB6 eigene Farben 0 bis 15 je Figur (+0x1E560), davor
  zwei Zeilen Farbe 1. Beim Aufschlagen faehrt die Seite nach der Tabelle +0x24816 von unten hoch.
- Zeichen im Paneel toter Figuren: Bildfolge im Bildwechsel (+0x1EB88), 60 Bilder.

## Textzeile unter dem Bild (**gesehen**, Port `src/core/messages.*`)
- Eigener Bildbereich ab Zeile 0xF2 (= Bildzeile 202), 8 Zeilen, zwei getrennte Ebenen (Dual Playfield), Schrift 8x8.
- +0x1F3A8 (Text, Farbe, Dauer in 1/10 s): feste Meldung, Farbverlauf +0x1E738. +0x1F354 (Text in A0): Laufschrift aus einem
  Ringpuffer mit 126 Zeichen, 1 Punkt je 2 Bilder; sie wird dunkel, solange eine Meldung steht (+0x1E6A8).
