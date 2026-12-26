#include "core/events.h"

#include <stdexcept>

namespace bc {
namespace {

using namespace event_node;

int node(std::uint8_t number) { return event_address(number); }

// Das Original bliebe bei einer kaputten Liste haengen; wir melden es
void check_steps(int& steps) {
    if (++steps > 256) throw std::runtime_error("Ereignisliste ist beschaedigt");
}

}  // namespace

void clear_events(GameState& state) {
    for (std::uint8_t i = 0; i < kNoEvent; ++i) state.set8(node(i) + Next, static_cast<std::uint8_t>(i + 1));
    state.set8(var::EventFree, 0);
    state.set8(var::EventHead, kNoEvent);
}

void schedule_event(GameState& state, const Event& event) {
    std::uint8_t before = kNoEvent;
    std::uint8_t at = state.u8(var::EventHead);
    for (int steps = 0; at != kNoEvent && state.u32(node(at) + Due) <= event.due; check_steps(steps)) {
        before = at;
        at = state.u8(node(at) + Next);
    }
    // Reihenfolge der Zugriffe wie im Original, damit auch der Ueberlauf gleich ausgeht
    const std::uint8_t fresh = state.u8(var::EventFree);
    state.set8(var::EventFree, state.u8(node(fresh) + Next));
    if (before == kNoEvent) {
        state.set8(node(fresh) + Next, state.u8(var::EventHead));
        state.set8(var::EventHead, fresh);
    } else {
        state.set8(node(fresh) + Next, state.u8(node(before) + Next));
        state.set8(node(before) + Next, fresh);
    }
    state.set8(node(fresh) + Type, event.type);
    state.set32(node(fresh) + Due, event.due);
    state.set8(node(fresh) + A1, event.a1);
    state.set8(node(fresh) + A2, event.a2);
    state.set8(node(fresh) + A3, event.a3);
    state.set8(node(fresh) + A4, event.a4);
    state.set16(node(fresh) + Word, event.word);
}

void remove_event(GameState& state, std::uint8_t number) {
    std::uint8_t before = kNoEvent;
    std::uint8_t at = state.u8(var::EventHead);
    for (int steps = 0; at != kNoEvent && at != number; check_steps(steps)) {
        before = at;
        at = state.u8(node(at) + Next);
    }
    if (at != number) return;
    const std::uint8_t next = state.u8(node(number) + Next);
    state.set8(before == kNoEvent ? var::EventHead : node(before) + Next, next);
    state.set8(node(number) + Next, state.u8(var::EventFree));
    state.set8(var::EventFree, number);
}

void cancel_events(GameState& state, std::uint8_t type, std::uint8_t a1, std::uint8_t a2, std::uint8_t a3) {
    const auto fits = [](std::uint8_t have, std::uint8_t want) { return want == kAnyValue || have == want; };
    std::uint8_t before = kNoEvent;
    std::uint8_t at = state.u8(var::EventHead);
    for (int steps = 0; at != kNoEvent; check_steps(steps)) {
        const std::uint8_t next = state.u8(node(at) + Next);
        if (state.u8(node(at) + Type) == type && fits(state.u8(node(at) + A1), a1)
            && fits(state.u8(node(at) + A2), a2) && fits(state.u8(node(at) + A3), a3)) {
            state.set8(before == kNoEvent ? var::EventHead : node(before) + Next, next);
            state.set8(node(at) + Next, state.u8(var::EventFree));
            state.set8(var::EventFree, at);
        } else {
            before = at;
        }
        at = next;
    }
}

std::uint8_t take_event(GameState& s, std::uint8_t type, std::uint8_t a1, std::uint8_t a2) {
    for (std::uint8_t node = s.u8(var::EventHead); node != kNoEvent; node = s.u8(event_address(node) + event_node::Next)) {
        const int at = event_address(node);
        if (s.u8(at + event_node::Type) != type || s.u8(at + event_node::A1) != a1 || s.u8(at + event_node::A2) != a2) continue;
        const std::uint8_t value = s.u8(at + event_node::A3);
        remove_event(s, node);
        return value;
    }
    return 0;
}

}  // namespace bc
