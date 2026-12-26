// Zaehlt den Zeichenaufwand einer Ansicht, fuer tools/measure_draw.py
// Aufruf: bc_draw_work <original/amiga> <Variablenbereich aus dem Amiga> <gespiegelt 0|1> x,y,richtung ...
//         bc_draw_work <original/amiga> <Variablenbereich> weg monster,x,y,nach x,nach y ...   zaehlt Wegsuchen: Felder, Nachbarn
// Ausgabe je Ort: Bilder mit Maske, ihre Woerter, volle Bilder, ihre Woerter, gespiegelte, umgefaerbte Bytes, gesetzte Zeilen
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/monsters.h"
#include "core/viewport.h"
#include "formats/graphics.h"
#include "formats/hunk.h"

namespace {
std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Datei fehlt: " + path.string());
    std::vector<std::uint8_t> data(static_cast<std::size_t>(std::filesystem::file_size(path)));
    in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return data;
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc < 5) throw std::runtime_error("Aufruf: siehe draw_work.cpp");
    const std::filesystem::path original = argv[1];
    const auto variables = read_file(argv[2]);
    bc::GameState state;
    if (variables.size() != state.bytes().size()) throw std::runtime_error("Variablenbereich hat die falsche Groesse");
    std::ranges::copy(variables, state.bytes().begin());
    if (std::string(argv[3]) == "weg") {
        for (int i = 4; i < argc; ++i) {
            int id = 0, x = 0, y = 0, to_x = 0, to_y = 0;
            if (std::sscanf(argv[i], "%d,%d,%d,%d,%d", &id, &x, &y, &to_x, &to_y) != 5) throw std::runtime_error("Weg: monster,x,y,x,y");
            bc::GameState now = state;
            bc::find_path(now, static_cast<std::uint16_t>(id), x, y, to_x, to_y);
            std::printf("%u %u\n", now.search.fields, now.search.looks);
        }
        return 0;
    }
    const int map = state.u16(bc::var::Map);
    if (map < 1 || map > 13) throw std::runtime_error("keine Karte geladen");
    bc::Graphics graphics(bc::load_game_program(read_file(original / "bcdft")));
    graphics.load_interface(read_file(original / "bcdfa"));
    const int set = map < 5 || map > 11 ? 1 : map == 5 ? 2 : 3;
    graphics.load_tiles(read_file(original / (std::string("bcdf") + static_cast<char>('w' + set))), set);
    graphics.load_monsters(read_file(original / (std::string("bcdf") + static_cast<char>('a' + map))), map);
    for (int i = 4; i < argc; ++i) {
        int x = 0, y = 0, facing = 0;
        if (std::sscanf(argv[i], "%d,%d,%d", &x, &y, &facing) != 3) throw std::runtime_error("Ort: x,y,richtung");
        bc::GameState now = state;
        now.mirrored = argv[3][0] == '1';
        now.set16(bc::var::PartyX, static_cast<std::uint16_t>(x));
        now.set16(bc::var::PartyY, static_cast<std::uint16_t>(y));
        now.set16(bc::var::Facing, static_cast<std::uint16_t>(facing));
        const bc::Work w = bc::draw_view(now, graphics).work;
        std::printf("%u %u %u %u %u %u %u\n", w.blits, w.masked, w.copies, w.copied, w.mirrored, w.recolored, w.dotted);
    }
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "Fehler: %s\n", e.what());
    return 1;
}
