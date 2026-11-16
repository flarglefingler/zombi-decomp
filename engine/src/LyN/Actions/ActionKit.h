#pragma once

#include <array>
#include <memory>
#include <unordered_map>

#include "Actions/Action.h"
#include "EdgeAnimation/track_list.h"
#include "BigFile/Archive.h"

// An action kit (.ack, tag ACK, version 5; loader 0x806BA0; docs/formats/animation.md 1.2): the
// actions by number, as the reference table gives them ({.act key, 0x10000001, role = the
// action's number}), with the track lists they play.
namespace LyN::Actions {

constexpr u32 kActionSlots = 1000;  // the kit's table (0x806AA0) and the component's (+0x38)

class Kit {
public:
    // Loads the kit, its actions and their track lists. An action or track list that can't be read
    // is logged and left out. Throws core::LoadError when the kit itself can't be read.
    static std::shared_ptr<const Kit> load(const LyN::BigFile::Library& library, u32 ackKey);

    // The action of that number, null when the slot is empty.
    const Action* action(u32 number) const { return number < kActionSlots ? actions_[number].get() : nullptr; }

    // The key of the track list whose animation this is, 0 if none (for the tools).
    u32 trackListKey(const LyN::EdgeAnimation::Animation* animation) const;

private:
    std::array<std::unique_ptr<Action>, kActionSlots> actions_;
    std::unordered_map<u32, std::unique_ptr<LyN::EdgeAnimation::AnimationTrackList>> trackLists_;
};

// What an action kit component plays (component +0x38: the actions, copied from its kit at its
// init, 0x75B9C0) and its default transition (+0xFE0, which ACT_DefaultTransitionSet changes;
// none, 0 blend frames, by default, 0x75B270).
struct ActionTable {
    std::array<const Action*, kActionSlots> actions{};
    Transition defaultTransition;
};

}  // namespace LyN::Actions
