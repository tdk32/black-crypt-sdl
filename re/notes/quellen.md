# Quellen und Regeln

- Datenformate: https://crawl.shaid.net/blackcrypt/
- Offene Punkte dort: https://crawl.shaid.net/blackcrypt/status/
- Anderes SDL-Projekt: https://github.com/theRenard/black-crypt-analysis

Vor dem Uebernehmen von Code die jeweilige Lizenz pruefen.
Im Zweifel gilt die Amiga-Fassung, nicht die Windows-Demo.
Jede Erkenntnis mit Datei, Adresse und Beleg notieren (gesehen / vermutet).

## Recherche vom 25.12.2026
**Code und Formate**
- https://github.com/Shaid/crawl : `docs/blackcrypt/amiga/game-rules.md` (38 Kapitel Regeln), Remake im
  Browser, Audit vom 4.12.2026. Das Repo nennt **keine Lizenz**: nur gelesen (Commit 25c9cd6),
  kein Code uebernommen.
- https://github.com/theRenard/black-crypt-analysis : Spielcode maschinell nach C (Amiga RE Kit), erste
  Dungeonbilder laut Projekt gleich mit PUAE. **Keine Lizenz**.
- https://github.com/peterkmet/dmmac : Dungeon Master (Amiga) nach C11/SDL3, Funktionen gegen den
  Originalcode im Emulator geprueft. GPL-3.0, Vorbild fuer die Methode.
- https://github.com/smikes75/amiga-re-kit : Werkzeug, MIT.
- Original-Quellcode: keine Veroeffentlichung gefunden.

**Spiel**
- https://archive.org/details/BlackCryptManualClueBook : Handbuch und Loesungsbuch mit Karten aller
  28 Ebenen, Schalterwirkungen, Koordinaten (x, y, Ebene). Volltext nur maschinell erkannt, fehlerhaft.
- https://www.whdload.de/games/BlackCrypt.html : Version 2.1, braucht Kickstart 1.3, behebt Zugriffsfehler
  des Originals, Handbuchabfrage abschaltbar.
- https://en.wikipedia.org/wiki/Black_Crypt

Nicht erreichbar gewesen: EAB-Forum, RPG Codex, Blue's News, CRPG Addict.

## An unserem Code nachgeprueft
| Angabe | Ort | Beleg |
|---|---|---|
| Zufallsgenerator, Startzustand `2D 14 CA 66 59 AF` | S1+0x26854, +0x26882, +0x268BA, +0x268CC | **gesehen**, 20.000 Aufrufe gleich (jetzt `tools/oracle.py`). Uebertrag am Anfang ist immer 1 |
| Takt-Routine mit Zaehler A4+0x1750 | S1+0x8B2 | **gesehen**, Anfang gelesen |
| Aktions-Verteiler, 36 Eintraege, Datensatz 8 Bytes ab A4+0x836 | S1+0xC4F6, +0xCE9C, Tabelle +0xCE54 | **gesehen**, Einzelwirkungen noch nicht geprueft |
| Dateinamen `TempDungeons`, `CHARACTERS`, `OrigDungeons` | bcdft | **gesehen** |
