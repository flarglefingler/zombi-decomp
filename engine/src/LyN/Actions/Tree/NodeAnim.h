#pragma once

#include <map>
#include <memory>
#include <utility>

#include "Actions/Tree/Node.h"
#include "EdgeAnimation/AnimationTrackList.h"

namespace LyN::Actions {
class CurSignals;
struct CurSignal;
}  // namespace LyN::Actions

// The anim node (type 4, 0x130 bytes, vtable 0xCA7348, constructor 0x7815F0): one track list
// played by an anim::Player from the start of its range to its end. It never loops by itself;
// what's left past the end goes back to its father (docs/formats/animation.md 3.2). As it goes
// forward the player gathers the track list's signals it crosses into its tree's signal lists
// (Actions/ActionSignals.h; 3.6).
namespace LyN::Actions {

class NodeAnim final : public Node {
public:
    explicit NodeAnim(Tree* tree) : Node(tree, kAnim) {}

    // No action: the 16-bit action number an anim holds before a visitor gives it one (+0x120), the
    // same value a crossed signal starts with (CurSignal::invokingAction)
    static constexpr u16 kNoAction = 0xFFFF;

    // 0x781740: the track list let go (0x782640 with none), which cuts the signals it still holds
    ~NodeAnim() override;

    // 0x782640: the track list, and the range (a start below 0 is 0, an end below 0 the duration),
    // from its start. The player's signal map is deleted (0x796FC0); the node takes its tree's
    // signal lists (+0xB0 = tree +0x84).
    void trackListSet(const LyN::EdgeAnimation::AnimationTrackList* trackList, f32 rangeStart, f32 rangeEnd);

    void reset() override;                                // 0x782500
    f32 time() const override;                            // 0x781F20: the time past the range's start
    f32 totalPlayTime() override;                         // 0x781F70: the range over the speed
    void setRatio(f32 newRatio) override;                 // 0x7828D0
    f32 goForward(f32 dt, u32 goFlags) override;          // 0x781FE0
    f32 goForwardRatio(f32 dRatio, u32 goFlags) override; // 0x7821E0
    u16 generateEdgeTree() override;                      // 0x781D20

    // 0x785F40 -> 0x782820: only the magic box: marked visited the first time (or with a share of
    // 0); after that, with a share, the previous sample taken again at the current time
    void weightsVisit() override;
    void actionVisit(u16 action) override { invokingAction = action; }  // 0x836720

    const LyN::EdgeAnimation::AnimationTrackList* trl = nullptr;  // +0xA0
    f32 playTime = 0;                      // +0xB8: the player's time (s)
    f32 start = -1, end = -1;              // +0x110, +0x114: the range
    f32 speed = 1;                         // +0x118
    f32 averageSpeed = 0;                  // +0x11C: the track list's m_speed
    u16 invokingAction = kNoAction;        // +0x120: the action it plays for (0x77BB10's visitor)

    // The magic box (Actions/Action.h): +0xC4 the previous sample is to be taken again at the
    // current time before the next advance (set by a reset, a setRatio, a new track list); +0xC5
    // visited once; +0xD0 the previous sample (identity from the constructor)
    bool resync = false;
    bool visited = false;
    Gear::Mat4 prevMb;

private:
    // 0x6E3AA0 on the tree's skeleton: the magic box at the player's current time (identity without
    // an animation or a skeleton)
    Gear::Mat4 magicBoxSampleNow() const;

    // 0x7818B0: this goForward's move (+0x50) from the previous sample to the new one, which becomes
    // the previous
    void magicBoxMove();
    f32 length() const;   // 0x781EA0: the range's length

    // 0x6E3940: the player's time forward by delta, clamped to the duration, and the signals crossed
    // on the way gathered (0x6E3840); returns what's past the end.
    f32 advance(f32 delta);

    // 0x7829B0: what the signals it crosses carry (the player's +0xC..+0x14): the node's share of
    // the pose, its action, its handle.
    void signalsCarry();

    // 0x776E50: the signals of one list crossed between the times.
    void signalsCross(const LyN::EdgeAnimation::SignalList& list, f32 fromTime, f32 toTime);

    // 0x776D00: every signal the map holds is cut (flags 6, no anim) and the map emptied.
    void signalsCut();

    // 0x797040: the map cut and deleted.
    void signalMapDelete();

    // The player's signal state (+0xA4 + 0x10): the signals it's inside of, by (list id, index),
    // made by 0x796F90 (null until then) on its tree's lists (+0xB0).
    CurSignals* signalOwner_ = nullptr;
    std::unique_ptr<std::map<std::pair<u32, u32>, CurSignal*>> signalMap_;
    f32 carryWeight_ = 1;         // player +0xC
    u16 carryAction_ = kNoAction;  // player +0x10
    u32 carryHandle_ = 0;         // player +0x14
};

}  // namespace LyN::Actions
