# Disketten (original/adf)

**gesehen** (Vergleich der Datei-Pruefsummen aus `tools/adf_extract.py --list`):
- `Black Crypt 1..3 of 3.adf`: verwendeter Satz, alle 27 Dateien.
- `Black Crypt (Raven + Electronic Arts) A/B/C.adf`: TRSI-Fassung. Zusatzdatei `TRSI!`,
  andere `bcdft` (83200 statt 85684 Bytes), `Startup-Sequence` und `System-Configuration`.
  Alle anderen Spieldateien sind gleich.
- `... savedisk.adf`: Spielstaende A und B. `BlackCrypt_Save.adf`: leer formatiert.

**vermutet**: Der Satz 1..3 ist das unveraenderte Original (kein Crack-Hinweis gefunden,
aber nicht mit einer Referenz-Pruefsumme abgeglichen).

Nicht alle ADFs zusammen entpacken, sonst mischen sich die Fassungen.

## Lesen im Spiel
Das Spiel liest die Abbilder selbst (`src/formats/adf.*`, `src/platform/game_files.*`). **gesehen**: alle Dateien der Disketten 1 bis 3
gleich mit denen aus `tools/adf_extract.py` (Test `original`). `bcdft` wird an der Pruefsumme erkannt (FNV-1a `E14AAC7A`), weil der Port
Tabellen an festen Stellen liest. Die TRSI-Fassung hat 5 statt 7 Hunks und einen anderen Packer und wird mit einer Meldung abgelehnt.
Liegen beide Saetze im selben Ordner, nimmt das Spiel die richtige `bcdft`.
