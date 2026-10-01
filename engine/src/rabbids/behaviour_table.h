#pragma once

#include <memory>

#include "rabbids/behaviour.h"

// The PlayableActor's behaviour table (the global *(0x1036DC98), filled by 0x1000CF80, 0x60 slots
// of 16 bytes: a factory, the priority, the channels, the blocked channels; 0x1025D380 registers
// one). The manager's CanDo reads a slot; the resumable starts make their behaviour from its
// factory (0x1025D300). docs/player.md, Behaviours.
namespace rabbids {

struct zd_BehaviourSlot {
    std::unique_ptr<zd_Behaviour> (*factory)() = nullptr;  // null: not implemented here
    i32 priority = 0;
    u32 channels = 0;
    u32 blocked = 0;
    bool registered = false;
};

// The slot of `id`, null when the table has none (0x1025D360 / 340 / 320 give 0 past the end).
const zd_BehaviourSlot* zd_BehaviourSlotGet(i32 id);
// 0x1025D300: a new behaviour of `id` from its slot's factory, null without one.
std::unique_ptr<zd_Behaviour> zd_BehaviourCreate(i32 id);

}  // namespace rabbids
