#pragma once
// Diskettenabbild (ADF) mit AmigaDOS-Dateisystem lesen, OFS und FFS. Gegenstueck: tools/adf_extract.py
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace bc {

// Dateien des Hauptverzeichnisses, Name -> Inhalt. Unterordner (nur Systemdateien) bleiben weg.
// Wirft std::runtime_error, wenn das Abbild keine lesbare AmigaDOS-Diskette ist oder eine Datei beschaedigt ist.
std::map<std::string, std::vector<std::uint8_t>> read_adf(std::span<const std::uint8_t> disk);

}  // namespace bc
