#pragma once

#include <optional>
#include <utility>
#include <vector>
#include <array>
#include <memory>
#include <unordered_map>

#include "EdgeAnimation/track_list.h"
#include "Resource/ResourceContainer.h"
#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "EdgeAnimation/EdgeAnimation.h"
#include "EdgeAnimation/EdgeSkeleton.h"

// Everything an action kit (.ack) is made of, as the exe stores it. Transition is a 6-byte switch
// into another action, TreeData a blend tree as the file stores it, Item one stage of an action
// (a track list or a tree, played one after the other), Action the list of items with its loop
// item, Kit the loaded .ack (the actions by number and the track lists they play), ActionTable
// the actions a kit component plays (copied from its kit at its init, with the default
// transition). The three free functions at the end are the magic box (root motion): the
// arithmetic every node of the tree shares, in the exe's operation order.
// Was: Action.h (Transition, TreeData, Item, Action), ActionKit.h (Kit, ActionTable) and
// MagicBox.h (the magic box's move). Spec: docs/formats/animation.md 1.2, 1.3 and 3.7.

namespace LyN::Actions {

// A transition (6 bytes, 0x857BC0).
struct Transition {
    // u16_DestAction / u16_TransAction values
    static constexpr u16 kAnyAction = 0xFFFF;       // as a destination: from any action; as a transAction: none
    static constexpr u16 kFallbackAction = 0xFFFE;  // as a destination: the fallback

    u16 destAction = kAnyAction;   // u16_DestAction: 0xFFFF any, 0xFFFE the fallback
    u16 transAction = kAnyAction;  // u16_TransAction: an action played first, 0xFFFF none
    u8 blendFrames = 0;        // the crossfade, in 1/60 s
    u8 flags = 0;              // 0x1 in step, 0x2 / 0x4 freeze the old / new, 0x20 ratio 1 − the old one's
};

// A blend tree as the file stores it (0x6E8490), which an item node copies (0x6E7A80).
struct TreeData {
    struct Node {
        u32 type = 0;     // 2..10 (factory 0x6E8C10)
        u32 handle = 0;
        i32 parent = -1;  // the parent's handle, -1 for the root

        // anim (type 4, 0x782400)
        u32 trlKey = 0;
        const LyN::EdgeAnimation::AnimationTrackList* trl = nullptr;

        // mix (type 5, 0x77FAC0)
        std::vector<f32> weights;
        i32 lead = -1;       // m_leadHandle
        u32 mixFlags = 0;    // m_MixFlags
        i8 mode = 0;
        std::vector<std::pair<u32, u32>> bindings;  // (weight slot, variable key)

        // speed mix (type 8, 0x784160)
        f32 mixSpeed = 0;
        bool hasCtrlVar = false;
        u32 ctrlVar = 0;
    };

    struct Variable {
        u32 key = 0;
        u32 type = 1;         // 0 i32, 1 f32, 2 vec3
        u32 value[3] = {};    // the raw words
    };

    std::vector<Node> nodes;  // depth first, [0] the root
    std::vector<std::pair<u32, u32>> ids;  // (node id, node handle): ACT_NodeByIdGet
    std::vector<Variable> variables;       // 0x77A010
};

// The track list signals' list whose signals are the spans items play (0x8368F0)
constexpr u32 kSpanSignalList = 60000;

// An item (0x836A80; 0x18 bytes in memory).
struct Item {
    // byte10 (+0x10) value: the item plays its whole track list, not the span of one of its signals
    static constexpr u8 kWholeTrackList = 0xFF;

    u32 trlKey = 0;                           // +0x00 m_ref: a .trl, or 0 when the item has a tree
    const LyN::EdgeAnimation::AnimationTrackList* trl = nullptr;
    std::vector<Transition> transitions;      // +0x08, count +0x0C
    u16 customFlags = 0;                      // +0x0E, u16_CustomFlags (0x80: a random variation)
    u8 byte10 = 0;                            // +0x10
    u8 repeats = 1;                           // +0x11: plays before it ends (0x77CE10)
    u8 blendFrames = 0;                       // +0x12: crossfade into the next item (0x77AC20)
    u8 byte13 = 0;                            // +0x13
    f32 freqMul = 1;                          // +0x14, f32_FreqMul
    std::optional<TreeData> tree;             // +0x04

    // 0x836750: the transition to that destination, null if none.
    const Transition* transition(u16 dest) const;

    // 0x8368F0: the span of the item's track list it plays, [start, end] in seconds: all of it, or with the
    // item's byte +0x10 not 0xFF and the track list's signals (m_Flags 2), the span of that signal of the
    // list 60000 (its time, and its time plus its length). An item with a tree has no span here (its root's
    // vt+0x20 gives the end in the exe: 0 for these static items).
    struct Range {
        f32 start = 0.0f;
        f32 end = 0.0f;
    };

    Range range() const;
};

// An action (.act, tag ACT, version 60; loader 0x807260, ACT_tt_Action; docs/formats/animation.md
// 1.3): items played one after the other, each a track list or a blend tree of them, with the
// transitions into other actions. The track lists are resolved by the kit that loads the action
// (Actions/Action.h).
struct Action {
    static constexpr u8 kNoLoopItem = 0xFF;  // loopItem value: the action ends after its last item

    u8 loopItem = kNoLoopItem;  // +0x02: played again after the last item; 0xFF the action ends
    u8 byte3 = 0;         // +0x03
    u32 editorFlags = 0;  // m_editorFlags
    std::vector<Item> items;  // +0x04 count, +0x08

    // Throws core::LoadError.
    static Action load(const LyN::Resource::Resource& resource);
};

// An action kit (.ack, tag ACK, version 5; loader 0x806BA0; docs/formats/animation.md 1.2): the
// actions by number, as the reference table gives them ({.act key, 0x10000001, role = the
// action's number}), with the track lists they play.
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

// The magic box (root motion; docs/formats/animation.md 3.7): the skeleton's joint 0, MagicBox,
// sampled alone from an anim's Edge animation. Every node keeps the magic box's move of its last
// goForward at +0x50, a row-vector matrix (rows X, Y, Z, T: core::Mat4's storage): an anim the
// move from its previous sample to its new one, an item or an action its children's composed, a
// mix and a blend theirs interpolated. The arithmetic the nodes share is here, in the exe's
// operation order (built with -ffp-contract=off).
// 0x6E3AA0 -> 0x6E2C40: the joint's matrix in the animation at `time` (the single-joint evaluate,
// its quaternion normalised with rsqrt and a Newton step, its rows scaled; T the translation). [I]
// The sample's copy into the skeleton's local 0 is left out: the job's locals overwrite it.
Gear::Mat4 magicBoxSample(const LyN::EdgeAnimation::Animation& animation, const LyN::EdgeAnimation::Skeleton& skeleton,
                          f32 time, u32 joint = 0);

// 0x7818B0's arithmetic: the new sample times the previous one's rigid inverse (its 3x3 transposed,
// T' = −T through it), the product 0xB6AD40: the move expressed in the previous sample's frame.
Gear::Mat4 magicBoxDelta(const Gear::Mat4& previous, const Gear::Mat4& now);

// The item's and action's compose (0x77CE10, 0x77B310): acc's 3x3 times the child's (0x4B0D20), the
// translations summed, not rotated.
void magicBoxCompose(Gear::Mat4& acc, const Gear::Mat4& child);

}  // namespace LyN::Actions
