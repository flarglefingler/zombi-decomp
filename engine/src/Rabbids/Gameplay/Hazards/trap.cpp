#include "Rabbids/Gameplay/Hazards/trap.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {
AI_Trap::AI_Trap(const reflx::View& v, const char* name) : PickableObject(v.base(PickableObject::kClassName), name) {
    activeAtInit_ = Tuning(v, kClassName).b("m_Trap_IsActifAtInit"); // 0x101642F0
}

void AI_Trap::init() {
    PickableObject::init(); // 0x10164240
    machine_ = {}; // 0x10163DB0 deletes the old machine before rebuilding it.
    machine_.stateAdd(5, -1);
    machine_.stateAdd(6, 5, [this](f32) { idleEnter(); });
    machine_.stateAdd(7, 5, [this](f32) { armingEnter(); }, {}, [this](f32 dt) { armingUpdate(dt); });
    machine_.stateAdd(8, 5, [this](f32) { armedEnter(); }, {}, [this](f32 dt) { armedUpdate(dt); });
    machine_.stateAdd(9, 5, [this](f32) { triggeredEnter(); }, {}, [this](f32 dt) { triggeredUpdate(dt); });
    machine_.stateAdd(10, 5);
    machine_.transitionAdd(5, 6, 6);
    machine_.transitionAdd(5, 7, 8);
    machine_.transitionAdd(5, 8, 9);
    machine_.transitionAdd(5, 9, 10);
    machine_.transitionAdd(5, 10, 7);
    machine_.start();
    machine_.post(activeAtInit_ ? 8 : 6);
}

void AI_Trap::update1(f32 dt) {
    dt_ = dt; // 0x10163D20
    PickableObject::update1(dt);
    machine_.tick(dt);
}
} // namespace Rabbids
