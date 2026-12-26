#include "platform/settings.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <stdexcept>
#include <utility>

namespace bc::platform {
namespace {

std::vector<std::string> read_lines(const std::string& path) {
    std::vector<std::string> lines(1);
    for (const std::uint8_t byte : read_file(path)) {
        if (byte == '\n') lines.emplace_back();
        else if (byte != '\r') lines.back() += static_cast<char>(byte);
    }
    if (lines.back().empty()) lines.pop_back();
    return lines;
}

// Name und Wert ohne Leerzeichen und Bemerkung; beide leer = nichts in der Zeile
std::pair<std::string, std::string> parse(const std::string& line) {
    std::string text = line.substr(0, line.find('#'));
    std::erase_if(text, [](char c) { return static_cast<unsigned char>(c) <= ' '; });
    const auto equals = text.find('=');
    return {text.substr(0, equals), equals == std::string::npos ? "" : text.substr(equals + 1)};
}

// value ist einer der beiden Texte; sonst false
bool choose(const std::string& value, const char* yes, const char* no, bool& out) {
    if (value != yes && value != no) return false;
    out = value == yes;
    return true;
}

bool number(const std::string& value, int least, int most, int& out) {
    int n = 0;
    const char* end = value.data() + value.size();
    if (const auto r = std::from_chars(value.data(), end, n); r.ec != std::errc{} || r.ptr != end || n < least || n > most) return false;
    out = n;
    return true;
}
}  // namespace

std::string program_dir() {
    const char* base = SDL_GetBasePath();
    return base ? base : "";
}

Settings read_settings() {
    Settings out;
    out.path = program_dir() + "black-crypt.cfg";
    if (exists("black-crypt.cfg")) out.path = "black-crypt.cfg";
    else if (!exists(out.path)) return out;
    for (const std::string& line : read_lines(out.path)) {
        const auto [name, value] = parse(line);
        if (name.empty() && value.empty()) continue;
        const bool known = name == "handbuchabfrage" ? choose(value, "an", "aus", out.ask_manual)
                         : name == "ton"             ? choose(value, "an", "aus", out.sound)
                         : name == "intro"           ? choose(value, "an", "aus", out.intro)
                         : name == "tempo"           ? choose(value, "amiga", "schnell", out.amiga_pace)
                         : name == "vollbild"        ? choose(value, "an", "aus", out.display.fullscreen)
                         : name == "skalierung"      ? choose(value, "fuellend", "ganzzahlig", out.display.fill)
                         : name == "groesse"         ? number(value, 1, Display::kMaxSize, out.display.size)
                                                     : false;
        if (!known) throw std::runtime_error(out.path + ": unbekannte Einstellung " + line);
    }
    return out;
}

bool save_display(const std::string& path, const Display& display) {
    std::array<std::pair<std::string, std::string>, 3> values{{{"vollbild", display.fullscreen ? "an" : "aus"},
                                                               {"groesse", std::to_string(display.size)},
                                                               {"skalierung", display.fill ? "fuellend" : "ganzzahlig"}}};
    try {
        std::string text;
        std::array<bool, 3> written{};
        for (const std::string& line : exists(path) ? read_lines(path) : std::vector<std::string>{}) {
            const auto found = std::ranges::find(values, parse(line).first, &std::pair<std::string, std::string>::first);
            const auto comment = line.find('#');
            if (found == values.end()) {
                text += line;
            } else {
                text += found->first + " = " + found->second + (comment == std::string::npos ? "" : "  " + line.substr(comment));
                written[static_cast<std::size_t>(found - values.begin())] = true;
            }
            text += '\n';
        }
        for (std::size_t i = 0; i < values.size(); ++i)
            if (!written[i]) text += values[i].first + " = " + values[i].second + '\n';
        return write_file(path, {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
    } catch (const std::runtime_error&) {
        return false;
    }
}

}  // namespace bc::platform
