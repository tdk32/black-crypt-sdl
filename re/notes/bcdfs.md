# bcdfs: Karten

171005 Bytes, Big-Endian, 13 Karten zu je hoechstens 64x64 Feldern.
**gesehen** = an den Originaldaten geprueft. **Doku** = aus den Notizen von
github.com/Shaid/crawl (`docs/blackcrypt/amiga/data-structure.md`), dort am Originalcode belegt,
von uns noch nicht im Code nachgelesen. Kein Code uebernommen.

## Aufbau (**gesehen**: alle 13 Karten gehen bytegenau auf)
| Teil | Bytes | Inhalt |
|---|---:|---|
| Tabelle | 52 | 13 Offsets zu 32 Bit; nur bei Karte 1 gefuellt, sonst 0 |
| Kopf | 4 + 1 | 0, dann Nummer der letzten Zeile |
| Zeile | 2 | erste und letzte Spalte, mit Vorzeichen; `40 FF` = leere Zeile |
| Feld | 4 | Nibbles: Typ, F, F, Ebene, Wandflags, 12 Bit Objektnummer (0 = keins) |
| Objekt | 20 | folgt direkt auf das Feld |
| Monster | 40 | wenn Bit 7 von Byte 0 gesetzt ist |
| Aktion | 8 | folgt direkt auf ihr Objekt |
| Ende | 2 + 3948 | Zaehler (immer 0, Doku) und Nullen |

- Zeile 0 liegt im **Sueden**. Beleg: Wandflags O/W passen zu ueber 98 % zu Nachbarwaenden;
  N/S passen bei umgekehrter Annahme nur zur Haelfte. **gesehen**
- Wandflags: N=1, O=2, S=4, W=8. Feldtyp (Doku): 1 Wand, 2 dunkel, 4 Zauber scheitert, 8 Wasser.

## Verkettung (**gesehen**)
- Wort 0x12: Nummer des naechsten Objekts auf dem Feld, 0 = Ende.
- Inhalt: Wort 0x0A bei Monstern, Wort 0x0C bei Typ 0x13 und 0x23. Der Inhalt steht in der Datei
  vor dem naechsten Objekt.
- Aktionen bei Typ 0x0F, 0x16, 0x1D, 0x1E, 0x1F, 0x21: erste Nummer in Byte 0x0D, Byte 7 jeder
  Aktion nennt die naechste. Ende bei 0 oder wieder bei der ersten.
- Objekttyp steht in Byte 5.
- **Nicht eindeutig**: In Karte 4 kommen 8 Nummern doppelt vor (z. B. 0x1D, 0x2A, 0x36, 0x37).
  Nummern nie als Schluessel benutzen, der Lader verknuepft ueber die Reihenfolge.

## Nachtrag aus der Laderoutine (S1+0x18852, `re/notes/spielstand.md`): **gesehen**
- Kopf = Uhrzeit beim Einpacken. Monster mit Byte 0x13 des Zweitdatensatzes ungleich 0 haben 4 weitere Bytes
  (naechste Handlung); in `bcdfs` kommt das nicht vor.
- Zaehler am Ende = Anzahl gespeicherter Ereignisse zu 12 Bytes.
- Die 4000 Nullen je Karte sind Platz zum Wachsen (200 Objekte).

## Offen
- Bedeutung der uebrigen Bytes in Objekten, Monstern und Aktionen
- Vergleich mit `maindung.gam` (Windows-Demo liegt nicht vor)

Gegenprobe: `tools/render_maps.py` (Python, eigener Leser, Bilder in `re/captures/bcdfs`).
