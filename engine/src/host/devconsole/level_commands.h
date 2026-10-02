#pragma once

#include "devconsole/console.h"
#include "devconsole/viewer_link.h"

namespace devconsole {

// map, restart, maps (level_commands.cpp). The link must outlive the console's use.
void registerLevelCommands(Console& console, const ViewerLink& link);

}  // namespace devconsole
