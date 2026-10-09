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
    // 0x101BD080: the current profile's casual difficulty (+0xAFD; the progress's "chicken")
    bool casual() const { return false; }
    // 0x101BCD50 / 0x101BE8B0: the missions completed at a difficulty (0 casual +0x314, 1 normal +0x318,
    // 2 survival +0x31C; another: 0, not kept), a bit per mission index (the mission manager's 0x102E7C00)
    u32 progressionMask(u32 mode) const { return mode < 3 ? progressionMasks_[mode] : 0; }
    void progressionMaskSet(u32 mode, u32 mask) {
        if (mode < 3) progressionMasks_[mode] = mask;
    }
    // 0x101BCDE0: the profile changed (+0xEBC counted up)
    void changed() { changes_++; }
    // 0x101BE4F0: the session restored from the profile after a load ([I] nothing to restore)
    void restore() {}
    // The current profile's player character (its DNA, SM+0xB04 (0x1007EE30)): its family (+0x1C, the
    // m_SpawnData's family enum 38D018F8; 0x101BE890 sets it), its kind (+0x24: 1 and 3 a man, 2 and 4 a
    // woman) and its voice index (+0x70, -1 none; 0x101BE880), which the loading state reads for the
    // session's kits (0x1019DB90). [I] A new game's DNA isn't read from m_DefaultProfile: no family (0)
    // and no kind (0) until the loading's fallbacks set them
    i32 family() const { return family_; }
    void familySet(i32 f) { family_ = f; }  // 0x101BE890
    i32 kind() const { return kind_; }
    i32 voice() const { return voice_; }
    void voiceSet(i32 v) { voice_ = v; }  // 0x101BE880
    // 0x101C0020: the session's snapshot (the player, the game manager's, the missions' and a manager's
    // parts into the save's buffers: docs/gameplay/flow/saves.md 1). [I] An empty stand-in until the
    // saves' package (plan.md 2, package 8): the flow's log notes it
    void snapshot();

private:
    u32 progressionMasks_[3] = {};  // +0x314, +0x318, +0x31C
    bool hasProfile_ = false;  // +0xAF4
    u32 changes_ = 0;          // +0xEBC
    u32 slot_ = 0;             // +0xEB4
    i32 family_ = 0;  // DNA +0x1C
    i32 kind_ = 0;    // DNA +0x24
    i32 voice_ = -1;  // DNA +0x70
};

}  // namespace rabbids
