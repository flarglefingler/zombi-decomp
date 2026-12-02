#pragma once

#include <memory>

#include "Abi/AiModel.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/UserInterface/DialogManager.h"

// The four places the player moves through with E, in the order of this file:
//   rabbids::Ladder (registration 0x101757B0, constructor 0x10174AB0): a ladder with a callback at each end.
//   rabbids::CrouchArea (registration 0x10179DC0, constructor 0x10179750): where the player crouches.
//   rabbids::SlideArea (registration 0x1017C0F0, constructor 0x1017B4A0): where the player slides under.
//   rabbids::ObstacleLow (registration 0x1016B360, constructor 0x1016A7F0): a low obstacle, vaulted or climbed.
// The three areas are InteractiveTemplate classes (their types 2, 3 and 4); the ladder is an AIBasic with two
// InteractiveCallback members.
// Was: ladder.h (Ladder), crouch_area.h (CrouchArea), slide_area.h (SlideArea), obstacle_low.h (ObstacleLow).
// Docs: docs/player.md (Vault and ladders, Crouch, Slide under).

namespace Rabbids {

// The interact key every area here answers to: INTERACTPRIMARY, E (0x1017B820; the same in all four classes)
constexpr i32 kMovementAreaPrimaryAction = 10;

// rabbids::Ladder (hash 0x56D75758, size 0x688, registration 0x101757B0, constructor 0x10174AB0,
// vtable 0x10333940; base rabbids::AIBasic; GPE_Ladder_*.obj, 37 in the game): a ladder with two
// embedded interactive callbacks, the bottom one (m_LadderDownCallback, +0x30: climbing up, its
// point 1 m above the ladder's origin, facing out along −Y) and the top one (m_LadderUpCallback,
// +0x2A0: climbing down, its point h m up by type, facing +Y). Their use starts the actor's
// behaviour 0x44. The rungs are m_LadderBarDistance apart from m_LadderBarOffset above the
// origin, along the ladder's Z. docs/player.md, Vault and ladders.
class Ladder final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Ladder";

    explicit Ladder(const reflx::View& values);

    // vt+0x10 (0x10175410): the frames, the callbacks' points, directions, heights and states
    void reset() override;
    void init() override;  // 0x10175250: saved unfold state

    // vt+0x1C -> vt+0x48 (0x10174E60): callbacks, then type 3's two sliding parts.
    void update(f32 dt) override;

    InteractiveCallback& down() { return *down_; }  // +0x30: the bottom's
    InteractiveCallback& up() { return *up_; }      // +0x2A0: the top's
    f32 barDistance() const { return m_LadderBarDistance; }  // +0x5AC
    f32 barOffset() const { return m_LadderBarOffset; }      // +0x5B0
    i32 barCount() const { return m_LadderBarCount; }        // +0x5B4
    i32 type() const { return m_LadderType; }                // +0x5B8

    // Ours (co-op): a guest's copy unfolded as the host's was (CoopLink); nothing when it is already
    void coopUnfold() {
        if (!up_->reachPosition()) unfold();
    }

    // +0x681: read by the behaviour's start, never set (dead code there)
    bool startOnRung() const { return false; }

private:
    // 0x101751A0, the top callback's activation (0x10175160): unfold and sound.
    void unfold();

    std::unique_ptr<InteractiveCallback> down_, up_;
    ai::Trigger m_TrigLadderUnfold;  // +0x528 m_TrigLadderUnfold
    bool m_UnfoldLadderOnShoot = false;  // +0x520 m_UnfoldLadderOnShoot
    f32 m_LadderBarDistance = 0;         // +0x5AC m_LadderBarDistance
    f32 m_LadderBarOffset = 0;           // +0x5B0 m_LadderBarOffset
    i32 m_LadderBarCount = 0;            // +0x5B4 m_LadderBarCount
    i32 m_LadderType = -1;               // +0x5B8 m_LadderType
    u32 m_LadderParts[2] = {};        // +0x510 m_LadderParts: the two sliding objects
    SoundKitPlayer sounds_;    // 0x10175410 initialises on the ladder's object
    Gear::Mat4 bottom_, top_;     // +0x5BC, +0x5FC: the bottom and top frames
    bool unfolding_ = false;      // +0x680
};

// rabbids::CrouchArea (hash 0xC10E7A42, size 0x148, registration 0x10179DC0, constructor
// 0x10179750, vtable 0x10333E68; PFB_GPE_CrouchArea*.obj): where the player crouches, with E. Its
// point is an anchor 0.9 m above its object, approached from behind its object's Y axis; its use
// starts the actor's interaction behaviour 0x34, which marks the actor in the area, and the crouch
// follows (CrouchIn 0x45, Crouched 0x46). Its zone with ID 0 is the crouch volume, the one with ID
// 0xF limits the interaction to it (m_InteractionOnlyInZDE). docs/player.md, Crouch.
class CrouchArea final : public InteractiveTemplate {
public:
    static constexpr const char* kClassName = "rabbids::CrouchArea";

    explicit CrouchArea(const reflx::View& values);

    // vt+0x10 (0x10179BB0): the base's reset, then the type (2), enabled, the area's frame from its
    // object (X and Y turned by π about Z) and its anchor, and its zones
    void reset() override;

    void promptShow(bool show) override;                                  // +0x58 (0x101799D0)
    f32 pointHeight() const override { return kPointHeight; }              // +0x60 (0x10179B20)
    f32 approachSpeedRatio() const override { return -1.0f; }             // +0x64 (0x100F6530)
    const Gear::Vec3& direction() const override { return frameY_; }      // +0x6C (0x10179B40): Y'
    const Gear::Vec3& point() const override { return anchor_; }          // +0x70 (0x10179B30)
    f32 range() const override { return m_Range; }                         // +0x7C (0x1017B870)
    f32 angle() const override { return m_Angle; }                         // +0x80 (0x10179B10)
    f32 allowedAngle() const override { return m_AllowedAngle; }           // +0x84 (0x1017B810)
    f32 allowedVerticalAngle() const override { return m_AllowedVerticalAngle; }  // +0x88 (0x10179B00)
    bool useAtOnce() const override { return false; }                     // +0x8C
    i32 pressMode() const override { return 0; }                          // +0x94
    i32 primaryAction() const override { return kMovementAreaPrimaryAction; }  // +0x98 (0x1017B820): INTERACTPRIMARY, E
    i32 secondaryAction() const override { return -1; }  // +0x9C

    // +0xC0 (0x10179910): the base's, and not in a crouch area already, and (m_InteractionOnlyInZDE)
    // the actor's position in the zone 0xF
    bool canInteract(Player* player) override;

    // +0xC8 (0x10179B50): the base's lock, then the actor in the area (0x100DD6C0)
    void use(Player* player) override;

    bool noZombieGrab() const { return m_NoZombieGrab; }

    // +0x140: the crouch volume (the zone with ID 0), which Crouched finds the player's area by
    MDF* crouchZone() const { return zone0_; }

private:
    // The type the base is given (0x10179BB0), and the anchor's height above the object: its point
    static constexpr u32 kType = 2;
    static constexpr f32 kPointHeight = 0.9f;

    f32 m_AllowedAngle = 0;  // +0xD0 m_AllowedAngle (deg)
    f32 m_AllowedVerticalAngle = 0;  // +0xD4 m_AllowedVerticalAngle (deg)
    f32 m_Range = 0;  // +0xD8 m_Range
    f32 m_Angle = 0;  // +0xDC m_Angle (deg, the full cone)
    bool m_InteractionOnlyInZDE = false;  // +0xE0 m_InteractionOnlyInZDE
    StringStruct m_Text;  // +0xE4 m_Text
    bool m_NoZombieGrab = false;  // +0xF8 m_NoZombieGrab
    Gear::Vec3 frameX_, frameY_, frameZ_;  // +0xFC, +0x10C, +0x11C: the area's frame
    Gear::Vec3 anchor_;  // +0x12C
    MDF* zoneF_ = nullptr;  // +0x13C: the zone with ID 0xF
    MDF* zone0_ = nullptr;  // +0x140: the zone with ID 0
};

// rabbids::SlideArea (hash 0xAE0C2B0A, size 0x150, registration 0x1017C0F0, constructor
// 0x1017B4A0, vtable 0x10334148; PFB_GPE_SlideArea*.obj, 31 in the game): where the player slides
// under something with E. Its frame follows the player (0x1017B8B0): the approach axis is its
// object's horizontal sight, turned toward the player's side, the point 0.25 m out from the object
// along it, at the nearest place across its width, at about the player's eye height; within 1 m
// the cone and the allowed angle widen as the player faces it. Its use starts the actor's
// behaviour 0x49: the walk to 1 m before it, then the generic action 0x100000A (349
// Interaction_SlideUnder), whose magic box moves the player under. docs/player.md, Slide under.
class SlideArea final : public InteractiveTemplate {
public:
    static constexpr const char* kClassName = "rabbids::SlideArea";

    explicit SlideArea(const reflx::View& values);

    // vt+0x10 (0x1017BF10): the base's reset, then the type (3), enabled, the frame from the object
    // (X and Y turned by π about Z, T raised by 0.6·Z), the angles kept, the zone 0xF
    void reset() override;

    void promptShow(bool show) override;  // +0x58 (0x1017B6E0)
    f32 pointHeight() const override { return kPointHeight; }  // +0x60 (0x1017B830)
    f32 approachSpeedRatio() const override { return -1.0f; }  // +0x64 (0x100F6530)
    const Gear::Vec3& direction() const override { return frameY_; }  // +0x6C (0x1017B850): +0x110
    const Gear::Vec3& point() const override { return frameT_; }  // +0x70 (0x1017B840): +0x130
    f32 range() const override { return m_Range; }  // +0x7C (0x1017B870)
    f32 angle() const override { return angle_; }  // +0x80 (0x10179B10)
    f32 allowedAngle() const override { return allowedAngle_; }  // +0x84 (0x1017B810)
    f32 allowedVerticalAngle() const override { return m_AllowedVerticalAngle; }  // +0x88 (0x10179B00)
    bool useAtOnce() const override { return false; }  // +0x8C
    i32 pressMode() const override { return 0; }  // +0x94
    i32 primaryAction() const override { return kMovementAreaPrimaryAction; }  // +0x98 (0x1017B820): E
    i32 secondaryAction() const override { return -1; }  // +0x9C
    i32 genericAction() const override { return kGenericActionSlideUnder; }  // +0xB0 (0x1017B860)

    // +0xBC (0x1017B880): the player kept (+0xFC), the base's refresh, the frame for that player
    void refresh(Player* player) override;

    // +0xC0 (0x1017B590): the base's; then, unless m_InteractionOnlyInZDE with a zone 0xF (the
    // actor's position in it), the first-person puppet within m_InteractionWidth + 0.1 of the
    // object across its frame
    bool canInteract(Player* player) override;

private:
    void frame();  // 0x1017B8B0

    // The type the base is given (0x1017BF10); the generic action 0x100000A (349 Interaction_SlideUnder); the
    // frame's T raised by 0.6 m of the object's Z, which is the point's height (0x1017B830)
    static constexpr u32 kType = 3;
    static constexpr i32 kGenericActionSlideUnder = 0x100000A;
    static constexpr f32 kPointHeight = 0.6f;

    f32 allowedAngle_ = 0;  // +0xD0 m_AllowedAngle (deg; widened near, 0x1017B8B0)
    f32 m_AllowedVerticalAngle = 0;  // +0xD4 m_AllowedVerticalAngle
    f32 m_Range = 0;  // +0xD8 m_Range
    f32 angle_ = 0;  // +0xDC m_Angle (deg; widened near)
    f32 m_InteractionWidth = 0;  // +0xE0 m_InteractionWidth
    bool m_InteractionOnlyInZDE = false;  // +0xE4 m_InteractionOnlyInZDE
    StringStruct m_Text;  // +0xE8 m_Text
    Player* player_ = nullptr;  // +0xFC
    Gear::Vec3 frameX_, frameY_, frameZ_, frameT_;  // +0x100, +0x110, +0x120, +0x130
    MDF* zoneF_ = nullptr;  // +0x140: the zone with ID 0xF
    f32 allowedAngleInit_ = 0;  // +0x144: m_AllowedAngle as the file has it
    f32 angleInit_ = 0;  // +0x148: m_Angle as the file has it
};

// rabbids::ObstacleLow (hash 0x2A14A62D, size 0x160, registration 0x1016B360, constructor
// 0x1016A7F0, vtable 0x10332C18; PFB_GPE_JumpOver*.obj): a low obstacle the player vaults (JumpOver)
// or climbs onto (ClimbOver) with E. Its frame follows the player (0x1016AD60): the approach axis is
// its object's horizontal sight (turned by m_InteractionAngleFromSight, flipped to the player's side
// when two-sided), the point the nearest one along its width, at about the player's eye height. Its
// use starts the actor's behaviour 0x4B: the walk to the stand point, then the vault's action, whose
// magic box moves the player. docs/player.md, Vault and ladders.
class ObstacleLow final : public InteractiveTemplate {
public:
    static constexpr const char* kClassName = "rabbids::ObstacleLow";

    explicit ObstacleLow(const reflx::View& values);

    // vt+0x10 (0x1016B2C0): the base's reset, then the type (4), the zone 0xF, the frame from the
    // object, the cone 60°, enabled
    void reset() override;

    void promptShow(bool show) override;  // +0x58 (0x1016AB40)
    f32 pointHeight() const override;  // +0x60 (0x1016ACD0): T.z − the object's z
    f32 approachSpeedRatio() const override { return 1.0f; }  // +0x64
    const Gear::Vec3& direction() const override { return frameY_; }  // +0x6C (0x1016AD10)
    const Gear::Vec3& point() const override { return frameT_; }  // +0x70 (0x1016AD00)
    f32 range() const override { return m_Range; }  // +0x7C (0x10179B10)
    f32 angle() const override { return cone_; }  // +0x80 (0x1016ACC0): 60 or 160
    f32 allowedAngle() const override { return kAllowedAngle; }  // +0x84 (0x1016ACA0)
    f32 allowedVerticalAngle() const override { return kAllowedVerticalAngle; }  // +0x88 (0x1016ACB0)
    bool useAtOnce() const override { return false; }
    i32 pressMode() const override { return 0; }
    i32 primaryAction() const override { return kMovementAreaPrimaryAction; }  // +0x98 (0x1017B820): E
    i32 secondaryAction() const override { return -1; }
    i32 genericAction() const override { return i32(m_InteractionAnimation); }  // +0xB0 (0x1016AD20)

    // +0xBC (0x1016AD30): the user kept (+0x110), the base's refresh, the frame for that player
    void refresh(Player* player) override;

    // +0xC0 (0x1016A9D0)
    bool canInteract(Player* player) override;

    u32 animation() const { return m_InteractionAnimation; }

private:
    void frame();  // 0x1016AD60

    // The type the base is given (0x1016B2C0); the cone (60°, or 160° when the width leaves no room to stand
    // aside, 0x1016AD60) and the allowed angles the overrides return (0x1016ACA0, 0x1016ACB0)
    static constexpr u32 kType = 4;
    static constexpr f32 kNarrowCone = 60.0f;
    static constexpr f32 kWideCone = 160.0f;
    static constexpr f32 kAllowedAngle = 60.0f;
    static constexpr f32 kAllowedVerticalAngle = 80.0f;

    f32 m_InteractionAngleFromSight = 0;  // +0xD0 m_InteractionAngleFromSight (rad)
    f32 m_InteractionLength = 0;  // +0xD4 m_InteractionLength
    f32 m_InteractionWidth = 0;  // +0xD8 m_InteractionWidth
    f32 m_Range = 0;  // +0xDC m_Range

    // +0xE0 m_InteractionAnimation: 0x1000004 JumpOver, 0x1000005 / 0x100001D ClimbOver
    u32 m_InteractionAnimation = 0;
    bool m_Interaction2Sides = false;  // +0xE4 m_Interaction2Sides
    bool m_InteractionOnlyInZDE = false;  // +0xE5 m_InteractionOnlyInZDE
    StringStruct m_JumpOverText;  // +0xE8 m_JumpOverText
    StringStruct m_ClimbOverText;  // +0xFC m_ClimbOverText
    Player* player_ = nullptr;  // +0x110
    Gear::Vec3 frameX_, frameY_, frameZ_, frameT_;  // +0x114 .. +0x144
    MDF* zoneF_ = nullptr;  // +0x154
    f32 cone_ = kNarrowCone;  // +0x158
};

}  // namespace Rabbids
