# bcdfr: Vollbilder

138560 Bytes, unkomprimiert, ohne Kopf. Bitebenen nacheinander, 40 Bytes je Zeile.
Offsets folgen aus den Groessen (Quelle: crawl.shaid.net), am Bild geprueft: **gesehen**.

| Bild  | Offset | Hoehe | Ebenen | Palette in bcdfq (Dateioffset) |
|-------|-------:|------:|-------:|--------------------------------|
| Raven |      0 |   200 |      4 | 0x266, 16 Farben |
| Titel |  32000 |   200 |      6 | 0x286, 32 Farben (EHB) |
| Logo  |  80000 |    44 |      6 | 0x286, wie Titel |
| Text  |  90560 |   200 |      6 | 0x2C6, 32 Farben |

- **gesehen**: `bcdfq` laedt die Paletten per `LEA d16(PC),A0` (41FA) bei 0xB4, 0xDE und 0x116.
- **gesehen** (WinUAE 6.1, A500, Kickstart 1.3, `tools/compare_title.py`): Titel mit Logo ist pixelgleich,
  0 von 64000 Pixeln weichen ab. Das Logo ersetzt die Zeilen 147 bis 190 vollstaendig, auch Farbe 0
  ist dort deckend. EHB-Farben aus halbierten 4-Bit-Werten sind damit am Titel bestaetigt.
- Ablauf in `bcdfq`: `intro.md`. Raven- und Textbild ebenso pixelgleich mit WinUAE (26.12.2026).

Gegenprobe: `tools/render_bcdfr.py` (Python, unabhaengig vom C++-Lader).
