#pragma once

#include "Render/ScreenLayout.h"

// AspectSetting: the setting "Aspect: Letterbox (classic) / Fill" (docs/after-finishing/widescreen.md 4.7). Ours; the
// original has no such setting (it letterboxes to 16:9, docs/deviations.md T313). The mode lives in Host::Render
// (ScreenLayout.h); this file reads it at start-up and keeps it in the config folder.
//
// Order: ZD_ASPECT (letterbox or fill) when set; else, for the windowed game, aspect.cfg in the config folder
// (ZD_CONFIG_DIR, else the OS's folder for the game's files); else Fill. The offline runs (--screenshot,
// --front-end-play) read the variable only, so a player's file never changes a render.
namespace Host::App {

// Sets the mode from the places above, once at start-up
void aspectSettingLoad(bool readFile);

// Sets the mode now (it takes effect with the next frame) and, unless ZD_ASPECT fixed it for this run, keeps it in
// aspect.cfg; false when the file could not be written (the mode is set all the same)
bool aspectSettingApply(Host::Render::AspectMode mode);

}  // namespace Host::App
