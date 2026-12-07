#pragma once

#include <array>
#include <memory>
#include <vector>

#include "Gear/Math/Math.h"
#include "Rabbids/Gameplay/Doors/DoorBlocker.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Library/StateMachine.h"
#include "Rabbids/UserInterface/DialogManager.h"

// Door.h (was door.h): the class of every door of the game; its code is Door.cpp, the states' delegates are in
// DoorStates.cpp and its locks are rabbids::DoorBlocker (DoorBlocker.h). Spec: docs/gpe/doors.md,
// docs/gameplay/flow/streaming.md 3, 4.
//
// rabbids::Door (hash 0xFB973B9B, size 0x6B8, registration 0x10158460, constructor 0x10151840,
// vtables 0x10330CC8 / +4 0x10330DA0 / +0x30 0x10330DCC; base rabbids::Entity): every door of the
// game. Its AI turns its own object about its initial Z axis (or slides it) at a speed read from a
// curve, in a small state machine (Closed, Opening, Opened, Closing...); the player opens and
// closes it with E through the embedded rabbids::InteractiveCallback, and it swings away from the
// opener. Its collision object and visuals follow its object (the engine's, CollisionObject/CollisionModifier.h,
// k3d::ObjectPlacement). The fields and states: docs/gpe/doors.md 3-9. The states' delegates are in
// DoorStates.cpp.
//
// The ordinary doors, their sound-field door and their zone's queries, the locks'
// own interactions (rabbids::DoorBlocker), the zombies' damage and shakes, the save, the HUD's
// loading icon and the bash's noise stimulus. The streaming and special gates' answers refuse, as the
// data has none on an ordinary door (docs/gpe/doors.md 12, docs/deviations.md T27).
namespace Rabbids {

class Crossable_Gen;
class DynLoading;

class Door final : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::Door";

    // The states (0x10152FA0) and the events posted
    enum State : i32 {
        kRoot = 4,
        kInit = 5,
        kClosed = 6,
        kClosedIdle = 7,
        kWaitLoading = 8,
        kMoving = 9,
        kOpening = 10,
        kClosing = 11,
        kOpened = 12,
        kDestroyed = 13,
    };

    enum Event : i32 { kTick = 2, kOpen = 6, kClose = 7, kDestroy = 8, kIsOpened = 9, kIsClosed = 10 };

    // D+0x690
    enum Flag : u32 {
        kFlagOpening = 0x1,
        kFlagClosing = 0x2,
        kFlagOpen = 0x4,
        kFlagClosed = 0x8,
        kFlagIdle = 0x10,
        kFlagListed = 0x20,
        kFlagDamageChanged = 0x40,
        kFlagSmash = 0x80,
        kFlagUsed = 0x100,
        kFlagBroken = 0x200,
        kFlagLate = 0x400,
        kFlagAutoOpen = 0x1000,
        kFlagStartSound = 0x2000,
        kFlagSynchro = 0x4000,
        kFlagFieldDoorUnknown = 0x8000,
        kFlagFieldDoorOpen = 0x10000,
    };

    // 0x10151840 with the reflected fields (0x10158460)
    explicit Door(const reflx::View& values);
    ~Door() override;

    // 0x10158460's methods (vt+0x28; Rabbids/Gameplay/Doors/Door.cpp): of its sixteen, the fourteen the
    // scripts call. [I] CallbackPaf (0x10212D40, the hits' paf callback) and
    // BeforeDestroy_InteractiveTemplate_CB (0x10151570) aren't registered (docs/deviations.md T84)
    static void methodsRegister();

    void reset() override;  // vt+0x10 (0x10157F80)
    void init() override;   // vt+0x14 (0x101574C0)
    void start() override;  // vt+0x18 (0x10157260)

    // Tools: the door's state
    i32 state() const { return state_; }               // D+0x69C
    u32 flags() const { return flags_; }               // D+0x690
    f32 progress() const { return progress_; }         // D+0x694
    f32 direction() const { return direction_; }       // D+0x608
    f32 openAngle() const;                              // |the sight's angle from its initial one| (deg)
    const InteractiveCallback& callback() const { return *m_OpenCloseCallback; }
    InteractiveCallback& callback() {
        return *m_OpenCloseCallback;
    }  // ours (co-op): a guest's use of it, run by the host
    const std::vector<DoorBlocker>& locks() const { return m_Locks; }
    std::vector<DoorBlocker>& locksEdit() { return m_Locks; }  // ours (co-op): a lock as the host has it, applied
    i32 lockedMask() const;  // the locks active and on (0x10155610)
    void saveRecord();       // 0x101BFB20 -> 0x10156B20
    i32 fieldBind(u32 layer) const { return fieldBind_[layer & 1]; }  // D+0x620 / +0x624

    // Tools: how many times a stop placed its stuck actors (0x10152730), and the last one's
    // objects in the zone and actors placed (not the DLL's: deviations.md #7)
    struct UnstickReport {
        u32 runs = 0;
        i32 found = 0, placed = 0;
    };

    const UnstickReport& unstickReport() const { return unstickReport_; }

    // --- What a commode's lock and the player's push read (docs/gpe/commodes.md) ---
    // The initial frame (D+0x5AC the sight, D+0x5B8 the rotation axis, D+0x5C4 X, D+0x5D0 the
    // position), which a commode's places are computed in
    const Gear::Vec3& initSight() const { return initSight_; }
    const Gear::Vec3& axis() const { return axis_; }
    const Gear::Vec3& initX() const { return initX_; }
    const Gear::Vec3& initPosition() const { return initPosition_; }

    // 0x100DF3C0: its first lock of type 5 (a commode), null for none
    DoorBlocker* commode();

    // 0x100A7580: open (flag 4) or not shown (m_displayVisual 0)
    bool openOrHidden() const { return (flags_ & kFlagOpen) != 0 || !m_displayVisual; }

    // 0x10155D00 (the minimap's doors, 0x101E91D0): its place's minimap floor (kept, +0x6AC / +0x6B0,
    // until the players list's floors change) has its plan visible (mb_Visible)
    bool minimapFloorShown();

    // Ours (co-op, docs/after-finishing/coop.md 12.10): the door as the host has it: opened-ish (opening or opened) or closed-ish
    // (closing, closed), opened or closed here the way a script's replay does (`direction` the host's -1 or +1)
    void coopApply(i32 hostState, f32 hostDirection);
    // Ours (co-op, coop.md 12.57): a player of the session pulls one of its shelves (behaviour 0x4C, on this machine or another): the
    // door can't be used meanwhile, as alone nobody else could use it during the pull that closed it
    void pullSet(bool on) { pulls_ = on ? pulls_ + 1 : (pulls_ > 0 ? pulls_ - 1 : 0); }
    bool pulled() const { return pulls_ > 0; }

    // Exec_OpenDoor's body (0x10153B50): the open (0x10156000) by the player of that slot (none when
    // the slot isn't active), forced or not, with its sound, in that direction
    void scriptOpen(i32 playerId, bool force, i32 direction);

    // Exec_UnlockAll's body (0x10153CA0): every lock off (0x10155F40), the scanner pickable's +0xCC
    // cleared (0x1001B0F0, 0x101E0620)
    void scriptUnlockAll();

    // --- The other script methods' bodies (DoorStates.cpp, DoorStates.cpp) ---
    bool locked() const;  // 0x10155680 (Test_DoorIsLocked; Test_DoorIsUnlocked its negation): an active lock that's on

    // Exec_Lock's body (0x101539F0, LockDoorParam m_LockMode): mode 0 locks 2 and 3, 1 locks 4 and 5,
    // 2 lock 0, each one there enabled (m_IsEnable 1) and, when off, switched on (0x1016E110(1));
    // then the scanner pickable's +0xCC cleared
    void scriptLock(i32 mode);

    // Exec_RealLock's body (0x10153C20, m_LockId): that lock enabled and switched on as above, the
    // scanner's +0xCC cleared; false (and nothing) for a lock it doesn't have
    bool scriptRealLock(u32 id);

    // Test_DoorUnlockFailed's body (0x10156C50): an active lock's callback showing its timed text
    // (vt+0xE0 > −1)
    bool unlockFailed() const;

    // Test_PlayerTryToOpen's body (0x10155EF0): the player tried it lately (D+0x6A8) or one of its
    // locks (their +0x444)
    bool triedToOpen() const;
    // Ours (co-op, coop.md 12.66): another machine's player tried it (CoopLink::doorTried): as beginCheck's mark
    void coopTriedSet() { triedToOpen_ = 2; }

    // Exec_Break's body (0x101537C0, m_TimeToBreak; none: the time the damage takes): a zombie's hit
    // standing a metre in front of it (+0x64C), the shake and the damage of a frame scaled so it
    // breaks in that time
    void scriptBreak(bool hasTime, f32 timeToBreak);

    // What a lock's switch (DoorBlocker::useEnd, 0x1016E110) asks of its door:
    void padlocksSet(bool on);  // 0x1016E020: every padlock (type 3) switched (0x1016DE80)
    void barricadesSet(bool on);  // 0x1016DF50: every barricade (4) shown (0x1016CE60) or its visual

    // off, then switched
    void lockOpen(Player* user) { open(user, false, true, 0); }  // 0x10156000(user, 0, 1, 0)
    // Ours (co-op, coop.md 12.41): one of the kit's sounds played as the game plays it (0x1003A180, flags −1, 0), and on the session's
    // other machines (CoopLink::doorSound) where only this machine's code plays it
    void sharedSoundPlay(i32 item, bool tracked);
    void locksOff();  // 0x10155F40

    // 0x101E05D0 (the scanner's analysis of a door with a hack lock, docs/gameplay/scanner.md 5): each
    // active lock (0x1016CFE0) armed for the Prepper's hack (0x1016D120)
    void locksHackArm();

    // 0x10152680: the gate's test without the prompt (a DRC hack's end waits for it, 0x1016C0C0): a
    // streaming door's objects, one loaded, the loader not committing; a special door's engine state
    // ([I] as gateOk: it refuses)
    bool hackGateOk() const;

    // +0x1B8 m_InitialState
    i32 initialState() const { return m_InitialState; }

    // 0x10155FE0(opener, fast): the fast close (D+0x6A5) and event 7 (close); the opener isn't read
    void closeFast(bool fast);

    // The zombies' damage bookkeeping (D+0x644 and D+0x640), which the push clears every frame
    // (0x10101A60)
    void damageClear() {
        damage_ = 0;
        damageBlocked_ = 0;
    }

    // +0x644 alone (a barricade's nailing clears it, 0x1016D960)
    void damageSet(f32 amount) { damage_ = amount; }

    // --- The zombies' bash (DoorStates.cpp; the path follower's 0x100A9900) ---
    // 0x101524B0: a zombie's hits on the closed door: on a metal or locked door they only count
    // toward giving up (D+0x640 past 7: D+0x688, the zombies held off for 10 s); on a wooden one
    // they add to the damage once a frame (flag 0x400), with the Boom or Crac sound at each hit
    // (`hit`: the zombie's hit window) and the barricades' damage
    void zombieHit(f32 amount, bool hit);

    // 0x10152ED0: the locks' strength (a used barricade's), −1 with a lock on that isn't one
    f32 damageNeeded() const;
    f32 breaking1() const { return breaking1_; }  // m_breaking1PartTime (+0x26C)
    f32 breaking2() const { return breaking2_; }  // m_breaking2PartTime (+0x270)
    f32 damage() const { return damage_; }  // +0x644
    f32 damageExtra() const { return damageExtra_; }  // +0x658: the locks' strength this frame
    void damageExtraSet(f32 amount) { damageExtra_ = amount; }
    bool displayVisual() const { return m_displayVisual; }

    // +0x688: the zombies gave up on it (a metal or locked door hit for 7 s), for 10 s
    bool zombiesHeldOff() const { return damageTimerOn_; }

    // +0x64C: where the zombie hitting it stands, which the shake and the burst push away from
    void storedOpenerSet(Gear::Vec3 position) { storedOpener_ = position; }

private:
    i32 rank() const override { return 30; }  // vt+0xC4 (0x100A09B0)
    void update1(f32 dt) override;  // vt+0x48 (0x10152090)
    void update3(f32 dt) override;  // vt+0x50 (0x10152040)
    // (vt+0x4C: 0x1019F8A0, nothing)

    // The definition (0x10152FA0)
    void machineBuild();

    // The steps of init() (0x101574C0), in the order it runs them (Door.cpp)
    void interactionValuesForce();  // m_ForceInteractionParams: the callback's and the locks' values
    void savedStateRestore();  // 0x101BDFA0: the save record read, the digicode's number drawn
    void barricadeRuleApply();  // the barricade slots' enable rule (docs/known-bugs.md #36)
    void gatesFind();  // the synchro, streaming and special gates
    void navigationLinkPlace();  // the navigation link and the sound navigation placed
    void machineStart();  // MOTION bodies, the machine started and its first event

    // 0x10156D40: the position and sight kept, the callback enabled while idle and no lock prompt
    // is offered on this side and no hack is armed; a special door 3's prompt hidden
    void callbackEnable();

    // 0x101567B0 (cb+0x188): may the player use it. 0x101569C0 (cb+0x198): the use.
    bool beginCheck(Player* player);
    void use();

    // 0x10156000: opened by `opener` (null: a stored position or player 0's), `force`d through its
    // locks, with the start sound, in a direction (0: m_RotationDirection's)
    void open(Player* opener, bool force, bool sound, i32 direction);

    // 0x10156930: the smash motion (a bash, zombies): item 3 (4 when `hit`), the noise stimulus
    void smash(bool stimulus, bool hit);

    // 0x101563C0 (DoorStates.cpp): the zombies' hits' shake, Closed's last step: the shake curve
    // and the dust by the damage's part; a hit starts a shake (Shake, item 5) that moves the door
    // along its sight away from the hitter by the curve, with the dust's copy at its start
    void shake(f32 dt);

    // 0x10155E20: a copy of the dust template at the door, along its axis, applied and rendered
    void dustSpawn(OBJ* dust);

    // 0x10157260's part: the six dust templates (DAT_103734D0..E4: VFX_Dust_WoodDoor1_Step1..3,
    // VFX_Dust_MetalDoor1_Step1..3), shared by the doors, each looked up once by its key
    static void dustTemplatesLoad();

    // The template of a part (0, 1, 2) for the door's type (wood, metal)
    OBJ* dustTemplate(int part) const;

    // 0x10152730: the actors stuck in its zone placed out of it
    void unstick();

    // The locks (D+0x538, count D+0x53C)
    void scannerClear();  // 0x1001B0F0 + 0x101E0620: the scanner pickable's +0xCC
    bool lockActiveOfType(i32 type) const;  // 0x101526E0
    i32 locksOnMask() const;  // 0x10155610
    bool lockedOtherSide() const;  // 0x10155760
    bool lockPromptHere() const;  // 0x101556F0
    bool lockSideHere(const DoorBlocker& lock) const;  // 0x101529D0
    bool hackArmed() const;  // 0x10155DD0
    bool triggersOk() const;  // 0x10152E60
    bool specialGameState() const;  // 0x10155C90
    bool gateOk();  // 0x10153CD0
    bool streamingLoaded() const;  // 0x10153700
    bool streamingLoading() const;  // 0x10153740
    bool streamingIdle() const;  // 0x10153780
    void streamingRequest(Player* opener);  // 0x10156820

    // 0x10156DF0: the navigation link's state, the sound navigation's type
    void navigationUpdate(f32 dt);

    // 0x10156F50: the sound-field door's open level
    void fieldDoorUpdate(bool open);

    // 0x10156EA0: m_SmashDelay's countdown after a use
    void smashDelayUpdate(f32 dt);

    // 0x10098A10 + the allowed angle: the callback's prompt for a moving or open door, or a closed one
    void promptOpenSide();
    void promptClosedSide();

    // The states' delegates (DoorStates.cpp)
    void closedEnter();  // 0x10153F50
    void closedExit();  // 0x10154070
    void closedUpdate(f32 dt);  // 0x10153D40
    void waitLoadingExit();  // 0x101555D0
    void waitLoadingUpdate();  // 0x10155500
    void movingEnter();  // 0x101547F0
    void movingExit();  // 0x10154890
    void openingEnter();  // 0x10155140
    void openingExit();  // 0x101554E0
    void openingUpdate(f32 dt);  // 0x10154A90
    void closingEnter();  // 0x101545C0
    void closingExit();  // 0x101546A0
    void closingUpdate(f32 dt);  // 0x10154080
    void openedEnter();  // 0x10154930
    void openedExit();  // 0x10154A50
    void destroyedEnter();  // 0x101546C0
    bool waitDone() const;  // 0x101547C0
    bool streamingClose() const;  // 0x10154910

    // The translation's direction (m_TranslateDirection: the object's current axes)
    Gear::Vec3 translateDirection() const;

    // MOTION's bodies switched (body 0 and 1, physics::Interface vt+0x2C; none here)
    void bodiesSet(bool body0, bool body1);

    // Reflected fields (D+0x1A8..)
    i32 m_DoorType = 0;  // +0x1A8 m_DoorType: 0 wood, 1 metal, 2 fake
    bool m_displayVisual = true;  // +0x1AC m_displayVisual
    i32 m_OpeningType = 0;  // +0x1B0 m_OpeningType: 0 rotation, 1 translation
    i32 m_RotationDirection = 2;  // +0x1B4 m_RotationDirection
    i32 m_InitialState = 0;  // +0x1B8 m_InitialState
    bool m_AutoOpening = false;  // +0x1C0 m_AutoOpening
    size_t m_NeededTriggers = 0;  // +0x1C4 m_NeededTriggers (count +0x1CC)
    i32 m_LogicalConnector = 0;  // +0x1D4 m_LogicalConnector
    std::array<u32, 2> m_DynLoadingObject{};  // +0x1D8 m_DynLoadingObject
    std::array<DynLoading*, 2> dynLoadingObjects_{};  // +0x670 / +0x674: their rabbids::DynLoading
    bool forceInteractionParams_ = true;  // +0x1E8
    std::array<bool, 10> m_SpecialDoor1{};  // +0x1E9.. m_SpecialDoor1..10
    i32 m_RotationType = 1;  // +0x1F4 m_RotationType
    f32 m_RotationTime = 2;  // +0x1F8 m_RotationTime
    MathCurve* m_CurveSpeed = nullptr;  // +0x1FC m_CurveSpeed
    MathCurve* m_CurveSpeed_RotationClose = nullptr;  // +0x204 m_CurveSpeed_RotationClose
    f32 m_RotationAngle = 90;  // +0x20C m_RotationAngle (deg)
    MathCurve* m_TranslateCurveSpeed = nullptr;  // +0x210 m_TranslateCurveSpeed
    i32 m_TranslateDirection = 0;  // +0x218 m_TranslateDirection
    f32 m_TranslateMove = 1;  // +0x21C m_TranslateMove
    f32 m_SmashDelay = 1;  // +0x234 m_SmashDelay
    i32 smashRotationType_ = 1;  // +0x238
    f32 smashRotationTime_ = 0.5f;  // +0x23C
    MathCurve* m_SmashCurveSpeed = nullptr;  // +0x240 m_SmashCurveSpeed
    bool smashDestroy_ = true;  // +0x248
    MathCurve* m_Shake_Slight = nullptr;  // +0x254 m_Shake_Slight
    MathCurve* m_Shake_Heavy = nullptr;  // +0x264 m_Shake_Heavy
    f32 breaking1_ = 4, breaking2_ = 3;  // +0x26C, +0x270
    f32 damageToPlayer_ = 5;  // +0x274
    std::unique_ptr<InteractiveCallback> m_OpenCloseCallback;  // +0x278 m_OpenCloseCallback
    StringStruct textOpen_, textClose_, textLockedOtherSide_;  // +0x4E8, +0x4FC, +0x510
    std::vector<DoorBlocker> m_Locks;  // +0x534 m_Locks
    Gear::Vec3 m_NavlinkOffset;  // +0x544 m_NavlinkOffset
    f32 navlinkHeavyDoorDelay_ = 15;  // +0x550
    // +0x554 m_Audio_CrossableType: the default 0x200 is the closed door's navigation type (kCrossableTypeShut in
    // Door.cpp; the reset sets 0x200 or 1 by the sound navigation modifier)
    i32 m_Audio_CrossableType = 0x200;
    bool m_IsDoorImpactSoundBind = true;  // +0x558 m_IsDoorImpactSoundBind
    bool m_ForceFullUpdate = false;  // +0x559 m_ForceFullUpdate

    // Run-time (D+0x55C..)
    MDF* motion81_ = nullptr;  // +0x55C: a class-81 modifier (no door has one)
    MDF* padlock_ = nullptr;  // +0x560: visual ID 10
    MDF* zone_ = nullptr;  // +0x564: the zone (class 0x13)
    f32 savedAllowedAngle_ = 0;  // +0x568
    StateMachine machine_;  // +0x56C (definition) / +0x584 (running)
    Gear::Vec3 initSight_, axis_, initX_, initPosition_;  // +0x5AC, +0x5B8, +0x5C4, +0x5D0
    Gear::Vec3 openSightPlus_, openSightMinus_;  // +0x5DC (+1), +0x5E8 (−1)
    Gear::Vec3 positionCopy_;  // +0x5F4
    f32 turned_ = 0;  // +0x600: the angle turned (deg), as the last step measured it
    f32 smashTimer_ = 0;  // +0x604
    f32 direction_ = 1;  // +0x608
    f32 shakeTimer_ = 0;  // +0x60C
    bool shaking_ = false;  // +0x610: a hit shakes it (the timer +0x60C); Moving's enter puts it back
    MathCurve* shakeCurve_ = nullptr;  // +0x614: the shake's curve (+0x254 / +0x264)
    bool shakeSoundOnce_ = false;  // +0x61C
    i32 fieldBind_[2] = {-1, -1};  // +0x620 / +0x624: its bind's UID on each layer
    MDF* field_[2] = {};  // +0x628 / +0x630: the field it was found in, per layer
    OBJ* fieldHandle_[2] = {};  // +0x62C / +0x634: that field's object (its handle)
    Crossable_Gen* navlink_ = nullptr;  // +0x638
    Crossable_Gen* soundNav_ = nullptr;  // +0x63C
    f32 damage_ = 0, damagePrev_ = 0, damageExtra_ = 0;  // +0x644, +0x648, +0x658
    f32 damageBlocked_ = 0;  // +0x640: the hits on a door that won't break
    bool hitLatch_ = false;  // +0x65C: a hit's sound and shake taken
    OBJ* dust_ = nullptr;  // +0x668: the dust template of the damage's part
    Gear::Vec3 storedOpener_;  // +0x64C
    bool hitEnemies_ = false;  // +0x65D
    u32 updates_ = 0;  // +0x660
    f32 navDelay_ = 0;  // +0x664
    bool streaming_ = false;  // +0x66C
    bool special_ = false;  // +0x678
    i32 specialId_ = -1;  // +0x67C
    bool saveOnState_ = true;  // +0x680: open/closed changes; lock saves remain enabled
    i32 locksMask_ = 0;  // +0x684
    bool damageTimerOn_ = false;  // +0x688
    f32 damageTimer_ = 0;  // +0x68C
    u32 flags_ = 0;  // +0x690
    f32 progress_ = 0;  // +0x694
    i32 previousState_ = kInit;  // +0x698
    i32 state_ = kInit;  // +0x69C
    bool fastClose_ = false;  // +0x6A5
    i32 pulls_ = 0;  // ours (co-op): the shelf pulls under way in the session (pullSet)
    u32 triedToOpen_ = 0;  // +0x6A8
    i32 minimapFloorsFrame_ = -1;  // +0x6AC: the players list's floors' frame its floor was found at
    i32 minimapFloor_ = -1;  // +0x6B0: its minimap floor's index (−1 none)
    UnstickReport unstickReport_;  // (tools)
};

}  // namespace Rabbids
