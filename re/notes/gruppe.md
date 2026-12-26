# Gruppenerstellung (`bcdfp`)

Port: `src/core/creation.*`, angeschlossen in `src/platform/shell.cpp`. Offsets **P+** = Code S1 aus `tools/load_hunks.py bcdfp`, **D+** = Datenteil S2.
Bilder in `bcdfo` (63010 Bytes, wird ganz nach A5+0 geladen, P+0x2162). Alles gesehen und am Orakel geprueft, wenn nicht anders vermerkt.

## Ablauf
Hauptteil P+0x1248: Bild aufbauen (+0x14DA), einblenden (+0x3F36), Schleife +0x139A bis zum Knopf ENTER CRYPT, ausblenden, dann
+0x102E: Speicherplatz erfragen (Nachricht 7, Menue 3), Dateien schreiben, Spiel starten (Nachricht 2). Abbrechen fuehrt ins Hauptmenue (8).

- Mausbereiche D+0: neun Bilder (1-9), vier Figuren (10-13), Gildenschild = naechste Figur (14), ENTER CRYPT (15).
- Tasten: Buchstaben nach Tabelle D+0xD2, Leertaste (nicht am Anfang), Rueck und Entf loeschen ein Zeichen, mit Umschalt den ganzen Namen;
  Eingabe und Pfeil hinunter = naechste, Pfeil hinauf = vorige Figur. Hoechstens 12 Zeichen. Es gibt kein Abbrechen auf diesem Bildschirm.
- Eigenschaften: 25 freie Punkte je Figur, hoechstens 20, nicht unter den Anfangswert. Pfeile D+0x11E, 14x10 Punkte.
- Figuren D+0x146, 0x26 Bytes: Name 14, fuenf Eigenschaften, Rest, fuenf Mindestwerte, Bildnummer (9 je Figur).

## Bild
- `bcdfo`: Maske 32x24 fuer alle Bilder ab 0, 36 Bilder zu 0x240 ab 0x60, Pfeil 0xA028 (gleich mit dem im Spiel), Schrift 0xA148 (Maske) und
  0xA320 (6 Ebenen). Die uebrigen Teile beschreibt die Liste P+0x3602, 28 Bytes je Bild: Lage, Ebenengroesse, gemeinsame Maske (Bit 1 in Byte 22), Breite, Hoehe.
- Farben P+0x416C. Farbe 0x13 wandert alle 3 Bilder (P+0x28B0) und hat in den sieben Zeilen des gewaehlten Namens eigene Werte (P+0x27AC),
  26 Bilder hell, 15 dunkel; darunter bleibt der letzte Wert stehen.

## Dateien
CHARACTERS wie in `spielstand.md`, Karte 1, Feld 8/21, Norden, Uhr 0. OrigDungeons = `bcdfs` ohne Offsettabelle.
Gegenstaende D+0x1DE, fuenf je Figur; Lebenspunkte = Tabelle D+0x3DC (Konstitution) + 8.

## Abweichung
Buchstaben gelten nach der Beschriftung der Tastatur (Y und Z), nicht nach der Lage.

## Pruefung
`python tools/oracle.py creation`: 40 zufaellige Durchgaenge; je Bild Farben und Namensstrich, bei jedem Bildwechsel alle sechs Ebenen, am Ende die
Datei CHARACTERS. Die Fehlermeldungen beim Schreiben laufen im Port ueber die Textseiten der Menues (nicht im Orakel).
