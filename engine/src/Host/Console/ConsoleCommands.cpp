// ConsoleCommands (source): the developer console's own commands: help, clear, switches and aspect (Commands.h). Ours.
#include <cstdlib>

#include "App/AspectSetting.h"
#include "Console/Commands.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Console {

namespace {

// help: the commands, or one command's usage and what it does
void help(Context& context, const Words& words) {
    if (words.size() > 1) {
        for (const Command& command : commands())
            if (command.name == words[1]) {
                context.say(command.usage);
                context.say("  " + command.help);
                return;
            }

        context.fail("no command '" + words[1] + "'");
        return;
    }

    context.say("commands (help <name> for one; Tab completes; Up and Down recall; ` or Esc closes):");
    for (const Command& command : commands()) context.say("  " + command.usage + "  -  " + command.help);
}

// switches: the ZD_* variables this run was started with, with the table's description
void switches(Context& context, const Words&) {
    int shown = 0;
    for (const Gear::DebugSwitch& row : Gear::debugSwitches()) {
        const char* value = std::getenv(row.name);
        if (!value) continue;
        context.say(std::string(row.name) + "=" + value + "  (" + row.description + ")");
        ++shown;
    }

    if (!shown) context.say("no ZD_* variable is set");
}

// aspect: the setting "Aspect: Letterbox (classic) / Fill" (docs/after-finishing/widescreen.md 4.7), live
void aspect(Context& context, const Words& words) {
    if (words.size() > 1) {
        Host::Render::AspectMode mode;
        if (!Host::Render::aspectModeParse(words[1].c_str(), mode)) {
            context.fail("aspect: letterbox or fill");
            return;
        }

        if (!Host::App::aspectSettingApply(mode)) context.say("  (could not keep it in the config folder)");
    }

    context.say(std::string("aspect: ") + Host::Render::aspectModeName(Host::Render::aspectMode()));
}

}  // namespace

void addBuiltinCommands(std::vector<Command>& table) {
    table.push_back({"help", "help [command]", "the commands, or one command's usage", help});
    table.push_back(
        {"clear", "clear", "empties the screen's lines", [](Context& context, const Words&) { context.clear(); }});
    table.push_back(
        {"aspect", "aspect [letterbox|fill]",
         "the window's picture: letterbox (classic: 16:9 in black bars) or fill (the whole window), kept for the next start",
         aspect});
    table.push_back(
        {"switches", "switches", "the ZD_* variables this run was started with (docs/debug_switches.md)", switches});
}

}  // namespace Host::Console
