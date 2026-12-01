#pragma once

#include <functional>

#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/UserInterface/DialogManager.h"

// InteractiveCallback.h (was interactive_callback.h): the interactive template whose values are data, the one doors,
// ladders, pickups and the zombies' finishing blow embed. Its code is InteractiveCallback.cpp; the base it extends
// is InteractiveTemplate.h.
//
// Was: interactive_callback.h / interactive_callback.cpp (moved only).
// Spec: docs/gpe/doors.md 7, docs/gameplay/melee.md 6, docs/gameplay/loot.md, docs/player.md (Vault and ladders;
// Doors).
//
// rabbids::InteractiveCallback (hash 0x4E7CAE20, size 0x270, registration 0x1015E4D0,
// constructor 0x1015D4B0, vtable 0x1032B188): a general interactive template whose point,
// direction, ranges, angles, zone, button and text are data (its reflected fields), and whose
// owner hooks delegates on its use. Ladders embed two (their bottom and top), doors one
// (docs/gpe/doors.md 7), the zombies one for the finishing blow (docs/gameplay/melee.md 6). What
// the classes here use is mirrored: the point and direction each frame (0x1015D790), the slots,
// the prompt (0x1015DB70) and its refresh (0x1015E020), a text shown for a while (0x1015DF70), the
// delegates (+0x168 the test, +0x178 the last test, +0x188 the begin, +0x198 the activation,
// +0x1A8 the end), the forced values a door writes, and the use that ends the interaction at once
// (+0x160, behaviour 0x35). docs/player.md, Vault and ladders; Doors.
namespace Rabbids {

class InteractiveCallback : public InteractiveTemplate {
public:
    static constexpr const char* kClassName = "rabbids::InteractiveCallback";

    // From the struct the owner embeds it as (an instance's values over its class defaults).
    explicit InteractiveCallback(const reflx::View& values);

    // 0x1015E270: the owner's object (+0x1C) and AI modifier (+0x20, which a door sets first), and
    // the object's initial frame (+0x1DC, 0x102FF6F0 from OBJ_SightInitGet and OBJ_BankingInitGet)
    // and position (+0x20C, OBJ_PosInitGet), which a callback without m_InteractivePositionUpdate
    // takes its point through.
    void objectSet(OBJ* ownerObject, MDF* ownerModifier);

    // Ours (co-op, docs/after-finishing/coop.md 12, C5): which of its owner's callbacks this is, for a guest's use of it to
    // reach the host's same one (a door's open/close callback is 0); 0xFF: not forwarded, it runs where it is used
    static constexpr u8 kNoCoopTag = 0xFF;
    u8 coopTag() const { return coopTag_; }
    void coopTagSet(u8 tag) { coopTag_ = tag; }

    // vt+0x10 (0x1015E440): the base's reset, the displays off (+0x158), the saved animation −1
    // (+0x24C, vt+0xFC), the base position the object's (+0x228), the timer −1 (+0x254) and its
    // user none (+0x250), the point's height m_PositionGlobal.z + m_Position.z (+0x1D8)
    void reset() override;
    void beforeDestroy() override;  // 0x1015DA80

    // vt+0x48 (0x1015D790): the base's update (the registration, the input), then the point (+0x234)
    // and the direction (+0x240), then a timed text's countdown (+0x254)
    void callbackUpdate(f32 dt);

    // What the owner sets (the ladder's reset, 0x10175410; the door's init, 0x101574C0)
    void baseSet(Gear::Vec3 position, Gear::Vec3 direction) {
        basePosition_ = position;    // +0x228
        baseDirection_ = direction;  // +0x21C
    }

    void basePositionSet(Gear::Vec3 position) { basePosition_ = position; }  // +0x228 (a pickup's, 0x10169BB0)
    void pointHeightSet(f32 height) { pointHeight_ = height; }               // +0x1D8
    void reachPositionSet(bool on) { m_Reach_Position = on; }                // +0xE0
    void enable(bool on) { enabledSet(on); }                                 // +0xA1

    // The values a door's m_ForceInteractionParams writes (0x101574C0)
    void allowedAngleSet(f32 deg) { m_AllowedAngle = deg; }                       // +0xF8
    void pointSet(Gear::Vec3 point) { position_ = point; }                        // +0x234, GPE_Raven 0x101811D0
    void rangeSet(f32 range) { m_Range = range; }                                 // +0xFC
    void localPositionSet(Gear::Vec3 position) { m_Position = position; }         // +0x108
    void globalPositionSet(Gear::Vec3 position) { m_PositionGlobal = position; }  // +0x114
    Gear::Vec3 globalPosition() const { return m_PositionGlobal; }                // (tools)
    void zoneSet(Gear::Vec3 lo, Gear::Vec3 hi) {                     // +0x120
        m_ZoneInteraction[0] = lo;
        m_ZoneInteraction[1] = hi;
    }

    // +0x154 m_RenderParamId (a barricade's or bar's DOF_Barricade, 0x203, the door's init forces)
    void renderParamIdSet(i32 paramId) { m_RenderParamId = paramId; }

    // +0x160 (vt+0xE8): the use ends the actor's interaction there, without an animation
    // (StartInteraction's behaviour 0x35 instead of 0x34)
    void endsAtUseSet(bool on) { endsAtUse_ = on; }

    // +0x188: asked first by vt+0xC4 with the player: false, the use doesn't start (a door's
    // 0x101567B0)
    void beginCheckSet(std::function<bool(Player*)> check) { beginCheck_ = std::move(check); }

    // +0x198: the activation delegate (vt+0xC8 calls it after the base's)
    void activationSet(std::function<void()> delegate) { activation_ = std::move(delegate); }

    // +0x168: a test with the player that vt+0xC0 ands with the base's
    void testSet(std::function<bool(Player*)> test) { test_ = std::move(test); }

    // +0x178: the manager's last test with the player (vt+0xF0; true without one)
    void lastTestSet(std::function<bool(Player*)> test) { lastTest_ = std::move(test); }

    // +0x1A8: the end delegate (vt+0xCC calls it first, with the abort)
    void endSet(std::function<void(bool)> delegate) { end_ = std::move(delegate); }

    // vt+0xF8: the generic action the use plays (m_AnimToPlay; a lock puts its own back after a use)
    void genericActionSet(i32 action) { m_AnimToPlay = action; }

    // vt+0xFC: the saved generic action (+0x24C) the next use takes (a body's container in water)
    void savedActionSet(i32 action) { animSaved_ = action; }
    i32 savedAction() const { return animSaved_; }  // (tools)

    // +0x100 m_Angle (a body's container's refused use writes 0)
    void angleSet(f32 deg) { m_Angle = deg; }

    // 0x1015E130: with a user (+0xA8) or a timed text's user (+0x250) and the HUD, the prompt hidden
    // (0x1012E530(0, "", its icon) when a timed text's user has the HUD's text empty, or when shown,
    // +0x158 / +0x159), then the users forgotten and the displays off
    void promptOff();

    // +0x13C: the prompt's text (0x10098A10 copies the struct in)
    void textSet(const StringStruct& newText) { m_Text = newText; }
    const StringStruct& text() const { return m_Text; }
    void buttonSet(i32 button) { m_Button = button; }  // +0xD0

    // 0x1015E020: the prompt shown again (with its new text), or the secondary display's
    void promptRefresh();

    // 0x1015DAA0: offered: a user while the game manager's HUD has no active text (0x1012F9B0), or
    // the prompt or the secondary display shown (+0x158, +0x159)
    bool offered() const;

    // 0x1015DF70: `message` shown for `seconds` to the current user, then the text it replaced back
    // (update); not while a timed text runs or a selection is busy (0x102B54A0)
    void timedTextShow(const StringStruct& message, f32 seconds);

    // vt+0xE0 (0x100F6820): the timed text's time left (+0x254), −1 for none
    f32 timedTextLeft() const { return timer_; }

    // --- the slots ---
    void promptShow(bool show) override;                                              // +0x58 (0x1015DB70)

    // +0x5C (0x1015DD70): the additional button's display (none: m_AdditionalButton −1)
    f32 pointHeight() const override { return pointHeight_; }                         // +0x60 (0x100F65A0)
    f32 approachSpeedRatio() const override { return m_SpeedAtInteractionPosition; }  // +0x64 (0x100F6680)
    f32 holdTime() const override { return m_InteractionDuration; }                   // +0x68 (0x10179B10)
    const Gear::Vec3& direction() const override { return direction_; }               // +0x6C (0x100F65F0)
    const Gear::Vec3& point() const override { return position_; }                    // +0x70 (0x100F65E0)
    bool aimBox(Gear::Vec3* lo, Gear::Vec3* hi) const override;                       // +0x74 (0x1015E0B0)
    f32 range() const override { return m_Range; }                                    // +0x7C (0x100F66A0)
    f32 angle() const override { return m_Angle; }                                    // +0x80 (0x100F6540)
    f32 allowedAngle() const override { return m_AllowedAngle; }                      // +0x84 (0x100F6520)
    bool useAtOnce() const override { return m_ForceInteraction; }                    // +0x8C (0x100F6590)
    i32 pressMode() const override { return m_Press; }                                // +0x94 (0x100F6690)
    i32 primaryAction() const override { return actionOf(m_Button); }                 // +0x98 (0x1015E080)
    i32 secondaryAction() const override { return actionOf(m_AdditionalButton); }     // +0x9C (0x1015E050)
    bool reachPosition() const override { return m_Reach_Position; }                  // +0xA0 (0x100F69A0)
    bool reachOrientation() const override { return m_Reach_Orientation; }            // +0xA4 (0x100F6990)
    OBJ* reachWaypoint() const override;                                              // +0xD8 (0x100F66B0)
    bool reachTeleport() const override { return m_Reach_Teleport; }                  // +0xDC (0x100F69B0)
    i32 renderParamId() const override { return m_RenderParamId; }                    // +0xE4 (0x100F69C0)
    i32 genericAction() const override { return m_AnimToPlay; }                       // +0xB0 (0x100F6670)

    // +0xC0 (0x1015DB00): the base's (0x10161400), and with a test delegate (+0x168) its answer too
    // (both asked)
    bool canInteract(Player* player) override;

    // +0xC4 (0x1015E300): the begin delegate (+0x188), the base's start, the animation kept
    void startUse(Player* player) override;

    // +0xC8 (0x1015E380): the base's lock, then the activation delegate
    void use(Player* player) override;

    // +0xCC (0x1015E3E0): the end delegate (+0x1A8) with the abort, then the base's clears (in use,
    // the user, the lock: +0xA0, +0xA8, +0xA2)
    void endUse(bool aborted) override;
    bool interaction35() const override { return endsAtUse_; }                // +0xE8
    bool lineOfSight() const override { return m_CheckCollisionToInteract; }  // +0xEC (0x100F5A40)

    // +0xF0 (0x1015E210): the last test delegate's answer (+0x178), true without one
    bool acceptFinal(Player* player) const override { return !lastTest_ || lastTest_(player); }

protected:
    // 0x1015D4B0 for a class over it (rabbids::ShortcutLoading, an AI instance of its own), its name
    // for the tuning's log
    InteractiveCallback(const reflx::View& values, const char* className);

private:
    u8 coopTag_ = kNoCoopTag;  // ours (co-op)
    // 0x1015E080: m_Button 0 is INTERACTPRIMARY (10, E), 1 action 8, 3 action 0x16, the others none
    // (a nested ternary kept: an if chain compiled to other instructions)
    static i32 actionOf(i32 button) {
        return button == 0 ? kActionInteractPrimary : button == 1 ? kActionButton1 : button == 3 ? kActionButton3 : -1;
    }

    // The action ids actionOf returns (0x1015E080; the button codes are 0, 1 and 3)
    static constexpr i32 kActionInteractPrimary = 10;  // INTERACTPRIMARY (E), m_Button 0
    static constexpr i32 kActionButton1 = 8;           // m_Button 1
    static constexpr i32 kActionButton3 = 0x16;        // m_Button 3 (action 0x16, whose aim block isn't mirrored)

    i32 m_Button = 0;                         // +0xD0 m_Button
    i32 m_AdditionalButton = -1;              // +0xD4 m_AdditionalButton
    i32 m_Press = 0;                          // +0xD8 m_Press
    f32 m_InteractionDuration = 0;            // +0xDC m_InteractionDuration
    bool m_Reach_Position = false;            // +0xE0 m_Reach_Position (the ladder's top: "unfolded")
    bool m_Reach_Orientation = false;         // +0xE1 m_Reach_Orientation
    u32 m_Reach_Waypoint = 0;                 // +0xE4 m_Reach_Waypoint (an object reference)
    bool m_Reach_Teleport = false;            // +0xEC m_Reach_Teleport
    i32 m_RenderParamId = -1;                 // +0x154 m_RenderParamId
    f32 m_SpeedAtInteractionPosition = 0;     // +0xF0 m_SpeedAtInteractionPosition
    f32 m_AllowedAngle = 0;                   // +0xF8 m_AllowedAngle
    f32 m_Range = 0;                          // +0xFC m_Range
    f32 m_Angle = 0;                          // +0x100 m_Angle
    f32 m_Direction = 0;                      // +0x104 m_Direction (deg about Z)
    Gear::Vec3 m_Position;                    // +0x108 m_Position (object space)
    Gear::Vec3 m_PositionGlobal;              // +0x114 m_PositionGlobal
    Gear::Vec3 m_ZoneInteraction[2];          // +0x120 m_ZoneInteraction
    bool m_CheckCollisionToInteract = true;   // +0x139 m_CheckCollisionToInteract
    bool m_InteractivePositionUpdate = true;  // +0x13A m_InteractivePositionUpdate
    bool m_ForceInteraction = false;          // +0x13B m_ForceInteraction
    StringStruct m_Text;                      // +0x13C m_Text
    i32 m_AnimToPlay = 0;                     // +0x150 m_AnimToPlay
    bool displayed_ = false;                  // +0x158: the prompt shown
    bool secondaryDisplayed_ = false;         // +0x159: the secondary display shown (none here)
    bool endsAtUse_ = false;                  // +0x160 (vt+0xE8)
    f32 pointHeight_ = 0;                     // +0x1D8
    Gear::Vec3 initRows_[3];                  // +0x1DC: the object's initial frame's X, Y, Z (0x102FF6F0)
    Gear::Vec3 initPosition_;                 // +0x20C
    Gear::Vec3 baseDirection_;                // +0x21C
    Gear::Vec3 basePosition_;                 // +0x228
    Gear::Vec3 position_;                     // +0x234
    Gear::Vec3 direction_;                    // +0x240
    i32 animSaved_ = -1;                      // +0x24C
    Player* timedUser_ = nullptr;             // +0x250: the user a timed text was shown to
    f32 timer_ = -1.0f;                       // +0x254: a timed text's time left, −1 none
    StringStruct savedText_;                  // +0x258: the text a timed text replaced
    std::function<bool(Player*)> test_;        // +0x168
    std::function<bool(Player*)> lastTest_;    // +0x178
    std::function<bool(Player*)> beginCheck_;  // +0x188
    std::function<void()> activation_;         // +0x198
    std::function<void(bool)> end_;            // +0x1A8
};

}  // namespace Rabbids
