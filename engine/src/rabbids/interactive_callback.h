#pragma once

#include <functional>

#include "rabbids/interactive_template.h"
#include "rabbids/string_struct.h"

// rabbids::InteractiveCallback (hash 0x4E7CAE20, size 0x270, registration 0x1015E4D0,
// constructor 0x1015D4B0, vtable 0x1032B188): a general interactive template whose point,
// direction, ranges, angles, zone, button and text are data (its reflected fields), and whose
// owner hooks delegates on its use. Ladders embed two (their bottom and top), doors one
// (docs/gpe/doors.md). What the classes here use is mirrored: the point and direction each frame
// (0x1015D790), the slots, the prompt (0x1015DB70), the activation delegate (+0x198).
// docs/player.md, Vault and ladders.
namespace rabbids {

class InteractiveCallback final : public InteractiveTemplate {
public:
    static constexpr const char* kClassName = "rabbids::InteractiveCallback";

    // From the struct the owner embeds it as (an instance's values over its class defaults).
    explicit InteractiveCallback(const reflx::View& values);

    // 0x1015E270: the owner's object and AI modifier. (The object's initial matrix and position,
    // +0x1DC / +0x20C from OBJ_SightInitGet / OBJ_BankingInitGet / OBJ_PosInitGet, which only a
    // callback with m_InteractivePositionUpdate 0 reads, aren't kept: every shipped ladder's has 1.)
    void objectSet(zd_OBJ* o, zd_MDF* m) {
        object = o;
        modifier = m;
    }
    // vt+0x10 (0x1015E440): the base's reset, the displays off (+0x158), the saved animation −1
    // (+0x24C, vt+0xFC), the base position the object's (+0x228), the timer −1 (+0x254), the
    // point's height m_PositionGlobal.z + m_Position.z (+0x1D8)
    void zd_Reset() override;
    // vt+0x48 (0x1015D790): the base's update (the registration, the input), then the point (+0x234)
    // and the direction (+0x240). (The timer +0x254, which nothing here sets, isn't mirrored.)
    void update(f32 dt);

    // What the owner sets (the ladder's reset, 0x10175410)
    void baseSet(core::Vec3 position, core::Vec3 direction) {
        basePosition_ = position;    // +0x228
        baseDirection_ = direction;  // +0x21C
    }
    void pointHeightSet(f32 h) { pointHeight_ = h; }        // +0x1D8
    void reachPositionSet(bool on) { reachPosition_ = on; }  // +0xE0
    void enable(bool on) { enabledSet(on); }                 // +0xA1
    // +0x198: the activation delegate (vt+0xC8 calls it after the base's)
    void activationSet(std::function<void()> f) { activation_ = std::move(f); }

    // --- the slots ---
    void promptShow(bool show) override;                                    // +0x58 (0x1015DB70)
    // +0x5C (0x1015DD70): the additional button's display (none: m_AdditionalButton −1)
    f32 pointHeight() const override { return pointHeight_; }                // +0x60 (0x100F65A0)
    f32 approachSpeedRatio() const override { return speedAtPosition_; }     // +0x64 (0x100F6680)
    f32 holdTime() const override { return duration_; }                      // +0x68 (0x10179B10)
    const core::Vec3& direction() const override { return direction_; }      // +0x6C (0x100F65F0)
    const core::Vec3& point() const override { return position_; }           // +0x70 (0x100F65E0)
    bool aimBox(core::Vec3* lo, core::Vec3* hi) const override;              // +0x74 (0x1015E0B0)
    f32 range() const override { return range_; }                            // +0x7C (0x100F66A0)
    f32 angle() const override { return angle_; }                            // +0x80 (0x100F6540)
    f32 allowedAngle() const override { return allowedAngle_; }              // +0x84 (0x100F6520)
    bool useAtOnce() const override { return force_; }                       // +0x8C (0x100F6590)
    i32 pressMode() const override { return press_; }                        // +0x94 (0x100F6690)
    i32 primaryAction() const override { return actionOf(button_); }         // +0x98 (0x1015E080)
    i32 secondaryAction() const override { return actionOf(additionalButton_); }  // +0x9C (0x1015E050)
    bool reachPosition() const { return reachPosition_; }                    // +0xA0 (0x100F69A0)
    i32 genericAction() const override { return animToPlay_; }               // +0xB0 (0x100F6670)
    // +0xC0 (0x1015DB00): the base's, and the delegate +0x168's (none here)
    // +0xC4 (0x1015E300): the pre-use delegate (+0x188, none), the base's start, the animation kept
    void startUse(zd_Player* player) override;
    // +0xC8 (0x1015E380): the base's lock, then the activation delegate
    void use(zd_Player* player) override;
    bool lineOfSight() const override { return checkCollision_; }            // +0xEC (0x100F5A40)

private:
    // 0x1015E080: m_Button 0 is INTERACTPRIMARY (10, E), 1 action 8, 3 action 0x16, the others none
    static i32 actionOf(i32 button) { return button == 0 ? 10 : button == 1 ? 8 : button == 3 ? 0x16 : -1; }

    i32 button_ = 0;                // +0xD0 m_Button
    i32 additionalButton_ = -1;     // +0xD4 m_AdditionalButton
    i32 press_ = 0;                 // +0xD8 m_Press
    f32 duration_ = 0;              // +0xDC m_InteractionDuration
    bool reachPosition_ = false;    // +0xE0 m_Reach_Position (the ladder's top: "unfolded")
    f32 speedAtPosition_ = 0;       // +0xF0 m_SpeedAtInteractionPosition
    f32 allowedAngle_ = 0;          // +0xF8 m_AllowedAngle
    f32 range_ = 0;                 // +0xFC m_Range
    f32 angle_ = 0;                 // +0x100 m_Angle
    f32 directionDeg_ = 0;          // +0x104 m_Direction (deg about Z)
    core::Vec3 localPosition_;      // +0x108 m_Position (object space)
    core::Vec3 globalPosition_;     // +0x114 m_PositionGlobal
    core::Vec3 zone_[2];            // +0x120 m_ZoneInteraction
    bool checkCollision_ = true;    // +0x139 m_CheckCollisionToInteract
    bool positionUpdate_ = true;    // +0x13A m_InteractivePositionUpdate
    bool force_ = false;            // +0x13B m_ForceInteraction
    StringStruct text_;             // +0x13C m_Text
    i32 animToPlay_ = 0;            // +0x150 m_AnimToPlay
    bool displayed_ = false;        // +0x158: the prompt shown
    f32 pointHeight_ = 0;           // +0x1D8
    core::Vec3 baseDirection_;      // +0x21C
    core::Vec3 basePosition_;       // +0x228
    core::Vec3 position_;           // +0x234
    core::Vec3 direction_;          // +0x240
    i32 animSaved_ = -1;            // +0x24C
    std::function<void()> activation_;  // +0x198
};

}  // namespace rabbids
