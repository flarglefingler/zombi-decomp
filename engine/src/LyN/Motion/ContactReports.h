#pragma once

#include <vector>

#include "Abi/Physics.h"
#include "Gear/Math/Math.h"
#include "Gear/Types.h"
#include "Abi/Handles.h"

// ContactReports (header): OverlapReport, ContactAnalysis.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   contact_report.h                   (no class of its own)
//   overlap_report.h                   OverlapReport
//   contact_analysis.h               ContactAnalysis
//   sound_play.h                           (no class of its own)

namespace LyN::Motion {

class PhysicsBody;
class PhysicsEntity;
class Modifier;

}  // namespace LyN::Motion

// A body's contact report (0x7C bytes, vtable 0xCA2274, filled by 0x7A0990 from the library's
// contact, MotionLibrary/Body.h; docs/formats/motion.md 4.7): its entity and body (+4, +8), shape
// (+0xC), its point in its body and in the world (+0x14, +0x20); the other body's the same (+0x38 ..
// +0x54); the normal from the body toward the other (+0x6C) and the separation (+0x78). The post
// frame makes one per other body a body touched (0x7995B0), which the effectors' contact triggers
// count and contact analysis reads.
namespace LyN::MotionLibrary {
struct BodyContact;
}

namespace LyN::Motion {

class PhysicsBody;

struct ContactReport final : public physics::Contact {
    PhysicsBody* body = nullptr;   // +8 (its entity +4)
    PhysicsBody* other = nullptr;  // +0x3C (+0x38)
    u16 shape = 0, otherShape = 0;  // +0xC, +0x40: the shapes' indices
    Gear::Vec3 local, point;             // +0x14, +0x20
    Gear::Vec3 otherLocal, otherPoint;   // +0x48, +0x54
    Gear::Vec3 normal;                   // +0x6C
    f32 separation = 0;                  // +0x78

    // 0x7A0990
    static ContactReport from(const LyN::MotionLibrary::BodyContact& c);

    // vt+0x20 (0x7A06D0 -> 0x647B30): the surface's sound id (a value of the Material switch): a ray
    // of `length` through the other body's point along the normal, from length/2 before it, through
    // the physics interface (world 0, the mask, one hit, context 0 run at once; docs/formats/
    // physics.md); 0 without a hit
    u32 surface(f32 length, u32 mask) const;

    // vt+0x28 (0x7A0890): the other body's (+0x3C) entity's (vt+4) owner (vt+4, 0x72DE60: its MTN
    // modifier), whose object the gamecode's reference (0x1000B810) resolves to. [I] The
    // reference's step through the modifier (its vt+0x14) isn't followed: the modifier's object
    // is what every reader takes it as (OBJ_MDFGet, OBJ_MdfByRankGet: the spitter's projectile,
    // 0x10049E70)
    OBJ* otherObjectGet() const override;
};

}  // namespace LyN::Motion

namespace LyN::Motion {

// A body's overlap report (0x10 bytes, vtable 0xCA8220, made by 0x798FE0 and 0x846EC0 from the
// library's entry, MotionLibrary/Body.h; docs/formats/motion.md 4.8): the overlap's state (+4: 0
// the bodies began to overlap, 1 they still do, 2 they've parted; 3 the zone's body was
// deactivated, 0x799F00), its body and the other (+8, +0xC: the library bodies' wrappers, 0xA78BE0).
// The post-frame remakes a zone's reports (0x799780), which the repulsive zones read (0x79D7D0).
struct OverlapReport {
    u32 state = u32(-1);
    PhysicsBody* body = nullptr;
    PhysicsBody* other = nullptr;
};

// An entity's contact analysis and its sounds (the entity's +0x18 .. +0x168; docs/formats/motion.md
// 4.7): the averaged velocity of its listed bodies, whether they touch something (with a
// persistence), move (with a hysteresis) or hit (a jump of the average above a threshold), as
// state bits the gamecode reads (entity vt+0x7C); the impact and slide sounds they play.
struct ContactAnalysis {
    bool on = false;                 // +0x18: m_contactAnalyze
    std::vector<u32> bodies;         // +0x1C: the analysed bodies' indices
    Gear::Vec3 previous, current;    // +0x2C, +0x38: the averaged velocity
    f32 impactThreshold = 1.0f;      // +0x44
    f32 movementThreshold = 0.3f;    // +0x48
    f32 hysteresis = 0.2f;           // +0x4C
    bool moving = false;             // +0x50
    f32 persistence = 0.5f;          // +0x54
    ContactReport held;              // +0x58: the contact kept while the persistence lasts
    f32 persistenceTimer = 0;        // +0xD4

    // +0xD8: 1 / 2 no contact (was none / was one), 4 / 8 a contact (new / kept), 0x10 / 0x20 not
    // moving (was not / was), 0x40 / 0x80 moving (new / kept), 0x100 an impact
    u32 state = 0x22;
    ContactReport found;             // +0xDC: this frame's (entity vt+0x80)
    bool sounds = false;             // +0x15C: m_soundsOnContacts
    bool impactStopsOthers = false;  // +0x15D
    i32 sound[2] = {0, 0};           // +0x160, +0x164: the impact's and the slide's instances

    // 0x72F470 (post-frame, list +0x2C)
    void analyze(PhysicsEntity& entity, f32 dt);

    // 0x72FCF0 (post-frame, list +0x3C)
    void playSounds(PhysicsEntity& entity);
};

// MOTION's sound play (0x72ED60; docs/formats/motion.md 4.7, 4.8): what the contact sounds
// (0x72FCF0) and the floating zones' falls into water (0x79BB30) play through SLib's interface
// (DAT_00DF81FC).
// 0x72ED60(&out, sound, surface, object, modifier): with a sound, the switch variable of a
// multi-player (SLib vt+0x38) set to `surface` for the modifier (vt+0x4C), played with the flags
// 3 (0x72C2F0) for the modifier (vt+0x64) and made to follow `object` (vt+0x90(…, 1, 1, 0xFF));
// the instance, 0 without a sound or SLib
i32 soundPlay(const SLibSound* sound, u32 surface, OBJ* object, Modifier& modifier);

}  // namespace LyN::Motion
