#pragma once

#include <optional>
#include <utility>
#include <vector>

#include "EdgeAnimation/track_list.h"
#include "Resource/ResourceContainer.h"

// An action (.act, tag ACT, version 60; loader 0x807260, ACT_tt_Action; docs/formats/animation.md
// 1.3): items played one after the other, each a track list or a blend tree of them, with the
// transitions into other actions. The track lists are resolved by the kit that loads the action
// (Actions/ActionKit.h).
namespace LyN::Actions {

// A transition (6 bytes, 0x857BC0).
struct Transition {
    u16 destAction = 0xFFFF;   // u16_DestAction: 0xFFFF any, 0xFFFE the fallback
    u16 transAction = 0xFFFF;  // u16_TransAction: an action played first, 0xFFFF none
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

struct Action {
    u8 loopItem = 0xFF;   // +0x02: played again after the last item; 0xFF the action ends
    u8 byte3 = 0;         // +0x03
    u32 editorFlags = 0;  // m_editorFlags
    std::vector<Item> items;  // +0x04 count, +0x08

    // Throws core::LoadError.
    static Action load(const LyN::Resource::Resource& resource);
};

}  // namespace LyN::Actions
