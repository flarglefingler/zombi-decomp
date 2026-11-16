#pragma once

#include "Gear/Core/Types.h"

// A .mtn effector at run time (0x7A0D70; docs/formats/motion.md 4.5): its data (Motion/MotionSetup/File.h,
// +4 .. +0x38) and its modifier (+0), its timer (+0x18). A command (0x7A0DA0) triggers it: it
// switches its modifier's bodies to its configurations at once, or when its timer runs out, or when
// one of its contact bodies touches something; pending, it's in its world's list (+0xBC), which the
// post-frame updates last to first.
namespace LyN::Motion {

class Modifier;
class MotionBody;
struct Configuration;
struct Effector;

class MtnEffector {
public:
    MtnEffector(Modifier& owner, const Effector& data) : owner_(owner), data_(data) {}
    MtnEffector(const MtnEffector&) = delete;
    MtnEffector& operator=(const MtnEffector&) = delete;

    const Effector& data() const { return data_; }
    Modifier& owner() const { return owner_; }

    // 0x7A1FC0: the world's pending effectors of its modifier cancelled (0x731560); applied now
    // without a timer or a contact trigger, or with a timer and f = 0; else pending (0x7A10F0), the
    // timer f (× the exe's random table's next value with m_applyOnTimerRandomDeadline), its contact
    // bodies flagged (the body's 0x100, its wrapper's effector-on-contact switch, 0x79B9B0)
    void trigger(f32 f);

    // 0x7A1200 (post-frame): the timer counts down by dt and fires at 0; a contact body with a
    // contact (wrapper vt+0xF4) fires and clears every contact body's flag; firing applies and
    // leaves the world's list (0x7315F0)
    void update(f32 dt);

    // 0x7A14A0: each configuration on each of its bodies (0x7A1520), then the extraction when
    // m_extractBonesAfterApply (entity vt+0x44)
    void apply();

    f32 timer = 0;  // +0x18

private:
    void contactFlagsSet(bool on);

    Modifier& owner_;      // +0
    const Effector& data_;
};

// 0x7A1630: a configuration on a body: a positive mass (vt+0x40), each damping not negative
// (vt+0x68, +0x70), a motor strength not negative (its parent joint's, 0x728F90), a move mode
// other than −1 (2 → 0 for a body without a parent body; vt+0x148), the collision group when it
// changes it (vt+0x88(group, 1)), then a pose blend (0x73F4B0) or a motor evolution (0x73F570) at
// 1/|duration| per second
void applyConfiguration(const Configuration& c, MotionBody& body);

}  // namespace LyN::Motion
