// Pruefspieler: geht mit den Regeln des Ports durch alle Karten, probiert Schalter, Schluessel, Nischen und Raetsel aus und
// schreibt auf, was sie bewirken. Koordinaten wie im Loesungsbuch: (x, y, Ebene). Belege: re/notes/durchspielen.md
// Kein Originalverhalten: Die Gruppe ist unverwundbar, erreichte Monster sterben sofort, Schriftzeichen werden entfernt,
// Zauberfelder gebannt (gebrauchte Staerke steht im Protokoll) und Raetsel richtig beantwortet.
// Aufruf: bc_playthrough <original/amiga> [--seconds n] [--threads n] [--seed n] [--tape datei] [--from datei] [--save datei] [--load datei] [--log datei] [--map karte,ebene] [--states datei [--every n] [--check]] [--starts ordner] [--new-saves ordner]
// Mehrere Spieler probieren gleichzeitig; weiter geht es mit denen, die am meisten Neues gefunden haben. Die Zuege der besten Partie
// kommen auf ein Band (--tape); --from spielt eins ab. --save und --load: Zwischenstaende, um weiterzusuchen.
// --starts mit --from: Spielstaende zum Probespielen, je Karte einer.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "core/actions.h"
#include "core/characters.h"
#include "core/combat.h"
#include "core/creation.h"
#include "core/events.h"
#include "core/items.h"
#include "core/monsters.h"
#include "core/objects.h"
#include "core/party.h"
#include "core/savegame.h"
#include "core/spells.h"
#include "core/tick.h"
#include "core/viewport.h"
#include "formats/graphics.h"
#include "formats/hunk.h"
#include "outfit.h"

namespace {
using namespace bc;
using Bytes = std::vector<std::uint8_t>;

Bytes read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Datei fehlt: " + path.string());
    Bytes data(static_cast<std::size_t>(std::filesystem::file_size(path)));
    in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return data;
}

struct NoHost : CreationHost {
    Input frame(const Creation&) override { return {0, 0, false, kNoKey}; }
};

constexpr int kLevelBase = -0x7BAA, kPlaques = -0x7B90, kAnswers = -0x7932;
constexpr int kDrawnDoor = area::Door;

struct Square { int x, y; auto operator<=>(const Square&) const = default; };
Square operator+(Square a, Offset d) { return {a.x + d.x, a.y + d.y}; }

enum class Enter { Blocked, Free, Door, Field, Monster, Rune, Plate, Pit, Move };

// Ein Spielzug. Nur so aendert der Spieler die Welt, deshalb laesst sich eine Partie genau wiederholen.
enum Code : std::uint8_t { Step = 'S', Turn = 'D', Click = 'C', Hold = 'H', Wait = 'T', Kill = 'M', Dispel = 'Z', Erase = 'R', Solve = 'L', Unpack = 'O', Discard = 'V', Artifact = 'E' };
struct Move { std::uint8_t code; int a = 0, b = 0, c = 0; };
using Tape = std::vector<Move>;

// Alles, was eine Partie ausmacht
struct Match {
    GameState state;
    Dungeons dungeons;
    std::vector<std::uint16_t> bag;
    std::set<std::uint16_t> left;           // absichtlich abgelegt
    std::set<std::pair<int, Square>> visited;
    std::map<std::string, int> tries, missing;
    std::set<std::string> news;             // jede Wirkung, die es noch nicht gab
    Tape tape;
    std::vector<std::string> log;
    int steps = 0, fails = 0;
    std::size_t worth() const { return visited.size() + 5 * news.size(); }
};

class Player : Match {
public:
    explicit Player(const std::filesystem::path& originals) : folder_(originals) {
        GameState& s = state;
        program_ = load_game_program(read_file(folder_ / "bcdft"));
        std::ranges::copy(program_.variables, s.bytes().begin());
        const Bytes maps = read_file(folder_ / "bcdfs");
        NoHost host;
        const Creation creation(load_program(read_file(folder_ / "bcdfp")), read_file(folder_ / "bcdfo"), host);
        load_game(s, portraits_, dungeons, creation.characters(maps), Creation::dungeons(maps), open_);
        s.set16(var::Idle, 1), s.set16(var::Finished, 0);
        start_screen(w);
        learn_levels();
        look();
        protect();
    }

    const Match& match() const { return *this; }
    void take_over(const Match& m) {
        static_cast<Match&>(*this) = m;
        look();
    }

    // Karte einer Ebene als Text. Gross = wirksam: D Tuer, P Saeule, T Teleporter oder Treppe, O Grube, F Zauberfeld, B Platte,
    // S Schalter, N Nische, R Raetsel, M Monster, * Gegenstand; . besucht, o noch nicht
    void draw(int m, int level) {
        const GameState keep = s;
        const Dungeons all = dungeons;
        if (m != map()) change_map(s, dungeons, map(), m, open_);
        const Square c = corner_.at({m, level});
        int width = 0, height = 0;
        const auto inside = [&](int x, int y) { return x >= 0 && y >= 0 && x < kMapSize && y < kMapSize && s.u32(cell_address(x, y)) != kEmptySquare && square_level(square_at(s, x, y)) == level; };
        for (int x = 0; x < kMapSize; ++x)
            for (int y = 0; y < kMapSize; ++y)
                if (inside(x, y)) width = std::max(width, x - c.x + 1), height = std::max(height, y - c.y + 1);
        for (int row = height - 1; row >= 0; --row) {
            std::string top = "    ", line;
            char number[8];
            std::snprintf(number, sizeof number, "%3d ", row);
            line = number;
            for (int column = 0; column < width; ++column) {
                const Square p{c.x + column, c.y + row};
                if (!inside(p.x, p.y)) { top += "    ", line += "    "; continue; }
                const std::uint32_t square = square_at(s, p.x, p.y);
                std::string mark;
                objects(p, [&](std::uint16_t id, int o) {
                    if (is_monster(s, id)) { mark += 'M'; return; }
                    const int type = s.u8(o + object::Type), quarter = s.u8(o + 4) & 0xF0;
                    const bool on = s.u16(o + object::WordA) == 0;
                    const auto add = [&](char letter, bool active) { mark += active ? letter : static_cast<char>(letter - 'A' + 'a'); };
                    if (type == 0x11) add('D', (s.u16(o + object::WordE) & 1) == 0);
                    else if (type == 0x17 || type == 0x2F) add('P', on);
                    else if (type == 0x12) add('T', on);
                    else if (type == 0x14 && s.u16(o + object::Word10) != 1) add('O', on);
                    else if (type == 0x10) add(s.u16(o + object::WordC) == 2 ? 'F' : 'G', on);
                    else if (type == 0x1E) add('B', on);
                    else if (type == 0x1D) add('S', on);
                    else if (type == 0x16) add('N', on);
                    else if (type == 0x21) add('R', s.u8(o + object::Value) != 0);
                    else if (type == 0x1F) mark += '~';
                    else if (quarter == 0x30 || quarter == 0x60 || quarter == 0x90 || quarter == 0xC0) mark += '*';
                });
                const bool solid = (square_type(square) & kSquareWall) != 0;
                std::string cell = mark.substr(0, 3);
                if (cell.size() < 3) cell += solid ? '#' : visited.contains({m, p}) ? '.' : 'o';
                while (cell.size() < 3) cell += solid ? '#' : ' ';
                top += (square_walls(square) & 1) != 0 ? "+---" : "+   ";
                line += ((square_walls(square) & 8) != 0 ? "|" : " ") + cell;
            }
            std::printf("%s\n%s\n", top.c_str(), line.c_str());
        }
        std::printf("    ");
        for (int column = 0; column < width; ++column) std::printf("%3d ", column);
        std::printf("\n");
        // Ausloeser: Stufe, Aktion (re/notes/regeln.md), Ziel, wie oft, Verzoegerung, Wert
        for (int x = 0; x < kMapSize; ++x)
            for (int y = 0; y < kMapSize; ++y)
                if (inside(x, y)) objects({x, y}, [&](std::uint16_t id, int o) {
                    if (is_monster(s, id)) return;
                    const int type = s.u8(o + object::Type), quarter = s.u8(o + 4) >> 4;
                    if (type == 0x12 || type == 0x14) std::printf("%s Sprung %02x Art %d%s nach Karte %d %s\n", name({x, y}).c_str(), type, s.u16(o + object::Word10), s.u16(o + object::WordA) != 0 ? " aus" : "",
                        type == 0x12 ? s.u8(o + object::Value) : 0, s.u16(o + object::WordC) < 64 && s.u16(o + object::WordE) < 64 ? name({s.u16(o + object::WordC), s.u16(o + object::WordE)}).c_str() : "?");
                    if (type == 0x22) std::printf("%s Schloss Bart %d, noch %d\n", name({x, y}).c_str(), s.u16(o + object::WordC), s.u16(o + object::WordE));
                    if (type == 0x1F) std::printf("%s Einsatz Art %d, hat %d\n", name({x, y}).c_str(), s.u16(o + object::WordE), s.u8(o + object::Value));
                    if (type != 0x0F && type != 0x16 && type != 0x1D && type != 0x1E && type != 0x1F && type != 0x21) return;
                    std::printf("%s Ausloeser %02x Seite %x Stand %d Stufe %d Art %d/%d:", name({x, y}).c_str(), type, quarter, s.u16(o + object::WordA), s.u16(o + object::Word10), s.u16(o + object::WordE), s.u8(o + object::Value));
                    const int first = s.u8(o + object::WordC + 1);
                    int steps = 0;
                    for (int at = first; at != 0 && ++steps < 60;) {
                        const int a = var::Actions + 8 * at;
                        std::printf(" [%d: %02x %s x%d +%d =%d]", s.u8(a + 1), s.u8(a), s.u8(a + 2) < 64 && s.u8(a + 3) < 64 ? name({s.u8(a + 2), s.u8(a + 3)}).c_str() : "?", static_cast<std::int8_t>(s.u8(a + 4)), s.u8(a + 5), s.u8(a + 6));
                        at = s.u8(a + 7);
                        if (at == first) break;
                    }
                    std::printf("\n");
                });
        s = keep;
        dungeons = all;
    }

    // Alle Schluessel, auch in Nischen, Behaeltern und bei Monstern
    void keys() {
        const GameState keep = s;
        const Dungeons all = dungeons;
        for (int m = 1; m <= kMapCount; ++m) {
            if (m != map()) change_map(s, dungeons, map(), m, open_);
            for (int x = 0; x < kMapSize; ++x)
                for (int y = 0; y < kMapSize; ++y) {
                    if (s.u32(cell_address(x, y)) == kEmptySquare) continue;
                    const std::function<void(std::uint16_t, int, std::string)> show = [&](std::uint16_t id, int depth, std::string in) {
                        for (; id != 0 && depth < 6; id = s.u16(object_address(id) + object::Next)) {
                            const int o = object_address(id), type = s.u8(o + object::Type);
                            if (is_monster(s, id)) { show(s.u16(o + monster::Loot), depth + 1, in + " bei Monster"); continue; }
                            if (type == 6 || type == 0x2B) std::printf("Karte %d %s%s: %s, Seite %x\n", m, name(m, {x, y}).c_str(), in.c_str(), item_text(id).c_str(), s.u8(o + 4) >> 4);
                            if (is_container(static_cast<std::uint8_t>(type))) show(s.u16(o + object::WordC), depth + 1, in + " in Behaelter");
                            if (type == 0x22) std::printf("Karte %d %s: Schloss Bart %d%s\n", m, name(m, {x, y}).c_str(), s.u16(o + object::WordC), s.u16(o + object::WordE) == 0 ? " offen" : "");
                        }
                    };
                    show(square_object(square_at(s, x, y)), 0, "");
                }
        }
        s = keep;
        dungeons = all;
    }

    // Sucht weiter, bis so viele Unternehmungen nichts Neues brachten
    // Ergebnis: leer, oder der Ort, an dem es nichts mehr zu tun gab
    std::string explore(unsigned seed, int patience, std::chrono::steady_clock::time_point until) {
        random_.seed(seed);
        for (int idle = 0; idle < patience && std::chrono::steady_clock::now() < until; ++idle) {
            const std::size_t before = worth();
            if (!act()) return "Karte " + std::to_string(map()) + " " + name(here());
            if (worth() > before) idle = -1;
        }
        return {};
    }

    Bytes frozen() const {  // Variablenbereich, Zufall, abgelegte Karten
        Bytes out(s.bytes().begin(), s.bytes().end());
        out.insert(out.end(), s.random.state.begin(), s.random.state.end());
        for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(dungeons.size() >> shift));
        out.insert(out.end(), dungeons.begin(), dungeons.end());
        return out;
    }

    // at_mark bekommt alle so vielen Zuege und am Ende den Zustand (fuer tools/verify_playthrough.py und den Test)
    void replay(const Tape& moves, std::size_t every = 0, const std::function<void(const Bytes&)>& at_mark = {}) {
        for (std::size_t i = 0; i < moves.size(); ++i) {
            const Move& m = moves[i];
            if (every != 0 && i % every == 0) at_mark(frozen());
            const int from = map(), x = here().x, y = here().y;
            if (const auto entry = entries_.find(i); entry != entries_.end() && at_the_door(entry->second) && m.code == Step) {
                const GameState keep = s;
                s.set16(var::Facing, static_cast<std::uint16_t>((facing() + m.a) & 3));
                write_start(entry->second, i);
                s = keep;
            }
            collect(m);
            try {
                apply(m);
            } catch (const std::exception&) {
                std::printf("Zug %zu: %c %d %d %d auf Karte %d Feld %d/%d Blick %d, danach Karte %d Feld %d/%d\n", tape.size(), m.code, m.a, m.b, m.c, from, x, y, facing(), map(), here().x, here().y);
                throw;
            }
            if (const auto entry = entries_.find(i); entry != entries_.end() && !at_the_door(entry->second)) write_start(entry->second, i);
        }
        if (every != 0) at_mark(frozen());
    }

    // Beim ersten Betreten jeder Karte einen Spielstand mit passender Gruppe schreiben: ordner/karteNN
    void write_starts(const std::filesystem::path& folder, const Tape& moves) {
        const Match begin = *this;
        std::set<int> seen{map()};
        for (std::size_t i = 0; i < moves.size(); ++i) {
            if (moves[i].code == Hold) last_use_[static_cast<std::uint16_t>(moves[i].a)] = i;
            apply(moves[i]);
            if (seen.insert(map()).second) entries_[i] = map();
        }
        static_cast<Match&>(*this) = begin;
        start_folder_ = folder;
        write_start(map(), 0);
    }

    // Zwei Spielstaende als Ausgangslage fuer tools/oracle.py, falls keine Save-Disk da ist: A = neues Spiel, B = ein Stueck weiter
    void write_new_saves(const std::filesystem::path& folder) {
        std::filesystem::create_directories(folder);
        const auto write = [&](const char* file, const Bytes& data) {
            std::ofstream out(folder / file, std::ios::binary);
            out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
            if (!out) throw std::runtime_error("nicht zu schreiben: " + (folder / file).string());
        };
        const Bytes maps = read_file(folder_ / "bcdfs");
        NoHost host;
        write("CHARACTERSA", Creation(load_program(read_file(folder_ / "bcdfp")), read_file(folder_ / "bcdfo"), host).characters(maps));
        write("OrigDungeonsA", Creation::dungeons(maps));
        (void)explore(1, 3, std::chrono::steady_clock::now() + std::chrono::seconds(60));
        store_map(s, dungeons, false);
        write("CHARACTERSB", save_characters(s, portraits_));
        write("OrigDungeonsB", dungeons);
        std::printf("Spielstaende A und B in %s, B auf Karte %d nach %d Schritten\n", folder.string().c_str(), map(), steps);
    }

    void report() {
        std::printf("Stand: Karte %d, %s, %d Schritte, %zu Zuege, %zu Gegenstaende, %zu Wirkungen, %d Datensaetze frei\n", map(), name(here()).c_str(), steps, tape.size(), bag.size(), news.size(), free_objects());
        std::map<int, int> count;
        for (const auto& [m, p] : visited) ++count[m];
        for (const auto& [m, n] : count) std::printf("Karte %2d: %3d Felder besucht\n", m, n);
        // Was fehlt: Felder und Gegenstaende
        const GameState keep = s;
        const Dungeons all = dungeons;
        for (const auto& [m, n] : count) {
            if (m != map()) change_map(s, dungeons, map(), m, open_);
            std::map<int, std::string> gaps;
            for (int y = 0; y < kMapSize; ++y)
                for (int x = 0; x < kMapSize; ++x) {
                    const std::uint32_t square = s.u32(cell_address(x, y));
                    if (square == kEmptySquare || (square_type(square) & kSquareWall) != 0) continue;
                    std::string things;
                    objects({x, y}, [&](std::uint16_t id, int o) {
                        const int quarter = s.u8(o + 4) & 0xF0;
                        const bool item = quarter == 0x30 || quarter == 0x60 || quarter == 0x90 || quarter == 0xC0;
                        if (!is_monster(s, id) && item) things += " " + item_text(id);
                    });
                    if (visited.contains({m, {x, y}}) && things.empty()) continue;
                    const std::string at = name({x, y});
                    gaps[square_level(square)] += (visited.contains({m, {x, y}}) ? " *" : " ") + at.substr(1, at.rfind(',') - 1) + things;
                }
            for (const auto& [level, text] : gaps) std::printf("Luecken Ebene %d:%s\n", s.u16(kLevelBase + 2 * (m - 1)) + level, text.substr(0, 900).c_str());
        }
        s = keep;
        dungeons = all;
        for (const auto& [text, m] : missing) std::printf("offen, Karte %d: %s\n", m, text.c_str());
        for (const std::uint16_t id : bag)
            if (const int type = s.u8(object_address(id) + object::Type); type == 6 || type == 0x2B) std::printf("uebrig: %s\n", item_text(id).c_str());
    }

private:
    // ---- Spielstaende zum Probespielen ----

    // Beim Abspielen gibt es keine Liste der Funde; sie ergibt sich aus den Zuegen
    void collect(const Move& m) {
        if (start_folder_.empty()) return;
        const auto id = static_cast<std::uint16_t>(m.a);
        const std::uint16_t held = s.u16(var::CursorItem);
        if (m.code == Hold && m.a == 0 && held != 0) held_.insert(held);
        if (m.code == Hold || m.code == Discard) held_.erase(id);
        if (m.code == Unpack)
            for (std::uint16_t in = s.u16(object_address(id) + object::WordC); in != 0; in = s.u16(object_address(in) + object::Next)) held_.insert(in);
        if (m.code != Discard) return;
        ItemRecord r;
        for (std::size_t i = 0; i < r.size(); ++i) r[i] = s.u8(object_address(id) + static_cast<int>(i));
        r[object::Next] = r[object::Next + 1] = 0;
        if (is_container(r[object::Type])) r[object::WordC] = r[object::WordC + 1] = 0;
        spare_.push_back(r);
    }

    // Hier wartet gleich hinter dem Eingang ein starkes Monster oder das Wasser: ein Schritt davor beginnen
    static bool at_the_door(int number) { return number >= 8 && number <= 10; }

    void write_start(int number, std::size_t move) {
        const GameState keep = s;
        const Dungeons all = dungeons;
        Finds finds{{held_.begin(), held_.end()}, spare_, {}, kStartHealth, number == 9 || number == 10, [this](std::uint16_t id) { return item_text(id); }};
        for (const std::uint16_t id : held_)
            if (const int o = object_address(id), type = s.u8(o + object::Type); (type == 6 || type == 0x2B || needed_.contains(s.u16(o))) && last_use_[id] > move) finds.important.insert(id);
        spend_points(s);
        std::vector<std::string> notes;
        if (number != 1) {
            notes = outfit(w, finds);
        } else {
            for (int k = 0; k < 4; ++k)
                for (const int field : {who::Health, who::HealthMax}) s.set16(character_address(k) + field, kStartHealth);
        }
        s.set16(var::CursorItem, 0);
        const int spare_records = free_objects();
        store_map(s, dungeons, false);
        char name[16];
        std::snprintf(name, sizeof name, "karte%02d", number);
        const std::filesystem::path folder = start_folder_ / name;
        std::filesystem::create_directories(folder);
        const Bytes people = save_characters(s, portraits_);
        const auto write = [&](const char* file, const Bytes& data) {
            std::ofstream out(folder / file, std::ios::binary);
            out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
            if (!out) throw std::runtime_error("nicht zu schreiben: " + (folder / file).string());
        };
        write("CHARACTERSA", people), write("OrigDungeonsA", dungeons);
        std::printf("Karte %d: Start auf Karte %d, Feld %d/%d, %d Datensaetze frei\n", number, map(), here().x, here().y, spare_records);
        for (const std::string& line : notes) std::printf("  %s\n", line.c_str());
        try_start(number, people, dungeons);
        s = keep;
        dungeons = all;
    }

    // Frisch laden und ohne Schutz eine Weile stehen bleiben: Wer lebt noch?
    void try_start(int number, const Bytes& people, const Bytes& maps) {
        Portraits portraits{};
        load_game(s, portraits, dungeons, people, maps, open_);
        s.set16(var::Idle, 1), s.set16(var::Finished, 0);
        start_screen(w);
        const int from = map();
        if (at_the_door(number)) move_party(w, Direction::Forward);
        if (map() != number) throw std::runtime_error("Spielstand fuehrt nicht auf Karte " + std::to_string(number));
        if (from != map()) std::printf("  ein Schritt vorwaerts: Feld %d/%d\n", here().x, here().y);
        for (const int ticks : {60, 240}) {
            for (int i = 0; i < ticks; ++i) run_tick(w);
            std::printf("  nach %d Takten mehr:", ticks);
            for (int k = 0; k < 4; ++k) std::printf(" %d/%d", s.u16(character_address(k) + who::Health), s.u16(character_address(k) + who::HealthMax));
            std::printf("\n");
        }
    }

    // ---- Welt ----

    Graphics& graphics() {
        const int map = s.u16(var::Map);
        auto& g = graphics_.at(static_cast<std::size_t>(map));
        if (!g) {
            g.emplace(program_);
            g->load_interface(read_file(folder_ / "bcdfa"));
            const int set = map < 5 || map > 11 ? 1 : map == 5 ? 2 : 3;
            g->load_tiles(read_file(folder_ / (std::string("bcdf") + static_cast<char>('w' + set))), set);
            g->load_monsters(read_file(folder_ / (std::string("bcdf") + static_cast<char>('a' + map))), map);
        }
        return *g;
    }

    void open(Open what, std::initializer_list<std::int32_t> a) {
        if (what == Open::DrawView && *a.begin() == 0) flip_view(s);
    }

    // Der einzige Weg, etwas zu aendern
    bool apply(const Move& m) {
        tape.push_back(m);
        switch (m.code) {
        case Step: move_party(w, static_cast<Direction>(m.a)); break;
        case Turn: turn_party(w, m.a); break;
        case Click: return press(m.a);
        case Hold: s.set16(var::CursorItem, static_cast<std::uint16_t>(m.a)); break;
        case Wait:
            for (int i = 0; i < m.a; ++i) protect(), run_tick(w);
            break;
        case Kill:
            s.set16(object_address(m.a) + monster::Health, 0);
            bury_monster(w, static_cast<std::uint16_t>(m.a), m.b, m.c, false);
            break;
        case Dispel: dispel_magic(w, m.a); break;
        case Erase:
            unlink_object(s, static_cast<std::uint16_t>(m.a), m.b, m.c);
            free_object(s, static_cast<std::uint16_t>(m.a));
            break;
        case Solve:  // Controls::answer_riddle nach der richtigen Antwort
            trigger(w, m.b, m.c, 0x21);
            s.set8(object_address(m.a) + object::Value, 0);
            break;
        case Unpack:  // Inhalt eines Behaelters herausnehmen
            for (std::uint16_t inside = s.u16(object_address(m.a) + object::WordC); inside != 0;) {
                const std::uint16_t next = s.u16(object_address(inside) + object::Next);
                s.set16(object_address(inside) + object::Next, 0);
                inside = next;
            }
            s.set16(object_address(m.a) + object::WordC, 0);
            break;
        case Discard: free_object(s, static_cast<std::uint16_t>(m.a)); break;
        case Artifact: {  // Schutz, Bannkreis, Tor und Verbannung wie mit den vier Artefakten
            constexpr std::array kSteps{&boss_protection, &boss_binding, &boss_opening, &boss_banishing};
            kSteps.at(static_cast<std::size_t>(m.a))(w);
            break;
        }
        default: throw std::runtime_error("unbekannter Zug");
        }
        protect();
        return true;
    }

    // Klickt nur, was in der gezeichneten Ansicht anzuklicken ist
    bool press(int what) {
        if (what != area::NearLeft && what != area::NearRight && what != area::FarLeft && what != area::FarRight) {
            draw_view(s, graphics());
            bool there = false;
            for (int i = 0; i < 3; ++i) there |= s.u8(var::ViewRegions + 14 * i + 8) == what;
            if (!there) return false;
        }
        click_view(w, what, 0);
        protect();
        return true;
    }
    bool click(int what) { return apply({Click, what}); }

    int map() const { return s.u16(var::Map); }
    Square here() const { return {s.u16(var::PartyX), s.u16(var::PartyY)}; }
    int facing() const { return s.u16(var::Facing) & 3; }
    bool wall(Square p, int side) const { return (square_walls(square_at(s, p.x, p.y)) >> side & 1) != 0; }

    void objects(Square p, const std::function<void(std::uint16_t id, int at)>& f) const {
        int steps = 0;
        for (std::uint16_t id = square_object(square_at(s, p.x, p.y)); id != 0;) {
            if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
            const std::uint16_t next = s.u16(object_address(id) + object::Next);
            f(id, object_address(id));
            id = next;
        }
    }

    // Was beim Betreten geschieht, Reihenfolge wie enter_square (S1+0x27BAA)
    Enter probe(Square p) const {
        Enter out = Enter::Free;
        bool decided = false;
        objects(p, [&](std::uint16_t id, int o) {
            if (decided) return;
            const auto is = [&](Enter e) { out = e, decided = true; };
            if (is_monster(s, id)) return is(Enter::Monster);
            const bool active = s.u16(o + object::WordA) == 0;
            const int kind = s.u16(o + object::Word10), what = s.u16(o + object::WordC);
            switch (s.u8(o + object::Type)) {
            case 0x11: if ((s.u8(o + object::WordE + 1) & 1) == 0) is(Enter::Door); break;
            case 0x14: if (active && kind != 1) is(Enter::Pit); break;
            case 0x12: if (active) is(Enter::Move); break;
            case 0x17: case 0x2F: if (active) is(Enter::Blocked); break;
            case 0x10: if (active && what == 3) is(Enter::Rune); else if (active && what == 2) is(Enter::Field); break;
            case 0x1E: if (active) is(Enter::Plate); break;
            case 0x1F: is(Enter::Blocked); break;
            default: break;
            }
        });
        return out;
    }

    // ---- Schutz und Zeit ----

    void protect() {
        for (int k = 0; k < 4; ++k) {
            const int at = character_address(k);
            for (const int field : {who::Health, who::HealthMax}) s.set16(at + field, 30000);
            for (const int field : {who::Food, who::Water, who::Energy}) s.set16(at + field, 5000);
            for (const int field : {who::Poison, who::Disease}) s.set8(at + field, 0);
        }
    }

    void ticks(int n) {
        apply({Wait, n});
        for (int i = 0; s.u16(var::HoldLeft) != 0 && i < 400; ++i) apply({Wait, 1});
        changes();
    }

    // Steht fuer dieses Feld eine verzoegerte Aktion an?
    bool pending(Square q) const {
        int guard = 0;
        for (std::uint8_t node = s.u8(var::EventHead); node != kNoEvent && ++guard < 200; node = s.u8(event_address(node) + event_node::Next)) {
            const int at = event_address(node);
            if (s.u8(at + event_node::Type) == 0x28 && s.u8(at + event_node::A1) == q.x && s.u8(at + event_node::A2) == q.y) return true;
        }
        return false;
    }

    // Verzoegerte Wirkung: mal davor stehen bleiben, bis sie eintritt, mal gleich weiterlaufen
    void await(Square p, std::uint8_t type) {
        const std::uint16_t id = find_object(s, p.x, p.y, type);
        if (id == 0 || s.u16(object_address(id) + object::WordA) == 0 || random_() % 2 == 0) return;
        const std::size_t lines = log.size();
        for (int i = 0; i < 70 && log.size() == lines; ++i) ticks(1);
    }

    // ---- Protokoll ----

    template <class... A>
    void say(const char* format, A... a) {
        char line[400];
        if constexpr (sizeof...(a) == 0) std::snprintf(line, sizeof line, "%s", format);
        else std::snprintf(line, sizeof line, format, a...);
        log.emplace_back(line);
    }

    void learn_levels() {
        // Ecke jeder Ebene, einmal von allen Karten
        const GameState keep = s;
        const Dungeons all = dungeons;
        for (int m = 1; m <= kMapCount; ++m) {
            if (m != map()) change_map(s, dungeons, map(), m, open_);
            for (int x = 0; x < kMapSize; ++x)
                for (int y = 0; y < kMapSize; ++y) {
                    if (s.u32(cell_address(x, y)) == kEmptySquare) continue;
                    const auto key = std::pair(m, square_level(square_at(s, x, y)));
                    auto [it, fresh] = corner_.try_emplace(key, Square{x, y});
                    objects({x, y}, [&](std::uint16_t id, int o) {
                        if (is_monster(s, id)) return;
                        if (s.u8(o + object::Type) == 0x16 && s.u16(o + object::WordE) == 2) needed_.insert(s.u8(o + object::Value));
                        if (s.u8(o + object::Type) == 0x12 && s.u8(o + object::Value) != 0) stairs_[m].insert(s.u8(o + object::Value));
                    });
                    it->second.x = std::min(it->second.x, x), it->second.y = std::min(it->second.y, y);
                }
        }
        s = keep;
        dungeons = all;
    }

    std::string name(Square p) const { return name(map(), p); }
    std::string name(int m, Square p) const {
        const int level = square_level(square_at(s, p.x, p.y));
        const auto corner = corner_.find({m, level});
        const Square c = corner == corner_.end() ? Square{0, 0} : corner->second;
        return "(" + std::to_string(p.x - c.x) + "," + std::to_string(p.y - c.y) + "," + std::to_string(s.u16(kLevelBase + 2 * (m - 1)) + level) + ")";
    }

    std::string item_text(std::uint16_t id) const {
        const int o = object_address(id);
        std::string text = s.u16(o + 2) == 0xFFFF ? "?" : code_text(program_.code, item_name(s, id));
        char more[40];
        std::snprintf(more, sizeof more, " [%x/%02x", s.u16(o), s.u8(o + object::Type));
        text += more;
        if (s.u8(o + object::Type) == 6) text += " Bart " + std::to_string(s.u16(o + object::WordC));
        return text + "]";
    }

    // Waende und Einrichtungen, deren Zustand den Weg bestimmt
    using Picture = std::map<std::tuple<int, int, int, int>, int>;
    Picture snapshot_map() const {
        Picture out;
        for (int x = 0; x < kMapSize; ++x)
            for (int y = 0; y < kMapSize; ++y) {
                const std::uint32_t square = s.u32(cell_address(x, y));
                if (square == kEmptySquare) continue;
                out[{x, y, 0, 0}] = square_walls(square) | square_type(square) << 4;
                std::map<int, int> count;
                objects({x, y}, [&](std::uint16_t id, int o) {
                    if (is_monster(s, id)) return;
                    const int type = s.u8(o + object::Type);
                    const int n = count[type]++;
                    if (type == 0x11) out[{x, y, type, n}] = s.u16(o + object::WordE) & 1;
                    else if (type == 0x10 || type == 0x12 || type == 0x14 || type == 0x17) out[{x, y, type, n}] = s.u16(o + object::WordA);
                    else if (type == 0x16 || type == 0x1D || type == 0x1E || type == 0x1F || type == 0x21) out[{x, y, type, n}] = s.u16(o + object::WordA) & 2;
                });
            }
        return out;
    }

    // Schnelle Pruefsumme ueber dasselbe wie snapshot_map
    std::uint64_t sum_map() const {
        std::uint64_t sum = 0;
        const auto add = [&](std::uint64_t v) { sum = (sum ^ v) * 1099511628211u; };
        for (int at = cell_address(0, 0); at < cell_address(0, kMapSize); at += 4) {
            const std::uint32_t square = s.u32(at);
            if (square == kEmptySquare) continue;
            add((square >> 12 & 15) | square >> 28 << 4);
            for (std::uint16_t id = square_object(square); id != 0; id = s.u16(object_address(id) + object::Next)) {
                const int o = object_address(id), type = s.u8(o + object::Type);
                if (is_monster(s, id)) continue;
                if (type == 0x11 || type == 0x10 || type == 0x12 || type == 0x14 || (type >= 0x16 && type <= 0x17) || (type >= 0x1D && type <= 0x1F) || type == 0x21)
                    add(static_cast<std::uint64_t>(type) << 32 | static_cast<std::uint64_t>(s.u16(o + object::WordA)) << 16 | s.u16(o + object::WordE));
            }
        }
        return sum;
    }

    void look() {
        before_map_ = map();
        before_ = snapshot_map();
        sum_ = sum_map();
    }

    void changes() {
        if (map() != before_map_) return look();
        const std::uint64_t sum = sum_map();
        if (sum == sum_) return;
        sum_ = sum;
        Picture now = snapshot_map();
        if (now == before_) return;
        const std::size_t first = log.size();
        for (const auto& [key, value] : now) {
            const auto [x, y, type, n] = key;
            const auto old = before_.find(key);
            const int was = old == before_.end() ? -1 : old->second;
            if (was == value) continue;
            const std::string at = name({x, y});
            if (type == 0) {
                const int gone = was & ~value & 15, come = value & ~was & 15;
                std::string sides;
                for (int i = 0; i < 4; ++i)
                    if (gone >> i & 1) sides += std::string("-") + "NOSW"[i];
                    else if (come >> i & 1) sides += std::string("+") + "NOSW"[i];
                if (!sides.empty()) say("      Wand %s %s", at.c_str(), sides.c_str());
                if ((was ^ value) >> 4) say("      Feldart %s %x -> %x", at.c_str(), was >> 4, value >> 4);
                continue;
            }
            const char* what = type == 0x11 ? "Tuer" : type == 0x10 ? "Feld/Scheinwand" : type == 0x12 ? "Teleporter/Treppe" : type == 0x14 ? "Grube"
                             : type == 0x17 ? "Saeule" : type == 0x16 ? "Nische" : type == 0x1D ? "Schalter" : type == 0x1E ? "Platte" : type == 0x1F ? "Brunnen" : "Raetsel";
            const char* how = type == 0x11 ? (value != 0 ? "auf" : "zu") : type == 0x10 || type == 0x12 || type == 0x14 || type == 0x17 ? (value != 0 ? "weg" : "da")
                            : value != 0 ? "gesperrt" : "frei";
            say("      %s %s %s%s", what, at.c_str(), how, was == -1 ? " (neu)" : "");
        }
        for (const auto& [key, value] : before_)
            if (!now.contains(key)) say("      %s: Einrichtung %02x entfernt", name({std::get<0>(key), std::get<1>(key)}).c_str(), std::get<2>(key));
        before_ = std::move(now);
        for (std::size_t i = first; i < log.size(); ++i) news.insert(log[i]);
    }

    // ---- Gegenstaende ----

    void put_in_bag(std::uint16_t id) {
        bag.push_back(id);
        const int o = object_address(id);
        say("  nimmt %s", item_text(id).c_str());
        news.insert("Gegenstand " + std::to_string(id) + "/" + std::to_string(map()));
        if (!is_container(s.u8(o + object::Type))) return;
        std::vector<std::uint16_t> all;
        for (std::uint16_t inside = s.u16(o + object::WordC); inside != 0; inside = s.u16(object_address(inside) + object::Next)) all.push_back(inside);
        if (!all.empty()) apply({Unpack, id});
        for (const std::uint16_t inside : all) put_in_bag(inside);
    }

    // Es gibt nur 700 Datensaetze, und auch das Original prueft beim Erscheinen von Monstern nicht, ob noch einer frei ist.
    // Von allem, was nirgends gebraucht wird, reicht einer.
    void clear_out() {
        std::set<int> kinds;
        std::vector<std::uint16_t> keep;
        for (const std::uint16_t id : std::vector(bag)) {
            const int o = object_address(id), type = s.u8(o + object::Type), gfx = s.u16(o);
            const bool precious = type == 6 || type == 0x2B || needed_.contains(gfx) || (is_container(static_cast<std::uint8_t>(type)) && s.u16(o + object::WordC) != 0);
            if (precious || kinds.insert(gfx).second) keep.push_back(id);
            else apply({Discard, id});
        }
        bag = std::move(keep);
    }

    int free_objects() const {
        int n = 0;
        for (std::uint16_t id = s.u16(object_address(0) + object::Next); id != 0 && n < 4096; id = s.u16(object_address(id) + object::Next)) ++n;
        return n;
    }

    bool take(int what) {
        if (!click(what)) return false;
        const std::uint16_t id = s.u16(var::CursorItem);
        if (id == 0) return false;
        apply({Hold, 0});
        put_in_bag(id);
        return true;
    }

    // Mit dem Gegenstand in der Hand klicken; bleibt er uebrig, wieder einstecken
    bool use(std::uint16_t id, int what) {
        std::erase(bag, id);
        apply({Hold, id});
        const bool clicked = click(what);
        const std::uint16_t still = s.u16(var::CursorItem);
        if (still != 0) apply({Hold, 0}), bag.push_back(still);
        return clicked && still != id;
    }

    // ---- Bewegung ----

    void turn_to(int to) {
        while (facing() != to) apply({Turn, ((to - facing()) & 3) == 3 ? -1 : 1});
    }

    void kill_monsters(Square p) {
        for (int guard = 0; guard < 300; ++guard) {
            std::uint16_t found = 0;
            objects(p, [&](std::uint16_t id, int) { if (found == 0 && is_monster(s, id)) found = id; });
            if (found == 0) return;
            const int gfx = s.u16(object_address(found));
            apply({Kill, found, p.x, p.y});
            if (guard == 0) say("  besiegt Monster %x bei %s", gfx, name(p).c_str());
            if (gfx == 0x80C5) {  // stirbt nicht durch Waffen: geschwaecht mit den Artefakten verbannen
                for (int i = 0; i < 4; ++i) {
                    apply({Artifact, i});
                    say("  Artefakt %d, Endgegner Stufe %d", i + 1, s.u16(var::BossStage));
                }
                return;
            }
            if (guard > 2) apply({Wait, 1});  // verwandelt sich erst
        }
        throw std::runtime_error("Monster stirbt nicht");
    }

    // Ein Schritt mit allem, was er ausloest. false = blieb stehen
    bool step(int side) {
        const Square from = here(), to = from + facing_offset(side);
        const int from_map = map();
        if (!wall(from, side)) {
            bool boss = false;
            objects(to, [&](std::uint16_t id, int o) { boss |= is_monster(s, id) && s.u16(o) == 0x80C5; });
            if (boss) turn_to(side);
            kill_monsters(to);
            if (probe(to) == Enter::Rune) {
                const std::uint16_t rune = find_object(s, to.x, to.y, 0x10);
                say("  entfernt Schriftzeichen %d (Staerke %d) bei %s", s.u16(object_address(rune) + object::Word10),
                    s.u16(object_address(rune) + object::WordE), name(to).c_str());
                apply({Erase, rune, to.x, to.y});
            }
        }
        apply({Step, (side - facing()) & 3});
        visited.insert({map(), here()});
        ticks(1);
        ++steps;
        return map() != from_map || here() != from;
    }

    struct Reach { int distance; Square from; int side; };
    std::map<Square, Reach> reachable() const {
        std::map<Square, Reach> out{{here(), {0, here(), -1}}};
        std::vector<Square> queue{here()};
        for (std::size_t i = 0; i < queue.size(); ++i) {
            const Square p = queue[i];
            for (int side = 0; side < 4; ++side) {
                if (wall(p, side)) continue;
                const Square q = p + facing_offset(side);
                if (q.x < 0 || q.y < 0 || q.x >= kMapSize || q.y >= kMapSize || out.contains(q)) continue;
                const Enter e = probe(q);
                if (e != Enter::Free && e != Enter::Monster && e != Enter::Rune) continue;
                out[q] = {out.at(p).distance + 1, p, side};
                queue.push_back(q);
            }
        }
        return out;
    }

    // ---- Unternehmungen ----

    struct Goal {
        int rank = 0, distance = 0;
        std::string key;
        Square stand{};
        int side = 0;  // Blick, bei Schritten auch die Richtung
        std::function<void()> act;
    };

    int tried(const std::string& key) const {
        const auto it = tries.find(key);
        return it == tries.end() ? 0 : it->second;
    }

    bool act() {
        std::erase_if(missing, [&](const auto& m) { return m.second == map(); });
        clear_out();
        ++acts;
        errands_ = errands();
        const auto reach = reachable();
        std::optional<Goal> best;
        // Je oefter versucht, desto spaeter wieder; ab und zu etwas Zufaelliges
        const bool wild = random_() % 8 == 0;
        const auto offer = [&](int rank, const std::string& key, Square stand, int side, int most, std::function<void()> act) {
            const int before = tried(key);
            if (before >= most) return;
            rank += 10 * before;
            if (wild && rank >= 3) rank = 3 + static_cast<int>(random_() % 20);
            const int distance = reach.at(stand).distance;
            if (best && std::pair(best->rank, best->distance) <= std::pair(rank, distance)) return;
            best = Goal{rank, distance, key, stand, side, std::move(act)};
        };
        for (const auto& [p, r] : reach) {
            const std::string at = std::to_string(map()) + ":" + std::to_string(p.x) + "/" + std::to_string(p.y);
            if (!visited.contains({map(), p})) offer(2, "gehe " + at, p, -1, 3, [] {});
            objects(p, [&](std::uint16_t id, int o) {
                if (is_monster(s, id)) {  // manche tragen Schluessel
                    offer(s.u16(o + monster::Loot) != 0 ? 1 : 8, "jagt " + at, p, -1, 5, [] {});
                    return;
                }
                const int quarter = s.u8(o + 4) & 0xF0, type = s.u8(o + object::Type);
                const std::string here_at = at + " " + std::to_string(type) + "/" + std::to_string(quarter >> 4);
                if ((quarter == 0x30 || quarter == 0x60 || quarter == 0x90 || quarter == 0xC0) && !left.contains(id)) {
                    const int side = quarter == 0x30 ? 1 : quarter == 0x60 ? 2 : quarter == 0xC0 ? 3 : 0;  // Blick mit dem Viertel vorn links
                    offer(0, "Boden " + at + " " + std::to_string(id), p, side, 2, [this] { take(area::NearLeft); });
                }
                int side = -1;
                for (int i = 0; i < 4; ++i)
                    if (quarter == 0x10 << i) side = i;
                if (side < 0) return;
                switch (type) {
                case 0x16: alcove(p, side, here_at, offer); break;
                case 0x1D:
                    if (s.u16(o + object::WordA) != 0 || s.u16(o + object::WordC) == 0) break;
                    offer(3, "Schalter " + here_at, p, side, 40, [this, p] {
                        say("Schalter %s", name(p).c_str());
                        if (!click(area::Switch)) say("  ! nicht anzuklicken");
                        await(p, 0x1D);
                    });
                    break;
                case 0x20:
                    offer(4, "Tafel " + here_at, p, side, 1, [this, p, text = s.u16(o + object::WordC)] { plaque("Tafel", p, text - 1); });
                    break;
                case 0x21:
                    if (s.u8(o + object::Value) == 0) break;
                    offer(4, "Raetsel " + here_at, p, side, 1, [this, p] { riddle(p); });
                    break;
                default: break;
                }
            });
            for (int side = 0; side < 4; ++side)
                if (!wall(p, side)) ahead(p, side, offer);
        }
        if (!best) {  // hinter Tueren, die von selbst auf und zu gehen, hilft nur warten
            if (++tries["warte " + name(here())] > 200) return false;
            const std::size_t lines = log.size();
            for (int i = 0; i < 16 && log.size() == lines; ++i) ticks(1);
            return true;
        }
        ++tries[best->key];
        walk(best->stand, reach);
        if (here() != best->stand) return true;  // unterwegs ist etwas geschehen
        if (best->side >= 0) turn_to(best->side);
        best->act();
        ticks(1);
        return true;
    }

    void walk(Square to, const std::map<Square, Reach>& reach) {
        std::vector<int> way;
        for (Square p = to; p != here(); p = reach.at(p).from) way.push_back(reach.at(p).side);
        const int m = map();
        for (auto side = way.rbegin(); side != way.rend(); ++side) {
            const Square next = here() + facing_offset(*side);
            if (wall(here(), *side)) return;
            const Enter e = probe(next);
            if (e != Enter::Free && e != Enter::Monster && e != Enter::Rune) return;
            if (!step(*side) || map() != m || here() != next) return;
        }
    }

    void alcove(Square p, int side, const std::string& at, const auto& offer) {
        std::uint16_t inside = 0, niche = 0;
        objects(p, [&](std::uint16_t id, int o) {
            if (is_monster(s, id) || (s.u8(o + 4) & 0xF0) != 0x10 << side) return;
            if (s.u8(o + object::Type) == 0x16) niche = id;
            else if (inside == 0) inside = id;
        });
        const int n = object_address(niche), when = s.u16(n + object::WordE), wanted = s.u8(n + object::Value);
        const bool acts = s.u16(n + object::WordC) != 0 && s.u16(n + object::WordA) == 0;
        if (inside != 0 && !left.contains(inside)) {
            offer(when == 0 || !acts ? 0 : 3, "Nische " + at + " " + std::to_string(inside), p, side, acts ? 40 : 2, [this, p, when, acts] {
                if (when != 0 && acts) say("Nische %s: nimmt heraus (Art %d)", name(p).c_str(), when);
                if (!take(area::Alcove)) say("  ! Nische %s gibt nichts her", name(p).c_str());
            });
        } else if (inside == 0 && s.u16(n + object::WordC) != 0 && when == 4) {  // zuruecklegen, um es in anderer Reihenfolge zu nehmen
            const auto item = std::ranges::find_if(bag, [&](std::uint16_t id) { return s.u16(object_address(id)) == wanted; });
            if (item == bag.end()) return;
            offer(8, "Zurueck " + at, p, side, 40, [this, p, id = *item] {
                say("Nische %s: legt %s zurueck", name(p).c_str(), item_text(id).c_str());
                if (!use(id, area::Alcove)) say("  ! geht nicht");
            });
        } else if (inside == 0 && acts && (when == 1 || when == 2)) {
            const auto item = std::ranges::find_if(bag, [&](std::uint16_t id) {
                const int gfx = s.u16(object_address(id)), type = s.u8(object_address(id) + object::Type);
                return when == 2 ? gfx == wanted : type != 6 && type != 0x2B && type != 0x13 && type != 0x23 && gfx != 0x1A && !needed_.contains(gfx);
            });
            if (item == bag.end()) {
                missing["Nische " + name(p) + " braucht " + (when == 2 ? "Gegenstand " + std::to_string(wanted) : "irgendetwas")] = map();
                return;
            }
            offer(5, "Ablage " + at, p, side, 6, [this, p, id = *item] {
                say("Nische %s: legt %s hinein", name(p).c_str(), item_text(id).c_str());
                left.insert(id);
                if (!use(id, area::Alcove)) say("  ! geht nicht");
            });
        }
    }

    // Naechste Karten auf dem Weg dorthin, wo ein Schluessel aus dem Beutel passt
    std::set<int> errands() const {
        std::set<int> goals;
        for (const auto& [text, m] : missing) {
            const std::size_t lock = text.find(" Bart "), socket = text.rfind(" Art ");
            if (m == map() || (lock == std::string::npos && (socket == std::string::npos || !text.starts_with("Einsatz")))) continue;
            const int kind = std::atoi(text.c_str() + (lock != std::string::npos ? lock + 6 : socket + 5));
            for (const std::uint16_t id : bag)
                if (const int o = object_address(id); s.u8(o + object::Type) == (lock != std::string::npos ? 6 : 0x2B) && s.u16(o + object::WordC) == kind) goals.insert(m);
        }
        std::set<int> out;
        for (const int goal : goals) {
            std::map<int, int> far{{goal, 0}};
            for (bool more = true; more;) {
                more = false;
                for (const auto& [m, next] : stairs_)
                    for (const int to : next)
                        if (far.contains(to) && !far.contains(m)) far[m] = far[to] + 1, more = true;
            }
            if (!far.contains(map())) continue;
            for (const int to : stairs_.at(map()))
                if (far.contains(to) && far[to] < far[map()]) out.insert(to);
        }
        return out;
    }

    // Treppe zu einer Karte, die schon weitgehend besucht ist
    int leads_to(Square q) const {
        const std::uint16_t id = find_object(s, q.x, q.y, 0x12);
        return id == 0 ? 0 : s.u8(object_address(id) + object::Value);
    }
    bool back(Square q) const {
        const int to = leads_to(q);
        return to != 0 && to < map() && std::ranges::count(visited, to, &std::pair<int, Square>::first) > 100;
    }

    void ahead(Square p, int side, const auto& offer) {
        const Square q = p + facing_offset(side);
        const std::string at = std::to_string(map()) + ":" + std::to_string(q.x) + "/" + std::to_string(q.y);
        const Enter e = probe(q);
        std::uint16_t door = 0, lever = 0, lock = 0, fountain = 0;
        objects(q, [&](std::uint16_t id, int o) {
            if (is_monster(s, id)) return;
            const int type = s.u8(o + object::Type);
            if (type == 0x11) door = id;
            if (type == 0x0F) lever = id;
            if (type == 0x22) lock = id;
            if (type == 0x1F) fountain = id;
        });
        // Was auf einem Feld liegt, das man nicht betreten kann (Tafel, Saeule), nimmt man vom Feld davor
        if (e == Enter::Blocked || e == Enter::Field || e == Enter::Move || e == Enter::Pit) objects(q, [&](std::uint16_t id, int o) {
            const int quarter = s.u8(o + 4) & 0xF0;
            if (is_monster(s, id) || left.contains(id) || (quarter != 0x30 && quarter != 0x60 && quarter != 0x90 && quarter != 0xC0)) return;
            offer(0, "Fern " + at + " " + std::to_string(id) + "/" + std::to_string(side), p, side, 1, [this, q] {
                say("greift nach %s", name(q).c_str());
                if (!take(area::FarLeft) && !take(area::FarRight)) say("  nichts erreicht");
            });
        });
        if (e == Enter::Door && lever != 0 && s.u16(object_address(door) + object::WordE) == 0)
            offer(1, "Tuer " + at, p, side, 6, [this, q] {
                say("Tuer %s", name(q).c_str());
                if (!click(kDrawnDoor)) say("  ! nicht anzuklicken");
            });
        // Hebel mit Aktionskette: auch bei offener Tuer noch einmal
        if (lever != 0 && door != 0 && s.u16(object_address(lever) + object::WordC) != 0 && s.u16(object_address(lever) + object::WordA) == 0
            && (e != Enter::Door || tried("Tuer " + at) > 0))
            offer(7, "Hebel " + at, p, side, 40, [this, q] {
                say("Hebel %s", name(q).c_str());
                if (!click(kDrawnDoor)) say("  ! Hebel nicht anzuklicken");
                await(q, 0x0F);
            });
        // Tuer oder Saeule, die nach der Uhr aufgeht: davor warten und hindurch
        if ((e == Enter::Door || e == Enter::Blocked) && pending(q)) offer(visited.contains({map(), q}) ? 5 : 2, "lauert " + at, p, side, 40, [this, p, q, e, side] {
            for (int i = 0; i < 90 && probe(q) == e; ++i) {
                ticks(1);
                if (here() != p) return;
            }
            if (probe(q) != e) say("wartet vor %s", name(q).c_str()), step(side);
        });
        if (e == Enter::Door && lock != 0 && s.u16(object_address(lock) + object::WordE) != 0) {
            const int wards = s.u16(object_address(lock) + object::WordC);
            const auto key = std::ranges::find_if(bag, [&](std::uint16_t id) {
                return s.u8(object_address(id) + object::Type) == 6 && s.u16(object_address(id) + object::WordC) == wards;
            });
            if (key == bag.end()) missing["Schloss " + name(q) + " braucht Schluessel mit Bart " + std::to_string(wards)] = map();
            else offer(1, "Schloss " + at, p, side, 6, [this, q, id = *key] {
                say("Schloss %s mit %s", name(q).c_str(), item_text(id).c_str());
                if (!use(id, area::Lock)) say("  ! passt nicht");
            });
        }
        if (fountain != 0 && s.u16(object_address(fountain) + object::WordE) != 0 && s.u16(object_address(fountain) + object::WordC) != 0) {
            const int kind = s.u16(object_address(fountain) + object::WordE);
            const auto item = std::ranges::find_if(bag, [&](std::uint16_t id) {
                return s.u8(object_address(id) + object::Type) == 0x2B && s.u16(object_address(id) + object::WordC) == kind;
            });
            if (item == bag.end()) missing["Einsatz " + name(q) + " braucht Art " + std::to_string(kind)] = map();
            else offer(1, "Einsatz " + at + " " + std::to_string(*item), p, side, 4, [this, q, id = *item] {
                say("Einsatz %s mit %s", name(q).c_str(), item_text(id).c_str());
                if (!use(id, area::Fountain)) say("  ! passt nicht");
            });
        }
        if (e == Enter::Field) {
            if ((square_type(square_at(s, p.x, p.y)) & kSquareSpellFails) != 0) {
                missing["Zauberfeld " + name(q) + ": davor gelingen keine Zauber"] = map();
            } else {
                offer(4, "Zauberfeld " + at, p, side, 3, [this, q] {
                    const std::uint16_t id = find_object(s, q.x, q.y, 0x10);
                    say("Zauberfeld %s, Staerke %d", name(q).c_str(), s.u16(object_address(id) + object::WordE));
                    apply({Dispel, 200});
                });
            }
        }
        // Platten zaehlen je Feld, Gruben und Teleporter auch; erst beim Durchgehen zeigt sich, wohin
        if (e == Enter::Plate) offer(6, "Platte " + at, p, side, 40, [this, q, side] {
            say("Platte %s", name(q).c_str()), step(side);
            await(q, 0x1E);
        });
        if (e == Enter::Pit || e == Enter::Move) offer(errands_.contains(leads_to(q)) ? 3 - 10 * std::min(tried("Sprung " + at), 30) : back(q) ? 30 : 9, "Sprung " + at, p, side, 40, [this, q, side, e] {
            const std::string from = name(q);
            step(side);
            say("%s %s -> %s", e == Enter::Pit ? "Grube" : "Treppe/Teleporter", from.c_str(), name(here()).c_str());
        });
    }

    std::string plaque_text(int number) const {
        const int entry = kPlaques + 6 * number, lines = s.u16(entry);
        std::string out;
        std::size_t at = s.u32(entry + 2) - kCodeBase;
        for (int i = 0; i < lines; ++i) {
            const std::string line = code_text(program_.code, at);
            at += line.size() + 1;
            out += (i != 0 ? " / " : "") + line;
        }
        return out;
    }

    void plaque(const char* what, Square p, int text) {
        say("%s %s: %s", what, name(p).c_str(), plaque_text(text).c_str());
        if (!click(std::string_view(what) == "Tafel" ? area::Plaque : area::Riddle)) say("  ! nicht anzuklicken");
    }

    void riddle(Square p) {
        const std::uint16_t id = find_object(s, p.x, p.y, 0x21);
        const int at = object_address(id), question = s.u16(at + object::WordE) - 1;
        plaque("Raetsel", p, question);
        say("  Antwort %s", code_text(program_.code, s.u32(kAnswers + 4 * (s.u8(at + object::Value) - 1)) - kCodeBase).c_str());
        apply({Solve, id, p.x, p.y});
    }

    std::filesystem::path folder_;
    GameProgram program_;
    std::array<std::optional<Graphics>, kMapCount + 1> graphics_;
    GameState& s = state;
    OpenCall open_ = [this](Open what, std::initializer_list<std::int32_t> a) { open(what, a); };
    World w{state, dungeons, open_};
    std::map<std::pair<int, int>, Square> corner_;
    static constexpr int kStartHealth = 20;  // wie Creation::characters
    Portraits portraits_{};
    std::filesystem::path start_folder_;
    std::map<std::size_t, int> entries_;              // Zug, der eine Karte zum ersten Mal betritt
    std::map<std::uint16_t, std::size_t> last_use_;   // letzter Zug, der einen Gegenstand in die Hand nimmt
    std::set<std::uint16_t> held_;
    std::vector<ItemRecord> spare_;
    std::set<int> needed_;  // Bildnummern, die anderswo gebraucht werden
    std::map<int, std::set<int>> stairs_;  // von Karte zu Karte
    std::set<int> errands_;
    std::mt19937 random_;
    Picture before_;
    std::uint64_t sum_ = 0;
    int before_map_ = 1;

public:
    // Zeitmessung: Unternehmungen, Schritte, Zuege
    long acts = 0;
};

// Zwischenstaende der Suche: die besten Partien, Aufbau nur fuer dieses Programm
class Archive {
public:
    explicit Archive(const std::string& path, bool write) : file_(path, std::ios::binary | (write ? std::ios::out | std::ios::trunc : std::ios::in)), write_(write) {
        if (!file_) throw std::runtime_error("Zwischenstand: " + path);
    }
    void raw(void* data, std::size_t size) {
        if (write_) file_.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
        else if (!file_.read(static_cast<char*>(data), static_cast<std::streamsize>(size))) throw std::runtime_error("Zwischenstand ist zu kurz");
    }
    template <class T> requires std::is_trivially_copyable_v<T>
    void value(T& v) { raw(&v, sizeof v); }
    void value(std::string& v) { list(v); }
    template <class T> void value(std::vector<T>& v) {
        std::size_t n = v.size();
        value(n), v.resize(n);
        for (T& e : v) value(e);
    }
    template <class T> void value(std::set<T>& v) {
        std::vector<T> all(v.begin(), v.end());
        value(all), v = std::set<T>(all.begin(), all.end());
    }
    void value(std::pair<int, Square>& v) { value(v.first), value(v.second); }
    void value(std::map<std::string, int>& v) {
        std::vector<std::string> names;
        std::vector<int> numbers;
        for (const auto& [a, b] : v) names.push_back(a), numbers.push_back(b);
        value(names), value(numbers), v.clear();
        for (std::size_t i = 0; i < names.size(); ++i) v[names[i]] = numbers[i];
    }
    void value(Match& m) {
        const auto bytes = m.state.bytes();
        raw(bytes.data(), bytes.size());
        value(m.state.random.state), value(m.state.mirrored), value(m.state.under_water), value(m.state.monster_jitter);
        value(m.dungeons), value(m.bag), value(m.left), value(m.visited), value(m.tries), value(m.missing), value(m.news);
        value(m.tape), value(m.log), value(m.steps), value(m.fails);
    }

private:
    void list(std::string& v) {
        std::size_t n = v.size();
        value(n), v.resize(n), raw(v.data(), n);
    }
    std::fstream file_;
    bool write_;
};

void save_tape(const std::string& path, const Tape& tape) {
    std::ofstream out(path);
    for (const Move& m : tape) out << static_cast<char>(m.code) << ' ' << m.a << ' ' << m.b << ' ' << m.c << '\n';
}

Tape load_tape(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Band fehlt: " + path);
    Tape tape;
    char code = 0;
    for (Move m{}; in >> code >> m.a >> m.b >> m.c;) m.code = static_cast<std::uint8_t>(code), tape.push_back(m);
    return tape;
}
}  // namespace

int main(int argc, char** argv) {
    int seconds = 40, threads = 12, seed = 1, every = 5000, show_map = 0, show_level = 0;
    bool check = false;
    std::string folder = "original/amiga", tape, from, log, save, load, states, starts, new_saves;
    for (int i = 1; i < argc; ++i) {
        const bool more = i + 1 < argc;
        const std::string arg = argv[i];
        if (arg == "--seconds" && more) seconds = std::atoi(argv[++i]);
        else if (arg == "--threads" && more) threads = std::max(1, std::atoi(argv[++i]));
        else if (arg == "--seed" && more) seed = std::atoi(argv[++i]);
        else if (arg == "--tape" && more) tape = argv[++i];
        else if (arg == "--from" && more) from = argv[++i];
        else if (arg == "--save" && more) save = argv[++i];
        else if (arg == "--load" && more) load = argv[++i];
        else if (arg == "--map" && more) std::sscanf(argv[++i], "%d,%d", &show_map, &show_level);
        else if (arg == "--check") check = true;
        else if (arg == "--states" && more) states = argv[++i];
        else if (arg == "--every" && more) every = std::atoi(argv[++i]);
        else if (arg == "--starts" && more) starts = argv[++i];
        else if (arg == "--new-saves" && more) new_saves = argv[++i];
        else if (arg == "--log" && more) log = argv[++i];
        else folder = arg;
    }
    if (!std::filesystem::exists(folder + "/bcdft")) {
        std::puts("Originaldateien fehlen, uebersprungen");
        return 77;
    }
    try {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
        Player first(folder);
        if (check) {
            if (!std::filesystem::exists(from) || !std::filesystem::exists(states)) {
                std::puts("Aufzeichnung fehlt (re/notes/durchspielen.md), uebersprungen");
                return 77;
            }
            const Bytes want = read_file(states);
            std::size_t at = 0, marks = 0, wrong = 0;
            first.replay(load_tape(from), static_cast<std::size_t>(every), [&](const Bytes& now) {
                if (at + now.size() > want.size() || !std::equal(now.begin(), now.end(), want.begin() + static_cast<std::ptrdiff_t>(at)))
                    if (++wrong <= 5) std::printf("Zustand %zu (Zug %zu) ist anders\n", marks, marks * static_cast<std::size_t>(every));
                at += now.size(), ++marks;
            });
            std::printf("%zu von %zu Zustaenden gleich\n", marks - wrong, marks);
            return wrong == 0 && at == want.size() ? 0 : 1;
        }
        if (!new_saves.empty()) return first.write_new_saves(new_saves), 0;
        if (!starts.empty()) first.write_starts(starts, load_tape(from));
        if (!from.empty() && states.empty()) {
            first.replay(load_tape(from));
        } else if (!from.empty()) {
            std::ofstream out(states, std::ios::binary);
            if (!out) throw std::runtime_error("nicht zu schreiben: " + states);
            first.replay(load_tape(from), static_cast<std::size_t>(every), [&](const Bytes& now) {
                out.write(reinterpret_cast<const char*>(now.data()), static_cast<std::streamsize>(now.size()));
            });
        }
        std::vector<Match> pool{first.match()};
        if (!load.empty()) {
            Archive(load, false).value(pool);
            for (Match& m : pool) m.tries.clear(), m.fails = 0;
        }
        std::vector<std::unique_ptr<Player>> players;
        for (int i = 0; i < threads; ++i) players.push_back(std::make_unique<Player>(folder));
        std::mt19937 random(static_cast<unsigned>(seed));
        int errors_seen = 0, rounds = 0;
        std::map<std::string, int> traps;
        const auto value = [](const Match& m) { return static_cast<long>(m.worth()) - 15L * m.fails; };
        while (std::chrono::steady_clock::now() < until) {
            ++rounds;
            std::vector<std::size_t> origin;
            std::vector<std::string> errors(players.size()), stuck(players.size());
            std::vector<std::thread> running;
            for (std::size_t i = 0; i < players.size(); ++i) {
                origin.push_back(std::min<std::size_t>(random() % pool.size(), random() % pool.size()));
                players[i]->take_over(pool[origin[i]]);
                running.emplace_back([&, i, seed = random()] {
                    try {
                        stuck[i] = players[i]->explore(seed, 60, until);
                    } catch (const std::exception& e) {
                        errors[i] = e.what();
                    }
                });
            }
            for (auto& t : running) t.join();
            for (std::size_t i = 0; i < players.size(); ++i) {
                const Match& m = players[i]->match();
                if (!stuck[i].empty()) ++traps[stuck[i]], pool[origin[i]].fails += 2;
                if (!errors[i].empty()) {
                    std::printf("Fehler: %s, zuletzt: %s\n", errors[i].c_str(), m.log.empty() ? "" : m.log.back().c_str());
                    if (!tape.empty()) save_tape(tape + ".fehler" + std::to_string(++errors_seen), m.tape);
                    ++pool[origin[i]].fails;
                } else if (m.worth() > pool[origin[i]].worth()) {
                    pool.push_back(m);
                    pool.back().fails = stuck[i].empty() ? 0 : 100;
                } else {
                    ++pool[origin[i]].fails;
                }
            }
            std::ranges::stable_sort(pool, [&](const Match& a, const Match& b) { return value(a) > value(b); });
            if (pool.size() > 40) pool.resize(40);
        }
        long acts = 0;
        for (const auto& p : players) acts += p->acts;
        if (seconds > 0) std::printf("%ld Unternehmungen, %d Runden\n", acts, rounds);
        for (const auto& [where, n] : traps) std::printf("nichts mehr zu tun: %s, %d mal\n", where.c_str(), n);
        if (!save.empty()) {
            std::vector<Match> top(pool.begin(), pool.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(pool.size(), 16)));
            Archive(save, true).value(top);
        }
        const auto best = std::ranges::max_element(pool, {}, &Match::worth);
        first.take_over(*best);
        if (show_map == 99) first.keys();
        else if (show_map != 0) first.draw(show_map, show_level);
        else first.report();
        if (!tape.empty()) save_tape(tape, best->tape);
        if (!log.empty()) {
            std::ofstream out(log);
            for (const std::string& line : best->log) out << line << '\n';
        }
    } catch (const std::exception& e) {
        std::fflush(stdout);
        std::fprintf(stderr, "Fehler: %s\n", e.what());
        return 1;
    }
    return 0;
}
