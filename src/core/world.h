#pragma once
// Was alle Regeln brauchen: Spielzustand, abgelegte Karten und Aufrufe noch offener Unterroutinen.
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <vector>

#include "core/game_state.h"

namespace bc {

// Unterroutinen, die Regeln aufrufen und die hier nicht nachgebaut sind. Wert = Offset in S1.
// Fertige Regeln verschwinden aus dieser Liste. Was nur Bild, Ton oder Texte betrifft, setzt die
// Plattform um; der Aufruf steht an derselben Stelle wie im Original.
enum class Open : std::uint32_t {
    PlaySound = 0x4AE,         // Nummer, mit Ort?, x, y
    DrawView = 0x2D46,         // 0 = vorher spiegeln (flip_view), 1 = nur neu zeichnen
    DrawHandItem = 0x3EBE,     // Objekt, x, y
    DrawHandItemBusy = 0x3FF2,
    SaveForEnding = 0x7E46,    // Sieg: speichern und Abspann, erledigt Game::run nach Finished = 3
    DrawCharacterStats = 0xFD40,  // Figur, Platz
    CharacterDied = 0x17686,   // Figur, war aktiver Zauberer?: Paneele, bevor alles neu gezeichnet wird
    DrawPartyPanel = 0x148C8,  // 0 = ganz neu, 1; stellt im Original auch ScreenMode auf 1
    DrawInventory = 0x14DAC,
    DrawBelongings = 0x15102,
    DrawSpellBook = 0x152D8,
    DrawCharacterSheet = 0x154C2,
    CloseDialog = 0x15F26,     // Hinweis des Ports: Tafel (1), Raetsel (2), Schriftrolle (3) schliesst sich von selbst
    ReadPlaque = 0x15D82,      // 0; beide Tafeln erledigt sonst Controls
    AnswerPlaque = 0x15F4C,
    DrawVitals = 0x170A8,      // Figur, sofort?
    LeaveView = 0x1A68A,       // Bildschirm vor dem Laden einer Karte
    LoadTileset = 0x1DD16,     // 1 bis 3: bcdfx, bcdfy, bcdfz
    WaitFrames = 0x1E02C,      // in Einheiten der Spielgeschwindigkeit
    WaterChange = 0x1EEB8,     // 0
    Announce = 0x1F354,        // Text in die Laufschrift, siehe GameState::text; dazu evtl. Zahl (1 = weglassen) und zweiter Text
    ShowMessage = 0x1F3A8,     // Text, Farbe, Dauer in Zehntelsekunden
    SetCursor = 0x1FAC4,       // Bildnummer des Gegenstands am Mauszeiger, 0 = nur der Pfeil
    SetCursorKey = 0x1FB1A,    // ... mit dem Bart des Schluessels
    SetCursorStep = 0x1FBA0,   // ... und wievieltes Bild davon
    RestartTimer = 0x1FF90,
    FlipScreen = 0x203A0,
    DrawSlot = 0x205D4,        // Bildnummer oder 0 = leerer Platz, x, y
    DrawItemStep = 0x20674,    // Bildnummer, x, y, wievieltes Bild davon
    DrawText = 0x20110,        // Text, x, y, Farbe
    DrawEmptyHand = 0x2062C,   // 0, x, y
    FillBox = 0x214B4,         // x, y, Breite, Hoehe, Farbe
    ThrowFlight = 0x219B6,     // Bildnummer, Laenge 1 bis 6, rechte Haelfte?
    ShootFlight = 0x21A78,     // 0 Pfeil, 1 Wurfpfeil; Laenge, rechte Haelfte?
    DrawBoss = 0x220F0,        // Endgegner versinkt: Bildnummer, Entfernung, 0, 4, Drehung; davor sein Strudel (+0x2558C)
    DissolveMonster = 0x227DA, // Bildnummer, Entfernung, Viertel aus Sicht der Gruppe, 2
    LoadMonsterSet = 0x21E7E,  // Karte
    ClearView = 0x230A0,       // Farbe
    ShowWithColors = 0x231FC,  // wie FlipScreen, dazu die Farbliste 1 bis 3
    DrawHit = 0x233B6,         // x, y; die Zahl folgt mit FormatNumber
    WipeTeleport = 0x237CE,
    WipeView = 0x237E0,        // 0 langsam, 1 schnell
    ShowField = 0x23958,       // 1: Zauberfeld haelt die Gruppe auf
    FallOut = 0x23AC0,         // Sturz: aus dem alten Feld ...
    FallIn = 0x23B28,          // ... und ins neue
    DrawCompass = 0x23CF4,     // Richtung oder 4, an/aus
    DrawBusyHand = 0x23E9C,    // x, y
    DrawPortrait = 0x2482A,    // x, y, Figur; bei Schaden dessen Art
    CopyView = 0x249DA,
    CopySheet = 0x24A1A,
    CopyPanel = 0x24A34,
    ShowSpell = 0x255DA,       // Bild, 0, 0, 0, auf Wasser?
    CloseDoor = 0x262C2,       // Bildnummer der Tuer
    OpenDoor = 0x262CC,
    WipeStairs = 0x2658C,
    Fade = 0x26936,            // 0, 1 = Farben des Spiels kommen, 0 = gehen
    StoneTiles = 0x26BA0,      // Arbeitsflaeche voller Steine
    ClearPage = 0x26C42,
    SetRamp = 0x26900,         // Farbreihe
    WipeBlocks = 0x26BCC,      // ganzer Bildschirm in Kacheln
    MonsterStep = 0x26CEE,     // Bildnummer & 0xFF, Lautstaerke, Kanal
    MonsterCry = 0x26E44,
    WipeWater = 0x27B92,
    FormatNumber = 0x28012,    // Stellen, Zahl
};

using OpenCall = std::function<void(Open routine, std::initializer_list<std::int32_t> arguments)>;

// Alle 13 Karten hintereinander, Inhalt der Datei TempDungeons. Die Anfaenge stehen in var::MapOffsets.
using Dungeons = std::vector<std::uint8_t>;

struct World {
    GameState& state;
    Dungeons& dungeons;
    const OpenCall& open;

    void call(Open routine, std::initializer_list<std::int32_t> arguments = {}) const { open(routine, arguments); }
    void sound(int number) const { open(Open::PlaySound, {number, 0, 0, 0}); }
    void sound_at(int number, int x, int y) const { open(Open::PlaySound, {number, 1, x, y}); }
};

// S1+0x82A: zeigt, was seit dem letzten Mal neu zu zeichnen ist, und loescht die Merker
void refresh_screen(const World& world);

}  // namespace bc
