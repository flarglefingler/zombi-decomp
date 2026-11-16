#pragma once

#include <string>

// The debug path's run of a scripted player (ZD_FIRE_RUN, docs/engine.md): what the gamecode will
// do through the interface with stage 4, by hand. Steps separated by ';': "frames N" (the movie's
// frames, the engine's clock at 60 Hz), "seconds S", "event NAME ARG,ARG,..." (the event call, the
// arguments ','-separated, empty ones allowed), "set PATH:PROP=VALUE,..." (movie element
// properties, as ZD_FIRE_SET).
namespace LyN::FIRe {

class Player;

// Logs what it can't do; false on a malformed step
bool runDebugSteps(Player& player, const std::string& steps);

}  // namespace LyN::FIRe
