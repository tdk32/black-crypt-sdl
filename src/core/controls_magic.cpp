// Zaubern und Zauberstaebe: Auswahltafeln fuer Personen und Ladungen. Belege: re/notes/magie.md
#include <array>
#include <string>

#include "core/characters.h"
#include "core/controls.h"
#include "core/objects.h"
#include "core/party.h"
#include "core/tick.h"

namespace bc {
namespace {
constexpr int kChargeNames = -0x7DAA;  // Zeiger je Ladung
constexpr int kCancel = 4, kPick = 10;
constexpr int kNameBox = 0x23642;
constexpr std::size_t kSpellsWereCast = 0x1D6E9, kLevel = 0x1B24E;

const char* ending(int n) { return n == 1 || n == 21 ? "ST" : n == 2 || n == 22 ? "ND" : n == 3 || n == 23 ? "RD" : "TH"; }
}  // namespace

Choices Controls::choices() {
    return {.person = [this](int purpose) { return panels_.purpose = purpose, pick_place(false); },
            .square = [this] { return wizard_map(); },
            .plaque = [this] { read_plaque(true); },
            .done = [this](bool buttons, bool slide) {
                if (buttons) panels_.buttons();
                else screen_.box(kNameBox);
                panels_.choose(4);
                if (slide) screen_.unroll();
            }};
}

void Controls::cast(int line) {
    if (s.u8(character_address(s.u16(var::ActiveCharacter)) + who::Prepared + line) == 0xFF) {
        cast_spell(w, {}, line);
        return;
    }
    cast_spell(w, choices(), line);
    input_.flush();
}

bool Controls::use_wand(std::uint16_t item) {
    const int at = object_address(item);
    s.set16(var::PanelKind, 1);
    const bool from_elsewhere = s.u16(var::ScreenMode) != 1;
    if (from_elsewhere) {
        s.set16(var::ScreenMode, 1);
        panels_.party_frame();
        panels_.party(true, true);
    }
    s.set16(var::ScreenMode, kPick);
    panels_.mouse(var::WandRegions);
    std::array<int, 4> charges{};
    int count = 0;
    for (int bit = 0; bit < 15; ++bit)
        for (const int half : {0, 16})
            if ((s.u16(at + (half == 0 ? object::WordC : object::WordE)) & (1 << bit)) != 0) charges.at(static_cast<std::size_t>(count++)) = bit + half;
    panels_.parchment();
    for (int i = 0; i < count; ++i) panels_.written(panels_.pointed_text(kChargeNames + 4 * charges[static_cast<std::size_t>(i)]), 0x25 + 14 * i);
    const int power = s.u16(at + object::Word10);
    panels_.written(panels_.code_text(kSpellsWereCast), 0x5D);
    panels_.written(std::to_string(power) + ending(power) + panels_.code_text(kLevel), 0x64);
    if (from_elsewhere) {
        screen_.flip(1);
        screen_.copy_sheet_and_panel();
    } else {
        panels_.unroll_parchment();
    }

    constexpr int kWaiting = 0xFF;
    int picked = kWaiting;
    s.set8(var::PanelChanged, 0);
    while (picked == kWaiting) {
        next();
        const int data = event(var::EventData);
        switch (s.u16(var::EventKind)) {
        case Input::Tick: run_tick(w); break;
        case Input::Left:
            if (data >= 0 && data <= 2) {
                if (data < count) picked = data;
            } else if (data == kCancel) {
                picked = kCancel;
            } else if (data != area::Plaque) {
                view_click(data);
            }
            break;
        case Input::Key: press(0); break;
        case Input::RightOutside: picked = kCancel; break;
        case Input::Timer:
            if (data == 1) press_queued();
            break;
        default: break;
        }
        if (s.u8(var::PanelChanged) != 0) {
            picked = kCancel;
            s.set8(var::PanelChanged, 0);
        }
    }
    if (picked < count) {
        const int charge = charges[static_cast<std::size_t>(picked)];
        const int half = at + (charge < 16 ? object::WordC : object::WordE);
        int result = 1;
        if ((square_type(square_at(s, s.u16(var::PartyX), s.u16(var::PartyY))) & kSquareSpellFails) != 0) say(0x1D39E, 1);
        else result = wand_spell(w, choices(), charge, power);
        if (result > 0) s.set16(half, static_cast<std::uint16_t>(s.u16(half) - (1 << (charge & 15))));
        else picked = kCancel;
    }
    panels_.buttons();
    panels_.choose(4);
    screen_.unroll();
    s.set16(var::ScreenMode, 1);
    panels_.mouse(var::PartyRegions);
    return picked < count;
}

}  // namespace bc
