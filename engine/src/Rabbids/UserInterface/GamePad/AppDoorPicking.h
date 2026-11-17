#pragma once

#include <vector>

#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Audio/SoundPlayers.h"

namespace Rabbids {

// PC vtable 0x1033D570, registration 0x102088F0. The PC update uses FIRe's lockpick;
// the reflected slider/picker models belong to the older 3D implementation.
class AppDoorPicking final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::AppDoorPicking";
    static constexpr u32 kClassHash = 0x7027E94A;
    explicit AppDoorPicking(const reflx::View& values);
    void reset() override;              // 0x10208730
    void update(f32 dt) override;       // 0x10208600
    std::string name() const override { return {}; }
    void activeSet(bool on) override;     // 0x10207C80
    bool ready() override;                // 0x10207870
    void closingPhase(f32 dt) override;   // 0x10207730

    // +0x234 and +0x298, the two fields Test_LockPickUnlockLevel (0x100315C0) compares with its m_levelID and m_door.
    // Nothing in the DLL writes either but the reset (-1) and the constructor (the object reference, 0): no
    // lock ever gives the application a level or a door (docs/gpe/doors.md 11.6)
    i32 unlockLevel() const { return unlockLevel_; }
    OBJ* lockTarget() const { return lockTarget_; }

    size_t pin() const { return pin_; }
    f32 goal() const { return pin_ < goals_.size() ? goals_[pin_].centre : 0; }
    f32 angle() const { return angle_; }
    f32 tolerance() const { return pin_ < goals_.size() ? goals_[pin_].high - goals_[pin_].centre : 0; }
    f32 blend() const { return pointerBlend_; }

private:
    // One pin of a template (the reflected m_sequences)
    struct Sequence {
        f32 amplitude = 0;  // m_resultAmplitude: half the width of the pin's arc
        f32 maximumSpeed = 0;  // m_resultMaximumSpeed
        f32 strength = 0;  // m_feedbackStrength
        f32 fixedGoal = 0;  // m_fixedGoalValue
        i32 feedback = 0;  // m_feedbackType
        bool fixed = false;  // m_isFixedGoal
    };

    // The arc of a pin in the lock's current game: its centre and its two ends
    struct Goal {
        f32 centre, low, high;
    };

    void display(bool on);  // 0x10207630 / 0x10207730
    void displayUpdate();  // 0x10209350
    void inputUpdate(f32 dt);  // 0x10207F80
    void pinUpdate(f32 dt);  // 0x102091C0
    void feedback(f32 amount);  // 0x10207B00
    void restoreDisplay();
    void sound(i32 item);

    std::vector<std::vector<Sequence>> templates_;  // +0xD8
    u32 backgroundKey_ = 0;  // +0x130
    bool displayReticule_ = false;  // +0xEB
    std::vector<Goal> goals_;  // +0x1D0
    f32 pointerBlend_ = 0;  // 0 the stick's angle, 1 the pointer's
    f32 pointerAngle_ = 0;
    f32 stickAngle_ = 0;
    f32 angle_ = 0;  // the pick's angle, -pi/2 .. pi/2
    bool moving_ = false;  // +0x1F8
    size_t pin_ = 0;  // +0x200
    i32 unlockLevel_ = 0;  // +0x234: zero from the allocator, -1 from the first reset
    OBJ* lockTarget_ = nullptr;  // +0x298: cleared by the constructor, released by the destructor

    // 0x704520 zeroes the entire AI instance before 0x10206F70 constructs it.
    // The PC update reads +0x224 without changing that initial zero.
    f32 speed_ = 0;  // +0x224
    f32 holdTime_ = 0;  // +0x22C: the seconds the pick has been held inside the pin's arc
    f32 shake_ = 0;  // +0x230: the picture's shake, 1 while held inside the arc
    SoundKitPlayer sounds_;
    SoundInstanceList feedbackSound_;
    u32 savedPlayers_ = 0;  // +0x308
    bool success_ = false;
    bool feedbackPlaying_ = false;
};

}  // namespace Rabbids
