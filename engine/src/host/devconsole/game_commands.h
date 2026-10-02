#pragma once

#include <set>
#include <string>
#include <vector>

#include "abi/handles.h"
#include "core/math.h"
#include "devconsole/console.h"
#include "devconsole/viewer_link.h"
#include "platform/app.h"

// The dev game commands (docs/devconsole.md, Dev commands; docs/deviations.md 7): getpos, setpos,
// give, noclip, timescale, zombie_omniscient, zombie_list. They change the game only through the
// test hooks the play session already has for zd_viewer's --play-* options and the viewer's own
// teleport (tools/player_session.h over abi/tools.h); none reaches into a gamecode class. god and
// notarget aren't here: no such hook exists, and adding one means a tools hook in the gamecode.
namespace devconsole {

class GameCommands {
public:
    GameCommands(Console& console, ViewerLink& link);

    // The live window's frame, around the viewer's: the frame time timescale gives the viewer, and
    // noclip's move (its keys taken out of the input, the player teleported)
    f32 frameTime(f32 dt) const { return dt * timescale_; }
    void beforeFrame(f32 dt, platform::Input& input);
    // zombie_omniscient's zombies, once each lives (as --play-omniscient)
    void afterFrame();
    const f32* timescale() const { return &timescale_; }

private:
    bool needPlayer(const char* command);
    void place(core::Vec3 feet, const f32* yawDeg, const f32* pitchDeg);

    Console& console_;
    ViewerLink& link_;
    f32 timescale_ = 1;
    bool noclip_ = false;
    f32 noclipSpeed_ = 8;
    core::Vec3 noclipFeet_;
    std::vector<std::string> omniscient_;  // the spawners' name parts
    std::set<zd_OBJ*> omniscientDone_;     // their spawners whose zombie was made omniscient
    std::vector<std::string> weapons_;     // give's completions
};

}  // namespace devconsole
