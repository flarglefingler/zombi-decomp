#pragma once

#include "core/types.h"

// rabbids::SaveManager (the universe's +0xA4, `SM`; hash 0x81459685; docs/gameplay/flow/saves.md 2):
// the profiles, the snapshot and the save files. [I] A stand-in until the saves' package (plan.md 2,
// package 8; docs/deviations.md): what the game flow's direct start reads of it. No file is read
// or written, its state machine (+0xE88) isn't made, nothing is ever busy, and the restore after a
// load (0x101BE4F0) does nothing.
namespace rabbids {

class SaveManager {
public:
    // 0x101BCE60: [I] the file names, the slots and the machine aren't mirrored
    void init() {}
    // 0x101C0280: the machine's tick with TIME's dt ([I] none)
    void update() {}
    // 0x101BD0E0: busy (the machine in its operation state 6, or the save interface's vt+0x50): [I] never
    bool busy() const { return false; }
    // 0x101BCE10: a profile is in (+0xAF4, m_HasProfile)
    bool hasProfile() const { return hasProfile_; }
    // 0x101BB750: a new game's profile in slot `slot` (< 2): +0xEB4 = the slot, the default profile
    // copied into the current one (0x101BB160 on +0x340: [I] its data isn't kept), +0xAF4 = 1, the torch's
    // battery and count at 99 (0x101BDDF0: [I] no inventory here)
    void newGame(u32 slot);
    // 0x101BD280: the current profile's survivorMode (+0xAFE)
    bool survivorMode() const { return false; }
    // 0x101BE4F0: the session restored from the profile after a load ([I] nothing to restore)
    void restore() {}
    // The current profile's player character's voice index (its DNA's +0x70, -1 none), which the
    // loading state draws (0x1019DB90 -> 0x101BE880)
    i32 voice() const { return voice_; }
    void voiceSet(i32 v) { voice_ = v; }  // 0x101BE880

private:
    bool hasProfile_ = false;  // +0xAF4
    u32 slot_ = 0;             // +0xEB4
    i32 voice_ = -1;
};

}  // namespace rabbids
