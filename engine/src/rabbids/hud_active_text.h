#pragma once

#include <string>

// The HUD's active text: the interaction prompt the selected template shows (its vt+0x58 ->
// 0x1012E530(show, text, icon) on the game manager's HUD, GameManager +0x508: the text into the
// icon's slot, or the Flash event displayActiveText2Event). [I] There's no HUD yet: the text it
// would show is kept here, and the tools show it (zd_player's prompt column, the viewer's title;
// docs/deviations.md T23). The icon (0x1012F200: the action's button glyph) isn't kept.
namespace rabbids {

// 0x1012E530's stand-in: shown, the text; hidden, empty
void zd_HudActiveTextSet(bool show, const std::string& text);
const std::string& zd_HudActiveText();

}  // namespace rabbids
