// Vergleicht die Lader mit Pruefsummen, Vollbilder aus tools/render_bcdfr.py (unabhaengige Umsetzung). Die Karten selbst prueft test_oracle.cpp gegen die Laderoutine des Originals.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/creation.h"
#include "core/objects.h"
#include "core/savegame.h"
#include "core/viewport.h"
#include "formats/adf.h"
#include "formats/fullscreen.h"
#include "formats/hunk.h"
#include "formats/graphics.h"

static std::vector<std::uint8_t> read(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

// FNV-1a ueber R, G, B aller Pixel
static std::uint32_t hash(const bc::IndexedImage& im) {
    std::uint32_t h = 2166136261u;
    for (const auto px : im.pixels)
        for (int shift = 16; shift >= 0; shift -= 8)
            h = (h ^ ((im.palette[px] >> shift) & 255u)) * 16777619u;
    return h;
}

// Anfangskarten aus bcdfs: Offsettabelle, dann die Karten
static void first_map(bc::GameState& state, bc::Dungeons& dungeons, const std::vector<std::uint8_t>& s, const bc::OpenCall& open) {
    constexpr std::ptrdiff_t kTable = 4 * bc::kMapCount;
    bc::reset_game(state);
    for (int i = 0; i < kTable; ++i) state.set8(bc::var::MapOffsets + i, s.at(static_cast<std::size_t>(i)));
    dungeons = bc::Creation::dungeons(s);
    state.mirrored = false;
    bc::change_map(state, dungeons, -1, 1, open);
}

// Jede Karte zweimal aus- und eingepackt: Das erste Mal vergibt neue Objektnummern, danach bleibt alles gleich
static int check_maps(bc::GameState& state, const std::vector<std::uint8_t>& s) {
    const bc::OpenCall ignore = [](bc::Open, std::initializer_list<std::int32_t>) {};
    bc::Dungeons dungeons;
    int failures = 0;
    for (int map = 1; map <= bc::kMapCount; ++map) {
        first_map(state, dungeons, s, ignore);
        bc::change_map(state, dungeons, 1, map, ignore);
        const auto repack = [&state](const std::vector<std::uint8_t>& packed) {
            bc::reset_game(state);
            bc::unpack_map(state, packed);
            return bc::pack_map(state, false);
        };
        const auto first = repack(bc::pack_map(state, false));
        const bool ok = first == repack(first);
        std::printf("Karte %d: %zu Bytes %s\n", map, first.size(), ok ? "ok" : "FEHLER");
        failures += !ok;
    }
    return failures;
}

// Ansichten nach einem neuen Spiel, jedes achte Feld. Die Pruefsummen stammen vom Port selbst, nachdem ihn
// test_oracle.cpp auf allen Karten gegen die Zeichenroutinen des Originals verglichen hat.
static int check_views(const bc::GameProgram& program, const std::filesystem::path& dir, const std::vector<std::uint8_t>& s) {
    const struct { int count; std::uint32_t want; } cases[bc::kMapCount] = {
        {292, 0x3cd47e3eu},  // Karte 1
        {368, 0xbd1d1046u},  // Karte 2
        {356, 0x51b801edu},  // Karte 3
        {424, 0x15dcb023u},  // Karte 4
        {316, 0x6fa04b8cu},  // Karte 5
        {308, 0x86440897u},  // Karte 6
        {376, 0xd0bd356au},  // Karte 7
        {48, 0x78758fe8u},  // Karte 8
        {268, 0xa4a62ad0u},  // Karte 9
        {36, 0x1cf8732au},  // Karte 10
        {336, 0x060effeeu},  // Karte 11
        {112, 0x28bfdff1u},  // Karte 12
        {32, 0x577da680u},  // Karte 13
    };
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < 256; ++i) {
        table[i] = i;
        for (int k = 0; k < 8; ++k) table[i] = (table[i] & 1 ? 0xEDB88320u : 0u) ^ (table[i] >> 1);
    }
    bc::Graphics graphics(program);
    graphics.load_interface(read(dir / "bcdfa"));
    const bc::OpenCall load = [&](bc::Open what, std::initializer_list<std::int32_t> arguments) {
        const int number = *arguments.begin();
        const char letter = static_cast<char>((what == bc::Open::LoadTileset ? 'w' : 'a') + number);
        const auto file = read(dir / (std::string("bcdf") + letter));
        if (what == bc::Open::LoadTileset) graphics.load_tiles(file, number);
        else graphics.load_monsters(file, number);
    };
    int failures = 0;
    bc::GameState state;
    std::ranges::copy(program.variables, state.bytes().begin());
    bc::Dungeons dungeons;
    first_map(state, dungeons, s, load);
    for (int map = 1; map <= bc::kMapCount; ++map) {
        if (map > 1) bc::change_map(state, dungeons, map - 1, map, load);
        std::uint32_t crc = 0xFFFFFFFFu;
        int count = 0;
        for (int y = 0; y < bc::kMapSize; ++y)
            for (int x = 0; x < bc::kMapSize; ++x) {
                const std::uint32_t q = bc::square_at(state, x, y);
                if (q == bc::kEmptySquare || (bc::square_type(q) & bc::kSquareWall) || (x + 3 * y) % 8) continue;
                for (int facing = 0; facing < 4; ++facing, ++count) {
                    state.set16(bc::var::PartyX, static_cast<std::uint16_t>(x));
                    state.set16(bc::var::PartyY, static_cast<std::uint16_t>(y));
                    state.set16(bc::var::Facing, static_cast<std::uint16_t>(facing));
                    bc::flip_view(state);
                    for (const std::uint8_t b : bc::draw_view(state, graphics).pixels) crc = table[(crc ^ b) & 255u] ^ (crc >> 8);
                }
            }
        crc = ~crc;
        const auto& c = cases[map - 1];
        const bool ok = count == c.count && crc == c.want;
        std::printf("Karte %d: %d Ansichten 0x%08xu %s\n", map, count, static_cast<unsigned>(crc), ok ? "ok" : "FEHLER");
        failures += !ok;
    }
    return failures;
}

int main(int argc, char** argv) {
    const std::filesystem::path dir = argc > 1 ? argv[1] : "original/amiga";
    for (const char* name : {"bcdfa", "bcdfb", "bcdfn", "bcdfr", "bcdfq", "bcdfs", "bcdft", "bcdfx", "bcdfy", "bcdfz"})
        if (!std::filesystem::exists(dir / name)) {
            std::printf("Originaldateien fehlen, Test uebersprungen\n");
            return 77;
        }
    const auto r = read(dir / "bcdfr");
    const auto q = read(dir / "bcdfq");
    const struct { bc::Fullscreen id; const char* name; std::uint32_t want; } cases[] = {
        {bc::Fullscreen::Raven, "raven", 0x7d7e987du},
        {bc::Fullscreen::Title, "title", 0x28c4775du},
        {bc::Fullscreen::Logo, "logo", 0x1503a1cau},
        {bc::Fullscreen::Plot, "plot", 0x91f4b920u},
    };
    int failures = 0;
    for (const auto& c : cases) {
        const std::uint32_t got = hash(bc::load_fullscreen(c.id, r, q));
        std::printf("%s %08x %s\n", c.name, got, got == c.want ? "ok" : "FEHLER");
        failures += got != c.want;
    }
    // Dieselben Dateien unmittelbar aus den Diskettenabbildern wie aus tools/adf_extract.py
    const std::filesystem::path disks = argc > 2 ? argv[2] : "original/adf";
    for (int number = 1; number <= 3; ++number) {
        const auto disk = disks / ("Black Crypt " + std::to_string(number) + " of 3.adf");
        if (!std::filesystem::exists(disk)) continue;
        for (const auto& [name, data] : bc::read_adf(read(disk))) {
            const bool ok = data == read(dir / name) || name == "disk.info";  // disk.info liegt auf allen dreien
            if (!ok) std::printf("Diskette %d: %s FEHLER\n", number, name.c_str());
            failures += !ok;
        }
        std::printf("Diskette %d gelesen\n", number);
    }
    const auto s = read(dir / "bcdfs");
    bc::GameState state;
    const auto program = bc::load_game_program(read(dir / "bcdft"));
    // Steinfarben: Karte 1, ein Farbwechsel auf Karte 3 (Aktion 0x1F mit Reihe 10) und die letzte Reihe
    for (const auto [ramp, first, last] : {std::array{0, 0x432, 0x986}, {10, 0x711, 0xF00}, {11, 0x006, 0x00F}})
        if (const auto colors = bc::load_dungeon_colors(program.code, ramp); colors[25] != 0xFFF || colors[26] != first || colors[31] != last)
            ++failures, std::printf("Farbreihe %d ist falsch\n", ramp);
    std::ranges::copy(program.variables, state.bytes().begin());
    failures += check_maps(state, s);
    failures += check_views(program, dir, s);
    return failures ? 1 : 0;
}
