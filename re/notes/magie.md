# Zauber, Zauberstaebe, Traenke (bcdft)

Adressen: Offset in S1 (Basis 0x80058), Variablen relativ zu A4. Port: `src/core/spells.*`, `controls_magic.cpp`, `items.cpp`.
**Orakel** = im Emulator gleich mit dem Original: Tests `orakel_magic01..13` (Zauber und Traenke in passenden Lagen, Antworten auf die
Auswahltafeln vorgegeben) und `orakel_clicks01..13` (alles echt angeklickt, mit Tafeln, Karte und Bildern). **gesehen** = im Code gelesen.
Alles hier ist **Orakel**, sofern nichts anderes dabeisteht.

## Sprechen (+0x7044)
- Zauber der gewaehlten Figur aus der Zeile +0x49 + n. Zauber 0x00 bis 0x3B, Sprungtabelle +0x7822; welche Nummer was tut, steht als Kommentar
  in `cast_spell`. Auf Feldern mit Kennzeichen "Zauber scheitert" ist er verloren.
- Macht = Stufe + Byte +0x6A, als Byte. `twice` = 2 x Macht - 4, mindestens 2. Bonus = Tabelle A4-0x7D1A je Eigenschaft: Klasse 1 und 3
  die zweite, sonst die dritte.
- Ergebnis der Zauberroutinen: 1 gewirkt, 2 gewirkt nach einer Auswahltafel (Feld rechts kommt zeilenweise zurueck), 0 gewirkt und schon
  gezeichnet, -1/-2 nicht gewirkt. Ab 1 rueckt die Liste auf (+0x4876), und es kostet Energie 6, Nahrung 1, Wasser 2.
- Personenwahl +0x10852; der Zweck ("HEAL", "SHIELD" ...) wird in die dritte Zeile des Textes am Zeiger A4-0x7170 kopiert.

## Geschosse (+0x6D9A)
- Schaden = Grundwert + Zufall(Bereich + 1) auf beide vordersten Monster, Reichweite 1 oder 3 Felder. Danach dieselbe Todesroutine wie im Kampf.
- Art 0x67 (Feuer) scheitert unter Wasser, ausser auf Karte 3. Art 0x66 ist das Beben. Trugbild 0x80B1 trifft nur, wer es durchschaut; 0x80B2 nichts;
  0x80BE nur Art 0x64 (Trank 0x8C); 0x80C5 nur Art 0x65, die niemand benutzt (**gesehen**).
- LIFESTEALER heilt um 3/10 des Schadens (A4+0x1E84).

## Dauer
| Ereignis | Takte | Wirkung |
|---|---|---|
| 0x1E | 0x708 | Ruestung, Schutz vor Besessenheit; ein neuer Zauber ersetzt den alten |
| 0x1F | 0x708 | Staerke |
| 0x20, 0x21 | 0xE10 | Kompass, Zauberersicht |
| 0x22 | Macht x 180 | Mauer |
| 0x23, 0x24 | Macht x 360, x 120 | Fallen sehen, Hast |
| 0x25 | 200 | Schutz vor dem Endgegner |

## Eigenheiten des Originals, uebernommen
- ETHEREAL SHIELD, SHADOW SHIELD (+0x66E2): Der neue Ruestungswert wird an den Platz mit der *Nummer der Figur* geschrieben statt an ihren
  Platz. Nach dem Umstellen der Gruppe stehen die Zahlen bis zum naechsten Zeichnen bei den Falschen; gerechnet wird richtig.
- RAISE DEAD (+0x5CFA) zieht das Gewicht der Gebeine der Figur mit der Nummer des Platzes ab.
- CREATE WALL vor einer Wand (+0x4F18) setzt kein Ergebnis: Es gilt der Rest im Register, der Bonus. Ist er positiv, ist der Zauber weg.
- DETECT TRAP zeichnet die Ansicht, bevor der Zaehler steigt: Die Fallen erscheinen erst beim naechsten Bild.
- Bricht man bei einem Trank oder verzauberten Gegenstand die Personenwahl ab, ist die Ladung trotzdem weg.

## Zauberstab (Typ 4, +0x10BCE)
Ladungen als Bits 0 bis 14 in Wort +12 und (Nummer 16 bis 30) in Wort +14, Macht in Wort +16. Die Tafel hat Platz fuer drei, ein Bit gilt fuer eine
Ladung. Keine Karte enthaelt einen Zauberstab; in den Tests entstehen sie aus umgewidmeten Waffen. Ob es im Spiel welche gibt, ist offen.

## Endgegner 0x80C5 (A4+0x1A1E)
Vier Gegenstaende nacheinander: 0x8D Schutz (1 -> 2), 0x8E binden (2 -> 3), 0x8F oeffnen (3 -> 4), 0x90 bannen (4 -> 5). Beim Bannen dreht er sich in
zwoelf Bildern in die Ferne, der Ausgang auf Karte 13, Feld 12/17 geht auf. Danach speichert das Original fuer den Abspann (+0x7E46) und beendet
die Hauptschleife mit 3 in A4+0x1E88; das Speichern folgt mit M7 (**gesehen**).

## Pruefung
- 500 absichtliche Fehler im Port, Zeile fuer Zeile (Zahlen, Vergleiche, weggelassene Aufrufe). Die nicht erkannten sind durchgesehen: Die
  meisten aendern nichts Sichtbares; zufallsabhaengig oder selten und deshalb nur **gesehen** sind die Schwellen von BINDING und DISMISS, das
  zweimalige Auffrischen von PROT. FROM POSSESSION und der Fehlschlag eines Zauberstabs auf Feldern, wo Zauber scheitern.
- Die zwoelf Bilder der Bannung: `orakel_effects13`. Auswahltafeln, Schriftrollen, Tafeln und Raetsel vergleicht `orakel_clicks..` seit M5 auch,
  waehrend sie zu sehen sind, vorher nur das Bild danach.
- Dabei gefunden und behoben, beides aus frueheren Schritten: Das Pergament der Schriftrollen war verrauscht (+0x24428 nimmt fuer alle 84 Zeilen
  dieselbe Musterzeile), und nach einer verheilten Wunde landete die naechste Zahl (Erfahrung) auf dem Portraet.
- Zwischenzeitlich meldete der Test Erfolg, ohne die Zauber zu vergleichen (Teil fehlte in der Liste). Ein unbekannter Teil ist jetzt ein Fehler.

## Noch offen
Nichts mehr; Ton siehe `ton.md`, Durchspielen siehe `durchspielen.md`.
