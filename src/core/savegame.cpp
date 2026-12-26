#include "core/savegame.h"

#include <algorithm>
#include <stdexcept>

#include "core/events.h"
#include "core/objects.h"

namespace bc {
namespace {

constexpr int kSpells = 60, kSpellSize = 8, kSpellWait = 4, kSpellPagesSize = 90;
constexpr int kPersonSize = 0xA8;
constexpr int kItems = 0x16, kItemCount = 18;     // Ausruestung und Gepaeck
constexpr int kPouches = 0x3A, kPouchCount = 5;   // hier wird immer auch der Inhalt gespeichert

struct Field { int at, size; };
constexpr Field kBeforeCursor[] = {{var::CursorOwner, 2}, {var::Tick, 4}, {var::PartyX, 2},
                                   {var::PartyY, 2}, {var::Facing, 2}, {var::CursorItem, 2}};
constexpr Field kAfterCursor[] = {
    {var::ShownCharacter, 2}, {var::ActiveCharacter, 2}, {var::Map, 2}, {0x1E62, 2}, {var::WizardSight, 2},
    {var::CompassLeft, 2}, {var::LightLeft, 2}, {var::HoldLeft, 2}, {var::DetectTraps, 2}, {var::Counter1E2E, 2},
    {var::BossStage, 2}, {0x1E74, 8}, {var::Places, 8}, {var::MapOffsets, 4 * kMapCount}};

std::span<std::uint8_t> range(GameState& state, int at, int size) {
    return state.bytes().subspan(static_cast<std::size_t>(at + GameState::kA4), static_cast<std::size_t>(size));
}

// Ereignisse, die an der Karte haengen, stehen bei der Karte
bool belongs_to_map(std::uint8_t type) { return type == 1 || type == 5 || type == 0x22 || type == 0x28 || type == 0x29; }

// Beide Richtungen gehen dieselben Stellen in derselben Reihenfolge durch
class Saver {
public:
    explicit Saver(GameState& state) : s(state) {}
    std::vector<std::uint8_t> out;

    void field(int at, int size) { put(range(s, at, size)); }
    void put(std::span<const std::uint8_t> data) { out.insert(out.end(), data.begin(), data.end()); }
    void item(int at, bool always_contents) {
        const std::uint16_t id = s.u16(at);
        if (id == 0) return;
        if (id >= kObjectCount) throw std::runtime_error("ungueltige Objektnummer");
        field(object_address(id), object::Size);
        if (always_contents || is_container(object_type(s, id))) pack_contents(s, id, false, out);
    }

private:
    GameState& s;
};

class Loader {
public:
    Loader(GameState& state, std::span<const std::uint8_t> file) : in(file), s(state) {}
    ByteSource in;

    void field(int at, int size) { std::ranges::copy(in.take(static_cast<std::size_t>(size)), range(s, at, size).begin()); }
    void item(int at, bool always_contents) {
        if (s.u16(at) == 0) return;
        const std::uint16_t id = allocate_object(s);
        if (id == 0 || id >= kObjectCount) throw std::runtime_error("kein Objekt mehr frei");
        s.set16(at, id);
        field(object_address(id), object::Size);
        if (always_contents || is_container(object_type(s, id))) unpack_contents(s, id, in);
    }

private:
    GameState& s;
};

template <typename Direction, typename Portrait>
void walk(Direction& d, Portrait portrait) {
    for (int i = 0; i < kSpells; ++i) d.field(var::SpellBook + i * kSpellSize + kSpellWait, 2);
    d.field(var::SpellPages, kSpellPagesSize);
    for (int k = 0; k < 4; ++k) {
        const int person = var::Characters + k * kPersonSize;
        d.field(person, kPersonSize);
        portrait(static_cast<std::size_t>(k) * kPortraitSize);
        for (int i = 0; i < kItemCount; ++i) d.item(person + kItems + 2 * i, false);
        for (int i = 0; i < kPouchCount; ++i) d.item(person + kPouches + 2 * i, true);
    }
    for (const Field f : kBeforeCursor) d.field(f.at, f.size);
    d.item(var::CursorItem, false);
    for (const Field f : kAfterCursor) d.field(f.at, f.size);
}

}  // namespace

void reset_game(GameState& state) {
    clear_map(state, true);
    for (const int at : {0x1E88, 0x1E60, 0x1E72, var::CursorOwner, var::Facing, var::HoldLeft, var::LightLeft,
                         var::CompassLeft, var::SpinObject, var::WizardSight, var::BossFrame, var::FlickerObject,
                         var::Counter1E2E, var::DetectTraps, var::Resting, var::CursorItem, var::ShownCharacter})
        state.set16(at, 0);
    for (const int at : {0x1E5E, 0x1EBA, var::ScreenMode, var::ActiveCharacter, var::Running}) state.set16(at, 1);
    for (const int at : {static_cast<int>(var::SheetPage), 0x1A06, 0x1E9E}) state.set8(at, 0);
    state.set32(var::Tick, 0);
    clear_events(state);
}

std::vector<std::uint8_t> save_characters(GameState& state, const Portraits& portraits) {
    Saver save(state);
    walk(save, [&](std::size_t at) { save.put(std::span(portraits).subspan(at, kPortraitSize)); });
    const std::size_t count_at = save.out.size();
    save.out.insert(save.out.end(), 2, 0);
    unsigned count = 0;
    for (std::uint8_t at = state.u8(var::EventHead); at != kNoEvent; at = state.u8(event_address(at) + event_node::Next)) {
        if (belongs_to_map(state.u8(event_address(at) + event_node::Type))) continue;
        if (++count > kNoEvent) throw std::runtime_error("Ereignisliste ist beschaedigt");
        save.field(event_address(at), event_node::Size);
    }
    save.out[count_at] = static_cast<std::uint8_t>(count >> 8);
    save.out[count_at + 1] = static_cast<std::uint8_t>(count);
    return std::move(save.out);
}

void load_characters(GameState& state, Portraits& portraits, std::span<const std::uint8_t> file) {
    Loader load(state, file);
    walk(load, [&](std::size_t at) {
        std::ranges::copy(load.in.take(kPortraitSize), portraits.begin() + static_cast<std::ptrdiff_t>(at));
    });
    for (unsigned count = load.in.u16(); count != 0; --count) load_event(state, load.in, 0);
}

void load_game(GameState& state, Portraits& portraits, Dungeons& dungeons, std::span<const std::uint8_t> characters,
               std::span<const std::uint8_t> orig_dungeons, const OpenCall& open) {
    reset_game(state);
    load_characters(state, portraits, characters);
    dungeons.assign(orig_dungeons.begin(), orig_dungeons.end());
    change_map(state, dungeons, -1, state.u16(var::Map), open);
}

}  // namespace bc
