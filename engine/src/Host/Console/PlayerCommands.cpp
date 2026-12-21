// PlayerCommands (source): the console's commands that act on the player, each the in-window form of an option that
// already exists in ZOMBI --headless and ZOMBI --play (Commands.h): `pos` (the status overlay's feet line),
// `teleport` (--teleport), `give` (--give-item), `weapon` (--give), `area` (--area-change), `drclevel` (--drc-level)
// and `shortcut` (--shortcut). Nothing here is game logic: each calls the play session's method the option calls.
// Ours (docs/after-finishing/dev-console.md).
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#include "BigFile/Archive.h"
#include "Console/Commands.h"
#include "Gear/Math/Math.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::Console {

namespace {

constexpr f32 kDegreesPerRadian = 57.2957795f;
constexpr f32 kRadiansPerDegree = 0.017453292f;

// --teleport's placement: the rotation's three columns and the translation's (HeadlessScriptedActions.cpp)
constexpr int kRotationColumns = 3;
constexpr int kTranslationColumn = 3;

bool number(const std::string& text, f32& out) {
    char* end = nullptr;
    out = std::strtof(text.c_str(), &end);
    return !text.empty() && !*end && std::isfinite(out);
}

bool whole(const std::string& text, i32& out) {
    char* end = nullptr;
    out = i32(std::strtol(text.c_str(), &end, 0));
    return !text.empty() && !*end;
}

// The player's feet and the sight's yaw (degrees from +X), as the status overlay says them
void feetOf(Host::Tools::PlayerSession& session, Gear::Vec3& feet, f32& yaw) {
    const Gear::Mat4& matrix = session.puppetMatrix();
    feet = {matrix.at(0, kTranslationColumn), matrix.at(1, kTranslationColumn), matrix.at(2, kTranslationColumn)};
    yaw = std::atan2(matrix.at(1, 1), matrix.at(0, 1)) * kDegreesPerRadian;
}

std::string format(const char* text, ...) __attribute__((format(printf, 1, 2)));
std::string format(const char* text, ...) {
    char buffer[256];
    va_list arguments;
    va_start(arguments, text);
    std::vsnprintf(buffer, sizeof(buffer), text, arguments);
    va_end(arguments);
    return buffer;
}

// pos: the feet, the sight's yaw and pitch, and the command that comes back here
void pos(Context& context, const Words&) {
    Host::Tools::PlayerSession* session = playingSession(context);
    if (!session) return;
    Gear::Vec3 feet;
    f32 yaw = 0;
    feetOf(*session, feet, yaw);
    context.say(format("feet: %.3f %.3f %.3f  yaw: %.1f  pitch: %.1f", feet.x, feet.y, feet.z, yaw,
                       session->state().pitch * kDegreesPerRadian));
    context.say(format("  back here: teleport %.3f %.3f %.3f %.1f", feet.x, feet.y, feet.z, yaw));
}

// teleport <x> <y> <z> [yaw]: --teleport's placement, now (the feet at the point, the sight at the yaw in degrees, the
// current one when left out)
void teleport(Context& context, const Words& words) {
    Host::Tools::PlayerSession* session = playingSession(context);
    if (!session) return;

    Gear::Vec3 point;
    f32 yaw = 0;
    Gear::Vec3 feet;
    feetOf(*session, feet, yaw);
    if (words.size() < 4 || words.size() > 5 || !number(words[1], point.x) || !number(words[2], point.y) ||
        !number(words[3], point.z) || (words.size() == 5 && !number(words[4], yaw))) {
        context.fail("teleport <x> <y> <z> [yaw in degrees]");
        return;
    }

    const f32 cosine = std::cos(yaw * kRadiansPerDegree), sine = std::sin(yaw * kRadiansPerDegree);
    Gear::Mat4 placement = Gear::Mat4::identity();
    const Gear::Vec3 axes[kRotationColumns] = {{sine, -cosine, 0}, {cosine, sine, 0}, {0, 0, 1}};
    for (int column = 0; column < kRotationColumns; ++column) {
        placement.at(0, column) = axes[column].x;
        placement.at(1, column) = axes[column].y;
        placement.at(2, column) = axes[column].z;
    }

    placement.at(0, kTranslationColumn) = point.x;
    placement.at(1, kTranslationColumn) = point.y;
    placement.at(2, kTranslationColumn) = point.z;
    session->teleport(placement);
    context.say(format("teleport %.3f,%.3f,%.3f yaw %.1f", point.x, point.y, point.z, yaw));
}

void weapon(Context& context, const Words& words);

// give <type> [count] [maximum]: --give-item type,count,countMax: an item as a script's Exec_InventoryAddItem gives it
void give(Context& context, const Words& words) {
    Host::Tools::PlayerSession* session = playingSession(context);
    if (!session) return;

    i32 type = 0, count = 1, countMax = -1;
    if (words.size() >= 2 && !whole(words[1], type)) return weapon(context, words);
    if (words.size() < 2 || words.size() > 4 || (words.size() > 2 && !whole(words[2], count)) ||
        (words.size() > 3 && !whole(words[3], countMax))) {
        context.fail("give <item type> [count] [maximum]");
        return;
    }

    const bool accepted = session->inventoryItemGive(type, count, countMax);
    context.say(format("give item %d count %d%s", type, count, accepted ? "" : " refused"));
}

// weapon <entity> [clip [reserve]]: --give NAME,clip,reserve: the weapon entity given through the inventory
void weapon(Context& context, const Words& words) {
    Host::Tools::PlayerSession* session = playingSession(context);
    if (!session) return;
    if (words.size() < 2 || words.size() > 4 || !context.services.library) {
        context.fail("weapon <entity name> [clip [reserve]]  (WPN_HandGunBrowningMP_Entity ...)");
        return;
    }

    std::string spec = words[1];
    if (!context.services.library->keyByName(spec + ".obj")) spec = "WPN_" + spec + "_Entity";
    for (size_t i = 2; i < words.size(); ++i) spec += "," + words[i];
    if (words.size() == 3) spec += ",0";  // (a clip without a reserve: none)
    context.say(session->weaponGive(*context.services.library, spec) ? "weapon " + spec + ": given"
                                                                     : words[1] + " isn't a weapon entity");
}

// area <level state> [map]: --area-change WOG,MAP: the snapshot and the game flow's level change an airlock makes
void area(Context& context, const Words& words) {
    Host::Tools::PlayerSession* session = playingSession(context);
    if (!session) return;

    i32 map = 0;
    if (words.size() < 2 || words.size() > 3 || (words.size() == 3 && !whole(words[2], map)) ||
        !context.services.library) {
        context.fail("area <level state name> [map id]  (M01M02_SafeHouseRoomSASS 1 ...)");
        return;
    }

    const u32 key = context.services.library->keyByName(words[1] + ".wog");
    if (!key) {
        context.fail("no level state '" + words[1] + "'");
        return;
    }

    context.say(format("area change %s map %d: %s", words[1].c_str(), map,
                       session->testAreaChange(key, map) ? "done" : "not in play"));
}

// drclevel <n>: --drc-level: the Prepper pad's upgrade level
void drclevel(Context& context, const Words& words) {
    Host::Tools::PlayerSession* session = playingSession(context);
    if (!session) return;

    i32 level = 0;
    if (words.size() != 2 || !whole(words[1], level)) {
        context.fail("drclevel <level>");
        return;
    }

    context.say(format("drc level %d: %s", level, session->drcLevelSet(level) ? "set" : "refused"));
}

// shortcut <id>: --shortcut: a shortcut the macro map shows as discovered
void shortcut(Context& context, const Words& words) {
    Host::Tools::PlayerSession* session = playingSession(context);
    if (!session) return;

    i32 id = 0;
    if (words.size() != 2 || !whole(words[1], id)) {
        context.fail("shortcut <id>");
        return;
    }

    context.say(format("shortcut %d: %s", id, session->shortcutDiscover(id) ? "discovered" : "refused"));
}

}  // namespace

void addPlayerCommands(std::vector<Command>& table) {
    table.push_back({"pos", "pos", "the player's feet, yaw and pitch, and the teleport that comes back", pos});
    table.push_back({"teleport", "teleport <x> <y> <z> [yaw]", "places the player (--teleport)", teleport});
    table.push_back(
        {"give", "give <type> [count] [maximum] or give <weapon> [clip] [reserve]", "Tab lists weapons", give});
    table.push_back(
        {"weapon", "weapon <entity> [clip [reserve]]", "Tab lists weapons, e.g. weapon UMP45 25 100", weapon});
    table.push_back({"area", "area <level state> [map]", "an area change (--area-change)", area});
    table.push_back({"drclevel", "drclevel <level>", "the Prepper pad's upgrade level (--drc-level)", drclevel});
    table.push_back({"shortcut", "shortcut <id>", "a macro map shortcut discovered (--shortcut)", shortcut});
}

}  // namespace Host::Console
