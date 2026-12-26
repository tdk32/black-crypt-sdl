// Rechnet den Klang des Ports in eine Datei (32-Bit-Gleitkomma, 48 kHz, links und rechts abwechselnd). Fuer tools/compare_sound.py
// Aufruf: bc_sound_dump <original/amiga> <ausgabe> <sekunden> intro
//         bc_sound_dump <original/amiga> <ausgabe> <sekunden> bilder intro|abspann <bild mit klick> ...
//         bc_sound_dump <original/amiga> <ausgabe> <sekunden> <karte 1..13> <auftrag> ...
// bilder spielt die ganze Folge und schreibt nach <ausgabe>.bilder jedes neue Bild: Nummer (32 Bit), 32 Farben (je 16 Bit), sechs Ebenen
// Auftrag: bild,art,nummer,lautstaerke,kanal; Art 0 = Geraeusch, 1 = Monster geht, 2 = Monster greift an
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/mixer.h"
#include "core/music.h"
#include "core/show.h"
#include "formats/graphics.h"
#include "formats/hunk.h"

namespace {
constexpr int kRate = 48000, kFrame = kRate / 50;

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Datei fehlt: " + path.string());
    std::vector<std::uint8_t> data(static_cast<std::size_t>(std::filesystem::file_size(path)));
    in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return data;
}

struct Finished {};

// Spielt eine Folge und schreibt Bilder und Ton mit. Ein Klick dauert vier Bilder
struct Recorder : bc::ShowHost {
    std::ofstream pictures, sound;
    std::vector<int> clicks;
    int at = 0, end = 0;
    std::vector<std::uint8_t> before;
    bc::Jukebox jukebox;
    std::vector<float> samples = std::vector<float>(2 * kFrame);

    Input frame(const bc::Show& show) override {
        std::vector<std::uint8_t> now;
        for (const std::uint16_t c : show.colors()) now.push_back(static_cast<std::uint8_t>(c >> 8)), now.push_back(static_cast<std::uint8_t>(c));
        now.insert(now.end(), show.screen().begin(), show.screen().end());
        if (now != before) {
            for (int shift = 24; shift >= 0; shift -= 8) pictures.put(static_cast<char>(at >> shift));
            pictures.write(reinterpret_cast<const char*>(now.data()), static_cast<std::streamsize>(now.size()));
            before = std::move(now);
        }
        jukebox.render(samples, kRate);
        sound.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(samples.size() * sizeof(float)));
        if (++at >= end) throw Finished{};
        for (const int click : clicks)
            if (at >= click && at < click + 4) return {true, false};
        return {};
    }
    void play(const bc::Music& music) override { std::printf("Musik ab Bild %d\n", at), jukebox.play(music); }
    void fade_music() override { std::printf("leiser ab Bild %d\n", at), jukebox.fade(); }
    void stop_music() override { jukebox.stop(); }
};

struct Order { int frame = 0, kind = 0, number = 0, volume = 0, channel = 0; };

void run(int argc, char** argv) {
    if (argc < 5) throw std::runtime_error("Aufruf: <original/amiga> <ausgabe> <sekunden> intro | <karte> <auftrag> ...");
    const std::filesystem::path data = argv[1];
    const int frames = static_cast<int>(std::stod(argv[3]) * 50);
    std::ofstream out(argv[2], std::ios::binary);
    std::vector<float> samples(2 * kFrame);
    const auto write = [&] { out.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(samples.size() * sizeof(float))); };

    if (std::string(argv[4]) == "intro") {
        constexpr std::size_t kModule = 4;  // S2 von bcdfq
        const bc::GameProgram program = bc::load_program(read_file(data / "bcdfq"));
        bc::Jukebox jukebox;
        jukebox.play(bc::Music(std::span<const std::uint8_t>(program.variables).subspan(kModule)));
        for (int i = 0; i < frames; ++i) jukebox.render(samples, kRate), write();
        return;
    }
    if (std::string(argv[4]) == "bilder") {
        if (argc < 6) throw std::runtime_error("bilder: intro oder abspann?");
        out.close();
        Recorder host;
        host.sound.open(argv[2], std::ios::binary);
        host.pictures.open(std::string(argv[2]) + ".bilder", std::ios::binary);
        host.end = frames;
        for (int i = 6; i < argc; ++i) host.clicks.push_back(std::stoi(argv[i]));
        try {
            if (std::string(argv[5]) == "intro") bc::Intro(bc::load_program(read_file(data / "bcdfq")), read_file(data / "bcdfr"), host).run();
            else bc::Ending(bc::load_program(read_file(data / "bcdfu")), read_file(data / "bcdfv"), host).run();
        } catch (const Finished&) {
        }
        std::printf("%d Bilder\n", host.at);
        return;
    }
    const int map = std::stoi(argv[4]);
    const bc::GameProgram program = bc::load_game_program(read_file(data / "bcdft"));
    bc::Graphics graphics(program);
    graphics.load_interface(read_file(data / "bcdfa"));
    graphics.load_monsters(read_file(data / (std::string("bcdf") + static_cast<char>('a' + map))), map);
    bc::Mixer mixer;
    mixer.load(program.code, graphics.buffer(0x28));
    std::vector<Order> orders;
    for (int i = 5; i < argc; ++i) {
        Order o;
        if (std::sscanf(argv[i], "%d,%d,%d,%d,%d", &o.frame, &o.kind, &o.number, &o.volume, &o.channel) != 5) throw std::runtime_error("Auftrag unlesbar");
        orders.push_back(o);
    }
    for (int i = 0; i < frames; ++i) {
        for (const Order& o : orders) {
            if (o.frame != i) continue;
            if (o.kind == 0) mixer.play(o.number, o.volume, o.channel);
            if (o.kind == 1) mixer.step(o.number, o.volume, o.channel);
            if (o.kind == 2) mixer.cry(o.number, o.volume, o.channel);
        }
        mixer.frame();
        mixer.paula.render(samples, kRate);
        write();
    }
}
}  // namespace

int main(int argc, char** argv) {
    try {
        run(argc, argv);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
