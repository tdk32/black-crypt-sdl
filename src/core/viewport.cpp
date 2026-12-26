#include "core/viewport.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <stdexcept>

#include "core/objects.h"
#include "core/party.h"

namespace bc {
namespace {
// Nummern wie im Original (Sprungtabelle +0x3570); 0 bis 3 sind die Ecken eines Feldes
enum Kind { FloorFirst = 4, Front = 5, Left = 6, Right = 7, Niche = 8, OnWall = 9,
            InDoor = 0xA, Door = 0xB, Floor = 0xC, Monster = 0xD };

struct Item {
    int kind;
    int key;  // 11 = nah .. 0 = fern, bei Scheinwaenden bis zu 3 mehr
    int priority;
    int depth;    // 0..3
    int lateral;  // -1 links, 0 Mitte, 1 rechts
    std::uint16_t object;
    int number = 0;  // Platz im Speicher der Liste
};

// Mausbereiche: Schloss, Gegenstand vor der Gruppe, Bild als Ganzes
enum Region { LockRegion, ThingRegion, WholeRegion };

constexpr std::size_t kJitter = 0x220CC, kSpots = 0x21D5C, kShapes = 0x26FDE, kShapeBlits = 0x271B6, kShapeCenters = 0x27774;

class Drawer {
public:
    Drawer(GameState& state, Graphics& graphics) : s(state), g(graphics), canvas(graphics), facing(state.u16(var::Facing) & 3) {}

    View run() {
        s.set16(var::FlickerObject, 0);
        s.set16(var::SpinObject, 0);
        update_water();
        reset_regions();
        background();
        collect();
        for (const Item& i : items) draw(i);
        const std::uint32_t here = square_at(s, s.u16(var::PartyX), s.u16(var::PartyY));
        if (square_type(here) & kSquareDark && s.u16(var::LightLeft) == 0) canvas.clear_rows(0, kViewHeight);
        if (s.under_water) canvas.water();
        const std::uint8_t thing = s.u8(region(ThingRegion) + 8);
        if (thing == 0xFF || thing == 0x64) set_region(WholeRegion, 0x6C, 0x2A, 0x18, 0x7C, 0x41);
        view.pixels = canvas.pixels(), view.work = canvas.work, view.work.views = 1;
        return view;
    }

    View run_with_boss(int depth, int turn) {  // Schleife in +0x7C40
        run();
        canvas.fill(0x28, 9, 0x7F, 0x5E, 0);
        draw_effect(0x5D, s.u16(var::BossFrame), 0);
        draw_standing(0x80C5, depth, 0, 4, turn, false);
        view.pixels = canvas.pixels(), view.work = canvas.work, view.work.views = 1;
        return view;
    }

private:
    std::uint16_t field(std::uint16_t id, int at) const { return s.u16(object_address(id) + at); }
    std::uint8_t byte(std::uint16_t id, int at) const { return s.u8(object_address(id) + at); }
    int relative(int direction) const { return (direction + 4 - facing) & 3; }

    static int region(Region r) { return var::ViewRegions + 14 * r; }
    void set_region(Region r, int id, int x, int y, int width, int height) {
        s.set8(region(r) + 8, static_cast<std::uint8_t>(id));
        int at = region(r);
        for (const int v : {x, y, width, height}) s.set16(at, static_cast<std::uint16_t>(v)), at += 2;
    }
    void reset_regions() {
        for (const Region r : {LockRegion, ThingRegion, WholeRegion}) set_region(r, 0xFF, 0, 0, 1, 1);
    }

    void update_water() {
        const std::uint32_t here = square_at(s, s.u16(var::PartyX), s.u16(var::PartyY));
        const std::uint16_t water = square_type(here) & kSquareWater ? 1 : 0;
        const int map = s.u16(var::Map);
        if (water == s.u16(var::OnWater) || map == 3) return;
        s.set16(var::OnWater, water);
        s.under_water = water != 0;
        s.set16(var::ColorRamp, water ? 4 : s.u16(var::MapRamps + 2 * (map - 1)));
    }

    void background() {  // +0x230A0; Decke und Boden sind nie beide gespiegelt
        if (g.map() == 5) canvas.fill(0, 0, kViewWidth, 30, 0x13);
        else canvas.copy(Graphics::kWalls, 0x9D38, 0, kViewWidth / 8, 30, s.mirrored);
        canvas.copy(Graphics::kWalls, 0xAF80, 72 * 40, kViewWidth / 8, 68, !s.mirrored);
    }

    // AddRenderItem +0x27D7A
    void add(Item item) {
        item.number = added++;
        if (item.priority & 0x80) {
            items.insert(items.begin(), item);
            return;
        }
        auto at = items.begin();
        for (; at != items.end(); ++at)
            if (at->priority < 0x80 && ((item.priority > at->priority && item.key == at->key) || item.key < at->key)) break;
        items.insert(at, item);
    }

    void add_corner(int corner, std::uint16_t id, int depth, int lateral, int key) {  // +0x2B86
        corner = relative(corner);
        if (corner > 1 && depth <= 0) return;
        add({corner, key, corner <= 1 ? 0x46 : 0x32, depth, lateral, id});
    }

    void add_monster(std::uint16_t id, int depth, int lateral, int key) {  // +0x2C16
        int place = byte(field(id, object::Word10), 0xB);
        if (place != 4) place = relative(place);
        add({Monster, key, place <= 1 ? 0x3D : place <= 3 ? 0x14 : 0x1E, depth, lateral, id});
    }

    void add_object(std::uint16_t id, int depth, int lateral, int key) {
        const std::uint8_t type = byte(id, object::Type);
        const int attached = byte(id, 4) >> 4;
        const bool ahead = (attached & 1 << facing) != 0;
        switch (attached) {
            case 0:
                if ((type == 0x14 && field(id, object::WordA) == 0) || (type == 0x1E && !(byte(id, 0xB) & 2))) {
                    add({FloorFirst, key, 0x80, depth, lateral, id});
                } else if (field(id, object::WordA) != 0) {
                    break;
                } else if (type == 0x10 && field(id, object::WordC) == 1) {  // Scheinwand
                    if (lateral == -1) add({Left, key + 2, 0x64, depth, 0, 0});
                    if (lateral == 1) add({Right, key + 1, 0x64, depth, 0, 0});
                    if (depth != 0) add({Front, key + 3, 0x64, depth - 1, lateral, 0});
                } else {
                    add({Floor, key, 0x3B, depth, lateral, id});
                }
                break;
            case 1: case 2: case 4: case 8:
                if (type == 0x16 || type == 0x20) add({Niche, key, 0x5A, depth, lateral, id});
                else add({OnWall, key, 0x59, depth, lateral, id});
                break;
            case 5: case 10:
                if (type == 0x11) {
                    if (depth > 0 && !ahead) add({Door, key, 0x3C, depth, lateral, id});
                    else if (ahead && depth == 0 && lateral == 0) add({InDoor, key, 0x47, depth, lateral, id});
                } else if ((type == 0x22 || type == 0x0F) && depth > 0 && !ahead) {
                    for (int corner = 0; corner < 4; ++corner)
                        if (byte(id, object::Value) & 1 << corner) add_corner(corner, id, depth, lateral, key);
                }
                break;
            case 9: add_corner(0, id, depth, lateral, key); break;
            case 3: add_corner(1, id, depth, lateral, key); break;
            case 6: add_corner(2, id, depth, lateral, key); break;
            case 12: add_corner(3, id, depth, lateral, key); break;
            default: break;
        }
    }

    void collect() {
        const int px = s.u16(var::PartyX), py = s.u16(var::PartyY);
        const Offset forward = facing_offset(facing), right = facing_offset(facing + 1);
        int key = 11;
        for (int depth = 0; depth <= 3; ++depth)
            for (const int lateral : {0, 1, -1}) {
                const int here = key--;
                const int x = px + depth * forward.x + lateral * right.x;
                const int y = py + depth * forward.y + lateral * right.y;
                if (x < 0 || y < 0 || x >= kMapSize || y >= kMapSize) continue;
                const std::uint32_t square = square_at(s, x, y);
                const auto wall = [&](int turn) { return (square_walls(square) & 1 << ((facing + turn) & 3)) != 0; };
                if (wall(0) && depth < 3) add({Front, here, 0x64, depth, lateral, 0});
                if (wall(3) && lateral == 0) add({Left, here, 0x64, depth, lateral, 0});
                if (wall(1) && lateral == 0) add({Right, here, 0x64, depth, lateral, 0});
                int steps = 0;
                for (std::uint16_t id = square_object(square); id != 0; id = field(id, object::Next)) {
                    if (++steps > kObjectCount) throw std::runtime_error("Objektliste ist ringfoermig");
                    if (is_monster(s, id)) add_monster(id, depth, lateral, here);
                    else add_object(id, depth, lateral, here);
                }
            }
        s.set16(var::RenderHead, static_cast<std::uint16_t>(items.empty() ? -1 : items.front().number));
        s.set16(var::RenderCount, static_cast<std::uint16_t>(added));
    }

    void draw(const Item& i) {
        switch (i.kind) {
            case 0: case 1: case 2: case 3: draw_corner(i); break;
            case FloorFirst: case Floor: draw_floor(i); break;
            case Front:
                draw_wall(i.lateral, i.depth);
                if (i.depth == 0 && i.lateral == 0) reset_regions();  // eine Wand verdeckt, was dahinter liegt
                break;
            case Left: draw_wall(3, i.depth); break;
            case Right: draw_wall(4, i.depth); break;
            case Niche: case OnWall: draw_on_wall(i); break;
            case InDoor: canvas.copy(Graphics::kDoorSide, 0, 9, 8, 0x88); break;
            case Door:
                draw_door_frame(i.depth, i.lateral);
                if (!(byte(i.object, 0xF) & 1)) draw_door_leaf(i.depth, i.lateral, field(i.object, object::Gfx));
                break;
            case Monster: draw_monster(i); break;
            default: break;
        }
    }

    // Tabellen mit x/y-Wortpaaren je Seite (links, Mitte, rechts)
    void sprite_from(std::size_t blit, std::size_t places, int index) {
        const std::size_t at = places + 4 * static_cast<std::size_t>(index);
        canvas.sprite(blit, g.i16(at), g.i16(at + 2));
    }

    void draw_wall(int part, int depth) {  // +0x22C78: -1..1 Vorderwand, 3 und 4 Seitenwaende
        if (part >= 3) {
            const auto index = static_cast<std::size_t>(2 * depth + part - 3);
            canvas.sprite_mirrored((s.mirrored ? 0x22F2A : 0x22E4A) + 28 * index);
            return;
        }
        const std::size_t t = (s.mirrored ? 0x22CE2 : 0x22D96) + 20 * static_cast<std::size_t>(3 * depth + part + 1);
        canvas.copy(Graphics::kWalls, g.u32(t), g.u32(t + 4), (g.u32(t + 8) + 1) * 2, g.u32(t + 12) + 1, !s.mirrored);
    }

    std::pair<int, int> jitter(int index) const {
        const std::size_t at = kJitter + 4 * static_cast<std::size_t>(index);
        return {g.i16(at), g.i16(at + 2)};
    }

    // Gegenstand: Umrissform nach Grafiknummer, size 0 = gross; kleiner Versatz, damit Stapel sichtbar sind
    void draw_shape(int shape, int size, int x, int y, int wobble) {
        const auto centre = kShapeCenters + static_cast<std::size_t>(12 * shape + 4 * size);
        x -= g.i16(centre);
        y -= g.i16(centre + 2);
        if (wobble >= 0) {
            const auto [dx, dy] = jitter(wobble);
            x += dx;
            y += dy;
        }
        // 10-Byte-Satz in die Schablone +0x24BDC (+0x24BAE)
        const std::size_t from = kShapeBlits + static_cast<std::size_t>(30 * shape + 10 * size), to = 0x24BDC;
        g.set16(to + 4, g.u16(from));
        g.set16(to + 8, g.u16(from + 2));
        g.set16(to + 0xE, g.u16(from + 4));
        g.set16(to + 0x10, g.u16(from + 6));
        g.set8(to + 0x19, g.u8(from + 8));
        g.set8(to + 0x1B, g.u8(from + 9));
        canvas.sprite(to, x, y);
    }
    int shape_of(std::uint16_t graphic) const { return static_cast<std::int8_t>(g.u8(kShapes + graphic)); }

    void draw_corner(const Item& i) {  // +0x2A0E
        const std::uint8_t type = byte(i.object, object::Type);
        const int side = i.kind == 2 ? 1 : 0;  // 0 links, 1 rechts
        const bool near = i.depth == 1 && i.lateral == 0;
        if (type == 0x22) {
            if (i.kind <= 1) return;
            draw_at_door(0x25E12, 0x25EA2 + 0x54 * static_cast<std::size_t>(field(i.object, object::Gfx) - 0x51), i, side);
            if (near) set_region(LockRegion, 0x6B, side ? 0x9C : 0x1F, 0x28, 0x15, 0x25);
        } else if (type == 0x0F) {
            if (i.kind <= 1) return;
            const int state = field(i.object, 2);
            if (state == 0) draw_at_door(0x26070, 0x26000, i, side);
            if (!near) return;
            if (state == 1) sprite_from(0x26054, 0x2612E, 2 * side + (g.tile_kind() ? 1 : 0));
            set_region(ThingRegion, 0x64, side ? 0x9C : 0x1F, 0x28, 0x15, 0x25);
        } else {
            draw_floor_item(i);
        }
    }

    // Schloss (+0x25DA0) und Hebel (+0x25F9E) neben einer Tuer
    void draw_at_door(std::size_t places, std::size_t blits, const Item& i, int side) {
        if (i.depth < 1) return;
        places += (side ? 0x48u : 0u) + (g.tile_kind() ? 0x24u : 0u);
        const int index = 3 * (i.depth - 1) + i.lateral + 1;
        if (g.i16(places + 4 * static_cast<std::size_t>(index) + 2) < 0) return;
        sprite_from(blits + 28 * static_cast<std::size_t>(i.depth - 1), places, index);
    }

    void draw_floor_item(const Item& i) {  // +0x21C84
        const auto place = static_cast<std::size_t>(12 * i.depth + 4 * (i.lateral + 1) + i.kind);
        const int shape = shape_of(field(i.object, object::Gfx));
        if (shape < 0) return;
        const std::size_t at = kSpots + 4 * place;
        if (g.i16(at + 2) < 0) return;
        const int size = static_cast<std::int8_t>(g.u8(0x21E1C + static_cast<std::size_t>(4 * i.depth + i.kind)));
        int& count = stacked[place];
        if (--count < 0) count = 8;
        draw_shape(shape, size, g.i16(at), g.i16(at + 2), count);
    }

    void draw_niche_item(const Item& i) {  // +0x218FA
        const int shape = shape_of(field(i.object, object::Gfx));
        if (shape < 0) return;
        const std::size_t at = 0x21992 + static_cast<std::size_t>(12 * i.depth + 4 * (i.lateral + 1));
        if (g.i16(at + 2) < 0) return;
        int wobble = -1;
        if (i.depth == 0) {
            if (--stacked_niche < 0) stacked_niche = 8;
            wobble = stacked_niche;
        }
        draw_shape(shape, i.depth, g.i16(at), g.i16(at + 2), wobble);
    }

    void draw_on_wall(const Item& i) {  // +0x2806
        const int side = relative(g.u8(0x20007 + (byte(i.object, 4) >> 4)) - 5);  // 0 = Wand gegenueber
        const std::uint8_t type = byte(i.object, object::Type);
        const bool near = side == 0 && i.depth == 0 && i.lateral == 0;
        const auto piece = [&](std::size_t table) {
            const int offset = g.u16(table + static_cast<std::size_t>(24 * i.depth + 8 * (i.lateral + 1) + 2 * side));
            if (offset != 0) canvas.piece(static_cast<std::size_t>(offset));
        };
        switch (type) {
            case 0x16:
                if (i.depth < 3) {
                    if (s.u16(var::Map) != 5) piece(0x24F90);
                    else if (near) canvas.sprite(0x218A6, s.mirrored ? 0x42 : 0x40, 0x12);  // eine Saeule als Nische
                }
                if (near) set_region(ThingRegion, 0x69, 0x40, 0x36, 0x50, 0x18);
                break;
            case 0x20: case 0x21:
                if (i.depth < 3) piece(0x250F0);
                if (near) set_region(ThingRegion, type == 0x20 ? 0x6A : 0x6F, 0x3A, 0x14, 0x5A, 0x44);
                break;
            case 0x1D:
                if (byte(i.object, 0xB) & 2) break;
                draw_switch(i, side);
                if (near) set_region(ThingRegion, 0x6D, 0x2C, 0x16, 0x8C, 0x46);
                break;
            default:
                if (side == 0 && i.depth < 3) draw_niche_item(i);
                break;
        }
    }

    void draw_switch(const Item& i, int side) {  // +0x2040E
        const std::uint16_t graphic = field(i.object, object::Gfx);
        const std::size_t state = field(i.object, 8);
        if (graphic == 0x3D) {  // Kette
            if (i.depth != 0 || i.lateral != 0 || side != 0) return;
            const std::size_t blit = state ? 0x20D5A : 0x20D3E;
            if (g.tile_kind()) canvas.sprite(blit, 0x36, 0x3E);
            else canvas.sprite(blit, 0x99, 0x3C);
        } else if (graphic == 0x3E) {
            if (side != 0 || i.depth > 1) return;
            const std::size_t at = (g.tile_kind() ? 0x204D0 : 0x204C6) + static_cast<std::size_t>(6 * i.depth + 2 * (i.lateral + 1));
            if (g.u8(at + 1) != 0) canvas.sprite(0x20D76 + 28 * (2 * static_cast<std::size_t>(i.depth) + state), g.u8(at), g.u8(at + 1));
        } else if (side == 0) {  // Druckschalter; gedrueckt kommt ein zweites Bild dazu
            const auto depth = static_cast<std::size_t>(i.depth);
            const std::size_t at = 0x205AC + 12 * depth + 4 * static_cast<std::size_t>(i.lateral + 1);
            if (i.depth == 3 || g.i16(at + 2) < 0) return;
            const std::size_t blit = 0x20DE6 + 56 * depth;
            canvas.sprite(blit, g.i16(at), g.i16(at + 2));
            if (state) canvas.sprite(blit + 28, g.i16(at), g.i16(at + 2) + static_cast<std::int8_t>(g.u8(0x205D0 + depth)));
        } else if (side != 2 && i.lateral == 0 && i.depth > 0) {  // von der Seite
            const bool right = side == 1;
            sprite_from((right ? 0x20E8E : 0x20EE2) + 28 * static_cast<std::size_t>(i.depth - 1), 0x20528,
                        2 * (i.depth - 1) + (right ? 0 : 1));
        }
    }

    void draw_floor(const Item& i) {  // +0x224C
        const int depth = i.depth, lateral = i.lateral;
        const bool near = depth == 1 && lateral == 0;
        switch (byte(i.object, object::Type)) {
            case 0x14:
                if (field(i.object, object::Word10) == 1) draw_ceiling_hole(depth, lateral);
                else draw_pit(depth, lateral);
                break;
            case 0x17:
                if (depth > 0) sprite_from(0x218A6 + 28 * static_cast<std::size_t>(depth - 1), 0x21876, 4 * (depth - 1) + lateral + 1);
                break;
            case 0x12:
                switch (field(i.object, object::Word10)) {
                    case 1: draw_field(depth, lateral, true); break;
                    case 2: draw_stairs(depth, lateral, false); break;
                    case 3: draw_stairs(depth, lateral, true); break;
                    default: break;
                }
                break;
            case 0x10:
                if (field(i.object, object::WordC) == 2) draw_field(depth, lateral, false);
                if (field(i.object, object::WordC) == 3 && near) {
                    s.set16(var::SpinObject, i.object);
                    draw_effect(field(i.object, object::Word10), byte(i.object, object::Value), 0);
                }
                break;
            case 0x1F: if (near) draw_fountain(i.object); break;
            case 0x1E: {
                if (lateral != 0 || byte(i.object, 0xB) & 2) break;
                const int trap = field(i.object, object::WordE);
                if (depth < 3 && trap == 0 && byte(i.object, object::Value) == 0) {
                    draw_plate(depth, field(i.object, 8) == 0);
                } else if (depth == 1 && trap == 1 && field(i.object, object::WordC) != 0 && s.u16(var::DetectTraps) != 0) {
                    draw_effect(0x59, 0, 0);
                }
                break;
            }
            case 0x2F:  // schwebendes Bild eines Monsters, Grafik 0xBD
                if (near) canvas.sprite(monster_blit(0xBD, 0, field(i.object, object::WordC)), 0x48, 0x14);
                break;
            default: break;
        }
    }

    void draw_pit(int depth, int lateral) {  // +0x215B0
        if (depth == 1) canvas.sprite(0x21616 + 28 * static_cast<std::size_t>(lateral + 1));
        else if (depth > 1) sprite_from(depth == 2 ? 0x2166A : 0x21686, 0x215FA, 4 * (depth - 2) + lateral + 1);
    }

    void draw_ceiling_hole(int depth, int lateral) {  // +0x216A2
        if (depth == 1 || depth == 2) sprite_from(depth == 1 ? 0x216DE : 0x216FA, 0x21716, 4 * (depth - 1) + lateral + 1);
    }

    void draw_plate(int depth, bool raised) {  // +0x21732
        if (depth == 0) return;
        const std::size_t blit = depth == 1 ? (raised ? 0x217D2 : 0x217EE) : (raised ? 0x2180A : 0x21826);
        const std::size_t places = depth == 2 ? 0x217BC : s.mirrored ? 0x217A2 : 0x21788;
        for (std::size_t n = 0; n < (depth == 1 ? 13u : 11u); ++n)
            canvas.sprite(blit, g.u8(places + 2 * n), g.u8(places + 2 * n + 1));
    }

    void draw_stairs(int depth, int lateral, bool down) {  // +0x251FE
        if (depth == 0) return;
        const std::size_t offset = g.u16(0x25232 + static_cast<std::size_t>(6 * (depth - 1) + 2 * (lateral + 1)));
        if (offset != 0) canvas.piece(offset + (down ? 0x7E : 0));
    }

    void draw_field(int depth, int lateral, bool second) {  // +0x214F4, +0x21504
        view.field_second = second;
        if (depth == 0) return;
        view.field_depth = depth;
        std::size_t at = 0x21568u + g.u16(0x21556 + 2 * static_cast<std::size_t>(3 * (depth - 1) + lateral + 1));
        const int height = g.u8(at), color = g.u8(at + 1), y = g.u8(at + 2);
        for (at += 3; g.u8(at) != 0xFF; ++at) canvas.checker(g.u8(at), y, height, color);
    }

    void draw_effect(int number, int skip, int dx) {  // +0x2558C: ein Bild einer Effektfolge
        const auto script = g.buffer(Graphics::kEffectScripts);
        if (number > 0x5E) throw std::out_of_range("Effektnummer");
        std::size_t at = g.u32(0x2598A + 4 * static_cast<std::size_t>(number)) + 4;
        const auto byte_at = [&](std::size_t i) {
            if (i >= script.size()) throw std::out_of_range("Effekt");
            return script[i];
        };
        for (; skip > 0; --skip, ++at)
            while (!(byte_at(at) & 0x80)) at += 6;
        for (; !(byte_at(at) & 0x80); at += 6)
            canvas.effect(byte_at(at), byte_at(at + 1), byte_at(at + 3) + dx, byte_at(at + 4));
    }

    void draw_fountain(std::uint16_t id) {
        const bool special = field(id, object::WordE) != 0;
        const int value = byte(id, object::Value);
        canvas.copy(Graphics::kFountain, special ? 0x17AC : 0x6CC, 0x5F8, 10, 0x48);  // +0x25340
        canvas.copy(Graphics::kFountain, 0, 0x170, 10, 0x1D);
        if (special) {
            for (std::size_t n = 0; n < 3; ++n)
                if (value & 1 << n) canvas.sprite(0x253C6 + 28 * n);
        } else if (value != 0) {
            s.set16(var::FlickerObject, id);
            draw_effect(0x5A, field(id, object::Word10), static_cast<std::int16_t>(field(id, 2) - 10));
        }
        set_region(ThingRegion, 0x6E, 0x3F, 0x27, 0x51, 0x46);
    }

    void draw_door_frame(int depth, int lateral) {  // +0x25CAE
        if (depth == 1) {
            if (lateral == 0) {
                canvas.sprite(0x2115E, 0x1A, 9);
                canvas.sprite(0x2117A, 0x86, 9);
                canvas.sprite(0x21196, 0x40, 9);
            } else if (lateral < 0) canvas.sprite(0x2117A, -32, 9);
            else canvas.sprite(0x2115E, 0xC0, 9);
        } else if (depth == 2) {
            if (lateral == 0) {
                canvas.sprite(0x211B2, 0x36, 0x14);
                canvas.sprite(0x211CE, 0x7C, 0x14);
                canvas.sprite(0x211EA, 0x50, 0x14);
            } else if (lateral < 0) {
                canvas.sprite(0x211EA, -26, 0x14);
                canvas.sprite(0x211CE, 0x12, 0x14);
            } else {
                canvas.sprite(0x211B2, 0xA0, 0x14);
                canvas.sprite(0x211EA, 0xBA, 0x14);
            }
        } else if (depth == 3) {
            sprite_from(0x21206, 0x25D94, lateral + 1);
        }
    }

    void draw_door_leaf(int depth, int lateral, std::uint16_t graphic) {  // +0x2613E
        const std::size_t kind = g.u16(0x21222 + 2 * static_cast<std::size_t>(graphic - 0x35));
        if (depth == 1) {
            if (lateral == 0) canvas.sprite(0x261D2 + kind);
        } else if (depth == 2) {
            sprite_from(0x2620A + kind, 0x261BA, lateral + 1);
        } else if (depth == 3) {
            sprite_from(0x26242 + kind, 0x261C6, lateral + 1);
        }
    }

    // Beschreibung eines Monsterbilds: drei Arten je Karte zu 3 Tiefen und 4 Richtungen (+0x2201C)
    int monster_index(std::uint16_t graphic, int depth, int turn) const {
        const int kind = graphic == g.u16(0x2223E) ? 0 : graphic == g.u16(0x22240) ? 1 : 2;
        return 12 * kind + 4 * depth + turn;
    }
    std::size_t monster_blit(std::uint16_t graphic, int depth, int turn) const {
        return 0x22244 + 28 * static_cast<std::size_t>(monster_index(graphic, depth, turn));
    }

    // Standort eines Monsters (+0x2204E); place 4 = Feldmitte. Leer = nicht zu sehen
    std::optional<std::pair<int, int>> monster_spot(int index, int depth, int lateral, int place) const {
        const std::size_t at = place == 4 ? 0x220A8 + static_cast<std::size_t>(12 * (depth - 1) + 4 * (lateral + 1))
                                          : kSpots + static_cast<std::size_t>(48 * depth + 16 * (lateral + 1) + 4 * place);
        if (place != 4 && g.i16(at + 2) < 0) return std::nullopt;
        const std::size_t centre = 0x22724 + 4 * static_cast<std::size_t>(index);
        return std::pair{g.i16(at) - g.i16(centre), g.i16(at + 2) - g.i16(centre + 2)};
    }

    void draw_standing(std::uint16_t graphic, int depth, int lateral, int place, int turn, bool dead) {
        graphic &= 0x7FFF;
        if (graphic == 0xB9) {  // Monster, das wie eine Wand aussieht
            if (dead) return;
            const int side = lateral < 0 ? 3 : 4;
            if (depth == 0) draw_wall(side, 0);
            else if (depth == 1) {
                draw_wall(lateral, 0);
                if (lateral != 0) draw_wall(side, 1);
            } else if (lateral == 0) draw_wall(0, depth - 1);
            else draw_wall(side, depth);
            return;
        }
        if (depth < 1) return;
        const int index = monster_index(graphic, depth - 1, turn);
        const std::size_t blit = 0x22244 + 28 * static_cast<std::size_t>(index);
        const auto spot = monster_spot(index, depth, lateral, place);
        if (!spot) return;
        if (dead) {  // +0x22B8A
            canvas.sprite_recolored(blit, spot->first, spot->second);
            return;
        }
        monster_jitter = monster_jitter >= 2 ? monster_jitter - 2 : 0x10;
        // Das Original nimmt den Zaehler als Byteabstand: x und y liegen dann ueber Kreuz
        const std::size_t shift = kJitter + static_cast<std::size_t>(monster_jitter);
        g.set16(blit + 0x12, static_cast<std::uint16_t>(spot->first + g.i16(shift)));
        g.set16(blit + 0x14, static_cast<std::uint16_t>(spot->second + g.i16(shift + 2)));
        canvas.sprite_mirrored(blit);
    }

    void draw_attack(std::uint16_t graphic, int place, int frame) {  // +0x221C0
        if (place < 2) return draw_standing(graphic, 1, 0, place, 2, false);
        graphic &= 0x7FFF;
        const std::size_t kind = graphic == g.u16(0x2223E) ? 0 : graphic == g.u16(0x22240) ? 1 : 2;
        const std::size_t late = frame != 0 ? 1 : 0;
        sprite_from(0x22634 + 0x38 * kind + 0x1C * late, 0x226DC, static_cast<int>(6 * kind + 2 * static_cast<std::size_t>(place - 2) + late));
    }

    void draw_monster(const Item& i) {  // +0x25B0
        const std::uint16_t graphic = field(i.object, object::Gfx);
        const int life = static_cast<std::int16_t>(field(i.object, 8));
        if (graphic == 0x80B1 && life > 0) {  // unsichtbar ohne Gegenstand 0xC0 oder Klasse 2
            const int person = var::Characters + 0xA8 * s.u16(var::CursorOwner);
            if (field(s.u16(person + 0x36), object::Gfx) != 0xC0 && s.u16(person) != 2) return;
        }
        const std::uint16_t body = field(i.object, object::Word10);
        const int turn = relative(byte(body, 0xC));
        int place = byte(body, 0xB);
        if (place != 4) place = relative(place);
        if (life <= 0) return draw_standing(graphic, i.depth, i.lateral, place, turn, true);
        const bool near = i.depth == 1 && i.lateral == 0;
        if (graphic == 0x80C5 && s.u16(var::BossStage) == 4 && near) {
            canvas.fill(0x28, 9, 0x7F, 0x5E, 0);
            draw_effect(0x5D, s.u16(var::BossFrame), 0);
        }
        const int attack = byte(body, 0xA);
        if (attack > 0 && near) return draw_attack(graphic, place, attack - 1);
        draw_standing(graphic, i.depth, i.lateral, place, turn, false);
        s.set8(object_address(body) + 0xA, 0);
    }

    GameState& s;
    Graphics& g;
    Canvas canvas;
    int facing;
    View view{};
    std::vector<Item> items;
    int added = 0;
    std::array<int, 48> stacked = [this] {  // Zaehler je Ecke (+0x21E2C)
        std::array<int, 48> a;
        a.fill(s.mirrored ? 4 : 0);
        return a;
    }();
    int stacked_niche = 0;
    int monster_jitter = s.monster_jitter;
};
}  // namespace

View draw_view(GameState& state, Graphics& graphics) { return Drawer(state, graphics).run(); }

View draw_boss(GameState& state, Graphics& graphics, int depth, int turn) { return Drawer(state, graphics).run_with_boss(depth, turn); }

void flip_view(GameState& state) {
    state.mirrored = !state.mirrored;
    state.monster_jitter = state.monster_jitter >= 2 ? state.monster_jitter - 2 : 0x10;
}

}  // namespace bc
