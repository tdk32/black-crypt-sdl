#pragma once
// Karte im Speicher ein- und auspacken, wie das Original sie in TempDungeons ablegt.
// Belege: re/notes/spielstand.md
#include <cstdint>
#include <span>
#include <vector>

#include "core/game_state.h"
#include "core/world.h"

namespace bc {

inline constexpr int kMapCount = 13;

// Bytestrom wie der Dateipuffer des Originals. Lesen ueber das Ende wirft std::out_of_range.
class ByteSource {
public:
    explicit ByteSource(std::span<const std::uint8_t> data) : data_(data) {}
    std::span<const std::uint8_t> take(std::size_t count);
    std::uint8_t u8() { return take(1)[0]; }
    std::uint16_t u16();
    std::uint32_t u32();

private:
    std::span<const std::uint8_t> data_;
};

// S1+0x1E4: alle Felder und Aktionen leeren, auf Wunsch auch alle Objekte
void clear_map(GameState& state, bool objects);
// S1+0x1900E ohne Dateizugriff. release: Objekte und Kartenereignisse danach freigeben (Kartenwechsel).
std::vector<std::uint8_t> pack_map(GameState& state, bool release);
// S1+0x18852 ohne Dateizugriff. Holt fuer alle Objekte neue Nummern; Ereignisse laufen um die
// Zeit weiter, die seit dem Einpacken vergangen ist.
void unpack_map(GameState& state, std::span<const std::uint8_t> packed);

// S1+0x18DAE und S1+0x18570: Inhalt eines Behaelters bzw. Beute eines Monsters
void pack_contents(GameState& state, std::uint16_t id, bool release, std::vector<std::uint8_t>& out);
void unpack_contents(GameState& state, std::uint16_t id, ByteSource& in);
bool is_container(std::uint8_t type);
// Einen gespeicherten Ereignisknoten wieder einreihen
void load_event(GameState& state, ByteSource& in, std::uint32_t elapsed);

// Aktuelle Karte ablegen. Wie im Original ohne Pruefung, ob sie in ihren Platz passt.
void store_map(GameState& state, Dungeons& dungeons, bool release);
// S1+0x1A578. from = bisherige Karte oder -1, wenn keine abzulegen ist
void change_map(GameState& state, Dungeons& dungeons, int from, int to, const OpenCall& open);

}  // namespace bc
