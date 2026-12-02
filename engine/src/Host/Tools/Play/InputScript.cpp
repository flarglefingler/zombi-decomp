// InputScript: the parser of the scripted input of the offline runs (ZOMBI --play --play-input, the headless mode).
// parseInputScript turns the text of a script into steps (the IO input held for a number of frames, one step per
// line or per ';'), loadInputScript takes a file path or the script itself, and virtualKey maps a key name to its
// Windows virtual key. The text format is documented in InputScript.h; check scripts under tools/ read it, so what
// it accepts and the messages of its errors stay as they are.
//
// Was: input_script.h / input_script.cpp.
#include "Tools/Play/InputScript.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "Gear/Logging/Log.h"

namespace Host::Tools {

namespace {

// The Windows virtual keys (WinUser.h's VK_*) the key names stand for
constexpr int kVkBackspace = 0x08;
constexpr int kVkTab = 0x09;
constexpr int kVkEnter = 0x0D;
constexpr int kVkEscape = 0x1B;
constexpr int kVkSpace = 0x20;
constexpr int kVkLeft = 0x25;
constexpr int kVkUp = 0x26;
constexpr int kVkRight = 0x27;
constexpr int kVkDown = 0x28;
constexpr int kVkDelete = 0x2E;
constexpr int kVkF9 = 0x78;
constexpr int kVkComma = 0xBC;   // VK_OEM_COMMA
constexpr int kVkMinus = 0xBD;   // VK_OEM_MINUS
constexpr int kVkSemicolon = 0xBA;  // VK_OEM_1 (; and, with Shift, :)
constexpr int kVkPeriod = 0xBE;  // VK_OEM_PERIOD
constexpr int kVkGrave = 0xC0;   // VK_OEM_3, the key of ` and ~ (the developer console's)
constexpr int kVkF10 = 0x79;
constexpr int kVkLeftShift = 0xA0;
constexpr int kVkRightShift = 0xA1;
constexpr int kVkLeftControl = 0xA2;
constexpr int kVkRightControl = 0xA3;
constexpr int kVkLeftAlt = 0xA4;
constexpr int kVkRightAlt = 0xA5;

// XInput's button bits (XINPUT_GAMEPAD_*) of the pad's buttons word
constexpr u16 kPadDpadUp = 0x0001;
constexpr u16 kPadDpadDown = 0x0002;
constexpr u16 kPadDpadLeft = 0x0004;
constexpr u16 kPadDpadRight = 0x0008;
constexpr u16 kPadStart = 0x0010;
constexpr u16 kPadBack = 0x0020;
constexpr u16 kPadLeftThumb = 0x0040;   // the left stick's click
constexpr u16 kPadRightThumb = 0x0080;  // the right stick's click
constexpr u16 kPadLeftShoulder = 0x0100;
constexpr u16 kPadRightShoulder = 0x0200;
constexpr u16 kPadA = 0x1000;
constexpr u16 kPadB = 0x2000;
constexpr u16 kPadX = 0x4000;
constexpr u16 kPadY = 0x8000;

// The mouse buttons' bits of io::Input::mouseButtons (bit 0 left, 1 right, 2 middle)
constexpr u32 kMouseButtonLeft = 1;
constexpr u32 kMouseButtonRight = 2;
constexpr u32 kMouseButtonMiddle = 4;

// The wheel's move for a notch (DirectInput's lZ: 120 a notch, up positive), each frame a step lasts
constexpr i32 kWheelNotch = 120;

// The ranges of a pad's analogue values: a thumb stick's 16-bit signed axes, a trigger's byte
constexpr long kThumbAxisMin = -32768;
constexpr long kThumbAxisMax = 32767;
constexpr long kTriggerMax = 255;

// The lengths of the prefixes "pointer=" and "pad:" of a word
constexpr size_t kPointerPrefixLength = 8;
constexpr size_t kPadPrefixLength = 4;

constexpr int kDecimalBase = 10;

}  // namespace

int virtualKey(const std::string& keyName) {
    std::string name;
    for (char character : keyName) name += char(std::tolower(u8(character)));
    if (name.size() == 1 && std::isalpha(u8(name[0]))) return std::toupper(u8(name[0]));  // 'A'..'Z'
    if (name.size() == 1 && std::isdigit(u8(name[0]))) return name[0];                    // '0'..'9'
    static const struct {
        const char* name;
        int virtualKey;
    } kKeyNames[] = {
        {"lshift", kVkLeftShift},  {"rshift", kVkRightShift},   {"shift", kVkLeftShift},
        {"lctrl", kVkLeftControl}, {"rctrl", kVkRightControl},  {"lalt", kVkLeftAlt},
        {"ralt", kVkRightAlt},     {"space", kVkSpace},         {"tab", kVkTab},
        {"enter", kVkEnter},       {"esc", kVkEscape},          {"up", kVkUp},
        {"down", kVkDown},         {"left", kVkLeft},           {"right", kVkRight},
        {"delete", kVkDelete},     {"backspace", kVkBackspace}, {"f9", kVkF9},
        {"f10", kVkF10},           {"grave", kVkGrave},         {"minus", kVkMinus},
        {"period", kVkPeriod},     {"comma", kVkComma},         {"semicolon", kVkSemicolon},
    };
    for (const auto& entry : kKeyNames)
        if (name == entry.name) return entry.virtualKey;

    return 0;
}

namespace {

// One `pad:` word of a step (what follows the prefix): a button, `on`, or an axis `name=value`
void padToken(io::XInputPad& pad, const std::string& token, int lineNumber) {
    pad.connected = true;
    std::string name = token;
    for (char& character : name) character = char(std::tolower(u8(character)));
    if (name == "on") return;
    static const struct {
        const char* name;
        u16 bit;
    } kButtons[] = {
        {"a", kPadA},
        {"b", kPadB},
        {"x", kPadX},
        {"y", kPadY},
        {"back", kPadBack},
        {"start", kPadStart},
        {"lb", kPadLeftShoulder},
        {"rb", kPadRightShoulder},
        {"ls", kPadLeftThumb},
        {"rs", kPadRightThumb},
        {"up", kPadDpadUp},
        {"right", kPadDpadRight},
        {"down", kPadDpadDown},
        {"left", kPadDpadLeft},
    };

    for (const auto& button : kButtons) {
        if (name == button.name) {
            pad.buttons |= button.bit;
            return;
        }
    }

    const size_t equalsAt = name.find('=');
    if (equalsAt == std::string::npos)
        throw Gear::LoadError(
            Gear::format("input script line %d: unknown pad control '%s'", lineNumber, token.c_str()));
    const std::string axis = name.substr(0, equalsAt);
    const char* value = name.c_str() + equalsAt + 1;
    char* end = nullptr;
    const long axisValue = std::strtol(value, &end, kDecimalBase);

    if (end == value || *end || axisValue < kThumbAxisMin || axisValue > kThumbAxisMax)
        throw Gear::LoadError(Gear::format("input script line %d: bad pad axis '%s'", lineNumber, token.c_str()));
    if ((axis == "lt" || axis == "rt") && axisValue >= 0 && axisValue <= kTriggerMax) {
        (axis == "lt" ? pad.leftTrigger : pad.rightTrigger) = u8(axisValue);
    } else if (axis == "lx") {
        pad.thumbLX = i16(axisValue);
    } else if (axis == "ly") {
        pad.thumbLY = i16(axisValue);
    } else if (axis == "rx") {
        pad.thumbRX = i16(axisValue);
    } else if (axis == "ry") {
        pad.thumbRY = i16(axisValue);
    } else {
        throw Gear::LoadError(Gear::format("input script line %d: bad pad axis '%s'", lineNumber, token.c_str()));
    }
}

}  // namespace

std::vector<InputStep> parseInputScript(const std::string& text) {
    std::vector<InputStep> steps;
    std::istringstream in(text);
    std::string line;
    int lineNumber = 0;
    while (std::getline(in, line)) {
        lineNumber++;
        if (const size_t commentAt = line.find('#'); commentAt != std::string::npos) line.resize(commentAt);

        // Steps may also be separated by ';' (a script given inline)
        std::istringstream parts(line);
        std::string part;
        while (std::getline(parts, part, ';')) {
            std::istringstream words(part);
            std::string word;
            if (!(words >> word)) continue;
            InputStep step;
            char* end = nullptr;
            step.frames = u32(std::strtoul(word.c_str(), &end, kDecimalBase));
            if (*end)
                throw Gear::LoadError(
                    Gear::format("input script line %d: '%s' isn't a frame count", lineNumber, word.c_str()));
            while (words >> word) {
                if (word == ".") continue;
                if (word == "unfocused") {  // the game's window not the active one
                    step.input.windowActive = false;
                    continue;
                }

                if (word.rfind("pointer=", 0) == 0) {
                    if (std::sscanf(word.c_str() + kPointerPrefixLength, "%f,%f", &step.input.pointerX,
                                    &step.input.pointerY) != 2 ||
                        !(step.input.pointerX >= 0 && step.input.pointerX <= 1 && step.input.pointerY >= 0 &&
                          step.input.pointerY <= 1))
                        throw Gear::LoadError(
                            Gear::format("input script line %d: bad pointer '%s'", lineNumber, word.c_str()));

                    continue;
                }

                if (word.rfind("pad:", 0) == 0) {
                    padToken(step.input.pads[0], word.substr(kPadPrefixLength), lineNumber);
                    continue;
                }

                if (word.find(',') != std::string::npos) {
                    if (std::sscanf(word.c_str(), "%f,%f", &step.input.mouseX, &step.input.mouseY) != 2)
                        throw Gear::LoadError(
                            Gear::format("input script line %d: bad mouse '%s'", lineNumber, word.c_str()));
                    continue;
                }

                std::istringstream keys(word);
                std::string key;
                while (std::getline(keys, key, '+')) {
                    std::string lowerKey;
                    for (char character : key) lowerKey += char(std::tolower(u8(character)));
                    if (lowerKey == "lmb")
                        step.input.mouseButtons |= kMouseButtonLeft;
                    else if (lowerKey == "rmb")
                        step.input.mouseButtons |= kMouseButtonRight;
                    else if (lowerKey == "mmb")
                        step.input.mouseButtons |= kMouseButtonMiddle;
                    else if (lowerKey == "wheelup")
                        step.input.wheel = kWheelNotch;  // a notch up each frame
                    else if (lowerKey == "wheeldown")
                        step.input.wheel = -kWheelNotch;  // (DirectInput's lZ)
                    else if (const int vk = virtualKey(key))
                        step.input.vk[size_t(vk)] = true;
                    else
                        throw Gear::LoadError(
                            Gear::format("input script line %d: unknown key '%s'", lineNumber, key.c_str()));
                }
            }

            steps.push_back(step);
        }
    }

    return steps;
}

std::vector<InputStep> loadInputScript(const std::string& pathOrText) {
    std::error_code error;
    if (std::filesystem::is_regular_file(pathOrText, error)) {
        std::ifstream file(pathOrText);
        std::stringstream contents;
        contents << file.rdbuf();
        return parseInputScript(contents.str());
    }

    return parseInputScript(pathOrText);
}

}  // namespace Host::Tools
