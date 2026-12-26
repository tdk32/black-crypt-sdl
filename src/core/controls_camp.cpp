// Tafel mit den vier Plaetzen der Gruppe: umstellen, rasten
#include <algorithm>
#include <array>

#include "core/characters.h"
#include "core/controls.h"
#include "core/items.h"
#include "core/party.h"
#include "core/tick.h"
#include "core/viewport.h"
#include "formats/hunk.h"

namespace bc {
namespace {
constexpr int kNobody = 4, kDead = 7;
constexpr int kWhoMoves = 0x1D65F, kSwapWith = 0x1D685, kWhoWakes = 0x1D6C3, kCannotSleep = 0x1D6B0;
constexpr int kDexterityArmour = -0x7D1A;
constexpr std::uint8_t kAwake = 3, kAsleep = 1, kTooHungry = 2;  // var::RestingPlaces: Bit 0 waehlbar, Bit 1 hell
}  // namespace

int Controls::pick_place(bool restore) {
    constexpr int kWaiting = 0xFF;
    s.set16(var::PanelKind, 1);
    const bool from_elsewhere = s.u16(var::ScreenMode) != 1;
    if (from_elsewhere) {
        s.set16(var::ScreenMode, 1);
        panels_.party_frame();
        panels_.party(true, true);
    }
    s.set16(var::ScreenMode, 10);
    panels_.mouse(var::PickRegions);
    panels_.pick_frame();
    if (from_elsewhere) {
        screen_.flip(1);
        screen_.copy_sheet_and_panel();
    } else if (s.u8(var::PickSlideIn) != 0) {
        screen_.unroll();
    } else {
        screen_.flip();
        screen_.copy_sheet();
    }

    int picked = kWaiting;
    s.set8(var::PanelChanged, 0);
    while (picked == kWaiting) {
        next();
        const int data = event(var::EventData), mode = s.u8(var::PickMode);
        const bool holding = s.u16(var::HoldLeft) != 0;
        switch (s.u16(var::EventKind)) {
        case Input::Tick: run_tick(w); break;
        case Input::Left:
            if (holding) break;
            if (data >= 0 && data <= 3) {
                if (s.u8(var::RestingPlaces + data) & 1) picked = data;
            } else if (data == kNobody) {
                picked = kNobody;
            } else if (data != area::Plaque && mode == 0) {
                view_click(data);
            }
            break;
        case Input::Key: {
            const auto turns = [&](std::size_t i) { return static_cast<std::int8_t>(keys[i]) == data; };
            if (!holding && (mode == 0 || (mode == 2 && (turns(4) || turns(5))))) press(0);
            break;
        }
        case Input::RightOutside: picked = kNobody; break;
        case Input::Timer:
            if (data == 1) press_queued();
            break;
        default: break;
        }
        if (s.u8(var::PanelChanged) != 0) {
            picked = kNobody;
            s.set8(var::PanelChanged, 0);
        }
    }
    s.set16(var::ScreenMode, 1);
    panels_.mouse(var::PartyRegions);
    if (restore) {
        panels_.buttons();
        panels_.choose(4);
        if (s.u8(var::PickSlideOut) != 0) screen_.unroll();
    }
    return picked;
}

void Controls::party_again() {
    panels_.party(true, true);
    screen_.flip();
    screen_.copy_panel();
}

void Controls::swap_places() {
    offer_places(s);
    const auto mark = [&](int place) { return var::RestingPlaces + place; };
    const auto picture = [&](int place) { return var::PickPlaces + 2 * place; };
    const auto member = [&](int place) { return var::Order + 2 * place; };
    for (int first = 0, second = 0; first != kNobody && second != kNobody;) {
        s.set32(var::PickText, kCodeBase + kWhoMoves);
        first = pick_place(false);
        s.set8(var::PickSlideOut, 0);
        s.set8(var::PickSlideIn, 0);
        if (first == kNobody) break;
        for (int i = 0; i < 4; ++i) s.set8(mark(i), i == first ? 0 : kAwake);
        s.set32(var::PickText, kCodeBase + kSwapWith);
        second = pick_place(false);
        s.set8(mark(first), kAwake);
        for (int i = 0; i < 4; ++i)
            if (s.u16(picture(i)) == kDead) s.set8(mark(i), 0);
        if (second == kNobody) break;

        const auto old_picture = static_cast<std::uint16_t>(s.u16(picture(first)) & 0xFF);
        const std::uint8_t old_mark = s.u8(mark(first));
        s.set16(picture(first), s.u16(picture(second)));
        s.set8(mark(first), s.u8(mark(second)));
        s.set16(picture(second), old_picture);
        s.set8(mark(second), old_mark);
        const std::uint16_t a = s.u16(member(first)), b = s.u16(member(second));
        s.set16(member(second), a);
        s.set16(member(first), b);
        const std::uint16_t place = s.u16(var::Places + 2 * b);
        s.set16(var::Places + 2 * b, s.u16(var::Places + 2 * a));
        s.set16(var::Places + 2 * a, place);
        party_again();
    }
    panels_.buttons();
    panels_.choose(4);
    screen_.unroll();
}

void Controls::rest() {
    // Wer schlaeft, hat nur die Ruestung aus seiner Geschicklichkeit. Das Original rechnet beim Wecken und Hinlegen
    // mit dem Platz statt der Figur; das bleibt hier so.
    std::array<std::uint8_t, 4> own{}, asleep{};
    const auto armour = [&](int k) { return character_address(k) + who::Armour; };
    const auto bare = [&](int k) {
        const int skill = static_cast<std::int8_t>(s.u8(character_address(k) + who::Dexterity));
        return static_cast<std::uint8_t>(s.u16(kDexterityArmour + 2 * skill) + 6);
    };
    const auto restore = [&](int k) {
        const auto i = static_cast<std::size_t>(k);
        s.set8(armour(k), static_cast<std::uint8_t>(s.u8(armour(k)) - asleep[i] + own[i]));
    };
    const int alive = offer_places(s);
    int sleeping = alive;
    for (int place = 0; place < 4; ++place) {
        const int k = s.u16(var::Order + 2 * place), who = character_address(k);
        own[static_cast<std::size_t>(k)] = s.u8(armour(k));
        s.set8(armour(k), asleep[static_cast<std::size_t>(k)] = bare(k));
        if (s.u8(var::RestingPlaces + place) != kAwake) continue;
        const auto enough = [&](int what) { return static_cast<std::int16_t>(s.u16(who + what)) > 2000; };
        const bool sleeps = enough(who::Food) && enough(who::Water);
        s.set8(var::RestingPlaces + place, sleeps ? kAsleep : kTooHungry);
        sleeping -= !sleeps;
    }
    const std::uint16_t ready = s.u16(var::ScreenReady);
    if (sleeping == 0) return say(kCannotSleep, 1);  // auch hier: die Ruestung bleibt verstellt

    bool dark = false;
    const auto all_asleep = [&] {
        s.set16(var::ScreenReady, 0);
        s.set8(var::PickMode, 1);
        s.set16(var::Resting, 2);
        dark = true;
    };
    const auto lights_on = [&] {
        s.set8(var::PickMode, 2);
        s.set16(var::ScreenReady, ready);
        dark = false;
        flip_view(s);
        panels_.view(true);
    };
    if (sleeping == alive) {
        w.call(Open::WaterChange, {0});
        s.set16(var::OnWater, 0);
        panels_.clear_view();
        panels_.party(true, true);
        screen_.flip();
        screen_.copy_all();
        all_asleep();
    } else {
        s.set16(var::Resting, 1);
        s.set8(var::PickMode, 2);
        party_again();
    }
    s.set32(var::PickText, kCodeBase + kWhoWakes);
    while (sleeping != 0) {
        const int picked = pick_place(false);
        s.set8(var::PickSlideOut, 0);
        s.set8(var::PickSlideIn, 0);
        if (picked == kNobody) break;
        const auto i = static_cast<std::size_t>(picked);
        const bool wakes = s.u8(var::RestingPlaces + picked) == kAsleep;
        s.set8(var::RestingPlaces + picked, wakes ? kAwake : kAsleep);
        restore(picked);
        own[i] = s.u8(armour(picked));
        asleep[i] = wakes ? own[i] : bare(picked);
        s.set8(armour(picked), asleep[i]);
        party_again();
        if (wakes) {
            --sleeping;
            if (dark) {
                lights_on();
                s.set16(var::Resting, 1);
            }
        } else if (++sleeping == alive) {
            w.call(Open::WaterChange, {0});
            s.set16(var::OnWater, 0);
            panels_.clear_view();
            screen_.flip();
            panels_.clear_view();
            all_asleep();
        }
    }
    if (s.u16(var::ScreenReady) == 0) lights_on();
    panels_.buttons();
    panels_.choose(4);
    screen_.unroll();
    s.set8(var::PickMode, 0);
    s.set16(var::Resting, 0);
    for (int place = 0; place < 4; ++place) restore(s.u16(var::Order + 2 * place));
    party_again();
}

}  // namespace bc
