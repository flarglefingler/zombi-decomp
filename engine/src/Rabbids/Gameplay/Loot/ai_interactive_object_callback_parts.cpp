// rabbids::AI_InteractiveObjectCallback: the animated parts, the doors and drawers its open and
// close move (docs/gameplay/loot.md 5).
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Vector.h"

namespace Rabbids {

namespace {
constexpr Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8

// A part's object: its reference's (m_obj: +4 the object when +8 > 0), the world's object of it
OBJ* partObject(u32 key) { return key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr; }
}  // namespace

void AI_InteractiveObjectCallback::partsOpen() {
    // 0x10177E90
    if (partsState_ != 0) return;
    partsState_ = 1;
    for (Part& p : m_animatedParts) {
        p.progress = 0.0f;
        p.object = partObject(p.key);
        if (!p.object) continue;  // ([I] the DLL calls through a null object)
        p.initSight = p.object->sightGet();     // vt+0x2C
        p.initX = p.object->xAxisGet();         // vt+0x24
        p.initPosition = p.object->posGet();    // vt+0x18
    }
}

void AI_InteractiveObjectCallback::partsClose() {
    // 0x10177710's / 0x10177610's: the closing sound (item 1 on +0x5F8), the motion closing
    sounds_.play(partsSound_, 1, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);  // 0x10039F00
    partsState_ = 2;
    for (Part& p : m_animatedParts) p.progress = 0.0f;
}

void AI_InteractiveObjectCallback::partsUpdate(f32 dt) {
    // 0x10176DC0's end
    if (partsState_ == 0) return;
    bool moving = false;
    for (i32 i = 0; i < i32(m_animatedParts.size()); i++) {
        Part& p = m_animatedParts[size_t(i)];
        f32 ratio = p.progress / p.duration;
        if (1.0f <= ratio) {
            if (partsState_ == 2) partReset(i);  // 0x10177F70
        } else {
            if (partsState_ == 2) ratio = 1.0f - ratio;
            partSet(i, ratio);  // 0x10177250
            moving = true;
        }

        p.progress = dt + p.progress;
    }

    if (moving) return;
    const i32 state = partsState_;
    partsState_ = 0;
    open_ = state == 1;  // +0x5A8
}

void AI_InteractiveObjectCallback::partSet(i32 i, f32 ratio) {
    // 0x10177250: the value at the ratio (degrees turned into radians for the turns, 0.0055555557
    // being 1/180); the turns by 0x101792D0 (rabbids::rotateCW's computation)
    Part& p = m_animatedParts[size_t(i)];
    OBJ* o = p.object;
    if (!o) return;
    const f32 v = p.value * ratio;
    const f32 angle = v * 3.1415927f * 0.0055555557f;
    const Gear::Vec3 banking = o->bankingGet();  // vt+0x34

    switch (p.type) {
        case 0: {
            const Gear::Vec3 s = rotateCW(p.initSight, angle, p.initX);
            o->sightBankingSet(&s, &kUp);  // vt+0x30
            return;
        }
        case 1: {
            const Gear::Vec3 x = rotateCW(p.initX, angle, p.initSight);
            o->xAxisBankingSet(&x, &kUp);  // vt+0x28
            return;
        }
        case 2: {
            const Gear::Vec3 s = rotateCW(p.initSight, angle, banking);
            o->sightBankingSet(&s, &kUp);
            return;
        }
        case 3:
        case 4:
        case 5: {
            // Moved along the kept X axis, sight, or the current banking
            const Gear::Vec3 d = p.type == 3 ? p.initX : p.type == 4 ? p.initSight : banking;
            const Gear::Vec3 to{v * d.x + p.initPosition.x, v * d.y + p.initPosition.y, v * d.z + p.initPosition.z};
            o->posSet(&to);  // vt+0x1C

            return;
        }
        default:
            return;
    }
}

void AI_InteractiveObjectCallback::partReset(i32 i) {
    // 0x10177F70: types 0..2 their kept sight then X axis (vt+0x30, vt+0x28), the others their kept
    // position (vt+0x1C)
    Part& p = m_animatedParts[size_t(i)];
    OBJ* o = p.object;
    if (!o) return;
    if (u32(p.type) < 3) {
        o->sightBankingSet(&p.initSight, &kUp);
        o->xAxisBankingSet(&p.initX, &kUp);
        return;
    }

    o->posSet(&p.initPosition);
}

}  // namespace Rabbids
