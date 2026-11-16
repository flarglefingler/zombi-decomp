#pragma once

#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/UserInterface/StringStruct.h"

// rabbids::ObstacleLow (hash 0x2A14A62D, size 0x160, registration 0x1016B360, constructor
// 0x1016A7F0, vtable 0x10332C18; PFB_GPE_JumpOver*.obj): a low obstacle the player vaults (JumpOver)
// or climbs onto (ClimbOver) with E. Its frame follows the player (0x1016AD60): the approach axis is
// its object's horizontal sight (turned by m_InteractionAngleFromSight, flipped to the player's side
// when two-sided), the point the nearest one along its width, at about the player's eye height. Its
// use starts the actor's behaviour 0x4B: the walk to the stand point, then the vault's action, whose
// magic box moves the player. docs/player.md, Vault and ladders.
namespace Rabbids {

class ObstacleLow final : public InteractiveTemplate {
public:
    static constexpr const char* kClassName = "rabbids::ObstacleLow";

    explicit ObstacleLow(const reflx::View& values);

    // vt+0x10 (0x1016B2C0): the base's reset, then the type (4), the zone 0xF, the frame from the
    // object, the cone 60°, enabled
    void reset() override;

    void promptShow(bool show) override;                         // +0x58 (0x1016AB40)
    f32 pointHeight() const override;                            // +0x60 (0x1016ACD0): T.z − the object's z
    f32 approachSpeedRatio() const override { return 1.0f; }    // +0x64
    const Gear::Vec3& direction() const override { return frameY_; }  // +0x6C (0x1016AD10)
    const Gear::Vec3& point() const override { return frameT_; }      // +0x70 (0x1016AD00)
    f32 range() const override { return m_Range; }               // +0x7C (0x10179B10)
    f32 angle() const override { return cone_; }                 // +0x80 (0x1016ACC0): 60 or 160
    f32 allowedAngle() const override { return 60.0f; }          // +0x84 (0x1016ACA0)
    f32 allowedVerticalAngle() const override { return 80.0f; }  // +0x88 (0x1016ACB0)
    bool useAtOnce() const override { return false; }
    i32 pressMode() const override { return 0; }
    i32 primaryAction() const override { return 10; }            // +0x98 (0x1017B820): E
    i32 secondaryAction() const override { return -1; }
    i32 genericAction() const override { return i32(m_InteractionAnimation); }  // +0xB0 (0x1016AD20)

    // +0xBC (0x1016AD30): the user kept (+0x110), the base's refresh, the frame for that player
    void refresh(Player* player) override;

    // +0xC0 (0x1016A9D0)
    bool canInteract(Player* player) override;

    u32 animation() const { return m_InteractionAnimation; }

private:
    void frame();  // 0x1016AD60

    f32 m_InteractionAngleFromSight = 0;   // +0xD0 m_InteractionAngleFromSight (rad)
    f32 m_InteractionLength = 0;           // +0xD4 m_InteractionLength
    f32 m_InteractionWidth = 0;            // +0xD8 m_InteractionWidth
    f32 m_Range = 0;            // +0xDC m_Range
    u32 m_InteractionAnimation =
        0;        // +0xE0 m_InteractionAnimation: 0x1000004 JumpOver, 0x1000005 / 0x100001D ClimbOver
    bool m_Interaction2Sides = false;    // +0xE4 m_Interaction2Sides
    bool m_InteractionOnlyInZDE = false;   // +0xE5 m_InteractionOnlyInZDE
    StringStruct m_JumpOverText;   // +0xE8 m_JumpOverText
    StringStruct m_ClimbOverText;  // +0xFC m_ClimbOverText
    Player* player_ = nullptr; // +0x110
    Gear::Vec3 frameX_, frameY_, frameZ_, frameT_;  // +0x114 .. +0x144
    MDF* zoneF_ = nullptr;  // +0x154
    f32 cone_ = 60.0f;         // +0x158
};

}  // namespace Rabbids
