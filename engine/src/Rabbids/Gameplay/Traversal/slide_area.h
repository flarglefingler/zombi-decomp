#pragma once

#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/UserInterface/StringStruct.h"

// rabbids::SlideArea (hash 0xAE0C2B0A, size 0x150, registration 0x1017C0F0, constructor
// 0x1017B4A0, vtable 0x10334148; PFB_GPE_SlideArea*.obj, 31 in the game): where the player slides
// under something with E. Its frame follows the player (0x1017B8B0): the approach axis is its
// object's horizontal sight, turned toward the player's side, the point 0.25 m out from the object
// along it, at the nearest place across its width, at about the player's eye height; within 1 m
// the cone and the allowed angle widen as the player faces it. Its use starts the actor's
// behaviour 0x49: the walk to 1 m before it, then the generic action 0x100000A (349
// Interaction_SlideUnder), whose magic box moves the player under. docs/player.md, Slide under.
namespace Rabbids {

class SlideArea final : public InteractiveTemplate {
public:
    static constexpr const char* kClassName = "rabbids::SlideArea";

    explicit SlideArea(const reflx::View& values);

    // vt+0x10 (0x1017BF10): the base's reset, then the type (3), enabled, the frame from the object
    // (X and Y turned by π about Z, T raised by 0.6·Z), the angles kept, the zone 0xF
    void reset() override;

    void promptShow(bool show) override;                                  // +0x58 (0x1017B6E0)
    f32 pointHeight() const override { return 0.6f; }                     // +0x60 (0x1017B830)
    f32 approachSpeedRatio() const override { return -1.0f; }             // +0x64 (0x100F6530)
    const Gear::Vec3& direction() const override { return frameY_; }      // +0x6C (0x1017B850): +0x110
    const Gear::Vec3& point() const override { return frameT_; }          // +0x70 (0x1017B840): +0x130
    f32 range() const override { return m_Range; }                         // +0x7C (0x1017B870)
    f32 angle() const override { return angle_; }                         // +0x80 (0x10179B10)
    f32 allowedAngle() const override { return allowedAngle_; }           // +0x84 (0x1017B810)
    f32 allowedVerticalAngle() const override { return m_AllowedVerticalAngle; }  // +0x88 (0x10179B00)
    bool useAtOnce() const override { return false; }                     // +0x8C
    i32 pressMode() const override { return 0; }                          // +0x94
    i32 primaryAction() const override { return 10; }                     // +0x98 (0x1017B820): E
    i32 secondaryAction() const override { return -1; }                   // +0x9C
    i32 genericAction() const override { return 0x100000A; }              // +0xB0 (0x1017B860)

    // +0xBC (0x1017B880): the player kept (+0xFC), the base's refresh, the frame for that player
    void refresh(Player* player) override;

    // +0xC0 (0x1017B590): the base's; then, unless m_InteractionOnlyInZDE with a zone 0xF (the
    // actor's position in it), the first-person puppet within m_InteractionWidth + 0.1 of the
    // object across its frame
    bool canInteract(Player* player) override;

private:
    void frame();  // 0x1017B8B0

    f32 allowedAngle_ = 0;          // +0xD0 m_AllowedAngle (deg; widened near, 0x1017B8B0)
    f32 m_AllowedVerticalAngle = 0;  // +0xD4 m_AllowedVerticalAngle
    f32 m_Range = 0;                 // +0xD8 m_Range
    f32 angle_ = 0;                 // +0xDC m_Angle (deg; widened near)
    f32 m_InteractionWidth = 0;                 // +0xE0 m_InteractionWidth
    bool m_InteractionOnlyInZDE = false;        // +0xE4 m_InteractionOnlyInZDE
    StringStruct m_Text;             // +0xE8 m_Text
    Player* player_ = nullptr;   // +0xFC
    Gear::Vec3 frameX_, frameY_, frameZ_, frameT_;  // +0x100, +0x110, +0x120, +0x130
    MDF* zoneF_ = nullptr;       // +0x140: the zone with ID 0xF
    f32 allowedAngleInit_ = 0;      // +0x144: m_AllowedAngle as the file has it
    f32 angleInit_ = 0;             // +0x148: m_Angle as the file has it
};

}  // namespace Rabbids
