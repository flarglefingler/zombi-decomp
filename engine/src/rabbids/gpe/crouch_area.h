#pragma once

#include "rabbids/gpe/interactive_template.h"
#include "rabbids/string_struct.h"

// rabbids::CrouchArea (hash 0xC10E7A42, size 0x148, registration 0x10179DC0, constructor
// 0x10179750, vtable 0x10333E68; PFB_GPE_CrouchArea*.obj): where the player crouches, with E. Its
// point is an anchor 0.9 m above its object, approached from behind its object's Y axis; its use
// starts the actor's interaction behaviour 0x34, which marks the actor in the area, and the crouch
// follows (CrouchIn 0x45, Crouched 0x46). Its zone with ID 0 is the crouch volume, the one with ID
// 0xF limits the interaction to it (m_InteractionOnlyInZDE). docs/player.md, Crouch.
namespace rabbids {

class CrouchArea final : public InteractiveTemplate {
public:
    static constexpr const char* kClassName = "rabbids::CrouchArea";

    explicit CrouchArea(const reflx::View& values);

    // vt+0x10 (0x10179BB0): the base's reset, then the type (2), enabled, the area's frame from its
    // object (X and Y turned by π about Z) and its anchor, and its zones
    void zd_Reset() override;

    void promptShow(bool show) override;                                  // +0x58 (0x101799D0)
    f32 pointHeight() const override { return 0.9f; }                     // +0x60 (0x10179B20)
    f32 approachSpeedRatio() const override { return -1.0f; }             // +0x64 (0x100F6530)
    const core::Vec3& direction() const override { return frameY_; }      // +0x6C (0x10179B40): Y'
    const core::Vec3& point() const override { return anchor_; }          // +0x70 (0x10179B30)
    f32 range() const override { return range_; }                         // +0x7C (0x1017B870)
    f32 angle() const override { return angle_; }                         // +0x80 (0x10179B10)
    f32 allowedAngle() const override { return allowedAngle_; }           // +0x84 (0x1017B810)
    f32 allowedVerticalAngle() const override { return allowedVerticalAngle_; }  // +0x88 (0x10179B00)
    bool useAtOnce() const override { return false; }                     // +0x8C
    i32 pressMode() const override { return 0; }                          // +0x94
    i32 primaryAction() const override { return 10; }                     // +0x98 (0x1017B820): INTERACTPRIMARY, E
    i32 secondaryAction() const override { return -1; }                   // +0x9C

    // +0xC0 (0x10179910): the base's, and not in a crouch area already, and (m_InteractionOnlyInZDE)
    // the actor's position in the zone 0xF
    bool canInteract(zd_Player* player) override;

    // +0xC8 (0x10179B50): the base's lock, then the actor in the area (0x100DD6C0)
    void use(zd_Player* player) override;

    bool noZombieGrab() const { return noZombieGrab_; }

    // +0x140: the crouch volume (the zone with ID 0), which Crouched finds the player's area by
    zd_MDF* crouchZone() const { return zone0_; }

private:
    f32 allowedAngle_ = 0;          // +0xD0 m_AllowedAngle (deg)
    f32 allowedVerticalAngle_ = 0;  // +0xD4 m_AllowedVerticalAngle (deg)
    f32 range_ = 0;                 // +0xD8 m_Range
    f32 angle_ = 0;                 // +0xDC m_Angle (deg, the full cone)
    bool onlyInZde_ = false;        // +0xE0 m_InteractionOnlyInZDE
    StringStruct text_;             // +0xE4 m_Text
    bool noZombieGrab_ = false;     // +0xF8 m_NoZombieGrab
    core::Vec3 frameX_, frameY_, frameZ_;  // +0xFC, +0x10C, +0x11C: the area's frame
    core::Vec3 anchor_;             // +0x12C
    zd_MDF* zoneF_ = nullptr;       // +0x13C: the zone with ID 0xF
    zd_MDF* zone0_ = nullptr;       // +0x140: the zone with ID 0
};

}  // namespace rabbids
