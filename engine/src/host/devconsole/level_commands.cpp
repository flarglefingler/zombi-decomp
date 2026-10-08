// map, restart and maps (docs/devconsole.md, Levels): the honest version of a level change, the
// viewer started again in the same process slot (execv) with the new --wog, the console's settings
// and the +commands kept. An in-process reload (the scene, the renderer's uploads, the play session
// and the sound made again) is later work.

#include "devconsole/level_commands.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "big/archive.h"
#include "core/math.h"
#include "render/renderer.h"
#include "tools/player_session.h"

namespace devconsole {

namespace {

// zd_viewer's options that take a value (host/app/viewer.cpp's parser), so a restart can tell
// their values from world keys
const std::set<std::string> kValueOptions = {
    "--data", "--worlog", "--map", "--wog", "--screenshot", "--camera", "--path", "--replay", "--fov", "--frames", "--time",
    "--size", "--play-input", "--play-shots", "--play-start", "--play-give", "--play-omniscient", "--play-zpaf", "--play-zplace", "--play-zevolved", "--play-zapply",
    "--play-matanim", "--play-paf", "--local-second"};

// The viewer's arguments without the options in `drop` (and their values); `dropWorlds`: without
// the world keys given on their own either
std::vector<std::string> without(const std::vector<std::string>& args, const std::set<std::string>& drop, bool dropWorlds) {
    std::vector<std::string> out{args.empty() ? "zd_viewer" : args[0]};
    for (size_t i = 1; i < args.size(); i++) {
        const std::string& a = args[i];
        const bool takesValue = kValueOptions.count(a) != 0 || (a == "--list-wogs" && i + 1 < args.size() && args[i + 1][0] != '-');
        if (drop.count(a)) {
            if (takesValue) i++;
            continue;
        }
        if (a.rfind("--", 0) != 0) {  // a world key
            if (!dropWorlds) out.push_back(a);
            continue;
        }
        out.push_back(a);
        if (takesValue && i + 1 < args.size()) out.push_back(args[++i]);
    }
    return out;
}

// The level states (.wog) in the archives, by name
std::vector<std::string> levelStates(const big::Library& library) {
    std::vector<std::string> out;
    for (const auto& archive : library.archives())
        for (const big::Entry& e : archive->entries())
            if (e.name.size() > 4 && lower(e.name.substr(e.name.size() - 4)) == ".wog") out.push_back(e.name.substr(0, e.name.size() - 4));
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

}  // namespace

void registerLevelCommands(Console& console, const ViewerLink& link) {
    auto states = std::make_shared<std::vector<std::string>>();
    auto allStates = [states, &link]() -> const std::vector<std::string>& {
        if (states->empty() && link.library) *states = levelStates(*link.library);
        return *states;
    };
    auto restartWith = [&console, &link](std::vector<std::string> args) {
        if (link.playing && link.playing() && std::find(args.begin(), args.end(), "--play") == args.end()) args.push_back("--play");
        for (const std::string& a : console.restartArguments()) args.push_back(a);
        std::string line;
        for (size_t i = 1; i < args.size(); i++) line += " " + args[i];
        console.printf(Level::Info, "restarting: zd_viewer%s", line.c_str());
        restartViewer(args);
    };

    console.registry().add(
        {"map", "<level state>",
         "Loads a level state (a .wog, by name or a unique part of it): restarts the viewer with it, the console's settings and "
         "+commands kept (an in-process reload is later work)",
         kNotKept | kLiveOnly,
         [&console, &link, allStates, restartWith](const Args& a) {
             if (console.launch().offscreen) {
                 console.print(Level::Warn, "map: only in the live window (an offscreen run renders the level it was given)");
                 return;
             }
             if (a.empty()) {
                 console.printf(Level::Info, "map <level state>: now %s (maps [text] lists them)", link.level.c_str());
                 return;
             }
             std::string found;
             std::vector<std::string> partial;
             for (const std::string& s : allStates()) {
                 if (lower(s) == lower(a[0])) found = s;
                 else if (lower(s).find(lower(a[0])) != std::string::npos) partial.push_back(s);
             }
             if (found.empty() && partial.size() == 1) found = partial[0];
             if (found.empty()) {
                 console.printf(Level::Warn, "map: %s level state \"%s\"%s", partial.empty() ? "no" : "more than one", a[0].c_str(),
                                partial.empty() ? "" : ":");
                 for (size_t i = 0; i < partial.size() && i < 20; i++) console.print(Level::Info, "  " + partial[i]);
                 return;
             }
             std::vector<std::string> args =
                 without(console.launch().viewerArgs,
                         {"--map", "--wog", "--camera", "--play-start", "--play-zplace", "--play-zevolved", "--path", "--replay", "--list-wogs"}, true);
             args.push_back("--wog");
             args.push_back(found);
             restartWith(args);
         },
         [allStates](const std::string& prefix) {
             std::vector<std::string> out;
             for (const std::string& s : allStates())
                 if (lower(s).compare(0, prefix.size(), lower(prefix)) == 0) out.push_back(s);
             return out;
         }});

    console.registry().add(
        {"restart", "",
         "Starts the viewer again on the same level from where the view is (to apply [restart] variables), the console's settings "
         "and +commands kept",
         kNotKept | kLiveOnly, [&console, &link, restartWith](const Args&) {
             if (console.launch().offscreen) {
                 console.print(Level::Warn, "restart: only in the live window");
                 return;
             }
             std::vector<std::string> args = without(console.launch().viewerArgs, {"--camera", "--play-start", "--path", "--replay"}, false);
             char pose[160];
             if (link.playing && link.playing() && link.player) {
                 const core::Mat4& m = link.player->puppetMatrix();
                 std::snprintf(pose, sizeof(pose), "%.4f,%.4f,%.4f,%.3f", m.at(0, 3), m.at(1, 3), m.at(2, 3),
                               std::atan2(m.at(1, 1), m.at(0, 1)) * 57.29578f);
                 args.push_back("--play-start");
             } else {
                 const render::Camera& c = link.camera();
                 std::snprintf(pose, sizeof(pose), "%.4f,%.4f,%.4f,%.3f,%.3f", c.position.x, c.position.y, c.position.z,
                               c.yaw * 57.29578f, c.pitch * 57.29578f);
                 args.push_back("--camera");
             }
             args.push_back(pose);
             restartWith(args);
         }});

    console.registry().add({"maps", "[text]", "Lists the level states (or those whose name contains the text)", 0,
                            [&console, allStates](const Args& a) {
                                size_t n = 0;
                                for (const std::string& s : allStates())
                                    if (a.empty() || lower(s).find(lower(a[0])) != std::string::npos) {
                                        console.print(Level::Info, s);
                                        n++;
                                    }
                                console.printf(Level::Info, "%zu level states", n);
                            }});
}

}  // namespace devconsole
