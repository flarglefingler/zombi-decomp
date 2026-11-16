#pragma once

#include "Gear/Core/Types.h"

// The dialogues' subtitle on the TV (0x1012ED30, the HUD's code without its instance): FIRe's player 9
// (HUD_VIDEO) cleared (pushSubtitleTextEvent "0", ""), the text sent in pieces of 254 characters
// (pushSubtitleTextEvent with `show`'s "%d" and each piece), then displaySubtitleEvent with `show`, the
// duration in milliseconds ("%f") and whether the text language is Japanese (TeXTs vt+0x18, 0x1A).
// docs/gameplay/flow/dialogues.md 4.
namespace Rabbids {

void hudSubtitle(bool show, const char* text, f32 duration);

}  // namespace Rabbids
