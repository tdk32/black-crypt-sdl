// Karte der Zauberersicht: Ablauf auf dem Bildschirm
#include "core/controls.h"
#include "core/actions.h"
#include "core/items.h"
#include "core/wizard_map.h"

namespace bc {

int Controls::wizard_map() {
    Transitions& change = panels_.transitions();
    w.call(Open::WaterChange, {0});
    screen_.fallen.fill(false);
    change.leave();
    panels_.handle(Open::SetCursor, {0});
    screen_.map.emplace(s, screen_.g);
    screen_.pointer_off = false;  // +0x3C10
    change.fade(true);
    input_.flush();
    Input in;
    do in = input_.wait(); while (in.kind != Input::Left);
    const int square = screen_.map->square(in.x, in.y);
    change.fade(false);
    screen_.map.reset();
    show_cursor_item(w, false);
    s.set16(var::ScreenMode, 1);
    w.call(Open::ShowWithColors, {1});
    build_screen(w);
    w.call(Open::FlipScreen);
    input_.flush();
    w.call(Open::RestartTimer);
    return square;
}

}  // namespace bc
