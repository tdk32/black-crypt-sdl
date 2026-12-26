#include "core/panels.h"

#include <array>
#include <cstddef>
#include <utility>

#include "core/characters.h"
#include "core/objects.h"
#include "formats/hunk.h"

namespace bc {
namespace {
// Bildschirmbereiche zu 14 Bytes in den Variablen: x, y, Breite, Hoehe, Kennung, Zeiger auf den naechsten
constexpr int kChoiceRegions = -0x774E;
constexpr int kPickBox = -0x7C3C;       // Kasten hinter den vier Plaetzen
constexpr int kNameBox = -0x7C46;       // Kasten hinter dem Namen der gewaehlten Figur
constexpr int kBookPortrait = -0x728C;  // x, y
constexpr int kPageCorner = -0x727E;    // x der Ecke zum Umblaettern
constexpr int kClassNames = -0x7D2A;
constexpr int kNoPouch = 0xFF, kNoSpell = 0xFF;

int s16(std::uint16_t v) { return static_cast<std::int16_t>(v); }
int s8(std::uint8_t v) { return static_cast<std::int8_t>(v); }
}  // namespace

Panels::Point Panels::region(int list, int number) const {
    return {s16(s.u16(list + 14 * number)), s16(s.u16(list + 14 * number + 2))};
}

std::string Panels::string_at(int a4) const {
    std::string text;
    while (const std::uint8_t c = s.u8(a4 + static_cast<int>(text.size()))) text += static_cast<char>(c);
    return text;
}

std::string Panels::message(int offset) {
    return std::exchange(s.text, {}) + (offset == 0 ? std::string() : code_text(static_cast<std::size_t>(offset)));
}

std::string Panels::announcement(std::initializer_list<std::int32_t> arguments) {
    const auto* a = arguments.begin();
    std::string text = message(a[0]);
    if (arguments.size() < 3) return text;
    if (a[1] != 1) text += std::to_string(a[1]);
    return text + code_text(static_cast<std::size_t>(a[2]));
}

std::string Panels::code_text(std::size_t offset) const {
    std::string text;
    while (const std::uint8_t c = g.u8(offset + text.size())) text += static_cast<char>(c);
    return text;
}

std::string Panels::pointed_text(int a4) const { return code_text(s.u32(a4) - kCodeBase); }

int Panels::health(int k) const { return s16(s.u16(character_address(k) + who::Health)); }

bool Panels::handle(Open what, std::initializer_list<std::int32_t> arguments) {
    const auto a = [&](std::size_t i) { return static_cast<int>(arguments.begin()[i]); };
    if (what != Open::FormatNumber) damage_at_.reset();  // nur die Zahl gleich nach dem Bild gehoert hinein
    switch (what) {
    case Open::DrawView: view(a(0) == 0); return true;
    case Open::DrawHandItem: hand_item(a(0), a(1), a(2)); return true;
    case Open::DrawHandItemBusy: hand_item_busy(a(0), a(1), a(2)); return true;
    case Open::DrawCharacterStats: status(a(0), a(1)); return true;
    case Open::DrawPartyPanel: party(a(0) != 0, a(1) != 0); return true;
    case Open::DrawInventory: inventory(a(0) != 0, a(1)); return true;
    case Open::DrawBelongings: pouches(a(0) != 0); return true;
    case Open::DrawSpellBook: book_page(); return true;
    case Open::DrawCharacterSheet: character_sheet(a(0) != 0); return true;
    case Open::CharacterDied: character_died(a(0), a(1) != 0); return true;
    case Open::DrawVitals: vitals(a(0), a(1) != 0); return true;
    case Open::DrawEmptyHand: screen_.empty_hand(a(0), a(1), a(2)); return true;
    case Open::DrawBusyHand: screen_.busy(a(0), a(1)); return true;
    case Open::DrawCompass: compass(a(0), a(1) != 0); return true;
    case Open::DrawPortrait:
        screen_.portrait(a(2), a(0), a(1));
        damage_at_ = {a(0), a(1)}, damage_kind_ = a(2);
        return true;
    case Open::FormatNumber:
        number_ = number_text(a(0), static_cast<std::uint32_t>(a(1)));
        // Ohne feste Stellenzahl nach einem Schadensbild: Das Original schreibt sie gleich hinein
        if (a(0) == 0 && damage_at_) {
            if (damage_kind_ != 0) damage_number(*damage_at_, damage_kind_, static_cast<std::uint16_t>(a(1)));
            else screen_.text(number_text(0, static_cast<std::uint16_t>(a(1))), damage_at_->x + 9, damage_at_->y + 9, 5);
        }
        damage_at_.reset();
        return true;
    case Open::DrawHit:
        screen_.sprite(0x20C96, a(0), a(1));
        damage_at_ = {a(0), a(1)}, damage_kind_ = 0;
        return true;
    case Open::DrawSlot: screen_.item(a(0), a(1), a(2)); return true;
    case Open::DrawItemStep: screen_.item(a(0), a(1), a(2), a(3)); return true;
    case Open::CloseDialog:
        if (a(0) == 1) buttons(), choose(4);
        if (a(0) != 2) screen_.unroll();
        return true;
    case Open::ThrowFlight: transitions_.throw_item(a(0), a(1), a(2) != 0); return true;
    case Open::ShootFlight: transitions_.shoot(a(0), a(1), a(2) != 0); return true;
    case Open::DissolveMonster: transitions_.dissolve(a(0), a(1), a(2), a(3)); return true;
    case Open::DrawBoss:
        view_ = draw_boss(s, g, a(1), a(4));
        screen_.view_work.add(view_.work);
        screen_.back().put(view_.pixels);
        return true;
    case Open::ShowSpell: transitions_.effect(a(0), a(1) != 0, a(2), a(3), a(4) != 0); return true;
    case Open::DrawText:
        screen_.text(a(0) == var::NumberText ? number_ : string_at(a(0)), a(1), a(2), a(3));
        return true;
    case Open::FillBox: screen_.back().fill(a(0), a(1), a(2), a(3), a(4)); return true;
    case Open::FlipScreen: screen_.flip(); return true;
    case Open::CopyView: screen_.copy_view(); return true;
    case Open::CopySheet: screen_.copy_sheet(); return true;
    case Open::CopyPanel: screen_.copy_panel(); return true;
    case Open::ShowWithColors: screen_.flip(a(0)); return true;
    case Open::WaterChange: bubbles(a(0) != 0); return true;
    case Open::LeaveView:
        screen_.fallen.fill(false);
        bubbles(false);
        transitions_.leave();
        screen_.back().clear();
        screen_.flip();
        screen_.back().clear();
        return true;
    case Open::StoneTiles: transitions_.stones(); return true;
    case Open::Fade: transitions_.fade(a(1) != 0); return true;
    case Open::ClearPage: screen_.back().clear(); return true;
    case Open::ClearView: clear_view(); return true;
    case Open::SetCursor: set_cursor(a(0), 0, false); return true;
    case Open::SetCursorKey: set_cursor(a(0), 0, true); return true;
    case Open::SetCursorStep: set_cursor(a(0), s16(static_cast<std::uint16_t>(a(1))), false); return true;
    case Open::WipeTeleport:
        // Farbe 0x13 flimmert von da an wie in einem Zauberfeld, bis die Ansicht neu gezeichnet wird
        view_.field_depth = 1, view_.field_second = true;
        transitions_.sparkle();
        return true;
    case Open::WipeView: transitions_.sparkle(a(0) != 0); return true;
    case Open::ShowField: transitions_.shake(a(0) != 0); return true;
    case Open::FallOut: transitions_.fall_out(); return true;
    case Open::FallIn: transitions_.fall_in(); return true;
    case Open::OpenDoor: case Open::CloseDoor: transitions_.door(a(0), what == Open::OpenDoor); return true;
    case Open::WipeWater: clear_view(); [[fallthrough]];
    case Open::WipeStairs: transitions_.stairs(); return true;
    case Open::WipeBlocks: transitions_.reveal(); return true;
    default: return false;
    }
}

void Panels::mouse(int list) {
    screen_.regions = list;
    areas_ = mouse_areas(s, list);
}

int Panels::area(int x, int y, bool right_button) const { return area_at(areas_, x, y, right_button); }

void Panels::view(bool step) {
    if (s.u16(var::ScreenReady) == 0) {  // alle schlafen
        s.set16(var::FlickerObject, 0);
        s.set16(var::SpinObject, 0);
        return;
    }
    constexpr int kLock = var::ViewRegions + 8, kThing = var::ViewRegions + 14 + 8;
    const std::uint8_t before = s.u8(kThing);
    if (step) flip_view(s);
    const std::uint16_t water = s.u16(var::OnWater);
    view_ = draw_view(s, g);
    screen_.view_work.add(view_.work);
    if (s.u16(var::OnWater) != water) bubbles(water == 0);
    screen_.back().put(view_.pixels);
    if (step) {
        screen_.flip();
        screen_.copy_view();
    }
    // Nur wenn vor der Gruppe etwas anderes ist als vorher oder ein Schloss
    if (s.u8(kThing) == before && s.u8(kLock) == 0xFF) return;
    switch (s.u16(var::ScreenMode)) {
    case 1: mouse(var::PartyRegions); break;
    case 2: mouse(var::SheetRegions); break;
    case 3: mouse(var::BookRegions); break;
    case 4: mouse(var::StatsRegions); break;
    case 10: mouse(var::PickRegions); break;
    default: break;
    }
}

// ---- Gruppe ----

void Panels::draw_compass() {  // +0x23D0C
    const auto c = static_cast<std::size_t>(screen_.compass);
    screen_.sprite(0x20A2E, 0xDB, 0x51);
    screen_.sprite(0x20A4A + 28 * c, g.i16(0x23D3A + 4 * c), g.i16(0x23D3C + 4 * c));
}

void Panels::compass(int direction, bool draw) {
    screen_.compass = direction;
    if (draw) draw_compass();
}

void Panels::party_frame() {  // +0x23306
    screen_.clear_sheet();
    screen_.clear_panel();
    screen_.backdrop();
    screen_.sprites(0x2333A);
    draw_compass();
    screen_.sprite(s.u16(var::MoveButtons) == 0 ? 0x21112 : 0x210F6);
}

void Panels::fallen_member(int place) {  // +0x233CC
    const std::size_t t = 0x23450 + 24 * static_cast<std::size_t>(place);
    const auto at = [&](std::size_t i) { return static_cast<int>(g.i16(t + 2 * i)); };
    Canvas& c = screen_.back();
    c.fill(at(0), at(1), 0x77, 0x1A, 0);
    c.fill(at(2), at(3), 0x75, 0x18, 0x1A);
    screen_.sprite(0x20CB2, at(4), at(5));
    screen_.sprite(0x20CCE, at(6), at(7));
    const int width = g.i16(0x234B4), height = g.i16(0x234B6);
    c.fill(at(8), at(9), width, height, 0x14);
    c.fill(at(10), at(11), width, height, 0x34);
}

void Panels::fallen_name(int k, int place) {
    fallen_member(place);
    const Point at = region(var::PartyRegions, place + 0x11);
    const std::string name = string_at(character_address(k) + who::Name);
    const int x = at.x + 0x28 - 2 * static_cast<int>(name.size()) + (place == 1 || place == 2 ? 0x2B : -0x58);
    screen_.text(name, x + 1, at.y + 0xE, 0x14);
    screen_.text(name, x, at.y + 0xF, 0x17);
    screen_.fallen[static_cast<std::size_t>(place)] = true;
    screen_.portrait(7, at.x, at.y);
}

void Panels::character_died(int k, bool was_active) {
    const int mode = s.u16(var::ScreenMode), place = s.u16(var::Places + 2 * k);
    if (mode == 1 || mode == 10) {
        if (const int leader = s.u16(var::CursorOwner); leader != 4) screen_.leader(s.u16(var::Places + 2 * leader), true);
        fallen_name(k, place);
        if (mode != 1) return;
        name_plate(k, 2);
        if (!was_active) return;
        name_boxes();
        choose(4);
    } else if (s.u16(var::ShownCharacter) == k || (was_active && mode == 3)) {
        return;  // das ganze Gruppenpaneel folgt
    } else if (mode == 2 || mode == 4) {
        const Point at = region(var::SheetRegions, k + 11);
        screen_.portrait_corner(7, at.x, at.y);
    } else if (mode == 3) {
        name_plate(k, 2);
    }
}

void Panels::name_boxes() {
    screen_.box(0x23642);
    const auto box = [&](int i) { return s16(s.u16(kNameBox + 2 * i)); };
    screen_.back().fill(box(0), box(1), box(2), box(3), box(4));
}

void Panels::damage_number(Point at, int kind, std::uint16_t amount) {
    screen_.text(number_text(0, amount), at.x + 1, at.y + 0x11, kind == 6 ? 0xF : 5);
}

void Panels::face(int k, Point at) {
    const int who = character_address(k);
    if (s.u8(who + who::HurtCount) == 0) return screen_.portrait(k, at.x, at.y);
    const int kind = s.u8(who + who::HurtKind);
    screen_.portrait(kind, at.x, at.y);
    damage_number(at, kind, s.u16(who + who::LastDamage));
}

void Panels::party(bool hands_only, bool show) {
    s.set16(var::PanelKind, 1);
    s.set16(var::ScreenMode, 1);
    if (hands_only) {
        screen_.clear_panel();
        screen_.sprites(0x2333A);
    } else {
        party_frame();
        choose(4);
        if (s.u16(var::CompassLeft) != 0) compass(s.u16(var::Facing), true);
    }
    for (int place = 0; place < 4; ++place) {
        const int k = s.u16(var::Order + 2 * place), who = character_address(k);
        const Point at = region(var::PartyRegions, place + 0x11);
        const std::string name = string_at(who + who::Name);
        const int half = 2 * static_cast<int>(name.size());
        if (health(k) == 0) {
            fallen_name(k, place);
            continue;
        }
        status(k, place);
        if (s.u16(var::CursorOwner) == k) screen_.leader(place, true);
        face(k, at);
        for (int hand = 0; hand < 2; ++hand) {
            const Point h = region(var::PartyRegions, 2 * place + hand + 9);
            const int item = s.u16(who + who::Items + 2 * (3 - hand));
            const bool busy = (s.u8(who + who::BusyMask) & (2 - hand)) != 0;
            if (item != 0) {
                if (busy) hand_item_busy(item, h.x, h.y);
                else hand_item(item, h.x, h.y);
            } else {
                if (hand == 1) screen_.empty_hand(0, h.x, h.y);
                if (busy) screen_.busy(h.x, h.y);
            }
            if (s.u16(var::HoldLeft) != 0) screen_.busy(h.x, h.y);
            if (const std::uint16_t hit = s.u16(who + who::HandBusy + 2 * hand)) {  // eigener Treffer
                screen_.sprite(0x20C96, h.x, h.y);
                screen_.text(number_text(0, hit), h.x + 9, h.y + 9, 5);
            }
        }
        vitals(k, false);
        const Point bar = region(var::PartyRegions, place + 4);
        screen_.text(name, bar.x + 0x1C - half, bar.y + 1, 0x13);
        screen_.fallen[static_cast<std::size_t>(place)] = false;
        screen_.text(number_text(2, s.u8(who + who::Level)), bar.x + 0xF, bar.y + 0x12, 0x17);
        screen_.text(number_text(3, static_cast<std::uint32_t>(s8(s.u8(who + who::Armour)))), bar.x + 0x25, bar.y + 0x12, 0x17);
    }
    if (hands_only) return;
    if (show) {
        screen_.flip(1);
        screen_.copy_sheet_and_panel();
    }
    mouse(var::PartyRegions);
}

void Panels::status(int k, int place) {
    const int who = character_address(k);
    unsigned active = 0;
    for (int i = 0; i < 6; ++i) active |= (s.u8(who + who::ArmourBuffs + i) != 0 ? 1u : 0u) << i;
    if (s.u8(who + who::StatusBuff8F) != 0) active |= 0x40;
    if (s.u8(who + who::Bonus69) != 0) active |= 2;
    // +0x245E2
    const std::size_t at = 0x24650 + 24 * static_cast<std::size_t>(place), off = place == 4 ? 0x210BE : 0x210A2;
    for (std::size_t i = 6; i-- > 0;)
        screen_.sprite(active >> i & 1 ? 0x20FDE + 28 * i : off, g.i16(at + 4 * i), g.i16(at + 4 * i + 2));
    if (active & 0x40) screen_.sprite(0x21086, g.i16(at + 0x14), g.i16(at + 0x16));
}

void Panels::hand_item(int id, int x, int y) {
    if (id == 0) return screen_.item(0, x, y);
    const int at = object_address(id), gfx = s.u16(at);
    switch (s.u8(at + object::Type)) {
    case 5: return screen_.item(gfx, x, y, s.u16(at + object::WordC) - s.u8(at + object::Value));
    case 6: return screen_.key(gfx, x, y);
    case 9: case 0x1B: return screen_.large_item(gfx, x, y);
    case 0xE: return screen_.item(gfx, x, y, s.u8(at + object::Value) - s.u16(at + object::Word10));
    default: return screen_.item(gfx, x, y);
    }
}

void Panels::hand_item_busy(int id, int x, int y) {
    if (id == 0) {
        screen_.empty_hand(0, x, y);
        return screen_.busy(x, y);
    }
    const int gfx = s.u16(object_address(id));
    bool own_picture = false;  // zweites Bild statt des Zeichens "beschaeftigt"
    switch (gfx) {
    case 0x08: case 0x7E: case 0x7F: case 0x80: case 0x81: case 0x82: case 0x83: case 0x84: case 0x85: case 0x87:
    case 0x8A: case 0x91: case 0x92: own_picture = true; break;
    case 0x21: case 0x47: case 0xBB: own_picture = s.u16(var::BossStage) != 0; break;
    default: break;
    }
    if (own_picture) return screen_.item(gfx, x, y, 1);
    hand_item(id, x, y);
    screen_.busy(x, y);
}

void Panels::vitals(int k, bool show) {
    const int who = character_address(k), mode = s.u16(var::ScreenMode);
    if (health(k) <= 0) return;
    const int top = s16(s.u16(who + who::HealthMax));
    // Das Original rechnet mit 16 Bit: Ab 328 Lebenspunkten laeuft es ueber und malt den Balken quer durch den Speicher
    const int percent = top == 0 ? 0 : health(k) * 100 / top;
    const bool shown = s.u16(var::ShownCharacter) == k;
    if (mode == 1 || mode == 10) {
        const Point at = region(var::PartyRegions, s.u16(var::Places + 2 * k) + 4);
        const int height = percent * 21 / 100 + 1;
        screen_.back().fill(at.x - 4, at.y + 1, 2, 0x16, 0);
        screen_.back().fill(at.x - 4, at.y + 0x17 - height, 2, height, 0x1B);
        if (show) {
            screen_.flip();
            screen_.copy_panel();
        }
        s.set8(var::RedrawPanel, 1);
    } else if (mode == 2 && shown && s.u8(var::SheetPage) != 3) {
        // Ueberlaeufe der 16-Bit-Zaehler nach unten
        if (s16(s.u16(who + who::Energy)) > 10000) s.set16(who + who::Energy, 0);
        if (s16(s.u16(who + who::Food)) > 5000) s.set16(who + who::Food, 0);
        if (s16(s.u16(who + who::Water)) > 5000) s.set16(who + who::Water, 0);
        const auto hundredth = [](int v) { return s16(static_cast<std::uint16_t>(static_cast<std::uint32_t>(s16(static_cast<std::uint16_t>(v))) / 100u)); };
        bar(0, percent);
        bar(1, hundredth(s.u16(who + who::Energy)));
        bar(2, hundredth(s.u16(who + who::Food) + s.u16(who + who::Water)));
        if (show) {
            screen_.flip();
            screen_.copy_sheet();
        }
        s.set8(var::RedrawSheet, 1);
    } else if (mode == 4 && shown) {
        character_sheet(!show);
        s.set8(var::RedrawSheet, 1);
    }
}

void Panels::bar(int which, int percent) {  // +0x24142: 40 Zeilen, 8 Punkte breit
    if (percent < 0) return;
    const int filled = s16(static_cast<std::uint16_t>(2 * percent)) / 5;
    for (int row = 0; row < 40; ++row) {
        const std::size_t colors = 39 - row < filled ? 0x241A0u + 8u * static_cast<std::size_t>(which) : 0x241B6u;
        for (std::size_t p = 0; p < 6; ++p)
            screen_.back().byte(p, static_cast<std::size_t>(0xB14 + which + 40 * row), g.u8(colors + p));
    }
}

// ---- Feld rechts: gewaehlte Figur und ihre Zauber ----

void Panels::label(const std::string& text, int x, int y) {
    screen_.text(text, x + 1, y, 0x15);
    screen_.text(text, x + 2, y, 0x15);
    screen_.text(text, x, y + 1, 0x17);
}

void Panels::spell_name(int spell, int line) {
    const Point at = region(kChoiceRegions, line + 3);
    label(pointed_text(var::SpellBook + 8 * spell), at.x, at.y);
}

void Panels::name_plate(int k, int look) {  // +0x23504
    if (k > 0) screen_.sprite(0x23530 + 28 * static_cast<std::size_t>(3 * (k - 1) + look));
}

void Panels::choose(int k) {
    for (int i = 1; i < 4; ++i) name_plate(i, health(i) > 0 ? 0 : 2);
    if (k == 0 || (k == 4 && s.u16(var::ActiveCharacter) == 0)) return;
    if (k != 4) {
        name_boxes();
        s.set16(var::ActiveCharacter, static_cast<std::uint16_t>(k));
    }
    const int active = s.u16(var::ActiveCharacter), who = character_address(active);
    name_plate(active, 1);
    label(string_at(who + who::Name), 0xDE, 0xE);
    for (int i = 0; i < 5; ++i) {
        const int spell = s.u8(who + who::Prepared + i);
        if (spell == kNoSpell) continue;
        spell_name(spell, i);
    }
    if (s.u16(var::ScreenMode) == 3) {
        face(active, {s16(s.u16(kBookPortrait)), s16(s.u16(kBookPortrait + 2))});
        status(active, 4);
        screen_.book_tabs(s.u8(who + who::BookPage));
    }
    if (k == 4) return;
    screen_.flip();
    screen_.copy_sheet();
}

// ---- Inventar ----

void Panels::figure_buttons(int k) {  // +0x2422E
    screen_.sprites(0x24258);
    screen_.sprite(0x20C7A, g.i16(0x24250 + 2 * static_cast<std::size_t>(k)), 0x78);
}

void Panels::figure(int k, int group) {
    const auto n = static_cast<std::size_t>(k), i = static_cast<std::size_t>(group);
    screen_.sprite(0x20BD2 + 28 * n, 0xD5, 0x3E);
    screen_.portrait(k, 0xD6, 5);
    screen_.sprite(0x20B62);
    if (k == 0)  // der Kaempfer hat kein Zauberbuch
        for (const int x : {0xD4, 0xE4, 0xEC}) screen_.back().checker(x, 0x5D, 0x19, 0x36);
    figure_buttons(k);
    // +0x24340: leere Plaetze der Gruppe
    screen_.sprite(0x20B7E + 28 * i);
    std::size_t list = group == 2 ? 0x243FA : 0x243D6;
    for (; g.i16(list) >= 0; list += 6) screen_.symbol(g.u16(list), g.i16(list + 2), g.i16(list + 4));
    screen_.armour(g.u16(list + 2));
    if (group == 0) return;
    screen_.sprite(0x209BE, 0xFD, 0x59);
    screen_.busy(0xFE, 0x5C);
}

void Panels::weight(int used) {  // +0x24272: freie von 16 Plaetzen, die uebrigen durchgestrichen
    screen_.sprites(0x242DE);
    for (int i = 0; i < 16 - used; ++i) {
        const std::size_t at = 0x2429E + 4 * static_cast<std::size_t>(i);
        screen_.busy(g.i16(at), g.i16(at + 2));
    }
}

void Panels::portrait_corners() {
    for (int k = 0; k < 4; ++k) {
        const Point at = region(var::SheetRegions, 11 + k);
        screen_.portrait_corner(health(k) > 0 ? k : 7, at.x, at.y);
    }
}

void Panels::inventory(bool part, int pick) {
    const int k = s.u16(var::ShownCharacter), who = character_address(k), group = s.u8(who + who::Group);
    if (s.u16(var::ScreenMode) == 2 && !part) {  // +0x24070
        figure(k, group);
        screen_.sprites(0x24020);
    } else {
        s.set16(var::PanelKind, 2);
        s.set16(var::ScreenMode, 2);
        screen_.clear_sheet();
        if (!part) {
            screen_.clear_panel();
            screen_.boxes(0x23FCE);
        }
        screen_.sprites(0x23FEE);
        if (!part) screen_.sprites(0x24020);
        screen_.boxes(0x23FAE);
        figure(k, group);
        if (!part) weight(0);
        portrait_corners();
    }
    if (s.u8(who + who::HurtCount) != 0) {
        const Point at = region(var::SheetRegions, 9);
        face(k, {at.x + 1, at.y + 1});
    }
    vitals(k, false);
    const int items = who + who::Items + 12 * group;
    for (int i = 0; i < 5; ++i) {
        const int item = s.u16(items + 2 * i);
        const Point at = region(var::SheetRegions, 2 + i);
        if (group == 1 && (i == 2 || i == 3)) {  // Paar in zwei Bildern, zaehlt als ein Gegenstand
            if (item == 0 && i == 2) continue;
            const int pair = s.u16(items + 4);
            if (pair != 0) screen_.item(s.u16(object_address(pair)), at.x, at.y, 4 - i);
        } else if (item == 0) {
            if (group != 0 || i != 2) continue;
            screen_.empty_hand(0, at.x, at.y);
            if (s.u8(who + who::BusyMask) & 2) screen_.busy(at.x, at.y);
        } else if (group == 0 && (i == 2 || i == 3) && (s.u8(who + who::BusyMask) & (i - 1))) {
            hand_item_busy(item, at.x, at.y);
        } else {
            hand_item(item, at.x, at.y);
        }
    }
    if (const int worn = s.u16(items + 10)) {
        const int gfx = s.u16(object_address(worn));
        if (group == 2) ring(gfx);
        else screen_.worn(gfx);
    }
    if (part) return;
    pouches(pick != 0);
    screen_.flip(2);
    screen_.copy_sheet_and_panel();
    mouse(var::SheetRegions);
}

void Panels::pouches(bool pick) {
    const int who = character_address(s.u16(var::ShownCharacter));
    int open = s.u8(who + who::OpenPouch);
    for (int i = 0; i < 5; ++i) {
        const int item = s.u16(who + who::Pouches + 2 * i);
        const Point at = region(var::SheetRegions, 15 + i);
        if (open == kNoPouch && item != 0 && pick) s.set8(who + who::OpenPouch, static_cast<std::uint8_t>(open = i));
        screen_.back().fill(at.x - 1, at.y - 1, i == 4 ? 0x38 : 0x1A, 0x1A, open == i ? 0x1A : 0);
        if (i == 4) {
            screen_.trunk(item != 0);
        } else if (item != 0) {
            screen_.item(s.u16(object_address(item)), at.x, at.y, open == i);
        } else {
            screen_.empty_hand(i + 1, at.x, at.y);
        }
    }
    pouch_content();
}

void Panels::pouch_content() {
    const int who = character_address(s.u16(var::ShownCharacter)), open = s.u8(who + who::OpenPouch);
    const int pouch = open == kNoPouch ? 0 : s.u16(who + who::Pouches + 2 * open);
    if (pouch == 0) {
        weight(0);
        s.set8(who + who::OpenPouch, kNoPouch);
        return;
    }
    weight(2 * s16(s.u16(object_address(pouch) + object::Word10)));
    for (int item = s.u16(object_address(pouch) + object::WordC); item != 0; item = s.u16(object_address(item) + object::Next)) {
        const Point at = region(var::SheetRegions, 20 + s.u8(object_address(item) + object::Slot));
        hand_item(item, at.x, at.y);
    }
}

// ---- Zauberbuch ----

void Panels::book_page() {
    const int who = character_address(s.u16(var::ActiveCharacter)), page = s.u8(who + who::BookPage);
    const int entry = var::SpellPages + 6 * s.u8(who + who::Page);
    // +0x246C8: linke Seiten sind das gespiegelte Bild der rechten
    screen_.back().copy(0xB4, 0, 0x1680, 40, 56, page % 2 == 0);
    screen_.sprite(0x20AD6 + 28 * static_cast<std::size_t>(page - 1));
    screen_.book_tabs(page);
    const int level = s.u8(character_address(s.u16(var::ShownCharacter)) + who::Level);
    if (s.u8(entry + 1) != 0) {
        int y = 0x9F;
        for (int spell = s.u16(entry + 2); spell != kNoSpell; y += 10) {
            const int at = var::SpellBook + 8 * spell;
            std::string name = pointed_text(at);
            if (level < s.u8(at + 6) || s.u16(at + 4) != 0)  // noch nicht zu lesen: Geheimschrift
                for (char& c : name) c = static_cast<char>((static_cast<signed char>(c) + s8(static_cast<std::uint8_t>(spell))) % 26 + 0x21);
            screen_.big_text(name, 0x4D, y);
            spell = s.u8(at + 7);
        }
    }
    s.set16(kPageCorner, page % 2 != 0 ? 0x110 : 0xD);
}

void Panels::book(bool hidden, bool copy) {
    const std::uint16_t k = s.u16(var::ShownCharacter);
    if (k != 0) {  // +0x24560
        screen_.book_colors = k;
        screen_.clear_sheet();
        screen_.clear_panel();
        screen_.backdrop();
        screen_.boxes(0x2459A);
    }
    s.set16(var::ScreenMode, 3);
    s.set16(var::ActiveCharacter, k);
    choose(4);
    book_page();
    if (!hidden) screen_.flip(3);
    if (copy) screen_.copy_sheet_and_panel();
    mouse(var::BookRegions);
}

// ---- Charakterbogen ----

void Panels::shadowed(const std::string& text, int x, int y, int color) {
    screen_.text(text, x, y, 0x36);
    screen_.text(text, x - 1, y + 1, color);
}

void Panels::character_sheet(bool part) {
    const int k = s.u16(var::ShownCharacter), who = character_address(k);
    // +0x23ECE
    screen_.clear_sheet();
    screen_.sprite(0x209DA, 0xD5, 2);
    screen_.sprites(0x24258);
    screen_.stone(0x20);

    constexpr struct { std::size_t text; int x, y; } kLabels[] = {
        {0x1D7E3, 0xDC, 0x25}, {0x1D7EF, 0xDC, 0x2C}, {0x1D7FB, 0xDC, 0x33}, {0x1A8D2, 0xE0, 0x3B}, {0x1C7BC, 0xE0, 0x42},
        {0x1C4A3, 0xE0, 0x49}, {0x1C37A, 0xE0, 0x50}, {0x1CC43, 0xE0, 0x57}, {0x1D807, 0xF5, 0x5F}};
    for (const auto& l : kLabels) shadowed(code_text(l.text), l.x, l.y, 0x18);
    if (s.u8(who + who::Poison) != 0) shadowed(code_text(0x1D814), 0xDC, 0x66, 6);
    if (s.u8(who + who::Disease) != 0) shadowed(code_text(0x1D81D), 0x117, 0x66, 5);
    if (s16(s.u16(who + who::Energy)) < 1000) shadowed(code_text(0x1D826), 0x100, 0x6D, 2);
    if (s16(s.u16(who + who::Food)) < 2000) shadowed(code_text(0x1D82C), 0x11B, 0x6D, 0xD);
    if (s16(s.u16(who + who::Water)) < 2000) shadowed(code_text(0x1D833), 0xDD, 0x6D, 9);

    shadowed(pointed_text(kClassNames + 4 * s.u16(who + who::Class)), 0x10E, 0x25, 0x18);
    const auto number = [](int v) { return number_text(0, static_cast<std::uint32_t>(v)); };
    shadowed(number(health(k)) + "/" + number(s16(s.u16(who + who::HealthMax))), 0x10E, 0x33, 0x18);
    shadowed(number_text(0, s.u32(who + who::Experience)), 0x10E, 0x2C, 0x18);
    for (int i = 0; i < 5; ++i) {
        const int now = s8(s.u8(who + who::Stats + i)), usual = s8(s.u8(who + who::Strength + i));
        // Das Original zeigt auch eine 0 als 25
        const std::string text = now > 0 && now <= 25 ? number_text(3, static_cast<std::uint32_t>(now)) : code_text(now < 0 ? 0x1D83B : 0x1D83F);
        shadowed(text, 0x11A, 0x3B + 7 * i, now < usual ? 2 : now > usual ? 0xA : 0x18);
    }
    const Point at = region(var::SheetRegions, 9);
    face(k, {at.x + 1, at.y + 1});
    const std::string name = string_at(who + who::Name);
    screen_.text(name, 0x107, 0xD, 0x15);
    screen_.text(name, 0x106, 0xD, 0x15);
    screen_.text(name, 0x105, 0xE, 0x18);
    portrait_corners();
    figure_buttons(k);
    if (part) return;
    if (s.u16(var::ScreenMode) == 4) pouches(true);
    else s.set16(var::ScreenMode, 4);
    screen_.flip();
    screen_.copy_sheet_and_panel();
    mouse(var::StatsRegions);
}

// ---- Bedienung ----

void Panels::ring(int gfx) {
    screen_.box(0x20746);
    screen_.symbol(static_cast<std::size_t>(screen_.symbol_of(gfx)), 0xFE, 0x23);
}

void Panels::clear_view() { screen_.back().fill(0, 0, kViewWidth, kViewHeight, 0); }

void Panels::buttons() {
    screen_.backdrop();
    draw_compass();
    screen_.sprite(s.u16(var::MoveButtons) == 0 ? 0x21112 : 0x210F6);
}

void Panels::slide_buttons(bool camp) {
    constexpr std::size_t kHeights = 0x23E76;  // Weg der Klappe hinab, 0, wieder hinauf, 0
    constexpr int kSwitch = 0x6A;              // ab hier ist nur noch ein Rest der Knoepfe zu sehen
    const auto c = 28 * static_cast<std::size_t>(screen_.compass);
    const int lift = screen_.compass == 4 ? 0 : 3;
    std::size_t next = kHeights, follow = kHeights - 2;  // der Kompass folgt zwei Bilder spaeter
    int compass_y = 0;
    for (const bool camp_buttons : {!camp, camp}) {
        for (; g.u8(next) != 0; ++next) {
            screen_.back().copy(0xB4, 0x3480 + 81 * 14, 81 * 40 + 26, 14, 60, false, 141);
            const bool low = g.u8(next) >= kSwitch;
            screen_.sprite(camp_buttons ? (low ? 0x2112E : 0x210F6) : (low ? 0x21146 : 0x21112));
            screen_.sprite(0x20A2E, 0xDB, g.u8(next));
            if (g.u8(follow) == 0) ++follow;
            compass_y = g.u8(follow++) + lift;
            screen_.sprite(0x20A4A + c, 0x100, compass_y);
            screen_.flip();
            screen_.pause();
        }
        ++next;
    }
    screen_.copy_sheet();
    screen_.sprite(0x20A2E, 0xDB, g.u8(next - 2));
    screen_.sprite(0x20A4A + c, 0x100, compass_y - 1);
    screen_.flip();
    screen_.copy_sheet();
}

void Panels::pick_frame() {
    screen_.tablet();
    const auto box = [&](int i) { return s16(s.u16(kPickBox + 2 * i)); };
    screen_.back().fill(box(0), box(1), box(2), box(3), box(4));
    for (int place = 0; place < 4; ++place) {
        const Point at = region(var::PickRegions, place);
        const int shown = s.u16(var::PickPlaces + 2 * place);
        screen_.back().fill(at.x - 1, at.y - 1, 0x21, 0x1A, 0x16);
        if (shown < 0x8000) {
            screen_.portrait(shown, at.x, at.y);
        } else if (shown != 0x8000) {
            screen_.back().fill(at.x - 1, at.y - 1, 0x21, 0x1A, 0);
            hand_item(shown & 0x7FFF, at.x + 3, at.y);
        }
        if ((s.u8(var::RestingPlaces + place) & 2) == 0) {
            screen_.busy(at.x, at.y);
            screen_.busy(at.x + 6, at.y);
        }
    }
    constexpr int kWhom = -0x7170;
    const std::size_t line = s.u32(var::PickText) - kCodeBase;
    int y = g.u8(line) != 0 ? 0x10 : g.u8(line + 1) != 0 ? 0xD : 9;
    // Das Original kopiert den Zweck in die dritte Zeile des Textes
    const bool spell = s.u32(var::PickText) == s.u32(kWhom);
    y = engraved(static_cast<std::uint32_t>(line), spell ? 2 : 3, y);
    if (spell) engraved(static_cast<std::uint32_t>(purpose), 1, y);
}

int Panels::engraved(std::uint32_t line, int lines, int y) {
    for (int i = 0; i < lines; ++i, y += 7) {
        const std::string text = code_text(line);
        const int x = 0x109 - 2 * static_cast<int>(text.size());
        screen_.text(text, x + 1, y - 1, 0x15);
        screen_.text(text, x + 2, y - 1, 0x15);
        screen_.text(text, x, y, 0x18);
        line += static_cast<std::uint32_t>(text.size() + 1);
    }
    return y;
}

void Panels::parchment() {
    constexpr int kRows = 0x54;
    const auto line = g.buffer(0xB4).subspan(0x6DEC, 6 * 14);  // eine Zeile fuer das ganze Blatt
    for (std::size_t row = 0; row < kRows; ++row)
        for (std::size_t plane = 0; plane < 6; ++plane)
            for (std::size_t i = 0; i < 14; ++i) screen_.back().byte(plane, 0x4A2 + 40 * row + i, line[plane * 14 + i]);
}

void Panels::written(const std::string& text, int y) { screen_.text(text, 0x109 - 2 * static_cast<int>(text.size()), y, 0x21); }

void Panels::scroll(int entry) {
    parchment();
    const int lines = s.u16(entry);
    std::uint32_t line = s.u32(entry + 2) - kCodeBase;
    int y = 0x46 - (3 * lines + lines / 2);
    for (int i = 0; i < lines; ++i, y += 7) {
        const std::string text = code_text(line);
        written(text, y);
        line += static_cast<std::uint32_t>(text.size() + 1);
    }
    unroll_parchment();
}

void Panels::unroll_parchment() {
    constexpr int kTop = 0x1D, kEnd = 0x4D + 6;
    constexpr std::size_t kRoll = 0x20D22, kOpenRoll = 0x24F4E - 0x1D9E6, kSteps = 0x244E4, kLastSteps = 0x244F9;
    // Die fertige Seite kommt Stueck fuer Stueck zurueck, unten davon liegt die Rolle.
    const Canvas whole = screen_.back();
    screen_.back().piece(kOpenRoll);
    screen_.sprite(kRoll, 0xD0, kTop);
    screen_.flip();
    screen_.copy_sheet();
    std::size_t at = kSteps;
    for (int bottom = kTop, last = 0; g.u8(at) != 0;) {
        bottom += g.u8(at++);
        if (bottom >= kEnd && last == 0) at = kLastSteps, last = 1;
        screen_.back().copy_from(whole, 26, kTop, 14, static_cast<std::size_t>(bottom - kTop));
        screen_.sprite(kRoll, 0xD0, bottom);
        screen_.flip();
        screen_.pause();
    }
    screen_.copy_sheet();
}

void Panels::turn_book() {
    s.set16(var::Idle, 0);
    screen_.turn_book();
}

void Panels::bubbles(bool on) {
    Screen::Bubble& b = screen_.bubble;
    b.on = on, b.wait = 60, b.y = -1;
    b.x = s.random.below8(0x90) + 0x20;
}

bool Panels::next_frame() {
    if (Screen::Bubble& b = screen_.bubble; b.wait > 0) {
        --b.wait;
        if (b.wait == 0) b.y = 0x84;
    } else if (b.on && --b.y < 0) {  // oben angekommen: spaeter die naechste
        b.x = s.random.below8(0x90) + 0x20;
        b.wait = s.random.below8(0x23) + 0x14;
    } else if (b.on) {
        b.phase = b.phase == 0 ? 23 : b.phase - 1;
        b.x += static_cast<std::int8_t>(g.u8(0x1EEA0 + static_cast<std::size_t>(b.phase)));
    }
    // Solange das Buch auf- oder zuklappt, nimmt das Original dort keine Klicks an (+0x1EA66, +0x1EB00)
    const bool moving = screen_.book_moves(), turned = screen_.next_frame();
    if (screen_.color_mode == 3 && (moving || screen_.book_moves())) s.set16(var::Idle, screen_.book_moves() ? 0 : 1);
    return turned;
}

void Panels::set_cursor(int gfx, int step, bool key) {
    cursor_.clear();
    if (gfx == 0) return;
    // +0x27E54: aus den 64 Bildfarben werden 15 Farben der Sprites
    constexpr std::size_t kSpriteColors = 0x27F1E, kSize = 0x1B0;
    constexpr int kKeySymbol = 0x26;
    const auto number = static_cast<std::uint16_t>(key ? kKeySymbol : screen_.symbol_of(gfx) + step);
    std::vector<std::uint8_t> image(kSize);
    std::ranges::copy(g.buffer(0xD4).subspan(number * kSize, kSize), image.begin());
    if (key) {
        const auto head = g.buffer(0xB4).subspan(0x7CA0 + static_cast<std::size_t>(gfx - 0xC8) * 0x54, 0x54);
        for (std::size_t p = 0; p < 6; ++p)
            for (std::size_t row = 0; row < 14; ++row) image[p * 72 + (5 + row) * 3 + 1] = head[p * 14 + row];
    }
    cursor_.resize(24 * 24);
    for (std::size_t i = 0; i < cursor_.size(); ++i) {
        std::size_t color = 0;
        for (std::size_t p = 0; p < 6; ++p) color |= static_cast<std::size_t>(image[p * 72 + i / 8] >> (7 - i % 8) & 1) << p;
        const std::uint8_t sprite = g.u8(kSpriteColors + color);
        cursor_[i] = sprite == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(16 + sprite);
    }
}

std::vector<std::uint8_t> mouse_arrow(const Graphics& g) {  // +0x1E8C6: zwei gekoppelte Sprites
    const auto image = g.buffer(0xB4).subspan(0x7110, 0xA8);
    std::vector<std::uint8_t> out(16 * 18);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const std::size_t row = i / 16, byte = i % 16 / 8;
        int color = 0;
        for (std::size_t p = 0; p < 4; ++p) color |= (image[(p / 2) * 0x60 + 4 * row + 2 * (p % 2) + byte] >> (7 - i % 8) & 1) << p;
        out[i] = color == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(16 + color);
    }
    return out;
}

}  // namespace bc
