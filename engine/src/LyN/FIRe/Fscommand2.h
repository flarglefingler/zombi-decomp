#pragma once

#include <string>
#include <vector>

#include "Gear/Core/Types.h"

// FIRe's fscommand2 (action 0x2D, 0xB1EC10 -> 0xB00FC0): Flash Lite's commands by name. The name is
// looked up in a sorted table of 58 (0xD05E28, 26 bytes each: `escape` ... `unescape`), compared
// without regard to case by 0xAD5510's table, the id being the position; the id picks the case of
// 0xB00FC0's switch. The shipped movies call one command, `Send` (7 sites: HUD's ClearCross, the
// credits' CreditsFinished, the notebook's NotebookPage and NotebookIsFlipping); the rest of the
// table answers what the player's state gives it (the device, the clock, the network) and isn't
// reproduced (docs/formats/fire.md 8.10).
namespace LyN::FIRe {

constexpr i32 kFsCommand2Send = 0x30;
constexpr i32 kFsCommand2Unknown = -1;

// 0xB00CD0: the id of a command, -1 when the table has no such name
i32 fsCommand2Id(const std::string& name);

// 0xB00FC0 for the commands that answer without the device: true and the value pushed. `send` (0x30)
// is not here: it goes to the host (Player::Host::fscommand2). False: a command whose answer comes
// from state the engine has no counterpart of (the clock, the network, the dialogs)
bool fsCommand2Fixed(i32 id, i32& answer);

}  // namespace LyN::FIRe
