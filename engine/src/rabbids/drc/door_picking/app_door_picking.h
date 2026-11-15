#pragma once

#include <vector>

#include "rabbids/drc/drc_application.h"
#include "rabbids/sound/sound_kit_player.h"

namespace rabbids {

// PC vtable 0x1033D570, registration 0x102088F0. The PC update uses FIRe's lockpick;
// the reflected slider/picker models belong to the older 3D implementation.
class AppDoorPicking final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::AppDoorPicking";
    static constexpr u32 kClassHash = 0x7027E94A;
    explicit AppDoorPicking(const reflx::View& values);
    void zd_Reset() override;              // 0x10208730
    void zd_Update(f32 dt) override;       // 0x10208600
    std::string name() const override { return {}; }
    void activeSet(bool on) override;     // 0x10207C80
    bool ready() override;                // 0x10207870
    void closingPhase(f32 dt) override;   // 0x10207730

    // +0x234 and +0x298, the two fields Test_LockPickUnlockLevel (0x100315C0) compares with its m_levelID and m_door.
    // Nothing in the DLL writes either but the reset (-1) and the constructor (the object reference, 0): no
    // lock ever gives the application a level or a door (docs/gpe/doors.md 11.6)
    i32 unlockLevel() const { return unlockLevel_; }
    zd_OBJ* lockTarget() const { return lockTarget_; }

    size_t zd_Pin() const { return pin_; }
    f32 zd_Goal() const { return pin_ < goals_.size() ? goals_[pin_].centre : 0; }
    f32 zd_Angle() const { return angle_; }
    f32 zd_Tolerance() const { return pin_ < goals_.size() ? goals_[pin_].high - goals_[pin_].centre : 0; }
    f32 zd_Blend() const { return pointerBlend_; }

private:
    struct Sequence {
        f32 amplitude = 0, maximumSpeed = 0, strength = 0, fixedGoal = 0;
        i32 feedback = 0;
        bool fixed = false;
    };
    struct Goal { f32 centre, low, high; };
    void display(bool on);                 // 0x10207630 / 0x10207730
    void displayUpdate();                 // 0x10209350
    void inputUpdate(f32 dt);              // 0x10207F80
    void pinUpdate(f32 dt);                // 0x102091C0
    void feedback(f32 amount);             // 0x10207B00
    void restoreDisplay();
    void sound(i32 item);

    std::vector<std::vector<Sequence>> templates_;  // +0xD8
    u32 backgroundKey_ = 0;                        // +0x130
    bool displayReticule_ = false;                // +0xEB
    std::vector<Goal> goals_;                      // +0x1D0
    f32 pointerBlend_ = 0, pointerAngle_ = 0, stickAngle_ = 0, angle_ = 0;
    bool moving_ = false;                          // +0x1F8
    size_t pin_ = 0;                              // +0x200
    i32 unlockLevel_ = 0;                          // +0x234: zero from the allocator, -1 from the first reset
    zd_OBJ* lockTarget_ = nullptr;                 // +0x298: cleared by the constructor, released by the destructor
    // 0x704520 zeroes the entire AI instance before 0x10206F70 constructs it.
    // The PC update reads +0x224 without changing that initial zero.
    f32 speed_ = 0, holdTime_ = 0, shake_ = 0;      // +0x224, +0x22C, +0x230
    zd_SoundKitPlayer sounds_;
    zd_SoundInstanceList feedbackSound_;
    u32 savedPlayers_ = 0;                         // +0x308
    bool success_ = false, feedbackPlaying_ = false;
};

}  // namespace rabbids
