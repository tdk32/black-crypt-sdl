// Tafeln, Raetsel, Schriftrollen und das Auge: Texte im Feld rechts. Belege: re/notes/bedienung.md
#include <string>

#include "core/actions.h"
#include "core/characters.h"
#include "core/controls.h"
#include "core/items.h"
#include "core/objects.h"
#include "core/tick.h"
#include "formats/hunk.h"

namespace bc {
namespace {
// Tabellen: Texte zu 6 Bytes {Zeilenzahl, Zeiger}, Loesungen als Zeiger
constexpr int kPlaques = -0x7B90, kScrolls = -0x7A04, kTablets = -0x788A, kAnswers = -0x7932, kOtherAnswers = -0x78DE;
constexpr int kTabletItems = -0x7800;   // vier Gegenstaende zu 20 Bytes, die aus einer Steintafel werden
constexpr int kLevelBase = -0x7BAA, kHealthBonus = -0x7D1A;
constexpr int kKeyLetters = -0x7BF1, kLetterKeys = 0x46;
constexpr int kCannotReadPlaque = 0x1D843, kCorrect = 0x1D85C, kIncorrect = 0x1D864, kCannotReadTablet = 0x1D887;
constexpr int kReadingRing = 0x5C;
constexpr int kManualQuestion = 0x2E;   // steht fuer 17 Fragen zum Handbuch
constexpr std::size_t kLongestAnswer = 0x12;

std::string name_of(const GameState& s, int k) {
    std::string name;
    for (int c = character_address(k) + who::Name; s.u8(c) != 0; ++c) name += static_cast<char>(s.u8(c));
    return name;
}
}  // namespace

int Controls::show_text(int entry, bool answer) {
    const bool from_elsewhere = s.u16(var::ScreenMode) != 1;
    if (from_elsewhere) panels_.party(true, true);
    const int lines = s.u16(entry);
    screen_.tablet();
    int y = 0x37 - (3 * lines + lines / 2) - (answer ? 6 : 0);
    y = panels_.engraved(s.u32(entry + 2) - kCodeBase, lines, y);
    if (answer) {
        y += 4;
        screen_.back().fill(0xE0, y - 1, 0x52, 9, 0x15);
        screen_.back().fill(0xE1, y, 0x50, 7, 0);
        screen_.back().fill(0xE3, y + 1, 4, 5, 0xF);
    }
    if (from_elsewhere) {
        screen_.flip(1);
        panels_.mouse(var::PartyRegions);
        screen_.copy_sheet_and_panel();
    } else {
        screen_.unroll();
    }
    return y;
}

void Controls::read_plaque(bool by_magic) {
    const std::uint16_t plaque = find_object(s, s.u16(var::PartyX), s.u16(var::PartyY), 0x20);
    if (plaque == 0) return;
    const int at = object_address(plaque), reader = s.u16(var::CursorOwner);
    const std::uint16_t ring = s.u16(character_address(reader) + who::Items + 2 * 17);
    const bool knows = static_cast<std::int16_t>(s.u16(at + object::WordE)) <= s.u8(character_address(reader) + who::Level);
    const bool ringed = ring != 0 && s.u16(object_address(ring)) == kReadingRing;
    // So im Original: Das Wort +0x10 stammt vom Ring, gemeint war wohl die Tafel
    const int only = static_cast<std::int16_t>(s.u16(object_address(ring) + object::Word10));
    if (!(knows || ringed || by_magic) || (only > 0 && only != reader)) {
        s.text = name_of(s, reader);
        return say(kCannotReadPlaque, 1);
    }
    if (by_magic) {
        s.set16(at + object::WordE, 0);
        s.set16(at + object::Word10, s.u16(var::ActiveCharacter));
    }
    show_text(kPlaques + 6 * (s.u16(at + object::WordC) - 1), false);
    s.set8(var::SheetPage, 1);
}

void Controls::answer_riddle() {
    const int x = s.u16(var::PartyX), y = s.u16(var::PartyY);
    const std::uint16_t riddle = find_object(s, x, y, 0x21);
    if (riddle == 0) return;
    const int at = object_address(riddle);
    if (s.u8(at + object::Value) == 0) return;  // schon geloest
    int question = s.u16(at + object::WordE) - 1;
    const bool manual = question == kManualQuestion - 1;  // laesst sich nicht abbrechen
    const auto solved = [&] {
        trigger(w, x, y, 0x21);
        s.set8(at + object::Value, 0);
        say(kCorrect, 2);
    };
    if (manual && !ask_manual) return solved();
    if (manual) {
        const int drawn = s.random.below16(17);
        s.set8(at + object::Value, static_cast<std::uint8_t>(drawn + 5));
        question = drawn + 0x31;
    }
    const int line = show_text(kPlaques + 6 * question, true);
    s.set8(var::SheetPage, 2);

    enum { Waiting, Entered, GivenUp } state = Waiting;
    std::string typed;
    input_.typing(true);
    while (state == Waiting) {
        next();
        const int data = event(var::EventData);
        switch (s.u16(var::EventKind)) {
        case Input::Tick: run_tick(w); break;
        case Input::Left:
            if (s.u16(var::HoldLeft) == 0 && !manual) state = GivenUp;
            break;
        case Input::Key: {
            const int code = s.u16(var::EventData);
            const char c = code < kLetterKeys ? static_cast<char>(s.u8(kKeyLetters + code)) : '\0';
            if ((c >= 'A' && c <= 'Z') || c == ' ' || (c >= '0' && c <= '9')) {
                if (typed.size() < kLongestAnswer) typed += c;
            } else if (c == '\r' && (!manual || !typed.empty())) {
                state = Entered;
            } else if (c == '\b') {
                if (!typed.empty()) typed.pop_back();
            } else if (c == '\x1B' && !manual) {
                state = GivenUp;
            }
            if (state != Waiting) break;
            screen_.back().fill(0xE1, line, 0x50, 7, 0);
            screen_.text(typed, 0xE3, line + 1, 0xD);
            screen_.back().fill(0xE3 + 4 * static_cast<int>(typed.size()), line + 1, 4, 5, 0xF);
            screen_.flip();
            screen_.copy_sheet();
            break;
        }
        case 0x20: case Input::RightOutside:
            if (!manual) state = GivenUp;
            break;
        case Input::Timer:
            if (data == 1) press_queued();
            break;
        default: break;
        }
        if (s.u8(var::PanelChanged) != 0) {
            state = GivenUp;
            s.set8(var::PanelChanged, 0);
        }
    }
    input_.typing(false);
    s.set8(var::SheetPage, 0);
    s.set16(var::ScreenMode, 1);
    panels_.mouse(var::PartyRegions);
    panels_.buttons();
    panels_.choose(4);
    screen_.unroll();
    if (state != Entered || typed.empty()) return;
    const int number = 4 * (s.u8(at + object::Value) - 1);
    if (typed == panels_.pointed_text(kAnswers + number) || typed == panels_.pointed_text(kOtherAnswers + number)) return solved();
    say(kIncorrect, 1);
    refresh_screen(w);
    w.sound(0x0A);
    w.call(Open::ShowSpell, {6, 0, 0, 0, s.u16(var::OnWater)});
    const std::uint16_t tries = s.u16(at + 2);
    damage_party(w, static_cast<std::uint16_t>(16 * tries + 2), 0x14, 4);
    refresh_screen(w);
    s.set8(var::PanelChanged, 0);
    s.set16(at + 2, static_cast<std::uint16_t>(tries + 1));
}

void Controls::read_scroll() {
    const int item = object_address(held());
    if (held() == 0 || s.u8(item + object::Type) != 0x18) return;
    panels_.scroll(kScrolls + 6 * (s.u16(item + object::WordC) - 1));
    s.set8(var::SheetPage, 3);
}

void Controls::use_eye() {
    const int item = object_address(held()), who = character_address(shown());
    if (held() == 0 || s.u8(item + object::Type) != 0x30) {
        if (shown() != 0) return;  // nur der Kaempfer kennt den Ort
        const auto level_at = [&](int x, int y) { return square_level(square_at(s, x, y)); };
        const int px = s.u16(var::PartyX), py = s.u16(var::PartyY), level = level_at(px, py);
        int left = kMapSize, top = kMapSize;
        for (int x = 0; x < kMapSize; ++x)
            for (int y = 0; y < kMapSize; ++y)
                if (level_at(x, y) == level) left = std::min(left, x), top = std::min(top, y);
        const auto number = [](int n) { return number_text(2, static_cast<std::uint32_t>(static_cast<std::uint16_t>(n))); };
        s.text = "COORDINATES - (" + number(px - left) + "," + number(py - top) + ") LEVEL " +
                 number(s.u16(kLevelBase + 2 * (s.u16(var::Map) - 1)) + level);
        return w.call(Open::Announce, {0});
    }
    // Steintafel: staerkt die Figur, fuer die sie bestimmt ist
    if (s.u8(item + object::Value) != shown()) {
        s.text = name_of(s, shown());
        return say(kCannotReadTablet, 1);
    }
    const auto add8 = [&](int at, int d) { s.set8(at, static_cast<std::uint8_t>(s.u8(at) + d)); };
    const auto add16 = [&](int at, int d) { s.set16(at, static_cast<std::uint16_t>(s.u16(at) + d)); };
    const int amount = s.u16(item + object::Word10), effect = s.u16(item + object::WordE);
    int becomes = -1;
    if (amount != 0) {
        switch (effect) {
        case 0: case 1: case 2: case 3: case 4:
            add8(who + who::Stats + effect, amount);
            add8(who + who::Strength + effect, amount);
            break;
        case 5: {
            const int level = s.u8(who + who::Level);
            s.set32(who + who::Experience, s.u32(who + who::Experience) + (((level + 7) & 63) < 32 ? 1u << ((level + 7) & 63) : 0));
            add8(who + who::Level, 1);
            const int body = static_cast<std::int8_t>(s.u8(who + who::Stats + 3));
            const int gain = s.random.below16(9) + s.u16(kHealthBonus + 2 * body) + 7;
            add16(who + who::Health, gain);
            add16(who + who::HealthMax, gain);
            break;
        }
        case 6: add16(who + who::Health, amount), add16(who + who::HealthMax, amount); break;
        case 7: s.set16(who + who::Health, s.u16(who + who::HealthMax)); break;
        case 8: s.set16(who + who::Food, 5000), s.set16(who + who::Water, 5000); break;
        case 9:  // alle bekannten Zauber sofort wieder bereit
            for (int page = s.u8(who + who::FirstPage); page != 0xFF; page = s.u8(var::SpellPages + 6 * page + 5)) {
                if (s.u8(var::SpellPages + 6 * page + 1) == 0) continue;
                for (int spell = s.u8(var::SpellPages + 6 * page + 3); spell != 0xFF; spell = s.u8(var::SpellBook + 8 * spell + 7))
                    s.set16(var::SpellBook + 8 * spell + 4, 0);
            }
            break;
        case 10: case 11: case 12: case 13: becomes = effect - 10; break;
        default: break;
        }
        s.set16(item + object::Word10, 0);
    }
    const int text = s.u16(item + object::WordC) - 1;
    if (becomes >= 0) {
        for (int i = 0; i < 20; ++i) s.set8(item + i, s.u8(kTabletItems + 20 * becomes + i));
    } else {
        free_object(s, held());
        hold(0);
    }
    show_cursor_item(w, false);
    w.sound(7);
    w.call(Open::ShowSpell, {0x5C, 1, 0xD8, 0, 0});
    show_text(kTablets + 6 * text, false);
    s.set8(var::SheetPage, 1);
}

}  // namespace bc
