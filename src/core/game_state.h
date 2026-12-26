#pragma once
// Spielzustand als Abbild des Variablenbereichs (Hunk S2) des Originals, Big-Endian.
// Adressen sind wie im Originalcode relativ zu A4, das 0x7FFE hinter dem Anfang steht.
// So lassen sich Regeln Byte fuer Byte mit der Originalroutine vergleichen.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/random.h"

namespace bc {

class GameState {
public:
    static constexpr std::size_t kSize = 40808;
    static constexpr int kA4 = 0x7FFE;

    Random random;
    // Die Ansicht wird bei jedem Schritt gespiegelt. Liegt im Original ausserhalb dieses Bereichs.
    bool mirrored = false;
    bool under_water = false;  // Punktraster und Wasserfarben (+0x4A6); bleibt nach einem Kartenwechsel stehen wie im Original
    int monster_jitter = 0;  // kleiner Versatz der Monster, wechselt mit der Spiegelung

    // Wegsuchen der Monster seit dem letzten Abholen. Der Amiga rechnet daran so lange, dass der Spieltakt laenger wird (re/notes/tempo.md)
    struct Search {
        std::uint32_t count = 0, fields = 0, looks = 0;  // Suchen, davon ausgehende Felder, betretene Nachbarfelder
        std::uint32_t micros() const;
    } search;

    // Name fuer die naechste Meldung. Open::ShowMessage und Open::Announce zeigen ihn vor ihrem Text aus dem Spielcode
    // (Offset, 0 = keiner) und leeren ihn. Das Original baut solche Texte in einem Puffer zusammen (A4+0x1E7C).
    std::string text;

    GameState() : bytes_(kSize) {}

    std::uint8_t u8(int a4) const { return bytes_[index(a4, 1)]; }
    std::uint16_t u16(int a4) const;
    std::uint32_t u32(int a4) const;
    void set8(int a4, std::uint8_t value) { bytes_[index(a4, 1)] = value; }
    void set16(int a4, std::uint16_t value);
    void set32(int a4, std::uint32_t value);

    std::span<std::uint8_t> bytes() { return bytes_; }
    std::span<const std::uint8_t> bytes() const { return bytes_; }

private:
    static std::size_t index(int a4, std::size_t count);  // wirft std::out_of_range
    std::vector<std::uint8_t> bytes_;
};

// Bekannte Variablen (A4-Offset). Belege: re/notes/regeln.md
namespace var {
constexpr int SpellBook = -0x7FEC;     // Zauber zu 8 Bytes: +4 Wort Wartezeit, +7 naechster
constexpr int SpellPages = -0x7E0C;    // 15 Seiten zu 6 Bytes: +2 erster Zauber, 0xFF = keiner
constexpr int PartyRegions = -0x7652;  // Bildschirmbereiche zu 14 Bytes: x, y ...
constexpr int MapRamps = -0x7C60;      // je Karte ein Wort: Farbreihe 0 bis 4
constexpr int ViewRegions = -0x77B0;   // 3 Mausbereiche der Ansicht zu 14 Bytes: x, y, Breite, Hoehe, +8 Byte Art
constexpr int SheetRegions = -0x74BC;
constexpr int BookRegions = -0x72C4;
constexpr int StatsRegions = -0x720E;
constexpr int PickRegions = -0x7200;   // Auswahl eines Platzes
constexpr int WandRegions = -0x71AC;   // ... und einer Ladung des Zauberstabs
constexpr int Objects = -0x6E7A;       // Objekte zu 20 Bytes
constexpr int Cells = -0x37CA;         // 64 x 64 Felder zu 4 Bytes
constexpr int Actions = 0x836;         // Aktionen zu 8 Bytes
constexpr int EventNodes = 0x1036;     // 150 Knoten zu 12 Bytes
constexpr int EventFree = 0x173E;      // Byte: erster freier Knoten
constexpr int EventHead = 0x173F;      // Byte: naechstes Ereignis
constexpr int PartyY = 0x1740;
constexpr int PartyX = 0x1742;
constexpr int Facing = 0x1744;
constexpr int Resting = 0x1746;
constexpr int RedrawView = 0x1748;     // Bytes
constexpr int RedrawBook = 0x1749;
constexpr int ScreenMode = 0x174A;
constexpr int RedrawPanel = 0x174C;    // Bytes
constexpr int RedrawSheet = 0x174D;
constexpr int Running = 0x174E;
constexpr int Tick = 0x1750;           // 32 Bit
constexpr int LightLeft = 0x1754;
constexpr int HoldLeft = 0x1756;
constexpr int Characters = 0x1758;     // 4 Figuren zu 0xA8 Bytes
constexpr int Places = 0x19F8;         // je Figur ein Wort: Platz in der Aufstellung
constexpr int RestingPlaces = 0x1A07;  // Byte je Platz: 1 = ruht
constexpr int ActiveCharacter = 0x1A14;
constexpr int ShownCharacter = 0x1A16;
constexpr int Idle = 0x1A18;           // 0 waehrend einer Bildfolge im Interrupt (+0x1E928), sonst 1
constexpr int SpinObject = 0x1A1A;     // Objekte, die jeden Takt weiterschalten
constexpr int FlickerObject = 0x1A1C;
constexpr int BossStage = 0x1A1E;
constexpr int BossFrame = 0x1A20;
constexpr int CursorItem = 0x1A22;
constexpr int CursorOwner = 0x1A24;
constexpr int SheetPage = 0x1A26;      // Byte
constexpr int NumberText = 0x1A8C;
constexpr int SaveName = 0x1A28;     // Dateiname beim Speichern und Laden
constexpr int PickText = 0x1A00;       // Auswahl eines Platzes: Zeiger auf drei Textzeilen
constexpr int PickSlideIn = 0x1A04;    // Bytes: Tafel zeilenweise ein- und ausblenden
constexpr int PickSlideOut = 0x1A05;
constexpr int PickMode = 0x1A06;       // 0 frei, 1 alle schlafen, 2 einige schlafen
constexpr int PickPlaces = 0x1A0C;     // je Platz ein Wort: Bild, 7 = tot
constexpr int CompassLeft = 0x1E28;
constexpr int WizardSight = 0x1E2A;
constexpr int DetectTraps = 0x1E2C;
constexpr int Counter1E2E = 0x1E2E;    // Bedeutung offen
constexpr int Map = 0x1E5C;            // 1 bis 13
constexpr int ScreenReady = 0x1E5E;
constexpr int OnWater = 0x1E60;
constexpr int ColorRamp = 0x1E62;
constexpr int RenderHead = 0x1E64;     // Zeichenliste der Ansicht: erster Eintrag und Anzahl
constexpr int RenderCount = 0x1E66;
constexpr int Order = 0x1E74;          // je Platz ein Wort: Figur
constexpr int MoveButtons = 0x1E72;    // 1 = Lagerfeld statt der Pfeile
constexpr int KeysHead = 0x1E80;       // Warteschlange der Tasten: naechster freier Platz ...
constexpr int KeysTail = 0x1E82;       // ... und naechste Taste
constexpr int Finished = 0x1E88;       // Spielschleife endet: 1 = verlassen, 2 = alle tot
constexpr int PathDirections = 0x1E8A; // Ergebnis der Wegsuche: 4 Bytes, Anzahl, Art, Richtungsbits, Entfernung
constexpr int PathCount = 0x1E8E;
constexpr int PathResult = 0x1E8F;     // 1 = angrenzend, 2 = Weg gefunden, 3 = keiner
constexpr int PathBits = 0x1E90;
constexpr int PathLength = 0x1E91;
constexpr int PanelChanged = 0x1E9E;   // Byte
constexpr int EventKind = 0x1EB2;      // letzte Eingabe: Art, Daten, Maus
constexpr int EventData = 0x1EB4;
constexpr int EventX = 0x1EB6;
constexpr int EventY = 0x1EB8;
constexpr int PanelKind = 0x1EBA;      // letzter Bildschirm: 1 Gruppe, 2 Inventar
constexpr int KeyCodes = 0x1EBC;       // 10 Bytes
constexpr int KeyEnds = 0x1EC6;        // 10 Worte: Wert fuer Finished bei Esc
constexpr int DiskCursor = 0x1EDA;     // Zeiger in den Dateipuffer, im Port unbenutzt
constexpr int MapOffsets = 0x1EDE;     // 13 mal 32 Bit: Anfang jeder Karte in TempDungeons
constexpr int LastRow = 0x1F12;        // Byte: letzte Zeile der Karte
}  // namespace var

}  // namespace bc
