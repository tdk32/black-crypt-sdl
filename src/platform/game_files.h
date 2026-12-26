#pragma once
// Woher die Originaldateien kommen: aus einem Ordner oder unmittelbar aus den Diskettenabbildern
#include <map>
#include <string>

#include "platform/window.h"

namespace bc::platform {

class GameFiles {
public:
    // Leer = selbst suchen, siehe game_files.cpp. Wirft std::runtime_error mit einer Meldung fuer den Spieler.
    explicit GameFiles(const std::string& folder = {});

    Bytes read(const std::string& name) const;
    bool has(const std::string& name) const;

private:
    bool search();
    bool open_folder(const std::string& folder);
    bool open_disks(const std::string& folder);

    std::string folder_;                 // endet mit /; leer = aus den Abbildern
    std::map<std::string, Bytes> files_;
};

}  // namespace bc::platform
