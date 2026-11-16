#pragma once

#include <vector>

#include "Abi/AiEngineInterface.h"
#include "Gear/Core/Types.h"

namespace LyN::Objects {
class Modifier;
}

// The world's callbacks by event (the world object DAT_00D32724: 64 lists at +0x9B6C, filled by
// 0x60C860, run by 0x6056B0): the gamecode hooks an AI instance's callback onto an event of the
// world's frame through ai::EngineInterface vt+0x4C (0x6DA230). The frame (0x603290) runs event 2
// before the object pass; 6 and 3 after the later apply pass (0x601280); 1 ("after physics")
// after the old-transform pass (0x610BE0) and the physics step (0x647E00); then 4. The player's
// actor hooks rabbids::Entity's AfterPhysics_CB on event 1 (0x1025CA20).
namespace LyN::World {

class WorldCallbacks {
public:
    // Event 1: after the physics step (AfterPhysics_CB)
    static constexpr u32 kAfterPhysics = 1;

    // 0x60C860: a callback of `aiModifier`'s instance on `event`, at the head of list `list`
    // (0..63).
    void add(LyN::Objects::Modifier* aiModifier, u32 list, u32 event, ai::ModifierCallback callback);

    // 0x6056B0: every list in order, each from its head, the callbacks of that event; for events
    // 1, 2 and 6 only while the modifier applies and its object is active (0x602FE0, as the object
    // pass reads it, wor::Objects).
    void run(u32 event) const;

    // 0x6059A0: every record of `aiModifier` taken out of every list (an AI modifier's teardown,
    // 0x706450(0) from its destructor 0x7049A0)
    void remove(const LyN::Objects::Modifier* aiModifier);

private:
    struct Callback {  // 0x24 bytes
        u32 event = 0;
        LyN::Objects::Modifier* aiModifier = nullptr;
        ai::ModifierCallback callback = nullptr;
    };

    std::vector<Callback> lists_[64];  // each newest first
};

}  // namespace LyN::World
