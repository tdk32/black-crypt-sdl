#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <span>
#include <stdexcept>
#include <vector>

#include "core/mixer.h"
#include "core/objects.h"
#include "core/party.h"
#include "core/savegame.h"
#include "formats/adf.h"
#include "formats/big_endian.h"
#include "formats/ehb.h"
#include "formats/graphics.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FEHLER Zeile %d: %s\n", __LINE__, #c); ++failures; } } while (0)

// Kuenstliche Diskette (OFS): Datei "eins" aus zwei Datenbloecken, 500 Bytes
static std::vector<std::uint8_t> make_disk() {
    std::vector<std::uint8_t> disk(901120);
    disk[0] = 'D', disk[1] = 'O', disk[2] = 'S';
    const auto put = [&](std::size_t block, std::size_t at, std::uint32_t v) {
        for (std::size_t i = 0; i < 4; ++i) disk[512 * block + at + i] = static_cast<std::uint8_t>(v >> (24 - 8 * i));
    };
    const auto close = [&](std::size_t block) {  // Pruefsumme bei +20: alle Langworte zusammen 0
        std::uint32_t sum = 0;
        for (std::size_t i = 0; i < 512; i += 4) sum += bc::BigEndianReader(disk).u32(512 * block + i);
        put(block, 20, 0u - sum);
    };
    put(880, 0, 2), put(880, 508, 1), put(880, 24 + 4 * 7, 900);
    put(900, 0, 2), put(900, 8, 2), put(900, 24 + 4 * 71, 901), put(900, 24 + 4 * 70, 902), put(900, 324, 500), put(900, 508, 0xFFFFFFFDu);
    disk[512 * 900 + 432] = 4;
    for (std::size_t i = 0; i < 4; ++i) disk[512 * 900 + 433 + i] = static_cast<std::uint8_t>("eins"[i]);
    put(901, 0, 8), put(901, 8, 1), put(901, 12, 488), disk[512 * 901 + 24] = 7;
    put(902, 0, 8), put(902, 8, 2), put(902, 12, 12), disk[512 * 902 + 24 + 11] = 9;
    for (const std::size_t block : {880u, 900u, 901u, 902u}) close(block);
    return disk;
}

int main() {
    auto disk = make_disk();
    const auto files = bc::read_adf(disk);
    CHECK(files.size() == 1 && files.contains("eins") && files.at("eins").size() == 500);
    CHECK(files.at("eins")[0] == 7 && files.at("eins")[499] == 9);
    const auto refused = [](const std::vector<std::uint8_t>& data) {
        try { (void)bc::read_adf(data); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    disk[512 * 902 + 30] = 1;  // Pruefsumme stimmt nicht mehr
    CHECK(refused(disk));
    CHECK(refused({}));
    CHECK(refused(std::vector<std::uint8_t>(901120)));

    const std::array<std::uint8_t, 4> raw{0x12, 0x34, 0x56, 0x78};
    const bc::BigEndianReader r(raw);
    CHECK(r.u16(0) == 0x1234);
    CHECK(r.u32(0) == 0x12345678u);
    bool thrown = false;
    try { (void)r.u32(1); } catch (const std::out_of_range&) { thrown = true; }
    CHECK(thrown);

    std::array<std::uint16_t, 32> colors{};
    colors[1] = 0x0FA3;
    const auto pal = bc::make_ehb_palette(colors);
    CHECK(pal[1] == 0xFFFFAA33u);
    CHECK(pal[33] == 0xFF775511u);

    // 8x1 Pixel: Pixel 0 nur Ebene 1, Pixel 1 nur Ebene 6, Pixel 7 alle Ebenen
    const std::vector<std::uint8_t> planes{0x81, 0x01, 0x01, 0x01, 0x01, 0x41};
    const auto px = bc::decode_planar(planes, 8, 1, 6);
    CHECK(px[0] == 1);
    CHECK(px[1] == 32);
    CHECK(px[2] == 0);
    CHECK(px[7] == 63);

    // Kuenstliche Karte: leere Zeile, dann Monster mit Beute und Folgeobjekt mit Aktion
    std::vector<std::uint8_t> file;
    const auto put = [&file](std::initializer_list<int> l) {
        for (const int b : l) file.push_back(static_cast<std::uint8_t>(b));
    };
    put({0, 0, 0, 0, 1, 0x40, 0xFF, 5, 5, 0x2F, 0xF3, 0x90, 1});
    put({0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3});
    put({0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    put({0, 7, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    put({0, 8, 0, 0, 0, 0x1D, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0});
    put({1, 2, 3, 4, 5, 6, 7, 4});
    put({0, 0});
    bc::GameState state;
    bc::reset_game(state);
    bc::unpack_map(state, file);
    const std::uint32_t square = bc::square_at(state, 5, 1);
    CHECK(bc::square_at(state, 5, 0) == bc::kEmptySquare);
    CHECK(bc::square_type(square) == bc::kSquareDark && bc::square_level(square) == 3);
    CHECK(bc::square_walls(square) == (bc::kNorth | bc::kWest));
    CHECK(bc::square_object(square) == 1 && bc::is_monster(state, 1));  // 2 = Zweitdatensatz, 3 = Beute
    CHECK(state.u16(bc::object_address(1) + bc::object::WordA) == 3);
    CHECK(state.u16(bc::object_address(1) + bc::object::Next) == 4 && bc::object_type(state, 4) == 0x1D);
    // Neue Nummern, sonst gleich; danach ist nach dem Freigeben wieder alles frei
    const auto map = bc::pack_map(state, true);
    CHECK(map.size() == file.size() && std::equal(file.end() - 10, file.end() - 3, map.end() - 10));
    CHECK(bc::allocate_object(state) == 4);
    // Abgeschnittene Datei muss sauber scheitern
    for (std::size_t size = 0; size < file.size(); ++size) {
        bc::reset_game(state);
        thrown = false;
        try { bc::unpack_map(state, std::span(file).first(size)); } catch (const std::out_of_range&) { thrown = true; }
        CHECK(thrown);
    }

    // RLE: 3 Bytes kopieren, 2-mal 7, Ende; danach steht pos hinter dem Endezeichen
    const std::vector<std::uint8_t> packed{0x07, 1, 2, 3, 0x04, 7, 0, 99};
    std::size_t pos = 0;
    CHECK((bc::unpack_rle(packed, pos) == std::vector<std::uint8_t>{1, 2, 3, 7, 7}));
    CHECK(pos == 7);
    thrown = false;
    try { pos = 7; (void)bc::unpack_rle(packed, pos); } catch (const std::out_of_range&) { thrown = true; }
    CHECK(thrown);

    // Bewegung: Wand, geschlossene und offene Tuer, Rueckwaerts, Drehen. Alles Weitere prueft test_oracle.cpp
    bc::reset_game(state);
    bc::Dungeons dungeons;
    int drawn = 0;
    const bc::OpenCall open = [&](bc::Open what, std::initializer_list<std::int32_t>) { drawn += what == bc::Open::DrawView; };
    const bc::World world{state, dungeons, open};
    const auto is_at = [&state](int x, int y, int facing) {
        return state.u16(bc::var::PartyX) == x && state.u16(bc::var::PartyY) == y && state.u16(bc::var::Facing) == facing;
    };
    for (int x = 4; x <= 7; ++x)
        for (int y = 3; y <= 6; ++y) state.set32(bc::cell_address(x, y), bc::kEmptySquare);
    state.set32(bc::cell_address(5, 5), bc::kEmptySquare | bc::kNorth << 12);
    state.set16(bc::var::Map, 1);
    state.set16(bc::var::PartyX, 5);
    state.set16(bc::var::PartyY, 5);
    bc::move_party(world, bc::Direction::Forward);
    CHECK(is_at(5, 5, bc::FaceNorth) && drawn == 0);
    bc::move_party(world, bc::Direction::Backward);
    CHECK(is_at(5, 4, bc::FaceNorth) && drawn == 1);
    state.set32(bc::cell_address(6, 4), bc::kEmptySquare + 1);
    for (int i = 0; i < bc::object::Size; ++i) state.set8(bc::object_address(1) + i, i == bc::object::Type ? 0x11 : 0);
    bc::turn_party(world, 1);
    CHECK(is_at(5, 4, bc::FaceEast) && drawn == 2);
    bc::move_party(world, bc::Direction::Forward);
    CHECK(is_at(5, 4, bc::FaceEast));
    state.set16(bc::object_address(1) + bc::object::WordE, 1);
    bc::move_party(world, bc::Direction::Forward);
    CHECK(is_at(6, 4, bc::FaceEast) && bc::find_object(state, 6, 4, 0x11) == 1);

    // Tonkanal: Wiederholung nach 4 Worten, Lautstaerke halb, Kanal 1 ist rechts. 50 Ausgabewerte je Byte; am Ende jedes Bytes sind
    // die Filter eingeschwungen
    constexpr std::size_t kEach = 50;
    bc::Paula paula;
    for (int i = 0; i < 16; ++i) paula.memory.push_back(static_cast<std::uint8_t>(8 * i));
    paula[1] = {.at = 0, .words = 4, .period = 100 * kEach, .volume = 32};
    paula.start(1);
    paula[1].at = 8;  // gilt erst beim Wiederholen
    std::array<float, 2 * kEach * 24> heard{};
    paula.render(heard, static_cast<int>(bc::Paula::kClock / 100));
    for (std::size_t i = 0; i < 24; ++i) {
        const int byte = static_cast<int>(i < 8 ? i : 8 + i % 8);
        const std::size_t at = 2 * (kEach * (i + 1) - 2);
        CHECK(heard[at] == 0.0f);
        CHECK(std::abs(heard[at + 1] - static_cast<float>(8 * byte) / 128 / 4) < 0.002f);
    }

    std::printf(failures ? "%d Fehler\n" : "Alle Tests bestanden\n", failures);
    return failures ? 1 : 0;
}
