// Gesucht wird der Reihe nach, im Arbeitsordner, neben der EXE und bis zu drei Ordner darueber:
//   original/amiga           ausgepackte Dateien (tools/adf_extract.py)
//   ., disks, original/adf   ausgepackte Dateien oder Abbilder *.adf, der Name ist gleich
#include "platform/game_files.h"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <vector>

#include "formats/adf.h"
#include "platform/settings.h"

namespace bc::platform {
namespace {

// Der Port liest Tabellen an festen Stellen im Spielcode, deshalb geht nur die gepruefte Fassung (re/notes/disketten.md)
constexpr std::uint32_t kGameCode = 0xE14AAC7A;

std::uint32_t hash(std::span<const std::uint8_t> data) {  // FNV-1a
    std::uint32_t h = 2166136261u;
    for (const std::uint8_t byte : data) h = (h ^ byte) * 16777619u;
    return h;
}

std::vector<std::string> needed() {
    std::vector<std::string> names{"BlackCrypt"};
    for (char c = 'a'; c <= 'z'; ++c) names.push_back(std::string("bcdf") + c);
    return names;
}

constexpr const char* kMissing =
    "The files of the original Amiga game were not found.\n"
    "Copy the images of your three Black Crypt disks (*.adf) into the folder of this program, or into a folder \"disks\" there.\n\n"
    "Die Dateien des Amiga-Originals fehlen.\n"
    "Lege die Abbilder deiner drei Black-Crypt-Disketten (*.adf) in den Ordner dieses Programms oder dort in einen Ordner \"disks\".";
constexpr const char* kOtherVersion =
    "These disks contain a different or modified version of the game (file bcdft). Only the unmodified original works.\n\n"
    "Auf diesen Disketten ist eine andere oder veraenderte Fassung des Spiels (Datei bcdft). Es geht nur das unveraenderte Original.";

}  // namespace

GameFiles::GameFiles(const std::string& folder) {
    if (folder.empty() ? !search() : !open_folder(folder + "/") && !open_disks(folder + "/")) throw std::runtime_error(kMissing);
    if (hash(read("bcdft")) != kGameCode) throw std::runtime_error(kOtherVersion);
}

bool GameFiles::search() {
    std::vector<std::string> places{""};
    for (std::string up = program_dir(); places.size() < 5; up += "../") places.push_back(up);
    for (const std::string& place : places)
        if (open_folder(place + "original/amiga/")) return true;
    for (const std::string& place : places)
        for (const char* inside : {"", "disks/", "original/adf/"})
            if (const std::string at = place + inside; open_folder(at) || open_disks(at)) return true;
    return false;
}

bool GameFiles::open_folder(const std::string& folder) {
    if (!std::ranges::all_of(needed(), [&](const std::string& name) { return exists(folder + name); })) return false;
    folder_ = folder.empty() ? "./" : folder;
    return true;
}

// Fremde und beschaedigte Abbilder stoeren nicht, solange alle Dateien zusammenkommen
bool GameFiles::open_disks(const std::string& folder) {
    std::vector<std::string> disks;
    // Nicht SDL_GlobDirectory: das liefe durch alle Unterordner
    const auto add = [](void* list, const char*, const char* name) {
        const std::string text = name;
        if (text.size() > 4 && SDL_strcasecmp(text.c_str() + text.size() - 4, ".adf") == 0) static_cast<std::vector<std::string>*>(list)->push_back(text);
        return SDL_ENUM_CONTINUE;
    };
    if (!SDL_EnumerateDirectory(folder.empty() ? "." : folder.c_str(), add, &disks)) return false;
    std::ranges::sort(disks);
    files_.clear();
    for (const std::string& disk : disks) {
        try {
            for (auto& [name, data] : read_adf(read_file(folder + disk))) {
                // Liegen mehrere Fassungen da, gilt die gepruefte; alle anderen Dateien sind in beiden gleich
                if (!files_.contains(name) || (name == "bcdft" && hash(data) == kGameCode)) files_[name] = std::move(data);
            }
        } catch (const std::runtime_error& e) {
            SDL_Log("%s%s: %s", folder.c_str(), disk.c_str(), e.what());
        }
    }
    return std::ranges::all_of(needed(), [&](const std::string& name) { return files_.contains(name); });
}

Bytes GameFiles::read(const std::string& name) const {
    if (!folder_.empty()) return read_file(folder_ + name);
    if (const auto it = files_.find(name); it != files_.end()) return it->second;
    throw std::runtime_error(name + ": not found on the disks / nicht auf den Disketten");
}

bool GameFiles::has(const std::string& name) const { return folder_.empty() ? files_.contains(name) : exists(folder_ + name); }

}  // namespace bc::platform
