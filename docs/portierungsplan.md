# Portierungsplan: Black Crypt komplett

Stand 25.12.2026. Ziel: das ganze Amiga-Spiel, vom Intro bis zum Abspann, unter Windows, mit den
Originaldateien des Spielers. Quellen: `re/notes/quellen.md`, Werkzeuge: `docs/werkzeuge.md`.

## Kernaussagen
1. **Machbar.** Zwei fremde Projekte zeigen es: Shaid/crawl hat fast alle Regeln beschrieben und ein
   im Browser spielbares Remake, theRenard hat den Spielcode maschinell nach C uebersetzt.
2. **Niemand hat bisher einen Durchlauf von Ebene 1 bis zum Ende nachgewiesen.** crawl fuehrt das
   selbst als offen. Das ist unser eigentliches Ziel und das groesste Risiko.
3. **Weg:** Regeln Routine fuer Routine neu in C++ schreiben und jede gegen die Originalroutine im
   68000-Emulator pruefen ("Orakel"). Gleiches Vorgehen wie DMMac (Dungeon Master) und crawl.
4. **Fremde Quellen:** crawl und theRenard nennen keine Lizenz, DMMac steht unter GPL-3.0: alle nur als Beschreibung
   gelesen, kein Code uebernommen. Alles wird am Original geprueft.

## Umfang (gesehen, an unseren Dateien gemessen)
| Datei | Code | Aufgabe |
|---|---:|---|
| `bcdft` | 166.676 Bytes, davon rund 200 C-Funktionen, Rest Assembler und Tabellen | Dungeon, alle Regeln |
| `bcdfp` | 22.032 | Gruppe erstellen |
| `BlackCrypt` | 12.496 | Hauptprogramm, Menues, startet die anderen |
| `bcdfu` | 8.244 | Abspann, Musik |
| `bcdfq` | 5.284 | Intro, Titelmusik |

Daten: 13 Karten in `bcdfs`. Das Loesungsbuch zaehlt 28 Ebenen; mehrere liegen auf einer Karte.
Das Ebenen-Nibble je Feld passt dazu ungefaehr, die genaue Zuordnung ist **vermutet**.

## Drei moegliche Wege
| Weg | Vorteil | Nachteil |
|---|---|---|
| A Neu schreiben mit Orakel (**empfohlen**) | lesbar, eigener Code, je Regel bewiesen | meiste Arbeit |
| B Maschinell nach C uebersetzen (Amiga RE Kit) | schnell originalgleich | hunderttausende unlesbare Zeilen, aus Originalcode abgeleitet, nicht committbar |
| C Remake nur nach crawl-Notizen | wenig Analyse | deren Fehler wandern mit; einzelne Angaben waren nachweislich falsch |

B bleibt als Reserve: oertlich als zweites Orakel fuer ganze Spielablaeufe.

## Architektur
- **Spielzustand = Speicherabbild des Originals** (Variablen ab A4, Big-Endian) mit benannten
  Zugriffen. Damit sind Orakel-Vergleich und Original-Spielstaende bytegenau moeglich, und
  Eigenheiten des Originals bleiben erhalten. Karte, Ort und Richtung stehen seit Schritt 2 ebenfalls dort.
- **Ein Takt = eine Funktion**, gleiche Reihenfolge wie S1+0x8B2. Takt 160 ms (PAL), im Code gesehen.
- **Eingaben als Ereignisliste.** Gleiche Startwerte und Eingaben ergeben denselben Ablauf; so sind
  Aufzeichnungen zugleich Regressionstests.
- `src/core` und `src/formats` ohne SDL; Bild, Ton, Fenster, Dateien nur in `src/platform`.

## Pruefung
1. **Orakel** (Unicorn): Zufallszustand in Original und Port, dann jedes geaenderte Byte vergleichen.
   Machbarkeit **gesehen**: `tools/oracle.py`: Zufall und Ereigniswarteschlange gleich.
2. **Bilder**: Originalzeichner im Emulator, Bitebenen gegen Port, Pixel fuer Pixel.
3. **WinUAE**: gleiche Eingaben, Bild und Speicher vergleichen; Zeitverhalten und Ton.
4. **Loesungsbuch**: Karten, Schalterwirkungen und Loesungswege als Pruefliste je Ebene.
5. **Gegenprobe je Test**: absichtlich falscher Wert muss auffallen.

Belegstufen in `re/notes`: Orakel > gesehen (im Code gelesen) > vermutet > Doku (nur fremde Notiz).

## Meilensteine
| | Inhalt | Fertig, wenn |
|---|---|---|
| **M0 Fundament** | Orakel-Rahmen, Speicherabbild, Zufall, Takt und Ereigniswarteschlange, Original-Spielstand lesen | Takt und Warteschlange im Orakel gleich; Spielstaende A/B der Save-Disk werden geladen und unveraendert zurueckgeschrieben |
| **M1 Dungeon sehen** | Treppen, Saeulen, Gruben, Nischen, Tafeln, Schalter, Bodenplatten, Gegenstaende, Monster (stehend), Felder, Dunkelheit | jede Ansicht aller 13 Karten pixelgleich mit dem Originalzeichner |
| **M2 Dungeon reagiert** | Aktions-Verteiler (S1+0xC4F6), Tueren, Schluessel, Fallen, Teleporter, Kartenwechsel mit `TempDungeons` | alle Aktionsarten im Orakel gleich; Stichproben aus dem Loesungsbuch |
| **M3 Gruppe und Bedienung** | Paneele, Schrift, Maus- und Tastaturbereiche, Inventar, Ausruestung, Nahrung, Automap | Spiel ohne Pruefhilfen bedienbar; Ebene 1 ohne Kampf loesbar |
| **M4 Kampf** (fertig, 26.12.2026) | Nah- und Fernkampf, Monster-Skripte, Wegsuche, Tod, Beute, Erfahrung, Generatoren, Kampfanzeige | Orakel gleich; aufgezeichneter Kampf gleich mit WinUAE |
| **M5 Magie** | Zauberbuecher, 60 Zauber, Rollen, Runen, Sondergegenstaende | jeder Zauber im Orakel gleich |
| **M6 Ton** | Effekte auf 4 Kanaelen: fertig (`src/core/mixer.*`, `re/notes/ton.md`). MED-Musik in Intro und Abspann: fertig (im Dungeon keine) | Tonregister-Folge gleich |
| **M7 Rahmen** | Intro, Hauptmenue, Konfiguration, Gruppe erstellen, Speichermenues, Tod, Abspann | Start bis Abspann ohne Pruefhilfe erreichbar |
| **M8 Durchspielen** | alle Ebenen nach Loesungsbuch, Fehler beheben, Paket | kompletter Durchlauf; Aufzeichnung laeuft als Test |

## Reihenfolge (vereinbart am 25.12.2026)
Erst Karte 1 komplett, dann die uebrigen Karten. M1 und M2 werden dafuer verschraenkt.

| # | Schritt | Stand |
|---|---|---|
| 1 | Spieltakt mit Ereignissen (M0) | fertig, Orakel; offene Unterroutinen stehen in `Open` (`src/core/world.h`) |
| 2 | Original-Spielstaende laden und zurueckschreiben (M0), Karte und Gruppe in den Spielzustand | fertig, Orakel (`src/core/mapstore.*`, `savegame.*`); Speichern im Spiel: fertig (`src/core/menu.*`, `re/notes/menues.md`) |
| 3 | Karte 1 vollstaendig zeichnen (M1) | fertig, Orakel, gleich fuer alle 13 Karten (`src/core/viewport.*`) |
| 4 | Karte 1 reagiert: Schalter, Tueren, Schluessel, Fallen, Teleporter (M2) | fertig, Orakel (`src/core/actions.*`, `party.*`, `characters.*`, `monsters.*`); auch Boden und Nischen, Schaden und Tod |
| 5 | Die uebrigen 12 Karten und Kartenwechsel (M2) | Zeichnen und Regeln auf allen 13 Karten im Orakel gleich; offen: Stichproben nach Loesungsbuch |
| 6 | M3 Gruppe und Bedienung | fertig: Spielbildschirm mit allen Paneelen (Orakel, `src/core/screen.*`, `panels.*`), Textzeile; Klicks und Tasten auf allen Bildschirmen, Mauszeiger, Essen, Rasten, Tafeln, Raetsel, Schriftrollen, Brunnen (Orakel, `src/core/controls*.cpp`). Blenden, Tueren, Treppen als Bildfolgen und Karte der Zauberersicht (Orakel, `transitions.*`, `wizard_map.*`). Offen: Probespielen |
| 7 | M4 Kampf | fertig, Orakel (`src/core/combat.*`, `monster_ai.*`); offen: Probespielen |
| 8 | M5 Magie | fertig: alle Zauber, Traenke, Zauberstaebe, Endgegner (Orakel, `src/core/spells.*`); offen: Probespielen |
| 9 | M6 Ton, M7 Rahmen | fertig, Orakel: Geraeusche, Menues, Speichern, Gruppe erstellen, Intro und Abspann mit Musik (`re/notes/ton.md`, `menues.md`, `gruppe.md`, `intro.md`); Klang, Intro und Abspann mit WinUAE verglichen (`tools/compare_sound.py`, `compare_show.py`) |
| 10 | M8 Durchspielen | alle 13 Karten samt Endgegner geloest und mit dem Originalcode verglichen (`re/notes/durchspielen.md`, Test `orakel_playthrough`); offen: Probespielen durch einen Menschen |

## Quellenlage je Bereich
Kapitel = `docs/blackcrypt/amiga/game-rules.md` in Shaid/crawl. Deren Note "harness" heisst: gegen
die Originalroutine geprueft. Fuer uns bleibt alles "Doku", bis unser eigenes Orakel es bestaetigt.

| Bereich | Kapitel | Stand dort |
|---|---|---|
| Takt, Bewegung, Wegsuche | 10 | harness |
| Warteschlange, Tod, Beute | 13, 14 | harness |
| Aktionen, Schloesser, Gegenstaende | 15 | harness |
| Eingabe, Inventar, Ausruestung | 17 bis 19 | harness, einige Dialoge offen |
| Ton, Geschosse, Automap | 20 bis 22 | harness |
| Kartenspeicher, Spielstaende | 23, 26, 28 | fertig, Orakel |
| Musik, Intro, Gruppe erstellen, Abspann | 24, 30 bis 32 | harness |
| Gegenstaende und Monster in der Ansicht | 33 bis 36 | harness |
| Schalter, Brunnen, Antworttafeln | 37, 38 | neu vom 24.12.2026 |

## Risiken
| Risiko | Gegenmittel |
|---|---|
| Fehler erst spaet im Spiel, z. B. unloesbare Raetsel | Loesungsbuch je Ebene abhaken, Aufzeichnungen aufheben |
| Fremde Notizen falsch | nichts uebernehmen ohne Orakel oder eigenes Lesen |
| Zeichner im Emulator braucht Blitter | kleines Blitter-Modell; Reserve: WinUAE-Bilder, Weg B |
| Zeitverhalten haengt an echter Hardware | WinUAE als A500 messen, Abweichungen notieren |
| Rechte: Rechteinhaber heute ungeklaert | keine Originaldaten, kein uebersetzter Originalcode im Repo oder Paket |

## Entscheidungen
- **Handbuchabfrage** (laut crawl Tafeln auf den Karten 1, 4 und 12), entschieden 25.12.2026: wird eingebaut,
  ist aber **standardmaessig aus** und per Konfiguration einschaltbar. Die Raetseltafeln (laut crawl Karten 3
  und 7) gehoeren zum Spiel und werden immer gefragt.
- **Komfort** (Skalierung, Tastenbelegung, mehr Spielstaende): noch offen (Zeit bis M7). Vorschlag: nur als Option, Standard original.
