# Black Crypt SDL

*[English version](README.md)*

Inoffizieller, originalgetreuer Nachbau des Amiga-Dungeon-Crawlers **Black Crypt** (Raven Software, 1992) für heutige Windows-Rechner,
neu geschrieben in C++20 mit SDL3. Er lädt die Originaldateien, **du brauchst also deine eigenen Originaldisketten**. Spieldateien sind hier
nicht enthalten.

Dies ist ein Fanprojekt. Es steht in keiner Verbindung zu Raven Software, Electronic Arts, Activision oder Microsoft.

![Titelbild](docs/screenshots/title.png)

Vier Helden, 13 Karten voller Monster, Fallen und Rätsel, gesehen durch ihre eigenen Augen.

| | |
|---|---|
| ![Im Dunkeln wartet jemand](docs/screenshots/demon.png)<br>Im Dunkeln wartet jemand | ![Überflutete Ebenen](docs/screenshots/underwater.png)<br>Überflutete Ebenen |
| ![Ein Treffer mit 15 Punkten](docs/screenshots/fight.png)<br>Ein Treffer mit 15 Punkten | ![Die violetten Hallen](docs/screenshots/spider.png)<br>Die violetten Hallen |
| ![Inventar und Rüstung](docs/screenshots/inventory.png)<br>Inventar und Rüstung | ![Das Zauberbuch des Klerikers](docs/screenshots/spellbook.png)<br>Das Zauberbuch des Klerikers |

Die Gruppe stellst du selbst zusammen: Kämpfer, Kleriker, Magier und Druide.

![Gruppenerstellung](docs/screenshots/party.png)

*Die Bilder stammen aus diesem Nachbau mit den Originaldateien. Die Grafik gehört ihren Inhabern.*

## Spielen

1. Das ZIP der [neuesten Fassung](../../releases/latest) herunterladen und irgendwo entpacken.
2. Die Abbilder deiner drei Black-Crypt-Disketten (`*.adf`) in den Ordner `disks` neben `black-crypt.exe` legen.
   Die Dateinamen sind egal. Es geht nur das unveränderte Original; Crackfassungen enthalten ein anderes Spielprogramm und werden abgelehnt.
3. `black-crypt.exe` starten. Windows warnt eventuell vor einem unbekannten Herausgeber, weil das Programm nicht signiert ist.

Spielstände liegen im Ordner `spielstaende` neben dem Programm. Spielstände von einer Original-Save-Disk gehen auch: `CHARACTERSA` und
`OrigDungeonsA` dorthin kopieren.

### Steuerung

Alles geht mit der Maus wie auf dem Amiga. Klick oder beliebige Taste überspringt das Intro.

- **Gehen und drehen:** Pfeiltasten, oder W/S/A/D zum Gehen und Q/E zum Drehen, oder die Pfeile im Bild
- **Benutzen:** Linksklick in die Ansicht: Türhebel, Schalter, Schloss, Nische, Gegenstand nehmen oder ablegen
- **Angreifen:** Porträt einer Figur anklicken. Vorn schlagen beide, hinten geht es nur mit Schusswaffen. Rechtsklick benutzt die Zauberkraft
  einer Waffe
- **Werfen:** Gegenstand an den Mauszeiger nehmen, oben in die Ansicht klicken
- **Gruppe:** Linksklick aufs Namensfeld tauscht die Plätze, Rechtsklick (oder F1 bis F4) öffnet das Inventar, die Ecke am Namensfeld macht
  zum Anführer
- **Inventar:** Gegenstand auf das Porträt = essen, trinken oder wiegen; Balken = Charakterbogen, Buch = Zauberbuch, Rüstung oben rechts =
  nächste Plätze
- **Zaubern:** Rechts den Namen anklicken = Zauberbuch, dort einen Zauber anklicken = vorbereiten, danach rechts seinen Namen anklicken =
  sprechen. In Runen geschriebene Zauber brauchen noch Zeit
- **Rasten, Laden, Speichern:** Totenkopf, Diskette oder Esc. Fünf Plätze, A bis E
- **Tafeln:** anklicken = lesen. Bei Rätseln Antwort tippen, Eingabetaste schickt sie ab
- **Karte der Zauberersicht:** F5, solange der Zauber wirkt
- **Anzeige:** F11 oder Alt+Eingabe = Vollbild, Strg+Plus und Strg+Minus = Fenstergröße, F12 = Skalierung

### Einstellungen

Die Datei `black-crypt.cfg` neben dem Programm darf fehlen; je Zeile eine Einstellung:

| Einstellung | Werte (Voreinstellung zuerst) | Bedeutung |
|---|---|---|
| `tempo` | `amiga`, `schnell` | `amiga` = Tempo eines echten A500 samt langsamem Zeichnen. `schnell` lässt das weg, Monster handeln im Kampf dann bis zu doppelt so oft |
| `handbuchabfrage` | `aus`, `an` | Fragen nach dem Handbuch wie im Original |
| `ton`, `intro` | `an`, `aus` | |
| `vollbild` | `aus`, `an` | |
| `groesse` | `3`, 1 bis 20 | Fenstergröße |
| `skalierung` | `ganzzahlig`, `fuellend` | ganze Vielfache oder so groß wie möglich |

## Bauen

Unter Windows ohne Visual Studio (braucht [uv](https://docs.astral.sh/uv/) oder Python 3.12):

    powershell -ExecutionPolicy Bypass -File tools\setup.ps1

Das holt Compiler, CMake und SDL3 nach `.tools` und baut `build\release\black-crypt.exe`. Systemweit wird nichts installiert.
Der Weg mit Visual Studio steht in der [englischen Fassung](README.md#build).

## Weiterentwickeln, mit oder ohne KI

Dieser Nachbau entstand mit [Claude Code](https://claude.com/claude-code), und das Repo enthält, was ein KI-Assistent zum Weitermachen
braucht. Ordner im Werkzeug deiner Wahl öffnen und sagen, was du möchtest: Claude Code liest [CLAUDE.md](CLAUDE.md), andere lesen
[AGENTS.md](AGENTS.md). Dort stehen Regeln, Aufbau und Arbeitsweise.

Für alle Tests die eigenen Diskettenabbilder nach `original/adf` legen, dann

    .tools\venv\Scripts\python tools\prepare.py
    .tools\venv\Scripts\ctest --test-dir build\release -j 8 --output-on-failure

Ohne Originaldateien werden die Tests übersprungen, die sie brauchen. Was über das Original bekannt ist, steht in [re/notes](re/notes).

**Bitte nie Originaldaten hochladen**: keine Diskettenabbilder, Kickstart-ROMs, ausgepackten Dateien, Disassembly, Aufnahmen oder
Spielstände, weder in Commits noch in Issues.

## Lizenz

Der Code steht unter der [MIT-Lizenz](LICENSE). Sie gilt nur für die eigene Arbeit dieses Projekts, nicht für das Spiel Black Crypt, seine
Daten, Grafiken (auch nicht die Bildschirmfotos), Namen und Marken; die gehören ihren Inhabern. Andere Quellen und Bestandteile: [THIRD-PARTY.md](THIRD-PARTY.md).
