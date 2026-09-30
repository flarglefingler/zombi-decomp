#pragma once

#include "act/node.h"
#include "anim/track_list.h"

// The anim node (type 4, 0x130 bytes, vtable 0xCA7348, constructor 0x7815F0): one track list
// played by an anim::Player from the start of its range to its end. It never loops by itself;
// what's left past the end goes back to its father (docs/formats/animation.md 3.2).
namespace act {

class NodeAnim final : public Node {
public:
    explicit NodeAnim(Tree* tree) : Node(tree, kAnim) {}

    // 0x782640: the track list, and the range (a start below 0 is 0, an end below 0 the duration),
    // from its start.
    void trackListSet(const anim::TrackList* trackList, f32 rangeStart, f32 rangeEnd);

    void reset() override;                                // 0x782500
    f32 time() const override;                            // 0x781F20: the time past the range's start
    f32 totalPlayTime() override;                         // 0x781F70: the range over the speed
    void setRatio(f32 ratio) override;                    // 0x7828D0
    f32 goForward(f32 dt, u32 flags) override;            // 0x781FE0
    f32 goForwardRatio(f32 dRatio, u32 flags) override;   // 0x7821E0
    u16 generateEdgeTree() override;                      // 0x781D20

    const anim::TrackList* trl = nullptr;  // +0xA0
    f32 playTime = 0;                      // +0xB8: the player's time (s)
    f32 start = -1, end = -1;              // +0x110, +0x114: the range
    f32 speed = 1;                         // +0x118
    f32 averageSpeed = 0;                  // +0x11C: the track list's m_speed
    bool resync = false;                   // +0xC4: the player's signals restart (not mirrored)

private:
    f32 length() const;   // 0x781EA0: the range's length
    // 0x6E3940: the player's time forward by d, clamped to the duration (the signals it crosses
    // aren't collected); returns what's past the end.
    f32 advance(f32 d);
};

}  // namespace act
