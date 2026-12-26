# Durchspielen (M8)

## Pruefspieler `tests/playthrough.cpp` (Ziel `bc_playthrough`, nur Release)
Spielt mit den echten Regeln des Ports (`move_party`, `click_view`, `run_tick`, `trigger` ...) selbst durch die Karten, probiert
Schalter, Schluessel, Nischen, Platten und Treppen aus und schreibt jede Wirkung mit den Koordinaten des Loesungsbuchs (x, y, Ebene) auf.
Kein Originalverhalten, nur zum Pruefen: Gruppe unverwundbar, erreichte Monster sterben sofort, Schriftzeichen werden entfernt,
Zauberfelder gebannt, Raetsel richtig beantwortet, Ueberfluessiges wird weggeworfen.

    bc_playthrough original/amiga --seconds 60 --threads 16 --save build/x.sav [--load build/x.sav] [--log datei] [--tape datei]
    bc_playthrough original/amiga --seconds 0 --load build/x.sav --map 4,1     Karte 4, Ebene 1 als Text, dazu alle Ausloeser und Ketten
    bc_playthrough original/amiga --seconds 0 --map 99                         alle Schluessel und Schloesser des Spiels
    bc_playthrough original/amiga --seconds 0 --from tape                      Band abspielen, nennt den Zug, an dem es scheitert

Zwischenstaende, Baender und Protokolle enthalten Originaldaten und bleiben in `build/`.

## Dieselbe Partie mit dem Originalcode (**Orakel**)
`tools/verify_playthrough.py` spielt das Band mit den Originalroutinen im Emulator nach (Schritt S1+0x16CC4, Drehen +0x1702A, Klick +0xDC70,
Takt +0x8B2, Monster besiegt +0x7ED0, Bannen +0x4C46, Ausloeser +0xCF34 ...). Alle 5000 Zuege wird der ganze Variablenbereich verglichen,
dazu Zufallszustand und alle abgelegten Karten.

    bc_playthrough original/amiga --seconds 0 --from BAND --states ZUSTAENDE
    python tools/verify_playthrough.py BAND ZUSTAENDE

Ergebnis (26.12.2026): **50 von 50 Abschnitten gleich**, 246693 Zuege: 106379 Schritte, 126875 Takte, 8950 Drehungen, 2501 Klicks,
603 besiegte Monster, ueber alle 13 Karten bis zur Verbannung des Endgegners (+0x78DA, +0x79C2, +0x7B2E, +0x7C40). Nicht verglichen werden Mausbereiche und Zeichenliste der Ansicht (im Emulator zeichnet
hier niemand). Wasser und Farbreihe, die im Original der Zeichner umschaltet, bildet das Skript nach. Die Eingriffe des Pruefspielers
(unverwundbar, Monster sofort besiegt ...) macht das Skript genauso; verglichen sind also die Regeln, nicht der Spielverlauf eines Menschen.

Band und Zustaende liegen in `re/captures/playthrough/` (nicht versioniert). Der Test `orakel_playthrough` spielt das Band mit dem Port ab
und vergleicht alle Zustaende (`--check`), rund 1 s in Release, 23 s in Debug.

## Spielstaende zum Probespielen (kein Originalverhalten)
    bc_playthrough original/amiga --seconds 0 --threads 1 --from re/captures/playthrough/tape --starts build/portable/probespiel

schreibt fuer jede der 13 Karten einen Spielstand am Ort des ersten Betretens. Schalter, Tueren und Karten sind so, wie die Partie des Bandes sie
hinterlaesst. Die Gruppe stellt `tests/outfit.cpp` zusammen: Erfahrung aus der Partie, die bis dahin gefundenen Tafeln gelesen,
Lebenspunkte je Stufe (gesetzt, nicht gewuerfelt), 25 freie Punkte je Figur verteilt, beste gefundene Ausruestung angelegt, bis dahin
gefundene Zauber gelernt und vorbereitet, dazu alles, was spaeter noch gebraucht wird. Wo etwas Wichtiges nicht passt, meldet das Programm "FEHLT".

| Karte | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Stufe | 1 | 4 | 6 | 7 | 8 | 10 | 9 | 11 | 9 | 13 | 10 | 13 | 13 |

Betreten werden sie in der Reihenfolge 1, 2, 3, 4, 5, 7, 9, 6, 11, 8, 10, 12, 13. Bei 8, 9 und 10 warten Monster oder Wasser gleich am
Eingang; dort steht die Gruppe einen Schritt davor auf der Nachbarkarte. Starten: `tools/probespiel.bat`, neben die EXE kopiert
(`build/portable/Probespiel.bat`); gespeichert wird nach `probespiel/eigene`. Geprueft: alle 13 laden im Spiel, Bilder angesehen, je 120 bis 300 Takte
ohne Schutz gelaufen. Ob die Staerke zum Spielgefuehl passt, ist nur geschaetzt. Die Spielstaende enthalten Originaldaten und werden nicht versioniert.

## Zwei Fehler des Originals, im Port bewusst behoben
Beide **gesehen** im Code und am Orakel nachgestellt. Die Vorgaben entstehen an genau diesen zwei Stellen mit der gleichen Absicherung
(`Oracle.__init__`, `_no_ghost` in `tools/oracle.py`), alles andere laeuft unveraendert.

1. **Nest auf besetztem Feld.** `wake_monsters` S1+0xB614 laesst aus einem Nest (Typ 0x2E) ein Monster erscheinen (S1+0xBAA6). Ist das
   Feld voll, kommt 0 zurueck. Ab S1+0xB9B4 wird das nicht geprueft: "Monster 0" bekommt Ziel, Abstand und ein Ereignis. Dessen Byte
   "wach" (+0x13) ist zugleich der Kopf der Liste freier Datensaetze (`Next` von Objekt 0), die damit zerstoert ist. Wenige Takte
   spaeter sucht S1+0xAAFC ein Skript mit einer Nummer ab 512 und bleibt in der Schleife S1+0xAB76 bis 0xB1DE haengen (zwei nachgestellte
   Lagen, Karte 5 und 7: 1 und 2 Takte spaeter). Im Port: kein Monster, sonst alles gleich.
2. **Zerquetschte Monster.** S1+0xC41A (Tuer zu, Saeule, Grube, Zauberfeld auf einem Monster) gibt den Datensatz frei, streicht aber die
   Ereignisse des Monsters nicht. Der gewoehnliche Tod (S1+0x7ED0) ruft dafuer S1+0xB25A. Bekommt etwas anderes den Datensatz, handelt
   es als Monster; ist es der zweite Datensatz eines neuen Monsters, haengt das Spiel. Im Port wird S1+0xB25A mitgerufen.

Beleg fuer die Vollstaendigkeit: In den Vorgaben `rules02/05/07/09/12` verwarf das Orakel vorher bis zu 150 Lagen, weil das Original
hing. Mit den beiden Absicherungen verwirft es dort keine mehr, und alle 98 Tests stimmen.

Ausserdem **gesehen**: Es gibt nur 700 Datensaetze fuer Gegenstaende und Monster zusammen, S1+0x6 prueft nicht, ob noch einer frei ist.
Mit fast 400 mitgeschleppten Gegenstaenden war der Vorrat leer. Ein Spieler kann so viel nicht tragen; nicht abgesichert.

## Stand nach Ebenen
Der Pruefspieler hat in einer einzigen Partie (rund 106000 Schritte, viel Hin und Her) alle 13 Karten erreicht, jedes Schloss
aufgeschlossen und alles eingesetzt, was die Tafeln verlangen. Kein Klick ging ins Leere. Die Wirkungen decken sich mit dem Loesungsbuch.

| Ebenen | Karte | Stand |
|---|---|---|
| 1 bis 9 | 1 bis 3 | geloest |
| 10 bis 12 | 4 | geloest, Zeitrennen am Schalter (18,15,10): 50 Takte warten, 5 Takte offen |
| 13 | 5 | geloest, alle vier Tueren mit OCTA KEY |
| 14, 15 | 6 | geloest, drei SKULL CROWN eingesetzt |
| 16 bis 20 | 7, 8 | geloest, unsichtbare Teleporter auf Ebene 19 |
| 21, 22 | 9 | geloest, Zeitlabyrinth ab (13,26,21), Perlen, Saeulen am Hebel (25,21,21) |
| 23 | 10 | geloest |
| 24 bis 26 | 11 | geloest, drei MIRROR KEY aus den Schlangentafeln (vom Feld davor aufheben) |
| 27 | 12 | geloest, vier RUBY KEY von den Monstern, die zweimal Ziehen an den Ketten herbeiruft |
| 28 | 13 | geloest: Endgegner geschwaecht und mit den vier Artefakten verbannt, Teleporter (5,16,28) auf, dahinter alle Stuecke des Loesungsbuchs |

Nicht mit dem Pruefspieler geprueft: Kampf, Hunger und Tod (er ist unverwundbar), Schriftzeichen. Die vier Artefakte (PROTECTOR, SOULFREEZER,
VORTEX, FORCEHAMMER) hat er gefunden, ihre Wirkung loest er direkt aus, nicht ueber den Klick auf den Gegenstand.
Dafuer gibt es die Tests `orakel_fight..`, `orakel_magic..` und `orakel_rules..`.

## Partie selbst aufzeichnen
`python tools/prepare.py --playthrough` laesst den Pruefspieler suchen und prueft die Partie mit dem Originalcode. Jeder weitere Aufruf sucht beim
letzten Stand weiter (`re/captures/playthrough/pool`). Die ersten 2 Minuten fuehren nur bis Karte 2 (33707 Zuege, 7 von 7 Abschnitten gleich);
bis zum Endgegner braucht es viele Laeufe. Der Test `orakel_playthrough` prueft dann genau so weit, wie die Aufzeichnung reicht.
