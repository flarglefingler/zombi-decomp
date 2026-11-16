#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "Gear/Core/Types.h"
#include "Motion/contact_report.h"

// An entity's contact analysis and its sounds (the entity's +0x18 .. +0x168; docs/formats/motion.md
// 4.7): the averaged velocity of its listed bodies, whether they touch something (with a
// persistence), move (with a hysteresis) or hit (a jump of the average above a threshold), as
// state bits the gamecode reads (entity vt+0x7C); the impact and slide sounds they play.
namespace LyN::Motion {

class PhysicsEntity;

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

}  // namespace LyN::Motion
