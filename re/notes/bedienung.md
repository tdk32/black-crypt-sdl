# Bedienung: Hauptschleife, Klicks, Tasten

Datei `bcdft`, S1 (Basis 0x80058, Offsets hier als +0x...), Variablen als A4-Offset. Port: `src/core/controls*.cpp`,
`items.*`, `panels.*`, Fenster und Zeit `src/platform/main.cpp`. **Orakel** = im Emulator verglichen, **gesehen** = im Code gelesen.

## Hauptschleife (**Orakel**)
- +0xD6D8 laeuft bis Finished != 0: Ereignis holen (+0x1FD06), nach Art verteilen. 1 = Esc oder Diskettensymbol, 2 = alle tot.
- Ereignisarten: 1 Takt, 2 links, 4 rechts, 8 Taste, 0x20/0x80 daneben links/rechts, 0x400 Buch fertig umgeblaettert, 0x800 Zeitgeber.
- Rechtsklick daneben wechselt zwischen Gruppe und Inventar. Ist eine Tafel offen, schliesst jede Eingabe sie zuerst.
- Gelaehmt (HoldLeft): nur Totenkopf, Diskette und Esc.
- Mausbereiche sind eine **Abschrift** (+0x1FF9C). Aendert ein Bildschirm seine Liste, gilt das erst nach dem naechsten Aufruf.
  +0x3620 erneuert sie beim Zeichnen der Ansicht nur, wenn sich das Ding vor der Gruppe aendert oder ein Schloss da ist.

## Tasten (**Orakel**; Belegung gesehen)
- Sechs einstellbare Amiga-Codes ab A5+0x58: zurueck 0x4D, vor 0x4C, links 0x4F, rechts 0x4E, links drehen 0x46, rechts drehen 0x5F.
  F1 bis F4 = Inventar der Figur, F5 = Karte der Zauberersicht, Esc = Ende.
- Nach jeder Taste Sperre ueber Zeitgeber 1, waehrenddessen kommen weitere in eine Schlange. Die Pfeile im Paneel druecken dieselben Tasten.
- Zeitgeber 2 laesst den gedrueckten Pfeil wieder los.

## Klicks je Bildschirm (**Orakel**; Lage und Tastenmaske aus `bcdft_s2.bin` gelesen, 0x20 links, 0x80 rechts)
| Bildschirm | Verteiler | Bereiche |
|---|---|---|
| Gruppe | +0xE190 | 1-6 Pfeile, 8/9 Lager auf/zu, 0x0A-0x0D Namensfeld (links, Plaetze tauschen), 0x0E Name rechts (Buch), 0x0F-0x12 Ecke am Namensfeld (Anfuehrer), 0x14-0x33 Haende, 0x3C-0x3F Portraets (Angriff, links und rechts), 0x41-0x44 Status, 0x47-0x49 Zauberer waehlen, 0x4B-0x4E Namensfeld (rechts, Inventar), 0x50-0x54 Zauber, 0x5A rasten, 0x5B Diskette |
| Inventar | +0xF0D6 | 0-3 Figur, 5 Buch oder Seite lernen, 6 Gruppe der Plaetze, 7 Bogen, 0x0A-0x0F Plaetze, 0x10 Auge, 0x11 Mund, 0x14-0x18 Behaelter, 0x1E-0x2D Faecher |
| Zauberbuch | +0xF548 | 0-3 Zeile vorbereiten, 0x0A naechste Figur, 0x14 blaettern, 0x1F-0x23 Seite, 0x28/0x29 Status |
| Bogen | +0xFC18 | wie Inventar, 0x0A zurueck |
| Platzauswahl | +0x10852 | 0-3 Platz, 4 fertig |

- Alles andere geht an die Klicks in die Ansicht (+0xDC70, `regeln.md`).
- Platz belegen +0xE56A: passt der Gegenstand hier nicht, blaettert das Inventar zur passenden Gruppe. Handschuhe belegen zwei Plaetze.
- Essen +0xECF0: Nahrung + 2 x WordE je Bissen, hoechstens 5000, ab 4901 satt. Gegenstaende ohne Wirkung werden gewogen.
- Seite lernen +0xF3A0: tauscht mit der ersten unbekannten Seite. Vorbereiten: Wartezeit siehe `Controls::prepare_spell`.
- Rasten +0x1038E: wer Nahrung oder Wasser bis 2000 hat, schlaeft nicht. Schlafen alle, ist die Ansicht schwarz.

## Tafeln, Raetsel, Rollen, Brunnen, Auge (**Orakel**; Texttabellen aus `bcdft_s2.bin` gelesen)
- Texte: je {Zeilenzahl, Zeiger}, Tafeln A4-0x7B90, Schriftrollen -0x7A04, Steintafeln -0x788A. Port: `controls_texts.cpp`.
- Tafel +0x15D82 (Typ 0x20), lesbar nur mit passender Figur, Zauber oder Ring 0x5C. Rolle +0x163E6 (Typ 0x18).
- Raetsel +0x15F4C (Typ 0x21): Antworten -0x7932, zweite Schreibweise -0x78DE, Nummer = Wert - 1. Tasten ueber die Tabelle -0x7BF1
  (A-Z, 0-9, Leertaste, Ruecktaste, Eingabe, Esc). Falsche Antwort: 16 x Fehlversuche + 2 Schaden fuer alle.
- WordE 0x2E = Frage nach dem Handbuch: eine von 17, laesst sich nicht abbrechen. Karten 1, 4 und 12. Im Port ab Werk aus
  (gilt beim Anklicken als beantwortet), einschaltbar mit `handbuchabfrage = an` in `black-crypt.cfg`.
- Brunnen +0xDD8E (Typ 0x1F): fuellt Flaschen (Bild 0x12); Wert = Vorrat, 0xFF = endlos, danach nur noch Wasser (0x9E).
  Mit WordE != 0 nimmt er Gegenstaende vom Typ 0x2B an und loest danach seine Aktionen aus.
- Auge +0x16502: beim Kaempfer Koordinaten und Ebene; mit Steintafel (Typ 0x30) in der Hand deren Wirkung (14 Arten).
- Stirbt eine Figur, zeichnet +0x17686 Grabplatte, Name und Portraet sofort, noch vor dem Neuzeichnen des ganzen Paneels.

## Eigenheiten des Originals (**Orakel**, uebernommen)
- Tastenschlange: beim Abarbeiten wird der Wert "Esc beendet" am Kopf statt am Ende gelesen (+0xD9E0).
- Rasten: die Ruestung wird beim Wecken nach dem Platz statt nach der Figur gerechnet; kann niemand schlafen, bleibt sie verstellt.
- Rasten liest im Takt hinter das Ende der Variablen (Seitennummer 0xFF). Was dort steht, haengt vom Speicher ab; der Port nimmt
  "nicht 1" an (`page_rests` in `tick.cpp`). Dieser Punkt ist **vermutet**.
- Zauberbuch ohne lebende Zauberer: das Original haengt in einer Schleife, der Port meldet einen Fehler.
- Ladepuffer: die verdeckte Bildflaeche dient beim Nachladen von Monstern als Puffer; bei Kachelblenden blitzt das kurz auf.

## Pruefung
- Tests `orakel_clicks01..13`: echte Hauptschleife, je Karte zufaellige Klicks, Tasten, Takte und Zeitgeber, passend zum offenen
  Bildschirm. Verglichen: Variablen, beide Bildflaechen, Mausbereiche, Zeitgeber, Zeigerbild, Zufall, Aufrufe offener Routinen.
- **Berichtigung (26.12.2026):** Bis Commit 4f97f17 liefen alle 13 Klicktests durch einen Fehler im Pruefskript auf Karte 13. Seitdem prueft
  eine Zusicherung in `tools/oracle.py` die Kartennummer. Dabei fielen Fehler nur im Pruefgeruest auf, keine in den alten Regeln.
- Nicht verglichen: Raetsel, das mitten in einer Platzauswahl angeklickt wird (das Pruefgeruest beendet die Auswahl dann nicht).
- Gegenproben: 24 absichtliche Fehler im Port, 20 fallen auf den richtigen Karten auf. Zwei weitere zeigten Luecken in den Testdaten
  (Laenge der Antwort, leerer Brunnen), die seitdem ergaenzt sind. Zwei bleiben ohne Folge, weil gleich darauf neu gezeichnet wird
  (Wasserkennzeichen beim Rasten, Namenskasten beim Tod des gewaehlten Zauberers).
- Auf Wasserfeldern schaltet der Zeichner +0x2D46 selbst Farbreihe (+0x26900) und Raster um. Diese zwei Aufrufe vergleicht der Test
  nicht einzeln, ihre Wirkung auf Variablen und Bild schon.
- Vom Orakel nicht erreicht: Obergrenze der Wartezeit eines
  Zaubers, je nach Zufall der Gifttrank (+0x1343E) und die Obergrenze beim Heiltrank (+0x135A0). Diese Teile sind nur **gesehen**.
- Uebergaenge, Karte der Zauberersicht und Luftblasen: `uebergaenge.md`.
- Die Mausbereiche werden in 320x200 gerechnet; Zeigerlage (Pfeil Ecke oben links, Gegenstand mittig) ist **gesehen**, nicht verglichen.

## Abweichungen im Fenster
- Pfeiltasten, WASD, QE auf die sechs Codes gelegt. Esc und Diskette fragen vorerst nur, ob das Spiel verlassen werden soll (Menue: M7).
- O und K sind Pruefhilfen.
- Vollbild, Fenstergroesse und Skalierung (F11, F12, Alt+Eingabe, Strg+Plus/Minus, `src/platform/window.*`, `settings.*`) gibt es im Original nicht.
  Diese Tasten kommen beim Spiel nicht an; F11 und F12 hat der Amiga nicht. Mit `--do` gilt `black-crypt.cfg` dafuer nicht, nur `--display`.
- Der Windows-Zeiger ist ueber dem Fenster ausgeblendet, das Spiel zeichnet seinen selbst.
