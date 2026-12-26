// Klicks auf Gegenstaende: Haende, Ruestung, Behaelter, Mund, Zauberbuchseiten
#include "core/characters.h"
#include "core/controls.h"
#include "core/items.h"
#include "core/objects.h"

namespace bc {
namespace {
constexpr int kNoPouch = 0xFF;
constexpr int kSlotKinds = -0x7FFE;  // je Gruppe 6 Bytes: welche Art Gegenstand passt
constexpr int kAnything = 0xFE, kPair = 0x2A;
constexpr int kTrunkA = 0xAA, kTrunkB = 0x1A;  // Bildnummern der Truhen, nur fuer den grossen Platz
constexpr int kNotInInventory = 0x1D5DF, kCannotWear = 0x1D5FE, kIsFull = 0x1D60F, kDash = 0x1D618;
constexpr int kLight = 0x1D61C, kMedium = 0x1D629, kHeavy = 0x1D637, kWrongBook = 0x1D644;
constexpr int kWillNotGoIn = 0x1D74D, kNotInSlot = 0x1D761, kPouchFull = 0x1D7A1;
constexpr int kMode = var::ScreenMode;

int s16(std::uint16_t v) { return static_cast<std::int16_t>(v); }
}  // namespace

void Controls::swap_worn(int k, int group, int slot) {
    const std::uint16_t item = held();
    const auto type_of = [&](std::uint16_t id) { return s.u8(object_address(id) + object::Type); };
    const auto gfx_of = [&](std::uint16_t id) { return static_cast<int>(s.u16(object_address(id))); };
    const auto kind_of = [&](int g, int n) { return static_cast<int>(s.u8(kSlotKinds + 6 * g + n)); };
    if (item != 0) {
        if (type_of(item) == 0x2C || gfx_of(item) == kTrunkA || gfx_of(item) == kTrunkB) return say(kNotInInventory, 3);
        const bool hand = group == 0 && (slot == 2 || slot == 3);
        if (!hand && !may_wear(s, k, item)) return say(kCannotWear, 3);
    }
    // Paare (Handschuhe) belegen zwei Plaetze und stehen im ersten
    const int clicked = slot;
    const bool was_pair = kind_of(group, slot) == kPair;
    if (was_pair) slot = 2;
    const int who = character_address(k);
    if (panels_.health(k) == 0 || s.u8(who + who::BusyMask) != 0) return;
    if (item == 0 && s.u16(who + who::Items + 12 * group + 2 * slot) == 0) return;

    const int mode = s.u16(kMode);
    int turned = 0, empty = slot - 5;  // Bild des leeren Platzes
    if (mode == 2) {
        if (item != 0) {  // passt er hier nicht, blaettert das Inventar zur passenden Gruppe
            while (turned < 3) {
                const int kind = kind_of((turned + group) % 3, slot);
                if (kind == type_of(item) || kind == kAnything) break;
                ++turned;
            }
            if (turned == 3) return;
            group = (turned + group) % 3;
        }
        if (group == 2) empty -= 5;
    }
    const bool pair = kind_of(group, slot) == kPair;
    if (pair) slot = 2, empty = -3;
    else if (was_pair) slot = clicked;

    const int place = who + who::Items + 12 * group + 2 * slot;
    const std::uint16_t before = s.u16(place);
    if (!change_load(w, k, item, before)) return;
    apply_item(w, k, group, slot, Equip::Off);
    s.set16(place, item);
    hold(before);
    apply_item(w, k, group, slot, Equip::On);
    const std::uint16_t now = s.u16(place);
    if (kind_of(group, slot) == kPair) s.set16(who + who::Items + 12 * group + 6, 0);

    if (mode == 1) {
        const int at = s.u16(var::Places + 2 * k);
        const auto hand = panels_.region(var::PartyRegions, 2 * at + 0xC - slot), bar = panels_.region(var::PartyRegions, at + 4);
        panels_.status(k, at);
        if (now == 0 && slot == 2) screen_.empty_hand(0, hand.x, hand.y);
        else panels_.hand_item(now, hand.x, hand.y);
        const int armour = static_cast<std::int8_t>(s.u8(who + who::Armour));
        screen_.back().fill(bar.x + 0x25, bar.y + 0x12, 0xC, 6, 0);
        screen_.text(number_text(3, static_cast<std::uint32_t>(armour)), bar.x + 0x25, bar.y + 0x12, 0x17);
        show_cursor_item(w, true);
        screen_.flip();
        screen_.copy_panel();
    } else if (turned != 0) {
        for (int i = 0; i < 4; ++i) s.set8(character_address(i) + who::Group, static_cast<std::uint8_t>(group));
        panels_.inventory(true, 0);
        show_cursor_item(w, true);
        screen_.flip();
        screen_.copy_sheet();
    } else {
        const auto at = panels_.region(var::SheetRegions, slot + 2), second = panels_.region(var::SheetRegions, slot + 3);
        if (slot == 5) {
            if (now == 0) screen_.worn(empty);
            else if (group == 2) panels_.ring(gfx_of(now));
            else screen_.worn(gfx_of(now));
        } else if (now != 0 && kind_of(group, slot) == kPair) {
            screen_.item(gfx_of(now), at.x, at.y, 2);
            screen_.item(gfx_of(now), second.x, second.y, 1);
        } else if (now != 0) {
            panels_.hand_item(now, at.x, at.y);
        } else if (group == 0 && slot == 2) {
            screen_.empty_hand(0, at.x, at.y);
        } else {
            screen_.item(empty, at.x, at.y);
            if (kind_of(group, slot) == kPair) screen_.item(-2, second.x, second.y);
        }
        show_cursor_item(w, true);
        screen_.flip();
        screen_.copy_sheet();
    }
    if (mode != 1 && group == 2 && slot == 4 && (gfx_of(now) == 0xC0 || gfx_of(held()) == 0xC0)) {  // veraendert die Sicht
        panels_.view(false);
        screen_.flip();
        screen_.copy_view();
    }
    adjust_vitals(w, s.u16(var::CursorOwner), -2, 0, -1);
}

void Controls::take_page_or_open_book() {
    const int item = object_address(held());
    if (held() == 0 || s.u8(item + object::Type) != 0x0C) {
        panels_.book(false, true);
    } else if (s.u16(item + object::WordE) == shown()) {
        learn_page();
    } else {
        for (int c = character_address(shown()) + who::Name; s.u8(c) != 0; ++c) s.text += static_cast<char>(s.u8(c));
        say(kWrongBook, 1);
    }
}

void Controls::learn_page() {
    // Die gelernte Seite tauscht mit der ersten noch unbekannten
    const auto entry = [](int page) { return var::SpellPages + 6 * page; };
    const int first = s.u8(character_address(shown()) + who::FirstPage), wanted = s.u16(object_address(held()) + object::WordC);
    int open = first, page = first;
    while (s.u8(entry(open) + 1) != 0) open = s.u16(entry(open) + 4);
    while (s.u8(entry(page)) != wanted) page = s.u16(entry(page) + 4);
    s.set8(entry(open) + 1, 1);
    const std::uint8_t number = s.u8(entry(open));
    const std::uint16_t spells = s.u16(entry(open) + 2);
    s.set8(entry(open), s.u8(entry(page)));
    s.set16(entry(open) + 2, s.u16(entry(page) + 2));
    s.set8(entry(page), number);
    s.set16(entry(page) + 2, spells);
    w.call(Open::SetCursor, {0});
    w.sound(7);
    w.call(Open::ShowSpell, {0, 1, 0xCE, 0x53, 0});
    free_object(s, held());
    hold(0);
}

void Controls::eat() {
    if (held() == 0) return;
    const int item = object_address(held()), who = character_address(shown()), type = s.u8(item + object::Type);
    constexpr int kFull = 4900, kMost = 5000, kWaterFlask = 0x9E, kFlask = 0x12;
    const auto full = [&] {
        for (int c = who + who::Name; s.u8(c) != 0; ++c) s.text += static_cast<char>(s.u8(c));
        say(kIsFull, 1);
    };
    const auto use_up = [&](bool gone) {
        if (!gone) return show_cursor_item(w, false);
        free_object(s, held());
        hold(0);
        w.call(Open::SetCursor, {0});
    };
    if (type == 0x0E) {
        if (s16(s.u16(who + who::Food)) > kFull) return full();
        s.set16(who + who::Food, static_cast<std::uint16_t>(s.u16(who + who::Food) + 2 * s.u16(item + object::WordE)));
        if (s16(s.u16(who + who::Food)) > kMost) s.set16(who + who::Food, kMost);
        const auto left = static_cast<std::uint16_t>(s.u16(item + object::Word10) - 1);
        s.set16(item + object::Word10, left);
        use_up(left == 0);
        if (s.u16(kMode) == 2) {
            panels_.vitals(shown(), true);
        } else {
            panels_.character_sheet(true);
            screen_.flip();
            screen_.copy_sheet();
        }
        return;
    }
    if (type == 5) {
        if (s16(s.u16(who + who::Water)) > kFull && s.u16(item + object::WordE) == kWaterFlask) return full();
        if (s.u8(item + object::Value) != 0) use_item(w, choices(), shown(), held());
        return use_up(s.u8(item + object::Value) == 0 && s.u16(item) != kFlask);
    }
    if (type == 0x18 && s.u16(kMode) == 2) return read_scroll();
    // Alles andere nur wiegen
    const std::uint16_t weight = s.u16(item + 8);
    s.text = panels_.message(static_cast<int>(item_name(s, held())));
    s.text = panels_.message(kDash);
    w.call(Open::Announce, {weight < 300 ? kLight : weight < 800 ? kMedium : kHeavy});
}

// ---- Behaelter ----

void Controls::click_pouch(int number) {
    constexpr int kBigPlace = 4;
    const int who = character_address(shown()), open = s.u8(who + who::OpenPouch);
    const auto pouch = [&](int i) { return who + who::Pouches + 2 * i; };
    const auto at = panels_.region(var::SheetRegions, number + 15);
    const std::uint16_t item = held();
    const auto done = [&] {
        show_cursor_item(w, true);
        screen_.flip();
        screen_.copy_panel();
    };
    const int type = s.u8(object_address(item) + object::Type), gfx = s.u16(object_address(item));
    if (item != 0 && (type == 0x13 || type == 0x23)) {
        if ((gfx == kTrunkA || gfx == kTrunkB) != (number == kBigPlace)) return say(kNotInSlot, 3);
        if (!change_load(w, shown(), item, s.u16(pouch(number)))) return;
        hold(s.u16(pouch(number)));
        s.set16(pouch(number), item);
        if (number == open) {
            if (number == kBigPlace) screen_.trunk(true);
            else screen_.item(gfx, at.x, at.y, 1);
            panels_.pouch_content();
        } else {
            s.set8(who + who::OpenPouch, static_cast<std::uint8_t>(number));
            panels_.pouches(false);
        }
        done();
    } else if (item != 0) {
        if (number == open || s.u16(pouch(number)) != 0) store(number);
    } else if (number == open) {  // offenen Behaelter nehmen
        change_load(w, shown(), 0, s.u16(pouch(number)));
        hold(s.u16(pouch(number)));
        s.set16(pouch(number), 0);
        s.set8(who + who::OpenPouch, kNoPouch);
        screen_.back().fill(at.x - 1, at.y - 1, number == kBigPlace ? 0x38 : 0x1A, 0x1A, 0);
        if (number == kBigPlace) screen_.trunk(false);
        else screen_.empty_hand(number + 1, at.x, at.y);
        panels_.weight(0);
        done();
    } else if (s.u16(pouch(number)) != 0) {
        s.set8(who + who::OpenPouch, static_cast<std::uint8_t>(number));
        panels_.pouches(false);
        screen_.flip();
        screen_.copy_panel();
    }
}

void Controls::store(int number) {
    const int who = character_address(shown());
    const std::uint16_t pouch = s.u16(who + who::Pouches + 2 * number), item = held();
    const int box = object_address(pouch);
    if (s.u8(box + object::Value) != kAnything && s.u8(box + object::Value) != s.u8(object_address(item) + object::Type))
        return say(kWillNotGoIn, 3);
    if (!fits_inside(w, pouch, item, 0)) return;
    // Freie Faecher als Bits; gerechnet wie im Original, zwei Reihen zu 8
    unsigned free = 0xFFFF;
    int steps = 0;
    for (std::uint16_t id = s.u16(box + object::WordC); id != 0 && steps < kObjectCount; ++steps) {
        free = (free - (1u << (s.u8(object_address(id) + object::Slot) & 63) % 32)) & 0xFFFF;
        id = s.u16(object_address(id) + object::Next);
    }
    const int width = s.u16(box + object::Word10);
    for (int i = width; i < 8; ++i) free = (free - (1u << i) - (0x100u << i)) & 0xFFFF;
    int slot = 0;
    while (slot < 16 && !(free >> slot & 1)) ++slot;
    if (slot == 16 || (slot & 7) >= width) return say(kPouchFull, 3);
    if (!change_load(w, shown(), item, 0)) return;
    s.set16(object_address(item) + object::Next, s.u16(box + object::WordC));
    s.set8(object_address(item) + object::Slot, static_cast<std::uint8_t>(slot));
    s.set16(box + object::WordC, item);
    if (s.u8(who + who::OpenPouch) == number) {
        const auto at = panels_.region(var::SheetRegions, slot + 20);
        panels_.hand_item(item, at.x, at.y);
        w.call(Open::SetCursor, {0});
        screen_.flip();
        panels_.hand_item(item, at.x, at.y);
    } else {
        w.call(Open::SetCursor, {0});
    }
    hold(0);
    adjust_vitals(w, s.u16(var::CursorOwner), -1, 0, 0);
}

void Controls::click_slot(int slot) {
    const int who = character_address(shown());
    const std::uint16_t pouch = s.u16(who + who::Pouches + 2 * s.u8(who + who::OpenPouch)), item = held();
    const int box = object_address(pouch);
    if ((slot & 7) >= s.u16(box + object::Word10)) return;
    if (item != 0 && s.u8(box + object::Value) != kAnything && s.u8(box + object::Value) != s.u8(object_address(item) + object::Type))
        return say(kWillNotGoIn, 3);
    std::uint16_t found = s.u16(box + object::WordC), before = 0;
    for (int steps = 0; found != 0 && s.u8(object_address(found) + object::Slot) != slot && steps < kObjectCount; ++steps) {
        before = found;
        found = s.u16(object_address(found) + object::Next);
    }
    if (!fits_inside(w, pouch, item, found) || !change_load(w, shown(), item, found)) return;
    if (found != 0) {
        const int next = object_address(found) + object::Next;
        s.set16(before == 0 ? box + object::WordC : object_address(before) + object::Next, s.u16(next));
        s.set16(next, 0);
    }
    if (item != 0) {
        s.set8(object_address(item) + object::Slot, static_cast<std::uint8_t>(slot));
        s.set16(object_address(item) + object::Next, s.u16(box + object::WordC));
        s.set16(box + object::WordC, item);
        adjust_vitals(w, s.u16(var::CursorOwner), -1, 0, 0);
    }
    hold(found);
    const auto at = panels_.region(var::SheetRegions, slot + 20);
    panels_.hand_item(item, at.x, at.y);
    show_cursor_item(w, true);
    screen_.flip();
    panels_.hand_item(item, at.x, at.y);
}

}  // namespace bc
