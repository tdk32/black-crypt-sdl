# Intro, Abspann und Musik

Port: `src/core/show.*` (Bilder), `music.*` (Musik), angeschlossen in `src/platform/shell.cpp`. Offsets in S1 von `bcdfq` (**Q+**) und
`bcdfu` (**U+**), beide mit `tools/load_hunks.py` geladen. Musik und Musikspieler sind in beiden gleich gebaut.

## Intro `bcdfq` (Orakel: Teil `show`)
1. Musik ab, Raven-Bild (4 Ebenen, Farben Q+0x242) einblenden, 500 Musiktakte warten.
2. Titelbild (Q+0x262) einblenden, 165 Musiktakte warten.
3. Schriftzug per Rasterblende in 16 Schritten zu 2 Bildern in die Zeilen 147 bis 190 (Q+0x608, Plaetze Q+0x6BA, Muster Q+0x6FA).
4. **Wartet auf einen Klick**, dann das Bild mit der Vorgeschichte (Q+0x2A2), wieder bis zum Klick.
5. Ausblenden, Musik in 106 Bildern leiser (Q+0x314), Hauptmenue.

Ein Klick vor Schritt 4 beendet das ganze Intro. Nur die linke Taste zaehlt, abgefragt im Zeitgeber der Musik (Q+0xAD2).

## Abspann `bcdfu` (Orakel: Teil `show`)
- Bilder RLE-gepackt der Reihe nach aus `bcdfv`. Beide Maustasten zaehlen, abgefragt je Bild (U+0xEEA).
- Glueckwunsch der vier Alten, bis 1000 Bilder oder Klick. Dann zehn Seiten: Rasterblende (U+0xF38), Text tippen (3 Bilder je Zeichen,
  Texte ab U+0x5C8), 600 Bilder oder Klick, Text rollt heraus (U+0x106C).
- Zweites Stueck: Befehl F auf Spur 3 ist das Zeichen fuer die Blitze (U+0xAF0, U+0x9E6), danach weiss und die eingestuerzte Fassade.
- Drittes Stueck: Schlusstext rollt 352 Schritte zu 6 Bildern in Ebene 5 ueber das Bild (U+0x1178, U+0x1218), dann bis zum Klick.
- Rasterblende: Das Original wartet nur auf den Strahl unter dem Bild (WaitBOVP). Drei Schritte je Bild sind **gerechnet**, nicht gemessen.
- Im laufenden Original zu sehen: `tools/ending_disk.py` macht eine Kopie von Diskette 1, auf der `BlackCrypt` (S1+0x80, +0x84) statt des Intros
  `bcdfq` den Abspann `bcdfu` von GAMEDISK2 startet. Ein Einsprung in die Siegroutine S1+0x7E40 aus dem Spieltakt heraus stuerzt dagegen ab.

## Musik: MMD0 (MED), drei Stuecke in U, eins in Q
- Stellen in S2: Q 4; U 4 (Reise), 0x1A1A0 (Truemmer), 0x6280 (Schlusstext).
- Spieler Q+0xAD4, Note Q+0x74E, Start Q+0x11EC. Zeitgeber CIA B: 470000 / Tempo + 1 Takte bei 709379 Hz, 6 Takte je Zeile.
- Wirksam ist nur der Befehl C (Lautstaerke, dezimal). F9 schaltet den LED-Filter ein, der schon an ist. Ausklingen (Hold, Decay) ist ueberall 0.
  Alle anderen Befehle, die der Spieler kennt, kommen in den vier Stuecken nicht vor und fehlen im Port.
- Ein neues Stueck uebernimmt die Lautstaerken der Spuren vom vorigen, bis die erste Note kommt (gesehen und am Orakel geprueft; unhoerbar).

## Pruefung
`python tools/oracle.py show`: 6 Durchgaenge Intro und 6 Abspann mit zufaelligen Klicks, 48647 Bilder. Verglichen werden je Bild Farben,
Bild und Tonregister (Klangstelle, Laenge, Periode, Lautstaerke, DMA). Der Zeitgeber laeuft dabei im Raster der Bilder mit.
Fehlerproben: 99 von 130 erkannt; die uebrigen aendern Unbenutztes, den LED-Filter, die Meldungen ans Fenster oder nichts.
WinUAE: Raven-, Titel- und Textbild pixelgleich.

Klang des Intros gegen eine Aufnahme aus WinUAE (26.12.2026, `tools/compare_sound.py`, 60 s, gesehen):
- Kein Auseinanderlaufen, Pegel 1,000. Wo eine Stimme allein klingt, Rest um -50 bis -70 dB.
- Neue Noten setzen im Original bis 1 ms frueher oder spaeter ein als das Raster des Zeitgebers. Vermutet: je nachdem, wie viel die Grafik
  den Prozessor gerade bremst. Gibt man jeder Stimme ihren eigenen Versatz, bleibt ueberall ein Rest um -30 dB; kein Instrument ist falsch.
- Vor einer neuen Note haelt der Spieler die Stimme an und wartet (Q+0x834, zaehlt die waagerechte Strahlposition): in der Aufnahme 1,3 bis
  2,2 ms, im Port fest 1,8 ms (`Music::kDelay`).

Intro gegen einen Mitschnitt aus WinUAE (26.12.2026, `tools/compare_show.py intro`, gesehen):
- Alle 92 verschiedenen Bilder samt Blenden und Schriftzug gleich, Standzeiten auf 1 bis 2 Bilder gleich (521 zu 520, 175 zu 174).
- Nach dem Klick auf dem Text: ausblenden, Musik in 106 Bildern leiser. Pegel ueber die ganze Zeit 1,00, Rest bis -74 dB.

Abspann gegen einen Mitschnitt aus WinUAE (26.12.2026, `tools/compare_show.py abspann`, `compare_show` in `tools/compare_sound.py`, gesehen):
- Bilder: ganze Folge bis zum Hauptmenue, gleiche Bilder in gleicher Reihenfolge. 54 Bilder weichen ab: 29 zeigen halb das vorige und halb
  das naechste Bild (der Strahl laeuft waehrend des Zeichnens), 25 eine halb gezeichnete Rasterblende.
- Zeiten: Tippen 3 Bilder je Zeichen, Schlusstext 6 Bilder je Schritt, 604 Bilder je Seite wie im Port. Nur wo waehrend der Seite von
  Diskette nachgeladen wird, steht sie im Original 576 bis 591 Bilder; **vermutet**: der Zaehler U+0xEEA zaehlt beim Laden schneller.
- Musik: alle drei Stuecke gleich, Pegel 1,000, gehaltene Toene Rest -50 bis -65 dB; Einsaetze schwanken um +-0,7 ms wie im Intro.
  Das Leiserwerden am Ende des ersten Stuecks hat gleichen Verlauf und gleiche Laenge.

Stolperstein: `Disk` in `tools/oracle.py` schrieb ein `rts` nach S1+0x2066. Das gilt nur fuer `bcdft`; im Intro lag dort eine Note.

## Abweichungen des Ports
- Jede Taste wirkt wie die linke Maustaste. `intro = aus` in `black-crypt.cfg` ueberspringt das Intro.
- Ton: siehe `ton.md`.
