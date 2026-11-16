#pragma once

#include "Abi/Handles.h"
#include "Gear/Core/Types.h"

// MOTION's sound play (0x72ED60; docs/formats/motion.md 4.7, 4.8): what the contact sounds
// (0x72FCF0) and the floating zones' falls into water (0x79BB30) play through SLib's interface
// (DAT_00DF81FC).
namespace LyN::Motion {

class Modifier;

// 0x72ED60(&out, sound, surface, object, modifier): with a sound, the switch variable of a
// multi-player (SLib vt+0x38) set to `surface` for the modifier (vt+0x4C), played with the flags
// 3 (0x72C2F0) for the modifier (vt+0x64) and made to follow `object` (vt+0x90(…, 1, 1, 0xFF));
// the instance, 0 without a sound or SLib
i32 soundPlay(const SLibSound* sound, u32 surface, OBJ* object, Modifier& modifier);

}  // namespace LyN::Motion
