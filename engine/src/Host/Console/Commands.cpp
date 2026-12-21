// Commands (source): the developer console's table of commands, how a line's command is found and run, and what Tab
// completes (Commands.h). The commands themselves are in ConsoleCommands.cpp, GameCommands.cpp and PlayerCommands.cpp.
#include "Console/Commands.h"

#include <algorithm>
#include <cctype>

#include "Abi/Inspection.h"
#include "BigFile/Archive.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::Console {

namespace {

// How many rows of the Cheat and Debug pages one list holds (the pages have 40 between them)
constexpr i32 kMostRows = 64;

// The name of the group of a Cheat page row, the command that lists and presses them
const char* const kCheatGroup = "cheat";

const Command* find(const std::string& name) {
    for (const Command& command : commands())
        if (command.name == name) return &command;

    return nullptr;
}

}  // namespace

const std::vector<Command>& commands() {
    static const std::vector<Command> table = [] {
        std::vector<Command> built;
        addBuiltinCommands(built);
        addGameCommands(built);
        addPlayerCommands(built);
        return built;
    }();

    return table;
}

void runCommand(Context& context, const Words& words) {
    if (words.empty()) return;
    if (const Command* command = find(words[0])) {
        command->run(context, words);
        return;
    }

    // A word of the Cheat page used as a command: `god`, `buddha`, `fly` ... is `cheat god`, `cheat buddha` ...
    if (Host::Tools::PlayerSession* session = context.services.session ? context.services.session() : nullptr) {
        DeveloperRowReport rows[kMostRows];
        const i32 count = session->developerRowsGet(rows, kMostRows);
        for (i32 i = 0; i < count; ++i)
            if (words[0] == rows[i].word && std::string(rows[i].group) == kCheatGroup) {
                Words asked = {kCheatGroup};
                asked.insert(asked.end(), words.begin(), words.end());
                find(kCheatGroup)->run(context, asked);
                return;
            }
    }

    context.fail("unknown command '" + words[0] + "' (help lists them)");
}

std::vector<std::string> completions(Services& services, const Words& before, const std::string& prefix) {
    std::vector<std::string> names;
    if (before.empty()) {
        for (const Command& command : commands()) names.push_back(command.name);
    } else if (before.size() == 1 && services.library && (before[0] == "weapon" || before[0] == "give")) {
        // Use the installed game data. Multiple world archives can share one weapon.
        const auto starts = [](std::string_view text, std::string_view part) {
            return text.size() >= part.size() &&
                   std::equal(part.begin(), part.end(), text.begin(),
                              [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
        };
        const bool full = starts(prefix, "WPN_");
        std::vector<std::string> matches;
        for (const auto& archive : services.library->archives()) {
            for (const auto& entry : archive->entries()) {
                std::string_view name = entry.name;
                constexpr std::string_view suffix = "_Entity.obj";
                if (name.size() <= 4 + suffix.size() || !starts(name, "WPN_") ||
                    !starts(name.substr(name.size() - suffix.size()), suffix))
                    continue;
                if (full)
                    name.remove_suffix(4);
                else {
                    name.remove_prefix(4);
                    name.remove_suffix(suffix.size());
                }
                if (starts(name, prefix)) matches.emplace_back(name);
            }
        }
        std::sort(matches.begin(), matches.end());
        matches.erase(std::unique(matches.begin(), matches.end()), matches.end());
        return matches;
    } else if (before.size() == 1 && (before[0] == "cheat" || before[0] == "debug" || before[0] == "display")) {
        if (Host::Tools::PlayerSession* session = services.session ? services.session() : nullptr) {
            DeveloperRowReport rows[kMostRows];
            const i32 count = session->developerRowsGet(rows, kMostRows);
            for (i32 i = 0; i < count; ++i)
                if (before[0] == rows[i].group) names.push_back(rows[i].word);
        }
    }

    std::vector<std::string> matches;
    for (const std::string& name : names)
        if (name.compare(0, prefix.size(), prefix) == 0) matches.push_back(name);
    std::sort(matches.begin(), matches.end());
    return matches;
}

Host::Tools::PlayerSession* playingSession(Context& context) {
    Host::Tools::PlayerSession* session = context.services.session ? context.services.session() : nullptr;
    if (!session || !session->spawned()) {
        context.fail("not in play (the player isn't in a level)");
        return nullptr;
    }

    return session;
}

}  // namespace Host::Console
