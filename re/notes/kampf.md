# Kampf und Monsterverhalten (bcdft)

Adressen: Offset in S1 (Basis 0x80058), Variablen relativ zu A4. Port: `src/core/combat.*`, `monster_ai.*`, `sound.*`.
**Orakel** = im Emulator gleich mit dem Original (Tests `orakel_fight01..13`, dazu `rules`, `play`, `tick`, `clicks` mit echten Bildern),
**gesehen** = im Code gelesen. Alle Routinen hier sind **Orakel**, sofern nichts anderes dabeisteht. Durchlaufen sind alle Zweige bis auf
tote (+0x94A0: Angriffsart 12 ruft niemand). Zauberstaebe: `magie.md`.

## Angriff der Gruppe (+0x13768, Klick aufs Portraet)
- Links schlaegt zu, rechts benutzt die Verzauberung (Typ 0 bis 3 und 0x29 mit Wort +14 ab 0x80). Welche Hand: rechte, solange sie frei ist,
  sonst die linke; mit links schlaegt nur Figur 0. Hintere Reihe: Nahkampf nur, wenn der Platz davor leer ist.
- Art +0x12BE0: Faust, Schlag (Typ 0 bis 3), Magie, Bogen (0x24, braucht Pfeil 0x25 in der anderen Hand), Stab (4), Wurf (0x25, 0x28).
- Treffer: Zufall(20) + 1 + Waffenbonus >= 7 - (Stufe - 1) / 2 - Kraftbonus - 2 x Trefferbonus + Ruestung, begrenzt auf 2 bis 20.
- Schaden +0x1451E: Zufall(Bereich) + Mindestwert + Kraftbonus + Waffenbonus, mindestens 1. Tabelle je Bildnummer: +0xBDE8.
- Wartezeit: Gewicht / 23 + Tabelle A4-0x7C9E je Geschick, mindestens 5 Takte. Kostet Energie 4, Nahrung 2, Wasser 1.
- Sonderregeln: 0x804B/4C doppelter Schaden durch 0x89; 0x80B2 nur 0x8C, dreifach; 0x80BE gar nicht (die Regel faellt in die fuer 0x80B2);
  0x80C5 nur 0x21, 0x47, 0xBB; Trugbild 0x80B1: traegt der Anfuehrer nicht die MASK OF TRUE SIGHT
  (Bild 0xC0), Bonus -10, und es verschwindet kurz; der MAGIC USER als Anfuehrer sieht es, trifft aber nicht besser.
- Flugbahn +0x435C, Wurf +0x13F10: Reichweite 7 - Gewicht x 7 / Kraft / 16. Nur Pfeil und Wurfpfeil schaden, Pfeile bleiben als Beute stecken.
  Offene Gruben und Teleporter geben Geworfenes weiter.
- Tod +0x7ED0: Beute auf das Feld, Erfahrung an alle Lebenden, Endgegner 0x80C5 faellt nicht unter 49. Stufe +0x17D2A.

## DOOM HAMMER und STONE MACE
Beide Waffen (Bilder 0x85 auf Karte 5, 0x86 auf Karte 6) fehlen in der Schadenstabelle. Das Original rechnet mit ungesetzten Variablen,
und dort liegen immer die Koordinaten des Angriffsfelds vom Zeichnen der Hand (+0x3FF2). **Orakel**, in den Klicktests natuerlich entstanden:
0x85: Mindestwert = y, Bereich 1; 0x86: Mindestwert = x, Bereich = y. Also mindestens 146 Schaden vorn oben. Der Port macht es ebenso.

## Monster (+0xAAFC, Ereignis 1)
- 12 Skripte, Zeiger ab A4-0x6EB4, Befehle zu 6 Bytes (Nummer, Byte, zwei Woerter). Zeile = Wort +4 im zweiten Datensatz.

| Befehl | Wirkung |
|---|---|
| 2, 3, 4 | angreifen: nah, fern, beides; erstes Wort 1 = vorher hinlaufen |
| 5, 6 | warten: feste Zeit, eigenes Tempo |
| 9, 10 | durch die Gruppe springen, teleportieren |
| 11, 30, 255 | weglaufen, zurueckweichen, umherstreifen |
| 13, 33 | sich heilen, stehlen |
| 14, 16, 18, 19, 22, 25, 28, 29 | Sprung, Zaehler, Bedingungen (Kraefte, Nachbarfeld, Vergleiche) |
| 34, 36, 39, 40, 41, 43 | Gestalt, Lebenspunkte, Text, sterblich, verwandelt sich, doppelte Wartezeit |
| 20, 21 | Kopfzeile: stirbt, verwandelt sich statt zu sterben |

- Fernangriffe: Bits 2 bis 10 im Wort +12 Geschosse, 11 laehmt; Bits 12 bis 15 wirken nur aus der Naehe (verschlingen, einsperren, Krankheit, Gift).
- Eigenheiten des Originals, uebernommen: Der Schutz der zweiten Figur wird an der ersten geprueft. Nach dem Teleport zaehlt y zweimal zur
  Entfernung. Die Pruefung der Reichweite fehlt nach Westen und Sueden.
- Schussbahn (+0x9EB8, +0xA102): Welche Haelfte des Feldes gilt, steht in einer nie gesetzten Variablen. Beim Schuss ist sie immer 0 (gemessen,
  rund 60 Faelle), der Port nimmt das fest an. Vor dem Umdrehen liegt dort auch anderes; das haengt vom Verlauf ab und ist **nicht** nachgebaut.

## Abweichungen vom Original
- +0x227DA: Ragt ein besiegtes Monster links ueber den Rand (Karte 4, Bild 75, vorn links), malt das Original in die naechste Bitebene: ein
  verstuemmeltes zweites Bild rechts. Der Port schneidet ab.
- +0x170A8: Ab 328 Lebenspunkten laeuft die Rechnung des Lebensbalkens ueber, und das Original malt ueber fremden Speicher. Der Port rechnet richtig.
- Toene (`ton.md`): Schritt +0x26CEE, Schrei +0x26E44, Lautstaerke aus +0x2FE.
