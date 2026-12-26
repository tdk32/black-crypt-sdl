#pragma once
// Einstellungen aus black-crypt.cfg (Arbeitsordner, sonst neben der EXE): Zeilen "name = wert", # leitet eine Bemerkung ein
#include <string>

#include "platform/window.h"

namespace bc::platform {

struct Settings {
    std::string path;         // gelesene Datei, sonst die, in die gespeichert wird
    bool ask_manual = false;  // handbuchabfrage = an
    bool sound = true;        // ton = aus
    bool intro = true;        // intro = aus
    bool amiga_pace = true;   // tempo = amiga oder schnell: Zeichenzeit des A500 nachbilden, sonst nur der reine Takt
    Display display;          // vollbild = an, groesse = 1 bis 20, skalierung = ganzzahlig oder fuellend
};

std::string program_dir();  // endet mit /, leer = unbekannt
Settings read_settings();
bool save_display(const std::string& path, const Display& display);  // laesst alle anderen Zeilen stehen

}  // namespace bc::platform
