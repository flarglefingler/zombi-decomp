#pragma once

#include <vector>

#include "Abi/Physics.h"
#include "Gear/Math/Math.h"
#include "Gear/Types.h"
#include "Abi/Handles.h"

// A body's contact and overlap reports, an entity's contact analysis, and the sound play they share.
//   ContactReport    a body's contact with another, filled from the library's contact (0x7A0990); the effectors'
//                    contact triggers count them and contact analysis reads them.
//   OverlapReport    a zone body's overlap with another body (0x798FE0, 0x846EC0).
//   ContactAnalysis  the entity's averaged velocity, touch / move / hit state bits (0x72F470) and the impact and
//                    slide sounds they play (0x72FCF0).
//   soundPlay        MOTION's sound play (0x72ED60) through SLib's interface.
// Was: contact_report.h (ContactReport), overlap_report.h (OverlapReport), contact_analysis.h (ContactAnalysis,
// contact analysis and sounds), sound_play.h (the MOTION sound-play helper).
// Docs: docs/formats/motion.md 4.7 (contact reports, analysis, sounds), 4.8 (overlap reports, the sound play).

namespace LyN::Motion {

class PhysicsBody;
class PhysicsEntity;
class Modifier;

}  // namespace LyN::Motion

namespace LyN::MotionLibrary {
struct BodyContact;
}

namespace LyN::Motion {

// A body's contact report (0x7C bytes, vtable 0xCA2274, filled by 0x7A0990 from the library's
// contact, MotionLibrary/Body.h; docs/formats/motion.md 4.7): its entity and body (+4, +8), shape
// (+0xC), its point in its body and in the world (+0x14, +0x20); the other body's the same (+0x38 ..
// +0x54); the normal from the body toward the other (+0x6C) and the separation (+0x78). The post
// frame makes one per other body a body touched (0x7995B0), which the effectors' contact triggers
// count and contact analysis reads.
struct ContactReport final : public physics::Contact {
    PhysicsBody* body = nullptr;   // +8 (its entity +4)
    PhysicsBody* other = nullptr;  // +0x3C (+0x38)
    u16 shape = 0;                 // +0xC: the shape's index
    u16 otherShape = 0;            // +0x40: the other shape's index
    Gear::Vec3 local;              // +0x14
    Gear::Vec3 point;              // +0x20
    Gear::Vec3 otherLocal;         // +0x48
    Gear::Vec3 otherPoint;         // +0x54
    Gear::Vec3 normal;             // +0x6C
    f32 separation = 0;            // +0x78

    // 0x7A0990
    static ContactReport from(const LyN::MotionLibrary::BodyContact& contact);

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
    // The state bits (the member `state`, +0xD8, below)
    static constexpr u32 kNoContactNew = 0x1;
    static constexpr u32 kNoContactKept = 0x2;
    static constexpr u32 kNoContactBits = kNoContactNew | kNoContactKept;
    static constexpr u32 kContactNew = 0x4;
    static constexpr u32 kContactKept = 0x8;
    static constexpr u32 kContactBits = kContactNew | kContactKept;
    static constexpr u32 kNotMovingNew = 0x10;
    static constexpr u32 kNotMovingKept = 0x20;
    static constexpr u32 kNotMovingBits = kNotMovingNew | kNotMovingKept;
    static constexpr u32 kMovingNew = 0x40;
    static constexpr u32 kMovingKept = 0x80;
    static constexpr u32 kMovingBits = kMovingNew | kMovingKept;
    static constexpr u32 kImpact = 0x100;

    // The state at the start: no contact (kept) and not moving (kept)
    static constexpr u32 kInitialState = kNoContactKept | kNotMovingKept;

    // The MTN setup's defaults (File.h: m_contactAnalyze...ImpactWhileContactThreshold, ...MovementVelocityThreshold,
    // ...MovementVelocityHysteresis, ...PersistenceDuration)
    static constexpr f32 kDefaultImpactThreshold = 1.0f;
    static constexpr f32 kDefaultMovementThreshold = 0.3f;
    static constexpr f32 kDefaultHysteresis = 0.2f;
    static constexpr f32 kDefaultPersistence = 0.5f;

    bool on = false;                                    // +0x18: m_contactAnalyze
    std::vector<u32> bodies;                            // +0x1C: the analysed bodies' indices
    Gear::Vec3 previous;                                // +0x2C: the averaged velocity
    Gear::Vec3 current;                                 // +0x38
    f32 impactThreshold = kDefaultImpactThreshold;      // +0x44
    f32 movementThreshold = kDefaultMovementThreshold;  // +0x48
    f32 hysteresis = kDefaultHysteresis;                // +0x4C
    bool moving = false;                                // +0x50
    f32 persistence = kDefaultPersistence;              // +0x54
    ContactReport held;                                 // +0x58: the contact kept while the persistence lasts
    f32 persistenceTimer = 0;                           // +0xD4

    // +0xD8: 1 / 2 no contact (was none / was one), 4 / 8 a contact (new / kept), 0x10 / 0x20 not
    // moving (was not / was), 0x40 / 0x80 moving (new / kept), 0x100 an impact
    u32 state = kInitialState;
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
