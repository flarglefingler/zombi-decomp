#pragma once

#include "Gear/Core/Types.h"

// A diagnostic of ours, not the game's (docs/gameplay/loot.md 9, docs/engine.md debug variables):
// ZD_LOOT_TRACE=1 prints to stdout, with the frame and the clocks, each step of a container's or
// a body's loot: the prompt, the begin, the interaction behaviour (0x34), the screen's request and
// its fate in the DRC manager and the inventory application, the body's lootable state. It changes
// nothing: every call is a read.
namespace Rabbids::loot_trace {

// ZD_LOOT_TRACE is set (and not "0")
bool on();

// Once a frame (the DRC manager's update): the frame counter the lines carry
void tick();

// "loot-trace f=<frame> t=<game clock> dt=<ms> wall=<s> <text>"
void line(const char* format, ...) __attribute__((format(printf, 1, 2)));

}  // namespace Rabbids::loot_trace
