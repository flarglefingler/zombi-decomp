#include "Tools/Play/InputScript.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "Gear/Logging/Log.h"

namespace Host::Tools {

int virtualKey(const std::string& n) {
    std::string name;
    for (char c : n) name += char(std::tolower(u8(c)));
    if (name.size() == 1 && std::isalpha(u8(name[0]))) return std::toupper(u8(name[0]));  // 'A'..'Z'
    if (name.size() == 1 && std::isdigit(u8(name[0]))) return name[0];                    // '0'..'9'
    static const struct {
        const char* name;
        int vk;
    } kNames[] = {{"lshift", 0xA0}, {"rshift", 0xA1},    {"shift", 0xA0}, {"lctrl", 0xA2}, {"rctrl", 0xA3},
                  {"lalt", 0xA4},   {"ralt", 0xA5},      {"space", 0x20}, {"tab", 0x09},   {"enter", 0x0D},
                  {"esc", 0x1B},    {"up", 0x26},        {"down", 0x28},  {"left", 0x25},  {"right", 0x27},
                  {"delete", 0x2E}, {"backspace", 0x08}, {"f9", 0x78},    {"f10", 0x79}};
    for (const auto& k : kNames)
        if (name == k.name) return k.vk;

    return 0;
}

namespace {

void padToken(io::XInputPad& pad, const std::string& token, int lineNo) {
    pad.connected = true;
    std::string name = token;
    for (char& c : name) c = char(std::tolower(u8(c)));
    if (name == "on") return;
    static const struct {
        const char* name;
        u16 bit;
    } kButtons[] = {
        {"a", 0x1000}, {"b", 0x2000}, {"x", 0x4000}, {"y", 0x8000}, {"back", 0x20}, {"start", 0x10}, {"lb", 0x100},
        {"rb", 0x200}, {"ls", 0x40},  {"rs", 0x80},  {"up", 0x1},   {"right", 0x8}, {"down", 0x2},   {"left", 0x4},
    };
    for (const auto& b : kButtons) {
        if (name == b.name) {
            pad.buttons |= b.bit;
            return;
        }
    }

    const size_t eq = name.find('=');
    if (eq == std::string::npos)
        throw Gear::LoadError(Gear::format("input script line %d: unknown pad control '%s'", lineNo, token.c_str()));
    const std::string axis = name.substr(0, eq);
    const char* value = name.c_str() + eq + 1;
    char* end = nullptr;
    const long n = std::strtol(value, &end, 10);

    if (end == value || *end || n < -32768 || n > 32767)
        throw Gear::LoadError(Gear::format("input script line %d: bad pad axis '%s'", lineNo, token.c_str()));
    if ((axis == "lt" || axis == "rt") && n >= 0 && n <= 255) {
        (axis == "lt" ? pad.leftTrigger : pad.rightTrigger) = u8(n);
    } else if (axis == "lx")
        pad.thumbLX = i16(n);
    else if (axis == "ly")
        pad.thumbLY = i16(n);
    else if (axis == "rx")
        pad.thumbRX = i16(n);
    else if (axis == "ry")
        pad.thumbRY = i16(n);
    else
        throw Gear::LoadError(Gear::format("input script line %d: bad pad axis '%s'", lineNo, token.c_str()));
}

}  // namespace

std::vector<InputStep> parseInputScript(const std::string& text) {
    std::vector<InputStep> steps;
    std::istringstream in(text);
    std::string line;
    int lineNo = 0;
    while (std::getline(in, line)) {
        lineNo++;
        if (const size_t hash = line.find('#'); hash != std::string::npos) line.resize(hash);

        // Steps may also be separated by ';' (a script given inline)
        std::istringstream parts(line);
        std::string part;
        while (std::getline(parts, part, ';')) {
            std::istringstream words(part);
            std::string word;
            if (!(words >> word)) continue;
            InputStep step;
            char* end = nullptr;
            step.frames = u32(std::strtoul(word.c_str(), &end, 10));
            if (*end)
                throw Gear::LoadError(
                    Gear::format("input script line %d: '%s' isn't a frame count", lineNo, word.c_str()));
            while (words >> word) {
                if (word == ".") continue;
                if (word == "unfocused") {  // the game's window not the active one
                    step.input.windowActive = false;
                    continue;
                }

                if (word.rfind("pointer=", 0) == 0) {
                    if (std::sscanf(word.c_str() + 8, "%f,%f", &step.input.pointerX, &step.input.pointerY) != 2 ||
                        !(step.input.pointerX >= 0 && step.input.pointerX <= 1 && step.input.pointerY >= 0 &&
                          step.input.pointerY <= 1))
                        throw Gear::LoadError(
                            Gear::format("input script line %d: bad pointer '%s'", lineNo, word.c_str()));

                    continue;
                }

                if (word.rfind("pad:", 0) == 0) {
                    padToken(step.input.pads[0], word.substr(4), lineNo);
                    continue;
                }

                if (word.find(',') != std::string::npos) {
                    if (std::sscanf(word.c_str(), "%f,%f", &step.input.mouseX, &step.input.mouseY) != 2)
                        throw Gear::LoadError(
                            Gear::format("input script line %d: bad mouse '%s'", lineNo, word.c_str()));
                    continue;
                }

                std::istringstream keys(word);
                std::string key;
                while (std::getline(keys, key, '+')) {
                    std::string k;
                    for (char c : key) k += char(std::tolower(u8(c)));
                    if (k == "lmb")
                        step.input.mouseButtons |= 1;
                    else if (k == "rmb")
                        step.input.mouseButtons |= 2;
                    else if (k == "mmb")
                        step.input.mouseButtons |= 4;
                    else if (k == "wheelup")
                        step.input.wheel = 120;     // a notch up each frame
                    else if (k == "wheeldown")
                        step.input.wheel = -120;  // (DirectInput's lZ)
                    else if (const int vk = virtualKey(key))
                        step.input.vk[size_t(vk)] = true;
                    else
                        throw Gear::LoadError(
                            Gear::format("input script line %d: unknown key '%s'", lineNo, key.c_str()));
                }
            }

            steps.push_back(step);
        }
    }

    return steps;
}

std::vector<InputStep> loadInputScript(const std::string& pathOrText) {
    std::error_code ec;
    if (std::filesystem::is_regular_file(pathOrText, ec)) {
        std::ifstream f(pathOrText);
        std::stringstream s;
        s << f.rdbuf();
        return parseInputScript(s.str());
    }

    return parseInputScript(pathOrText);
}

}  // namespace Host::Tools
