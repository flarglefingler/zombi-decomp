#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// InteractiveTemplate.h (was interactive_template.h): the base of everything the player can interact with. Its code
// is InteractiveTemplate.cpp; the template whose values are data, which doors and ladders embed, is
// InteractiveCallback.h.
//
// Was: interactive_template.h / interactive_template.cpp (moved only).
// Spec: docs/player.md (Interactions), docs/gpe/doors.md, docs/gameplay/loot.md.
//
// rabbids::InteractiveTemplate (hash 0x75865BC3, size 0xD0, registration 0x10161ED0, constructor
// 0x10161180, vtable 0x1032B060; base rabbids::AIBasic): what the player can interact with, the
// base of the crouch areas (rabbids::CrouchArea), the low obstacles (rabbids::ObstacleLow), doors
// and the other interactive objects. The interactive objects' manager selects one per player
// (rabbids::InteractiveObjectsManager), the template shows its prompt and, on the frame its action
// key goes down, starts its use: the actor's interaction behaviour. docs/player.md, Interactions.
// The virtuals are the vtable's slots that the manager, the input and the behaviours call.
namespace Rabbids {

struct Player;

class InteractiveTemplate : public ai::Model {
public:
    // The instance's values over the class defaults (m_InteractiveTemplateType,
    // m_needToUseThirdPersonView, m_CanUseInteractiveTemp, m_CollisionExclusionObject; the camera
    // fields, which only a third-person interaction reads, aren't read).
    InteractiveTemplate(const reflx::View& values, const char* className);

    // Tools: a token that expires with the template (a picked-up item's goes with its object), so
    // a pointer kept to it can be told dead
    std::weak_ptr<const char> life() const { return life_; }

    // 0x10161220: out of the manager's lists
    ~InteractiveTemplate() override;

    // vt+0x10 (0x10161D40): the template's reset at its object's init: its state cleared, out of
    // the manager (when it was registered), the collision-exclusion objects resolved. Each class
    // calls it first from its own.
    void reset() override;

    // vt+0x1C (AIBasic's 0x10251910) -> vt+0x48 (0x10161300): registered with the manager on the
    // first update, then the input (vt+0xD0)
    void update(f32 dt) override;

    // --- the slots ---
    // +0x54 (0x100F64C0): selected or not by the manager for the player (the user is kept unless it
    // is in use)
    virtual void select(bool isSelected, Player* player);

    // +0x58: the prompt shown or hidden (the HUD's active text)
    virtual void promptShow(bool show) = 0;

    // +0x5C: a secondary display (nothing in the classes here)
    virtual void promptSecondary(bool) {}

    // +0x60: the template's point's height above what the behaviours walk to
    virtual f32 pointHeight() const = 0;

    // +0x64: the approach's arrival speed over the maximum (< 0: the current ratio)
    virtual f32 approachSpeedRatio() const = 0;

    // +0x68: the hold time (press mode 1)
    virtual f32 holdTime() const { return 1.0f; }

    // +0x6C: the interaction's direction; +0x70: the template's point T
    virtual const Gear::Vec3& direction() const = 0;
    virtual const Gear::Vec3& point() const = 0;

    // +0x74 / +0x78: an aim box (none here) and whether it shrinks with the distance
    virtual bool aimBox(Gear::Vec3* lo, Gear::Vec3* hi) const { return false; }
    virtual bool aimBoxShrinks() const { return true; }

    // +0x7C range (m), +0x80 cone (deg, half used), +0x84 allowed sight angle (deg), +0x88 allowed
    // vertical angle (deg; ≤ 0: one angle test against +0x84)
    virtual f32 range() const = 0;
    virtual f32 angle() const = 0;
    virtual f32 allowedAngle() const = 0;
    virtual f32 allowedVerticalAngle() const { return -1.0f; }

    // +0x8C used at once without input; +0x90 after such a use
    virtual bool useAtOnce() const = 0;
    virtual void usedAtOnce(i32) {}

    // +0x94 press mode (0 single press, 1 hold, 2 release), +0x98 / +0x9C the primary and secondary
    // action ids (−1 none)
    virtual i32 pressMode() const = 0;
    virtual i32 primaryAction() const = 0;
    virtual i32 secondaryAction() const = 0;

    // +0xA8 / +0xAC (0x100F6640 / 0x100F6600): the objects the manager's line of sight ignores: the
    // resolved exclusion objects, then the template's own object
    i32 ignoredCount() const;
    OBJ* ignored(i32 i) const;

    // +0xB0: the generic action the use plays (−1 none)
    virtual i32 genericAction() const { return -1; }

    // +0xB4 / +0xB8 (0x100F6560 / 0x100F6550): the objects the use's behaviour doesn't collide with:
    // the template's own object
    i32 unColCount() const { return object ? 1 : 0; }
    OBJ* unColObject(i32) const { return object; }

    // +0xBC (0x10161D10): before the manager's tests, for the player
    virtual void refresh(Player* player);

    // +0xC0 (0x10161400): the player may interact with it
    virtual bool canInteract(Player* player);

    // +0xC4 (0x10161CE0): the use starts: the actor's interaction (0x100E0190)
    virtual void startUse(Player* player);

    // +0xC8 (0x10106070): the behaviour uses it (locks the user)
    virtual void use(Player* player);

    // +0xCC (0x10106090): the use is over
    virtual void endUse(bool aborted);

    // +0xD0 (0x101614C0): the input, every update while there's a user
    void input(f32 dt);

    // +0xD4 (0x100F6830): selected
    bool selected() const { return selected_; }

    // +0xE0: busy (> −1)
    virtual f32 busyValue() const { return -1.0f; }

    // +0xE8: the walk-in interaction is behaviour 0x35 rather than 0x34
    virtual bool interaction35() const { return false; }

    // The use's walk-in (behaviour 0x34's first updates, 0x101049C0): +0xA0 to its point (1.5 s),
    // +0xA4 its orientation too, +0xD8 a waypoint object instead of the point, +0xDC placed at once;
    // +0xE4 a world render-parameter modifier's ID switched on during the use (−1 none). None in
    // the base
    virtual bool reachPosition() const { return false; }
    virtual bool reachOrientation() const { return false; }
    virtual OBJ* reachWaypoint() const { return nullptr; }
    virtual bool reachTeleport() const { return false; }
    virtual i32 renderParamId() const { return -1; }

    // +0xEC: the manager's line of sight is cast; +0xF0: the last per-player test
    virtual bool lineOfSight() const { return true; }
    virtual bool acceptFinal(Player*) const { return true; }

    // vt+0xF4, 0x101613D0: remove this interaction before its owner is destroyed.
    virtual void beforeDestroy();

    // BeforeDestroy_InteractiveTemplate_CB (0xDFFFF on the modifier): the callback of the owner of
    // modifier `owner`
    static void callbackBeforeDestroy(ai::Model* owner);

    // State, for the manager, the behaviours and the tools
    u32 type() const { return type_; }         // +0x30 m_InteractiveTemplateType (the classes set it)
    bool enabled() const { return enabled_; }  // +0xA1
    bool inUse() const { return inUse_; }      // +0xA0
    Player* user() const { return user_; }     // +0xA8
    void userSet(Player* newUser) { user_ = newUser; }  // (a door's begin check writes it, 0x101567B0)
    bool forced() const { return forced_; }             // +0xBC: never set in the shipped code paths
    bool cancelled() const { return cancelled_; }       // +0xA3
    void cancelledClear() { cancelled_ = false; }
    void cancelledSet(bool value) { cancelled_ = value; }  // (a barricade's: its use refused, a door's burst)
    bool needToUseThirdPersonView() const { return m_needToUseThirdPersonView; }  // +0x34
    void needToUseThirdPersonViewSet(bool on) { m_needToUseThirdPersonView = on; }  // (a barricade's begin)

    // 0x10161350: an object appended to the collision-exclusion objects (+0xC4; a barricade's planks)
    void exclusionAdd(OBJ* exclusion) { exclusions_.push_back(exclusion); }
    bool canUseInteractiveTemp() const { return m_CanUseInteractiveTemp; }  // +0x36

    // +0x48..+0x9C: the camera of a third-person use (behaviour 0x34's enter, 0x100F8520): the
    // default mode (m_CameraModeDefault, with m_CameraActionDefault, m_CameraPivotDefault and its
    // offset, the default blend times and collision) when m_CameraMode is −1, else m_CameraMode
    // with m_CameraPivot (mode 4's object), m_CameraAction (mode 5's), m_CameraCollision,
    // m_CameraFocale, the blend times and m_CameraViewControlled (and its limits)
    struct Camera {
        i32 modeDefault = 0;  // +0x48 m_CameraModeDefault
        i32 actionDefault = 0;  // +0x4C m_CameraActionDefault (a body's container in water writes 0x2C0)
        bool pivotDefault = false;  // +0x50 m_CameraPivotDefault
        Gear::Vec3 pivotDefaultOffset;  // +0x54 m_CameraPivotDefaultOffset
        f32 blendInDefault = 0;  // +0x60 m_CameraBlendInTimeDefault
        f32 blendOutDefault = 0;  // +0x64 m_CameraBlendOutTimeDefault
        bool collisionDefault = true;  // +0x68 m_CameraCollisionDefault
        i32 mode = -1;  // +0x6C m_CameraMode
        u32 pivot = 0;  // +0x70 m_CameraPivot (an object reference)
        i32 action = 0;  // +0x78 m_CameraAction
        bool collision = true;  // +0x7C m_CameraCollision
        f32 focale = -1;  // +0x80 m_CameraFocale
        f32 blendIn = 0;  // +0x84 m_CameraBlendInTime
        f32 blendOut = 0;  // +0x88 m_CameraBlendOutTime
        bool viewControlled = false;  // +0x8C m_CameraViewControlled
        f32 viewLimits[4] = {-1, 1, -1, 1};  // +0x90..+0x9C m_CameraViewControlledLimits (left, right, down, up)
    };

    const Camera& camera() const { return camera_; }
    i32 cameraActionDefault() const { return camera_.actionDefault; }
    void cameraActionDefaultSet(i32 action) { camera_.actionDefault = action; }

    // (a barricade's and a bar's: the door's init and the lock's, 0x101574C0, 0x1016E250)
    void cameraModeDefaultSet(i32 mode) { camera_.modeDefault = mode; }  // +0x48
    void cameraModeSet(i32 mode) { camera_.mode = mode; }  // +0x6C
    bool needToResetAimOrientation() const { return m_needToResetAimOrientation; }  // +0x35

protected:
    // The ControlApplyOn / Off callbacks (0x1017B580 / 0x1017B570 through 0x10179720 / 0x101796F0,
    // hooked on the object's apply events 0x14FFFF / 0x15FFFF): enabled or not
    void enabledSet(bool value) { enabled_ = value; }
    u32 type_ = 0;  // +0x30

private:
    // The templates each AI modifier holds (a door's callback and its locks' share the door's)
    static std::unordered_map<MDF*, std::vector<InteractiveTemplate*>>& holders();

    // FUN_10161CC0: StartUse when there's a player
    void startUseFor(Player* player);

    bool m_needToUseThirdPersonView = false;      // +0x34 m_needToUseThirdPersonView
    bool m_CanUseInteractiveTemp = false;         // +0x36 m_CanUseInteractiveTemp
    bool m_needToResetAimOrientation = false;     // +0x35 m_needToResetAimOrientation
    Camera camera_;                               // +0x48..+0x9C
    std::vector<u32> m_CollisionExclusionObject;  // +0x38 m_CollisionExclusionObject (object references)
    std::vector<OBJ*> exclusions_;                // +0xC4: their objects (null for one that isn't there)
    bool inUse_ = false;                          // +0xA0
    bool enabled_ = false;                        // +0xA1
    bool used_ = false;                           // +0xA2: locks the user
    bool cancelled_ = false;                      // +0xA3
    bool registered_ = false;                     // +0xA4
    Player* user_ = nullptr;                      // +0xA8
    bool selected_ = false;                       // +0xAD
    bool cooldown_ = false;                       // +0xAE: 2 s after a single-press use
    f32 cooldownTime_ = 0;                        // +0xB0
    bool holdArmed_ = false;                      // +0xB4
    f32 holdTime_ = 0;                            // +0xB8
    bool forced_ = false;                         // +0xBC
    std::shared_ptr<const char> life_ = std::make_shared<const char>(0);  // (tools, life)
};

}  // namespace Rabbids
