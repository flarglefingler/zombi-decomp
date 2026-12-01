// GameCommands (source): the console's commands for the game's own developer pages (Commands.h): `cheat`, `debug`,
// `display` and `notarget`. The rows are the DLL's Cheat page (m_CheatMode_*) and Debug pages (the General, Tracking
// and Ai Director rows, and the Display page's m_DebugMode_* flags); a row is pressed through the gamecode's tools
// interface, which runs the page's own confirm (Rabbids/UserInterface/Menus/DeveloperRows.cpp, 0x101250B0, 0x10122740),
// so the console sets nothing the page would not. The words are ZD_CHEATS' and ZD_DEBUG_DISPLAYS' where the row has
// one (docs/debug_features.md section 0). Ours: the retail game has no console (docs/after-finishing/dev-console.md).
#include <algorithm>

#include "Abi/Inspection.h"
#include "Console/Commands.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::Console {

namespace {

// The most rows of the pages, the longest answer a press gives
constexpr i32 kMostRows = 64;
constexpr i32 kAnswerSize = 160;

// The column the label starts at in a list (the words are at most 14 characters)
constexpr size_t kWordColumn = 16;

Host::Tools::PlayerSession* sessionOf(Context& context) {
    Host::Tools::PlayerSession* session = context.services.session ? context.services.session() : nullptr;
    if (!session) context.fail("the game isn't running a session (not past the logos)");
    return session;
}

// `<group>`: every row of the group; `<group> <word> [value]`: the row pressed
void rowsCommand(Context& context, const Words& words, const char* group) {
    Host::Tools::PlayerSession* session = sessionOf(context);
    if (!session) return;

    if (words.size() == 1) {
        DeveloperRowReport rows[kMostRows];
        const i32 count = session->developerRowsGet(rows, kMostRows);
        if (count == 0) context.fail("the game's universe isn't there yet (not in play)");
        for (i32 i = 0; i < count; ++i) {
            if (std::string(rows[i].group) != group) continue;
            std::string word = rows[i].word;
            word.resize(std::max(word.size(), kWordColumn), ' ');
            const std::string value = rows[i].value;
            context.say(word + rows[i].label + (value.empty() ? "" : ": " + value));
        }

        return;
    }

    char answer[kAnswerSize] = {};
    const bool done = session->developerRowPress(group, words[1].c_str(), words.size() > 2 ? words[2].c_str() : nullptr,
                                                 answer, kAnswerSize);
    if (done)
        context.say(answer);
    else
        context.fail(answer);
}

void cheat(Context& context, const Words& words) { rowsCommand(context, words, "cheat"); }
void debug(Context& context, const Words& words) { rowsCommand(context, words, "debug"); }
void display(Context& context, const Words& words) { rowsCommand(context, words, "display"); }

// notarget: the Cheat page's Invisible row (m_CheatMode_Invisible, +0x106D), which nothing in the DLL reads
void notarget(Context& context, const Words& words) {
    Words asked = {"cheat", "invisible"};
    if (words.size() > 1) asked.push_back(words[1]);
    cheat(context, asked);
    context.say("  (no code of the game reads that flag, so zombies still see the player: docs/debug_features.md 3)");
}

}  // namespace

void addGameCommands(std::vector<Command>& table) {
    table.push_back({"cheat", "cheat [word [on|off|level]]",
                     "the Cheat page's rows by name (a bare `cheat` lists them); a row's word alone works: god",
                     cheat});
    table.push_back({"debug", "debug [word [on|off|name]]",
                     "the Debug pages' General, Tracking and Ai Director rows (reinit, killbunnies ...)", debug});
    table.push_back(
        {"display", "display [word [on|off]]", "the Debug pages' Display rows (enemycount, hud ...)", display});
    table.push_back({"notarget", "notarget [on|off]", "the Invisible row (nothing in the game reads it)", notarget});
}

}  // namespace Host::Console
