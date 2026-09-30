#include "rabbids/input_script.h"

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "core/log.h"

namespace rabbids {

int virtualKey(const std::string& n) {
    std::string name;
    for (char c : n) name += char(std::tolower(u8(c)));
    if (name.size() == 1 && std::isalpha(u8(name[0]))) return std::toupper(u8(name[0]));  // 'A'..'Z'
    if (name.size() == 1 && std::isdigit(u8(name[0]))) return name[0];                    // '0'..'9'
    static const struct {
        const char* name;
        int vk;
    } kNames[] = {{"lshift", 0xA0}, {"rshift", 0xA1}, {"shift", 0xA0}, {"lctrl", 0xA2}, {"rctrl", 0xA3},
                  {"lalt", 0xA4},   {"ralt", 0xA5},   {"space", 0x20}, {"tab", 0x09},   {"enter", 0x0D},
                  {"esc", 0x1B},    {"up", 0x26},     {"down", 0x28},  {"left", 0x25},  {"right", 0x27}};
    for (const auto& k : kNames)
        if (name == k.name) return k.vk;
    return 0;
}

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
            if (*end) throw core::LoadError(core::format("input script line %d: '%s' isn't a frame count", lineNo, word.c_str()));
            while (words >> word) {
                if (word == ".") continue;
                if (word.find(',') != std::string::npos) {
                    if (std::sscanf(word.c_str(), "%f,%f", &step.input.mouseX, &step.input.mouseY) != 2)
                        throw core::LoadError(core::format("input script line %d: bad mouse '%s'", lineNo, word.c_str()));
                    continue;
                }
                std::istringstream keys(word);
                std::string key;
                while (std::getline(keys, key, '+')) {
                    std::string k;
                    for (char c : key) k += char(std::tolower(u8(c)));
                    if (k == "lmb") step.input.mouseButtons |= 1;
                    else if (k == "rmb") step.input.mouseButtons |= 2;
                    else if (k == "mmb") step.input.mouseButtons |= 4;
                    else if (const int vk = virtualKey(key)) step.input.vk[size_t(vk)] = true;
                    else throw core::LoadError(core::format("input script line %d: unknown key '%s'", lineNo, key.c_str()));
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

}  // namespace rabbids
