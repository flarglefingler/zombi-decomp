// Console (source): the developer console's keys, its line and the commands it runs (Console.h). The drawing is
// ConsolePanel.cpp. Ours: the retail game has no console (docs/after-finishing/dev-console.md).
#include "Console/Console.h"

#include <algorithm>

#include "Console/CommandLine.h"
#include "Console/KeyText.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Overlay/TextRenderer.h"
#include "Tools/Play/CoopLobby.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::Console {

namespace {

// The Windows virtual keys the console reads
constexpr u8 kVkBackspace = 0x08;
constexpr u8 kVkTab = 0x09;
constexpr u8 kVkReturn = 0x0D;
constexpr u8 kVkEscape = 0x1B;
constexpr u8 kVkPageUp = 0x21;
constexpr u8 kVkPageDown = 0x22;
constexpr u8 kVkEnd = 0x23;
constexpr u8 kVkHome = 0x24;
constexpr u8 kVkLeft = 0x25;
constexpr u8 kVkUp = 0x26;
constexpr u8 kVkRight = 0x27;
constexpr u8 kVkDown = 0x28;
constexpr u8 kVkDelete = 0x2E;
constexpr u8 kVkShift = 0x10;
constexpr u8 kVkLeftShift = 0xA0;
constexpr u8 kVkRightShift = 0xA1;
constexpr u8 kVkGrave =
    0xC0;  // VK_OEM_3: the key of ` and ~ (read by neither the exe's keyboard code, the DLL's key table
                               // nor FIRe's key feed: docs/after-finishing/dev-console.md 1)

// The first and last keys that type a character (Space, then the digits and letters, then the OEM keys)
constexpr u8 kFirstTypingKey = 0x20;
constexpr u8 kLastTypingKey = 0xDF;

// A held editing key repeats after this long, then at this interval (seconds)
constexpr f32 kRepeatDelay = 0.4f;
constexpr f32 kRepeatInterval = 0.04f;

// How many lines the screen keeps, and how far PageUp and PageDown scroll
constexpr size_t kMostLines = 300;
constexpr size_t kPageLines = 8;

// The prompt printed before an entered line
const char* const kPrompt = "> ";

}  // namespace

Console::Console() {
    const char* value = Gear::switchGet("ZD_CONSOLE");
    enabled_ = value && *value && std::string(value) != "0";
    previous_.fill(false);
    repeatDue_.fill(0);
}

Console::~Console() = default;

bool Console::enabled() const {
    const auto* session = Host::Tools::PlayerSession::coopSession();
    if (session && session->active() && !session->isHost()) return false;
    auto* player = services_.session ? services_.session() : nullptr;
    if (player && player->coopLobby().state() != coop::LobbyState::Idle)
        return player->coopLobby().state() == coop::LobbyState::Started && player->coopLobby().cheatsOn();
    return enabled_;
}

void Console::print(const std::string& text, Tone tone) {
    size_t at = 0;
    while (at <= text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        lines_.push_back({text.substr(at, end - at), tone});
        if (mirror_) mirror_(lines_.back().text);
        at = end + 1;
    }

    while (lines_.size() > kMostLines) lines_.pop_front();
}

void Console::run(const std::string& line) {
    print(kPrompt + line, Tone::Input);

    Context context{services_, [this](const std::string& text, Tone tone) { print(text, tone); },
                    [this] { lines_.clear(); }};
    for (const Words& words : parseCommands(line)) runCommand(context, words);
}

void Console::submit() {
    const std::string text = line_.text();
    line_.remember(text);
    line_.clear();
    scroll_ = 0;
    if (!text.empty()) run(text);
}

// Tab: the last word of the line completed to what the commands or the pages' rows offer
void Console::complete() {
    const std::string& text = line_.text();
    const size_t commandStart = text.rfind(';') == std::string::npos ? 0 : text.rfind(';') + 1;
    const std::string command = text.substr(commandStart);
    Words words = parseCommands(command).empty() ? Words{} : parseCommands(command).back();
    const bool endsInSpace = !command.empty() && command.back() == ' ';
    std::string prefix;
    if (!endsInSpace && !words.empty()) {
        prefix = words.back();
        words.pop_back();
    }

    const std::vector<std::string> matches = completions(services_, words, prefix);
    if (matches.empty()) return;

    // The longest start the matches share
    std::string common = matches.front();
    for (const std::string& match : matches) {
        size_t same = 0;
        while (same < common.size() && same < match.size() && common[same] == match[same]) ++same;
        common.resize(same);
    }

    std::string completed = text.substr(0, text.size() - prefix.size()) + common;
    if (matches.size() == 1) {
        completed += " ";
    } else {
        std::string list;
        for (const std::string& match : matches) {
            if (!list.empty() && list.size() + match.size() + 2 > 60) {
                print(list, Tone::Output);
                list.clear();
            }
            if (!list.empty()) list += "  ";
            list += match;
        }
        print(list, Tone::Output);
    }

    line_.set(completed);
}

// Whether a held editing key acts in this frame: at its press, then after the delay at the interval
bool Console::repeats(u8 key, bool held, bool edge, f32 dt) {
    if (!held) return false;
    if (edge) {
        repeatDue_[key] = kRepeatDelay;
        return true;
    }

    repeatDue_[key] -= dt;
    if (repeatDue_[key] > 0) return false;
    repeatDue_[key] += kRepeatInterval;
    return true;
}

bool Console::escape() {
    if (!open_) return false;
    open_ = false;
    return true;
}

bool Console::frame(f32 dt, const FrameKeys& keys) {
    if (!enabled() || !keys.vk) {
        if (open_) {
            open_ = false;
            line_.set("");
            previous_.fill(false);
        }
        return false;
    }
    clock_ += dt;

    const auto held = [&](u8 key) { return keys.vk[key]; };
    const auto pressed = [&](u8 key) { return keys.vk[key] && !previous_[key]; };

    // The ` key opens and closes; the frame that closes is still the console's (its other keys are not the game's)
    const bool wasOpen = open_;
    const bool toggled = pressed(kVkGrave);
    if (toggled) {
        open_ = !open_;
        if (open_) clock_ = 0;
    }

    if (wasOpen && pressed(kVkEscape)) open_ = false;

    if (wasOpen && open_) {
        // Characters: the layout's own when the platform gives them (SDL's text input), else the keys' US ones
        if (keys.textGiven) {
            line_.insert(std::string(keys.text));
        } else {
            const bool shift = held(kVkShift) || held(kVkLeftShift) || held(kVkRightShift);
            for (int key = kFirstTypingKey; key <= kLastTypingKey; ++key)
                if (pressed(u8(key))) line_.insert(keyText(u8(key), shift));
        }

        // The editing keys
        if (repeats(kVkBackspace, held(kVkBackspace), pressed(kVkBackspace), dt)) line_.backspace();
        if (repeats(kVkDelete, held(kVkDelete), pressed(kVkDelete), dt)) line_.erase();
        if (repeats(kVkLeft, held(kVkLeft), pressed(kVkLeft), dt)) line_.left();
        if (repeats(kVkRight, held(kVkRight), pressed(kVkRight), dt)) line_.right();
        if (repeats(kVkUp, held(kVkUp), pressed(kVkUp), dt)) line_.older();
        if (repeats(kVkDown, held(kVkDown), pressed(kVkDown), dt)) line_.newer();
        if (pressed(kVkHome)) line_.home();
        if (pressed(kVkEnd)) line_.end();
        if (pressed(kVkTab)) complete();
        if (pressed(kVkPageUp)) scroll_ = std::min(scroll_ + kPageLines, lines_.size());
        if (pressed(kVkPageDown)) scroll_ = scroll_ > kPageLines ? scroll_ - kPageLines : 0;
        if (pressed(kVkReturn)) submit();
    }

    for (size_t key = 0; key < previous_.size(); ++key) previous_[key] = keys.vk[key];

    return wasOpen || open_;
}

}  // namespace Host::Console
