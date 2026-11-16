#pragma once

#include "Rabbids/Gameplay/Props/pickable_object.h"
#include "Rabbids/Library/state_machine.h"

namespace rabbids {
// AI_Trap, registrar 0x101642F0, hash 0x298AB3FB. Its state ids/events are 0x10163DB0's.
class AI_Trap : public PickableObject {
public:
    static constexpr const char* kClassName = "rabbids::AI_Trap";
    explicit AI_Trap(const reflx::View& v) : AI_Trap(v, kClassName) {}
    void init() override;
    void update1(f32 dt) override;
    void activate() { machine_.post(8); } // vt+0x134, 0x10163D90 (argument unused)
    void deactivate() { machine_.post(7); } // vt+0x138, 0x10163DA0
    i32 trapState() const { return machine_.leaf(); }

protected:
    AI_Trap(const reflx::View& v, const char* className);
    virtual void idleEnter() {}
    virtual void armingEnter() {}
    virtual void armingUpdate(f32) {}
    virtual void armedEnter() {}
    virtual void armedUpdate(f32) {}
    virtual void triggeredEnter() {}
    virtual void triggeredUpdate(f32) {}
    bool activeAtInit_ = false; // +0x648
    StateMachine machine_; // +0x64C
    f32 dt_ = 0; // +0x650
};
} // namespace rabbids
