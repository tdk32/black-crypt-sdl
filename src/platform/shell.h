#pragma once
// Was um das Spiel herum liegt: Menues, Spielstaende, Konfiguration. Belege: re/notes/menues.md
#include <deque>
#include <optional>
#include <string>

#include "core/creation.h"
#include "core/menu.h"
#include "core/show.h"
#include "platform/audio.h"
#include "platform/game_files.h"
#include "platform/window.h"

namespace bc::platform {

struct SaveFiles { Bytes characters, dungeons; };

// Ordner mit CHARACTERS<Buchstabe>, OrigDungeons<Buchstabe> und Configuration.dat, gleich aufgebaut wie eine Save-Disk
class SaveFolder {
public:
    explicit SaveFolder(std::string path) : path_(std::move(path)) {}  // endet mit /
    std::optional<SaveFiles> load(char slot) const;     // leer = fehlt oder nicht lesbar
    bool save(char slot, const SaveFiles& files) const;
    std::optional<Bytes> configuration() const;
    bool save_configuration(const Configuration& config) const;

private:
    std::string path_;
};

class Shell : private MenuHost, private CreationHost, private ShowHost {
public:
    Shell(Window& window, Script& script, Audio& audio, const GameFiles& files, const std::string& save_dir);

    Window& window;
    Script& script;
    Audio& audio;
    const GameFiles& originals;
    SaveFolder saves;
    Configuration config;
    Menus menus;

    void configure();  // Konfigurationsmenue
    char create_party();        // Gruppenerstellung und Speichermenue: Platz des neuen Spiels, 0 = abgebrochen
    SaveFiles ready_party();    // dasselbe mit den vorgegebenen Figuren, ohne Bildschirm

    void intro();
    void ending();

private:
    void frame(const MenuPicture& picture) override;
    Click click(const MenuPicture& picture) override;
    std::uint8_t key(const MenuPicture& picture) override;
    void show(const MenuPicture& picture);
    void show(std::vector<std::uint32_t> picture);
    CreationHost::Input frame(const Creation& creation) override;
    ShowHost::Input frame(const Show& show) override;
    void play(const Music& music) override { audio.music([&](Jukebox& j) { j.play(music); }); }
    void fade_music() override { audio.music([](Jukebox& j) { j.fade(); }); }
    void stop_music() override { audio.music([](Jukebox& j) { j.stop(); }); }
    void run_show(auto&& show);

    SaveFiles files(const Creation& creation) const;
    Creation creation();

    Bytes arrow_;
    std::deque<std::uint8_t> keys_;  // fuer die Gruppenerstellung, je Bild eine
    bool pressed_ = false;
    std::uint64_t next_frame_ = 0;
};

}  // namespace bc::platform
