#include "core/controls.h"

#include <stdexcept>

#include "core/characters.h"
#include "core/combat.h"
#include "core/items.h"
#include "core/objects.h"
#include "core/party.h"
#include "core/tick.h"

namespace bc {
namespace {
constexpr int kNoPouch = 0xFF, kNoSpell = 0xFF;
constexpr std::uint16_t kKeyPause = 10, kLongKeyPause = 30, kArrowTime = 12;  // Bilder
constexpr int kQueue = 10;
constexpr int kClassMage = 2;        // seine Zauber haengen an Stats+2, die der anderen an Stats+1
constexpr int kButtonsLink = -0x74C0, kArrowButtons = -0x76B4, kCampButtons = -0x76DE;  // Mausbereiche
constexpr int kStatPercent = -0x7CDC;
enum Mode { Party = 1, Inventory = 2, Book = 3, Sheet = 4, Pick = 10 };

int s8(std::uint8_t v) { return static_cast<std::int8_t>(v); }
}  // namespace

void Controls::next() {
    const Input in = input_.wait();
    int kind = in.kind, code = in.code;
    if (kind == Input::Left || kind == Input::Right) {
        code = panels_.area(in.x, in.y, kind == Input::Right);
        if (code == kNoArea) kind = kind == Input::Left ? 0x20 : static_cast<int>(Input::RightOutside), code = 0;
    }
    s.set16(var::EventKind, static_cast<std::uint16_t>(kind));
    s.set16(var::EventData, static_cast<std::uint16_t>(code));
    s.set16(var::EventX, static_cast<std::uint16_t>(in.x));
    s.set16(var::EventY, static_cast<std::uint16_t>(in.y));
}

void Controls::frame() {
    for (std::size_t i = 0; i < timers.size(); ++i)
        if (timers[i] > 0 && --timers[i] == 0) expired[i] = true;
}

void Controls::run() {
    while (s.u16(var::Finished) == 0) {
        next();
        dispatch();
    }
}

void Controls::dispatch() {
    const int kind = s.u16(var::EventKind), data = event(var::EventData), mode = s.u16(var::ScreenMode);
    const bool holding = s.u16(var::HoldLeft) != 0;  // gelaehmt
    if (s.u8(var::SheetPage) != 0 && kind != Input::Tick && kind != Input::Timer) return close_dialog();
    switch (kind) {
    case Input::Tick: run_tick(w); break;
    case Input::Left: case Input::Right:
        if (holding && !(mode == Party && (data == 8 || data == 9 || data == 0x5B))) break;
        if (mode == Party) party_click(data);
        else if (mode == Inventory) inventory_click(data);
        else if (mode == Book) book_click(data);
        else if (mode == Sheet) sheet_click(data);
        break;
    case Input::Key:
        if (!holding || data == key::Escape) press(1);
        break;
    case Input::RightOutside:
        if (holding && mode != Party) show_party();
        else switch_screen();
        break;
    case Input::BookTurned:
        if (mode != Book) break;
        panels_.book_page();
        panels_.mouse(var::BookRegions);
        screen_.flip();
        screen_.copy_panel();
        if (const int k = s.u16(var::ActiveCharacter); k != 0) {  // +0x247E2: neue Farben, Seite faehrt hoch
            screen_.book_colors = k;
            screen_.book_closing = false;
            screen_.book_frame = 0;
        }
        break;
    case Input::Timer:
        if (data == 1) {
            press_queued();
        } else if (data == 2 && mode == Party && s.u16(var::MoveButtons) == 0 && s.u8(var::SheetPage) == 0) {
            for (int page = 0; page < 2; ++page) {
                screen_.arrow(-1);
                if (page == 0) screen_.flip();
            }
        }
        break;
    default: break;
    }
}

void Controls::switch_screen() {
    const int mode = s.u16(var::ScreenMode);
    if (mode == Inventory) return show_party();
    if (panels_.health(shown()) < 1) {
        s.set16(var::ShownCharacter, 4);
        for (int k = 0; k < 4 && shown() == 4; ++k)
            if (panels_.health(k) > 0) s.set16(var::ShownCharacter, static_cast<std::uint16_t>(k));
    }
    if (mode == Party || s.u16(var::PanelKind) == 2) show_inventory();
    else if (s.u16(var::PanelKind) == 1) show_party();
}

void Controls::close_dialog() {
    const int page = s.u8(var::SheetPage);
    s.set8(var::SheetPage, 0);
    if (page == 1) {
        panels_.buttons();
        panels_.choose(4);
        screen_.unroll();
    } else if (page == 2) {
        s.set8(var::PanelChanged, 1);
    } else {
        panels_.inventory(true, 0);
        screen_.unroll();
    }
}

// ---- Tasten ----

void Controls::press(int finish) {
    const int head = s.u16(var::KeysHead);
    if (timers[1] == 0 && s.u16(var::KeysTail) == head) {
        timers[1] = kKeyPause;
        act_on_key(finish);
        if (s.u16(var::SpinObject) == 0) return;
        w.sound(0);
        timers[1] = kLongKeyPause;
    } else if (s.u16(var::SpinObject) == 0) {
        const int next = (head + 1) % kQueue;
        if (next == s.u16(var::KeysTail)) return;
        s.set8(var::KeyCodes + head, s.u8(var::EventData + 1));
        s.set16(var::KeyEnds + 2 * head, static_cast<std::uint16_t>(finish));
        s.set16(var::KeysHead, static_cast<std::uint16_t>(next));
    }
}

void Controls::press_queued() {
    const int tail = s.u16(var::KeysTail);
    if (tail == s.u16(var::KeysHead)) return;
    s.set16(var::KeysTail, static_cast<std::uint16_t>((tail + 1) % kQueue));
    s.set16(var::EventData, static_cast<std::uint16_t>(s8(s.u8(var::KeyCodes + tail))));
    timers[1] = kKeyPause;
    act_on_key(s.u16(var::KeyEnds + 2 * s.u16(var::KeysHead)));  // so im Original: nicht der Wert zu dieser Taste
    if (s.u16(var::SpinObject) == 0) return;
    s.set16(var::KeysHead, 0);
    s.set16(var::KeysTail, 0);
    w.sound(0);
    timers[1] = kLongKeyPause;
}

void Controls::show_arrow(int which) {
    if (s.u16(var::ScreenMode) != Party || s.u16(var::MoveButtons) != 0 || s.u8(var::SheetPage) != 0) return;
    screen_.arrow(which);
    screen_.flip();
    screen_.arrow(which);
    timers[2] = kArrowTime;
}

void Controls::act_on_key(int finish) {
    const int code = event(var::EventData);
    constexpr struct { int arrow; Direction direction; } kSteps[] = {
        {2, Direction::Backward}, {0, Direction::Forward}, {3, Direction::Left}, {1, Direction::Right}};
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (s8(keys[i]) != code) continue;
        if (i < 4) {
            show_arrow(kSteps[i].arrow);
            move_party(w, kSteps[i].direction);
        } else {
            show_arrow(static_cast<int>(i));
            turn_party(w, i == 4 ? 3 : 1);
        }
        return;
    }
    if (code == key::Escape) {
        s.set16(var::Finished, static_cast<std::uint16_t>(finish));
    } else if (code >= key::F1 && code <= key::F5 && s.u8(var::SheetPage) == 0 && s.u16(var::ScreenMode) != Pick) {
        const int k = code - key::F1;
        if (k == 4) {
            if (s.u16(var::WizardSight) != 0) wizard_map();
        } else if (panels_.health(k) > 0 && (s.u16(var::ScreenMode) != Inventory || k != shown())) {
            s.set16(var::ShownCharacter, static_cast<std::uint16_t>(k));
            show_inventory();
        }
    }
}

// ---- Gruppe ----

void Controls::view_click(int area) {
    if (area == area::Plaque) read_plaque(false);
    else if (area == area::Riddle) answer_riddle();
    else click_view(w, area, event(var::EventX));
}

void Controls::party_click(int area) {
    const auto place_of = [&](int first) { return area - first; };
    const auto at_place = [&](int place) { return static_cast<int>(s.u16(var::Order + 2 * place)); };
    if (area >= 1 && area <= 6) {
        s.set16(var::EventData, static_cast<std::uint16_t>(s8(keys[static_cast<std::size_t>(area - 1)])));
        press(0);
    } else if (area == 8 || area == 9) {
        const bool camp = area == 8;
        panels_.slide_buttons(camp);
        // Verkettung der Mausbereiche: hinter den gemeinsamen folgen Lager oder Pfeile
        s.set32(kButtonsLink, kVariablesBase + static_cast<std::uint32_t>(GameState::kA4 + (camp ? kCampButtons : kArrowButtons)));
        panels_.mouse(var::PartyRegions);
        input_.flush();
        s.set16(var::MoveButtons, camp ? 1 : 0);
    } else if (area >= 0x0A && area <= 0x0D) {
        if (panels_.health(at_place(place_of(0x0A))) > 0) swap_places();
    } else if (area == 0x0E) {
        if (s.u16(var::ActiveCharacter) == 0) return;
        s.set16(var::ShownCharacter, s.u16(var::ActiveCharacter));
        panels_.book(false, true);
        input_.flush();
    } else if (area >= 0x0F && area <= 0x12) {
        lead(place_of(0x0F));
    } else if (area == 0x14 || area == 0x15 || area == 0x1E || area == 0x1F || area == 0x28 || area == 0x29 || area == 0x32 || area == 0x33) {
        swap_worn(at_place(area / 10 - 2), 0, 3 - (area & 1));
    } else if (area >= 0x3C && area <= 0x3F) {
        attack(w, choices(), place_of(0x3C), [&](std::uint16_t item) { return use_wand(item); });
    } else if (area >= 0x41 && area <= 0x44) {
        const int k = at_place(place_of(0x41));
        const auto across = static_cast<std::uint16_t>(event(var::EventX) - panels_.region(var::PartyRegions, area - 0x2C).x);
        if (panels_.health(k) > 0) tell_status(k, across / 9 + 1);
    } else if (area >= 0x47 && area <= 0x49) {
        if (panels_.health(place_of(0x46)) >= 1) panels_.choose(place_of(0x46));
    } else if (area >= 0x4B && area <= 0x4E) {
        const int k = at_place(place_of(0x4B));
        if (panels_.health(k) <= 0) return;
        s.set16(var::ShownCharacter, static_cast<std::uint16_t>(k));
        show_inventory();
    } else if (area >= 0x50 && area <= 0x54) {
        cast(place_of(0x50));
    } else if (area == 0x5A) {
        rest();
    } else if (area == 0x5B) {
        s.set16(var::Finished, 1);
    } else {
        view_click(area);
    }
}

void Controls::lead(int place) {
    const int k = s.u16(var::Order + 2 * place);
    if (panels_.health(k) <= 0) return;
    screen_.leader(s.u16(var::Places + 2 * s.u16(var::CursorOwner)), false);
    screen_.leader(place, true);
    s.set16(var::CursorOwner, static_cast<std::uint16_t>(k));
    screen_.flip();
    screen_.copy_panel();
}

void Controls::tell_status(int k, int number) {
    const int who = character_address(k);
    const auto active = [&](int at) { return s.u8(who + at) != 0; };
    const bool on = number == 6 ? active(who::ArmourBuffs + 5) || active(who::StatusBuff8F)
                  : number == 2 ? active(who::ArmourBuffs + 1) || active(who::Bonus69)
                                : active(who::ArmourBuffs + number - 1);
    if (!on) return;
    constexpr int kTexts[6] = {0x1A89E, 0x1D59F, 0x1D5AC, 0, 0x1CD99, 0x1D5C9};
    constexpr int kGazeProtection = 0x1D5B9;
    if (number == 4) wizard_map();
    else if (number == 6 && !active(who::StatusBuff8F)) w.call(Open::Announce, {kGazeProtection});
    else if (number >= 1 && number <= 6) w.call(Open::Announce, {kTexts[number - 1]});
}

// ---- Inventar und Charakterbogen ----

void Controls::inventory_click(int area) {
    const int who = character_address(shown());
    const bool busy = s.u8(who + who::BusyMask) != 0;
    if (area >= 0 && area <= 3) {
        if (panels_.health(area) <= 0 || shown() == area) return;
        s.set16(var::ShownCharacter, static_cast<std::uint16_t>(area));
        show_inventory();
    } else if (area == 5) {
        if (shown() != 0) take_page_or_open_book();
    } else if (area == 6) {
        const auto group = static_cast<std::uint8_t>((s.u8(who + who::Group) + 1) % 3);
        for (int k = 0; k < 4; ++k) s.set8(character_address(k) + who::Group, group);
        panels_.inventory(false, 0);
    } else if (area == 7) {
        panels_.character_sheet(false);
    } else if (area >= 0x0A && area <= 0x0F) {
        swap_worn(shown(), s.u8(who + who::Group), area - 0x0A);
    } else if (area == 0x10) {
        use_eye();
    } else if (area == 0x11) {
        eat();
    } else if (area >= 0x14 && area <= 0x18) {
        if (!busy) click_pouch(area - 0x14);
    } else if (area >= 0x1E && area <= 0x2D) {
        if (!busy && s.u8(who + who::OpenPouch) != kNoPouch) click_slot(area - 0x1E);
    } else {
        view_click(area);
    }
}

void Controls::sheet_click(int area) {
    const int who = character_address(shown());
    if (area >= 0 && area <= 3) {
        if (panels_.health(area) <= 0 || shown() == area) return;
        s.set16(var::ShownCharacter, static_cast<std::uint16_t>(area));
        panels_.character_sheet(false);
    } else if (area == 0x0A) {
        panels_.inventory(false, 0);
    } else if (area == 0x11) {
        eat();
    } else if (area >= 0x14 && area <= 0x18) {
        if (s.u8(who + who::BusyMask) == 0) click_pouch(area - 0x14);
    } else if (area >= 0x1E && area <= 0x2D) {
        if (s.u8(who + who::OpenPouch) != kNoPouch) click_slot(area - 0x1E);
    } else {
        view_click(area);
    }
}

// ---- Zauberbuch ----

void Controls::book_click(int area) {
    const int active = s.u16(var::ActiveCharacter), who = character_address(active);
    const bool idle = s.u16(var::Idle) != 0;
    const auto open_for = [&](int k) {
        s.set16(var::ActiveCharacter, static_cast<std::uint16_t>(k));
        s.set16(var::ShownCharacter, static_cast<std::uint16_t>(k));
        panels_.choose(k);
        panels_.turn_book();
    };
    if (area >= 0 && area <= 3) {
        if (idle) prepare_spell(area);
    } else if (area == 0x0A) {
        if (!idle) return;
        int k = active, tries = 0;
        do {
            k = (k + 1) & 3;
            if (++tries > 8) throw std::runtime_error("Zauberbuch ohne lebende Figur");  // das Original haengt hier
        } while (k == 0 || panels_.health(k) < 1);
        open_for(k);
    } else if (area == 0x14) {
        if (!idle) return;
        int page = s.u16(var::SpellPages + 6 * s.u8(who + who::Page) + 4), number = s.u8(who + who::BookPage) + 1;
        if (page == 0xFF) page = s.u8(who + who::FirstPage), number = 1;
        turn_page(page, number);
    } else if (area >= 0x1F && area <= 0x23) {
        const int number = area - 0x1E;
        if (s.u8(who + who::BookPage) == number) return;
        int page = s.u8(who + who::FirstPage);
        for (int i = 1; i < number; ++i) page = s.u16(var::SpellPages + 6 * page + 4);
        turn_page(page, number);
        screen_.copy_sheet();
    } else if (area == 0x28 || area == 0x29) {
        tell_status(active, static_cast<std::uint16_t>(event(var::EventY) - 0x59) / 9 + 1 + 3 * (area - 0x28));
    } else if (area >= 0x47 && area <= 0x49) {
        const int k = area - 0x46;
        if (idle && panels_.health(k) > 0 && k != active) open_for(k);
    } else if (area >= 0x50 && area <= 0x54) {
        cast(area - 0x50);
    } else {
        view_click(area);
    }
}

void Controls::turn_page(int page, int number) {
    const int who = character_address(s.u16(var::ActiveCharacter));
    s.set8(who + who::BookPage, static_cast<std::uint8_t>(number));
    s.set8(who + who::Page, static_cast<std::uint8_t>(page));
    panels_.book_page();
    panels_.mouse(var::BookRegions);
    screen_.flip();
    screen_.copy_panel();
}

void Controls::prepare_spell(int line) {
    const int active = s.u16(var::ActiveCharacter), who = character_address(active);
    const int page = var::SpellPages + 6 * s.u8(who + who::Page);
    if (s.u8(page + 1) == 0) return;
    int spell = s.u16(page + 2);
    for (int i = 0; i != line && spell != kNoSpell; ++i) spell = s.u8(var::SpellBook + 8 * spell + 7);
    if (spell == kNoSpell) return;
    const int entry = var::SpellBook + 8 * spell, needed = s.u8(entry + 6), level = s.u8(who + who::Level);
    if (s.u16(entry + 4) != 0 || level < needed) return;
    int slot = 0;
    while (slot < 5 && s.u8(who + who::Prepared + slot) != kNoSpell) ++slot;
    if (slot == 5) return;

    // Wartezeit in Takten: hoehere Zauber dauern laenger, Erfahrung und Eigenschaft verkuerzen
    int wait = (needed - 1) * 540 + 1260;
    const int skill = static_cast<std::int16_t>(level + s8(s.u8(who + who::SpellBonus)));
    if (needed < skill) wait -= 180 * (skill - needed);
    wait = wait < 360 ? 360 : wait;
    const int stat = s8(s.u8(who + who::Stats + (s.u16(who + who::Class) == kClassMage ? 2 : 1)));
    wait += static_cast<std::int16_t>(s.u16(kStatPercent + 2 * stat)) * wait / 100;
    wait = wait > 0x7FFF ? 0x7FFF : wait < 60 ? 60 : wait;
    s.set16(entry + 4, static_cast<std::uint16_t>(wait));
    s.set8(who + who::Prepared + slot, static_cast<std::uint8_t>(spell));
    panels_.spell_name(spell, slot);
    panels_.book_page();
    screen_.flip();
    screen_.copy_panel();
    screen_.copy_sheet();
    adjust_vitals(w, active, -3, -1, 0);
}

}  // namespace bc
