#pragma once

#include <array>
#include <vector>

#include "Abi/Handles.h"
#include "Abi/UserManager.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Puppet/SoftCol.h"
#include "Rabbids/Puppet/Steering.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::HumanPuppetThird (hash 0x8DD9F12E, size 0xB50, registration 0x10084230, constructor
// 0x1007CF00, vtable 0x103233F8; base rabbids::HumanPuppet): the survivor's third-person body,
// Player_Fixed_Part_third.obj's AI (Puppet_Daren_Third($38D)_1.reflx) on a copy of the survivor's
// third-person template (0x102BC930(…, 2)), which SetupPuppets (0x100E47B0) makes the actor's puppet
// while a view shows the player from the outside (the backpack's kneel, the death, the grabs'
// kills). It keeps its own body frame (+0xAE4) turned by the steering, a look and pitch (+0x6EC,
// +0x6F4), the steering into its DYN, the head's and the camera box's matrices (+0x668, +0x6A8) the
// camera reads, and its aiming IK at the end of the object pass. docs/player.md, The survivor's
// puppets.
namespace Rabbids {

class GenericActionMap;

class HumanPuppetThird final : public HumanPuppet {
public:
    // vt+0x138 (0x1007EBA0): the loot action supplies the approach distance.
    void interactionFrameAdjust(Gear::Mat4& frame, i32 action) const override {
        HumanPuppet::interactionFrameAdjust(frame, action, kLootAction);
    }

    static constexpr const char* kClassName = "rabbids::HumanPuppetThird";

    // The loot action of HumanThirdActionKit (0x1007EBA0), passed as HumanPuppet's lootAction
    static constexpr i32 kLootAction = 0x102;

    // The FX items the puppet keeps (m_FXItemsList's three)
    static constexpr size_t kFxItemCount = 3;

    // The live puppet's values (0x10084230's fields over the class's defaults)
    explicit HumanPuppetThird(const reflx::View& puppet);
    ~HumanPuppetThird() override;

    // vt+0x10 (0x10276570, the Puppet's reset)
    void reset() override { puppetReset(); }

    // vt+0x14 (0x1007F890): HumanPuppet's init (0x10072C50, with the base's 0x10263C20: the action
    // kit, the third-person generic-action map, the table, the sound helper), the skeleton
    // (component 6, +0x1FC) and DYN (21, +0x1F8), the steering's init (0x102827D0: its DYN, the
    // crossable bits 0x40000002 through vt+0xB8, its variations), the soft collision (0x100130E0),
    // the head's and the camera box's matrices (Head 0x07C159A2 into +0x668, CamBox 0x9AB57F8A into
    // +0x6A8), the pitch 0 and the look to rebuild, the look and its up the object's sight and
    // banking (+0x6F4, +0x700), the aiming IK's table and turns (+0x70C..+0x794), the aiming
    // blend (+0x5DC) 0, the room ahead (+0xAE0) FLT_MAX, the hammer's link (+0x2F8) −1, the body
    // frame's sight (+0xB2C) the object's, then the effects' reset (vt+0x1C4)
    void init() override;

    // vt+0x18 (0x1007F840): BeforeDestroy_CB on its AI modifier, AfterAction_CB on the action kit
    // (0x2FFFF), its user-manager listener (+0x300) on event 0x2000 (the object pass's end)
    void start() override;

    // vt+0x1C (0x10251910): vt+0x48 (0x10071BE0: the delegate), vt+0x4C (0x10271390: the kit merge
    // when asked, the ground timer, vt+0x6C, vt+0x78)
    void update(f32 dt) override;

    // vt+0x144 (0x1007DCC0): the third-person generic-action map (global map 10), filled once from
    // the kit (98 adds)
    static GenericActionMap* genericActionsGet(MDF* kit);

    // vt+0x58 (0x1007DA00, HumanPuppetThird.cpp): list 4000's ids, with the SFX manager
    // (the AI manager's +0x4C): 100 its template at the Neck's (0x8023796D) matrix, 0x6D at
    // 0x8F39FA4E's, each linked to that bone (0x102728D0, can be destroyed)
    void effectSpawnSignal(i32 id) override;

    // vt+0x1C4 (0x1007EB30): the FX items' lists (m_FXItemsList's three, +0x5F0) whose effects run
    // (+0x24 each) stopped: the channel off (0x102742D0(channel, 0, 0x7F)) and each effect object let
    // go (0x10272820)
    void humanEffectsReset() override;

    // The FX items (m_FXItemsList, +0x5F0 + 0x28 i). The survivor's (Puppet_Daren_Third($38D)_1):
    // 0 channel 12 with three effects, 1 the rain (06D1134C on both shoulders, 06D11350 on the
    // head), 2 the water curtain (06D114E1, 06D114DD); docs/gameplay/weather.md 2.
    // 0x1007E9E0: every running item stopped first (vt+0x1C4), then the item's channel on (when
    // not 0, 0x102742D0(channel, 1, 0x7F)), each spawner's effect made on its bone (0x102728D0, no
    // matrix, destroyable with autokill) and those without autokill kept; running (+0x614)
    void fxItemStart(i32 itemIndex);

    // 0x1007EAB0: a running item's channel off, its kept effects let go (0x10272820), stopped
    void fxItemStop(i32 itemIndex);
    bool fxItemRunning(i32 itemIndex) const {
        return itemIndex >= 0 && itemIndex < i32(kFxItemCount) && fxItems_[size_t(itemIndex)].running;
    }

    // 0x1007E8C0: item 1's kept effects' particle emitters: ID 1 on with `light`, the others with
    // `heavy` (PAR_SubFX_Seti 0x3A)
    void fxRainPhase(bool light, bool heavy);
    size_t fxItemEffects(i32 itemIndex) const {  // (tools) the kept effects
        return itemIndex >= 0 && itemIndex < i32(kFxItemCount) ? fxItems_[size_t(itemIndex)].spawned.size() : 0;
    }

    // vt+0xA0 (0x1007F260): HumanPuppet's (0x10072850), then the aiming blend (+0x5DC) 0
    void stateFrom(Puppet& old) override;

    // vt+0x54 (0x10071D10): HumanPuppet's signals
    void signals() override { humanSignals(); }

    // vt+0x15C (0x1007DC30): the camera box's matrix (+0x6A8), as AfterAction_CB and the object
    // pass's end cache it, which the camera's view starts from
    const Gear::Mat4& camBox() const { return camBox_; }
    Gear::Mat4 headFrame() const override { return camBox_; }

    // vt+0xF4 (0x1007EEA0): the head's matrix (+0x668, the object pass's end's cache)
    const Gear::Mat4& headMatrix() const { return head_; }
    const Gear::Mat4& headFrameCached() const override { return head_; }

    // vt+0xF0 (0x1007EF30): the head's position (+0x698)
    Gear::Vec3 headPosition() const { return {head_.m[12], head_.m[13], head_.m[14]}; }

    // vt+0xE4 / +0xE8 / +0xEC (0x1007EE40, 0x1007EE50, 0x1007EE30): the body frame's X axis, sight
    // and up (+0xAE4, +0xAF4, +0xB04)
    Gear::Vec3 frameAxis(int row) const { return {frame_.m[row * 4], frame_.m[row * 4 + 1], frame_.m[row * 4 + 2]}; }

    // vt+0xFC / +0x100 (0x1007EE80, 0x1007EE70): the look and its up (+0x6F4, +0x700), rebuilt
    // first (0x1007F0C0) when asked (+0x6F0): the frame's up turned by −the pitch about its X axis,
    // the look its cross with X
    Gear::Vec3 look() override;
    Gear::Vec3 lookUp() override;

    // vt+0x104 (0x1007EE90): the pitch (+0x6EC)
    f32 pitch() const override { return pitch_; }

    // vt+0x108 (0x1007F1B0): the look, its up and the pitch set as they are
    void lookSet(Gear::Vec3 look, Gear::Vec3 up, f32 pitch) override;

    // vt+0xA4 (0x10076750): the steering's maximum speed
    f32 maxSpeed() const override { return m_Steering.maxSpeed(); }

    // vt+0xB0 (0x1007EF60): the steering's measured velocity (+0x4D8.. × +0x500)
    Gear::Vec3 steeringVelocity() const override { return m_Steering.measuredVelocity(); }

    // vt+0xBC / +0xC0 (0x1007F220, 0x1007EE60): the steering's acceleration scale (+0x514)
    void accelScaleSet(f32 scale) override { m_Steering.accelScale = scale; }
    f32 accelScale() const override { return m_Steering.accelScale; }

    // vt+0xD4 (0x1007EF50): the steering (+0x304)
    Steering& steeringMutable() override { return m_Steering; }
    const Steering& steering() const { return m_Steering; }

    // vt+0xE0 (0x1007EF40): the soft collision (+0x55C)
    sharedLib::SoftCol* softColGet() override { return &m_SoftCol; }

    // vt+0xD8 (0x1007F280): HumanPuppet's placement (0x10072BF0), the steering's reset (0x10282410)
    // and the object's matrix read (vt+0x3C)
    void place(const SteeringTarget& target) override;

    // vt+0x188 (0x1007F830 -> 0x10072C20)
    void weaponSet(Weapon_Entity* weapon) override { HumanPuppet::weaponSet(weapon); }

    // vt+0x190 (0x1007DBD0): the request cleared (+0x2A8); the kit of the weapon held (its object's
    // action kit of ID 5) merged into the puppet's over actions 20 to 100 (ACT_KitMerge flags 0)
    void kitMerge() override;

    // vt+0x1A0 (0x1007F080): the gait (+0x2B0); 1 also running (+0x512, the steering's +0x20E) and
    // +0xB40 0; 0 and 2 not running
    void setGait(int gait) override;

    // vt+0x1C8 / vt+0x1CC (0x1007F070, 0x1007F060): the view mode (+0xB3C)
    void viewModeSet(i32 mode, f32 time) override { (void)time, viewMode_ = mode; }
    i32 viewMode() const override { return viewMode_; }

    // vt+0x17C (0x1007EFC0): a jump: +0x6E8 set, the DYN's vertical speed `vz` (DYN_SpeedGet /
    // DYN_SpeedSet)
    void jump(f32 vz);

    // Ours (co-op, PlayableActorRemote.cpp): a remote player's body has no weapon, so its aiming IK, which turns the spine and the
    // head toward the aim (the owner's look) within the original's limits and reaches the hands for the weapon's props, runs
    // for the spine and the head and leaves the arms to the animation, whatever the action's flags say
    void remotePadSet(OBJRef* pad) { remotePad_ = pad; }
    void remoteViewSet(bool on) { remoteView_ = on; }
    void remoteAimSet(bool on) { remoteAim_ = on; }
    // Ours (co-op, coop.md 12.59): another player's body that moves faces its look all the time (movementStep follows it at once), so
    // a strafe walks sideways under a body that keeps facing ahead; standing, use the scanner steps
    void remoteFaceLookSet(bool on, bool canStep) {
        remoteFaceLook_ = on;
        remoteCanStep_ = canStep;
    }
    void remoteLook(f32 dt);
    void remoteMoveSet(const Gear::Vec3& velocity) { strideVelocity_ = velocity; }
    // ... and crouched as its owner is (a crouch area's crouch: its first person's hips drop, metres, 0 standing; remoteStride squats it)
    void remoteCrouchSet(f32 drop) { crouchDrop_ = drop; }
    // ... and its steps' sounds walking or running as its owner's (its first person's gait, HumanPuppet::gait, 1 running: the
    // original's footsteps pick the run's by it, 0x10075D60), not by the speed
    void remoteRunSet(bool running) { remoteRunning_ = running; }
    f32 crouchShare() const;  // how far into the crouch, 0 standing to 1 down
    void remoteStride(f32 dt);
    void remoteShotKick(f32 degrees);
    f32 recoilDegrees() const { return recoilDegrees_; }
    // ... a whole-body clip (remoteWholeClipSet) lowered or raised as one so its lower foot is on the floor: a first person's clip has its
    // hips where the camera wants them, and its stomp lands below the standing foot (coop.md 12.72)
    void remoteGroundFit();
    void remoteVaultStart(const Gear::Vec3& origin) { vaultOrigin_ = origin; vaultLanding_ = 0.0f; }
    void remoteVaultLand(f32 dt);
    void remoteVaultFit(Gear::Mat4 hips, f32 lowest, bool climb);
    f32 strideBlend() const { return strideBlend_; }
    f32 stridePhase() const { return stridePhase_; }
    const Gear::Vec3& strideVelocity() const { return strideVelocity_; }
    // ... the arms swing with the legs unless the hands hold a weapon (its kit's actions pose them)
    void strideArmsSet(bool free) { strideArmsFree_ = free; }
    // ... a weapon's clip, played on this body, is the first person's: its spine, head and legs are posed for a camera (the animators
    // bent them out of the way of the arms). Masked, only the clip's arm bones are the body's, as the clip has them: the hips, the
    // spine, the head, the face and the legs are the standing idle's (then the gait's and the look's) (docs/after-finishing/coop.md 12.19)
    // The arms keep the clip's own orientation in the body (the clip's chest's, which the first person's camera holds level, so a weapon points
    // ahead and not at the ground) turned by the look: fully while the weapon is aimed (`aimed`), as the spine takes it while it is held
    enum class SupportGrip { None, Draw, Hold, LongStock, ScopedRifle, ScopedBow, DoubleBarrel, Pump, PumpEnd, BarrelReload, BenelliReload, Reload, Melee, Independent };
    void remoteMaskSet(bool masked, bool aimed = false, SupportGrip supportGrip = SupportGrip::None) {
        supportGrip_ = supportGrip;
        remoteMasked_ = masked;
        armsAimWanted_ = aimed ? 1.0f : 0.0f;
    }
    // ... the scanner's clips are the game's own on this body (both hands on the pad): no look-at or arms' retarget of ours, the game's own
    // aiming IK where the clip's custom flags ask for it (0x20: the scanner's, objectPassEnd)
    void remoteOwnClipSet(bool on) { remoteOwnClip_ = on; }
    // ... and a clip that is the whole body's (its owner's finishing blow, whose stomp is the legs': coop.md 12.72): none of ours on it at
    // all, no mask, gait, look, arms or shoulders, the game's own aiming IK where the clip asks for it
    void remoteWholeClipSet(bool on, f32 ladderPhase = -1.0f) {
        remoteWholeClip_ = on;
        remoteLadderPhase_ = ladderPhase;
    }
    // ... and with the cricket bat in its hands its shoulders raised (the user's ask: the bat's clip holds them low, the neck stretched
    // over them; coop.md 12.46), and lowered a little while a weapon is aimed (12.48)
    void remoteShouldersRaiseSet(bool on) { shouldersRaiseWanted_ = on ? 1.0f : 0.0f; }
    // Ours (co-op, coop.md 12.55): its owner readies a melee weapon (holds the aim with it): the shoulders up a little more, no aim's drop
    void remoteMeleeReadySet(bool on) { meleeReadyWanted_ = on ? 1.0f : 0.0f; }
    void remoteShouldersRaise(f32 dt);
    void shoveRestart() { shoveTime_ = 0.0f; }  // a new shove's arms start from the guard
    void remoteShoveTrace() const;
    void remoteShoveArms(f32 dt);  // a bare shove's arms, drawn here (HumanPuppetThirdRemote.cpp)
    f32 aimYaw() const { return aimYawWanted_; }
    bool idleKnown() const { return idleKnown_; }
    // Ours (co-op, [I], docs/deviations.md T533): a remote body's own standing idle plays at three quarters of its clip's speed, the
    // played clip (unarmed) as the clip sampled under a weapon's arms (armed); the user found the clip's own speed too quick on a body
    // that a camera looks at from outside
    static constexpr f32 kRemoteIdleSpeed = 0.75f;
    f32 idleClock() const { return idleClock_; }  // s into the idle's loop while a weapon's clip has the arms
    f32 idleSpan() const { return idleSpan_; }    // that loop's length
    f32 faceClipMoved() const {
        return faceClipMoved_;
    }  // how far a weapon's clip moved the face off the idle's (the last masked frame)
    f32 faceKept() const { return faceKept_; }  // how far the face is off the idle's after the mask
    void remoteArmsBegin();
    void remoteArmsEnd();
    f32 strideRun() const { return strideRun_; }
    f32 strideSprint() const { return strideSprint_; }
    f32 strideSpeed() const { return strideSpeed_; }
    u32 strideSteps() const { return strideSteps_; }
    // A foot of the gait (0 left, 1 right): where the gait put it (world), whether it is on its plant, and its roll
    const Gear::Vec3& strideFootWorld(int foot) const { return strideFoot_[foot].world; }
    bool strideFootStance(int foot) const { return strideFoot_[foot].stance; }

    // vt+0x14C (0x1007F7D0): the depth range (draw mask 0x100) with the outfit's (Shape_Manager
    // 0x1007F720: its +0xA0 / +0xA1 / +0xA2) on a table and `on`, else the object's visuals'
    // (0x10275430)
    void depthRangeSet(bool on, bool shapes) override;

private:
    // The listener the puppet registers with the user manager (+0x300, vtable 0x103235F8): event
    // 0x2000 (0x1007FBA0, human_puppet_third_ik.cpp)
    struct User final : LyNUser {
        HumanPuppetThird* puppet = nullptr;
        void objectPassEnd() override { puppet->objectPassEnd(); }
    };

    // AfterAction_CB (0x1007CED0 -> 0x1007D9D0): the camera box's matrix (CamBox) into +0x6A8
    static void callbackAfterAction(ai::Model* puppet);

    // BeforeDestroy_CB (0x10073BD0 -> 0x10074AB0): the listener (+0x300) out of the user manager
    static void callbackBeforeDestroy(ai::Model* puppet);

    // 0x1007FBA0 (the object pass's end, while the object applies: vt+0x68 of the object's base):
    // the steering's root motion and DYN push (0x1027FAF0) with TIME's dt, its per-frame states
    // cleared (0x10280C20), the table +0x200 kept (+0x264 of the listener: the puppet's +0x564);
    // the aiming IK while the action's custom flags have 0x20 (its blend +0x5DC up at 20/s), else
    // its blend down at 20/s; while it has run (+0xADC), the bones blended from the animation's
    // toward the IK's by it; then the head's and the camera box's matrices cached (+0x668, +0x6A8)
    void objectPassEnd();

    // The animation's locals of the bones the aiming IK sets, as 0x1007FBA0 reads them first: the
    // spine's three, the shoulders' two (right, left), the right arm's and the left arm's three,
    // Neck and Head
    struct AimingLocals {
        Gear::Mat4 spine[3], shoulder[2], rightArm[3], leftArm[3], neck, head;
    };

    // 0x1007FBA0's flag-0x20 branch (human_puppet_third_ik.cpp): the aim's turns of the spine and
    // shoulders, the arms' chains to their hands' targets and the head's turn, set on the skeleton
    // and kept (+0x79C..+0xADB)
    void aimingIk(f32 dt);
    void aimingSpine(f32 dt, f32 yaw, f32 pitch);
    void aimingHead(f32 dt, const Gear::Vec3& target);
    void remoteLookPose(f32 dt);
    void remoteTurnStep(f32 dt);
    void remoteTurnLegs();
    void remoteRecoil(f32 dt);
    f32 recoilDegrees_ = 0.0f;
    f32 recoilVelocity_ = 0.0f;
    f32 recoilTwist_ = 0.0f;  // trailing shoulder rotation, radians

    // 0x1007FBA0's end while the IK has run (+0xADC): each bone from the animation's local toward
    // the kept one by the blend (+0x5DC) and set back
    void aimingPoseBlend(AimingLocals& anim);

    // vt+0x6C (0x1007F490): the body frame (+0xAE4) turned toward the target's sight by the
    // steering's sight (0x1027E6E0, its own rates +0xB24) and placed at the object; +0x268 its yaw
    // rate; the pitch from the target's look, ±60°, +0x26C its rate; the soft collision's push; the
    // target's sight kept toward the object's while its angle stays below 0.8 rad (then followed at
    // 40/s until below 0.3); the frame's look (+0xB2C) toward the target's look at 15/s; the object
    // turned (0x1027F1E0); the steering's update (0x1027F580); +0x264 the measured speed; the
    // repulsive zones (0x10276F90)
    void movementStep(f32 dt);

    // vt+0x78 (0x1007F2B0): the action request (0x102751A0 -> vt+0x134), then the hammer: shown and
    // linked to RightProp1 (0x9820BF06, turned −π/2) while the action has signal list 0x177A,
    // hidden and unlinked after
    void animationStep(f32 dt);

    // 0x1007F0C0
    void lookRebuild();

    // m_FXItemsList's items (+0x5F0, 0x28 each): mat (+0), m_EffectSpawners (+8: {obj, bone,
    // autokill}, 16 bytes each), m_SpawnedEffects (+0x18), m_Running (+0x24)
    struct FXSpawner {
        u32 obj = 0;
        u32 bone = 0;
        bool autokill = false;
    };

    struct FXItem {
        i32 channel = 0;
        std::vector<FXSpawner> spawners;
        std::vector<OBJRef*> spawned;
        bool running = false;
    };

    std::array<FXItem, kFxItemCount> fxItems_;
    User user_;                          // +0x300
    Steering m_Steering;                  // +0x304 m_Steering
    sharedLib::SoftCol m_SoftCol;         // +0x55C m_SoftCol

    // The aiming IK's fields (0x10084230): the curves from the aim's yaw (horizontal) and pitch
    // (vertical) to each spine bone's and the shoulders' turns, from the head's angle to the aim to
    // its turn, and the speeds the turns follow them at; the init copies them into its table
    // (+0x718..+0x768, +0x5BC.. read in place)
    MathCurve* m_VerticalAiming_Spine0[3] = {};          // +0x580 m_VerticalAiming_Spine0..2
    MathCurve* m_HorizontalAiming_Spine0[3] = {};        // +0x598 m_HorizontalAiming_Spine0..2
    f32 m_Aiming_BlendSpeed_Spine0[3] = {0, 0, 0};              // +0x5B0 m_Aiming_BlendSpeed_Spine0..2
    MathCurve* m_VerticalAiming_Shoulder = nullptr;     // +0x5BC m_VerticalAiming_Shoulder
    MathCurve* m_HorizontalAiming_Shoulder = nullptr;   // +0x5C4 m_HorizontalAiming_Shoulder
    f32 m_Aiming_BlendSpeed_Shoulder = 0;                      // +0x5CC m_Aiming_BlendSpeed_Shoulder
    MathCurve* m_Aiming_Head = nullptr;                 // +0x5D0 m_Aiming_Head
    f32 m_Aiming_BlendSpeed_Head = 0;                          // +0x5D8 m_Aiming_BlendSpeed_Head
    f32 m_Aiming_Blend_Factor = 0;                // +0x5DC m_Aiming_Blend_Factor (the init's 0)
    Gear::Mat4 head_;                    // +0x668: Head's world matrix
    Gear::Mat4 camBox_;                  // +0x6A8: CamBox's world matrix
    f32 pitch_ = 0;                      // +0x6EC
    bool lookDirty_ = true;              // +0x6F0
    Gear::Vec3 look_, lookUp_;           // +0x6F4, +0x700
    bool jumped_ = false;                // +0x6E8

    // The aiming IK's turns (the init's 0): each spine bone's by the yaw and by the pitch (+0x748..),
    // the shoulders' (+0x774 yaw, +0x778 pitch), the head's (+0x794)
    f32 spineAngles_[3][2] = {{0, 0}, {0, 0}, {0, 0}};
    f32 shoulderAngles_[2] = {0, 0};
    f32 headAngle_ = 0;
    bool turning_ = false;               // +0x798: the target's sight follows the object's no more

    // The aiming IK's pose, the locals it set last: the spine's (+0x79C), the shoulders' (+0x85C
    // right, +0x89C left), the left arm's (+0x8DC), the right arm's (+0x99C), Neck's (+0xA5C) and
    // Head's (+0xA9C)
    Gear::Mat4 spinePose_[3];
    Gear::Mat4 shoulderPose_[2];
    Gear::Mat4 leftArmPose_[3];
    Gear::Mat4 rightArmPose_[3];
    Gear::Mat4 neckPose_, headPose_;
    f32 remoteSpineAngles_[3][2] = {};
    f32 remoteHeadAngle_ = 0;
    f32 chestYaw_ = 0.0f;
    f32 chestPitch_ = 0.0f;
    Gear::Vec3 strideVelocity_{};  // ours (co-op): a remote body's velocity (world, m/s), from its poses (remoteStride)
    Gear::Vec3 strideWay_{0.0f, 1.0f, 0.0f};  // the way it moves in its object's space, the swing's across
    f32 stridePhase_ = 0.0f;  // turns: 0 to 1 over a cycle of two steps
    f32 strideBlend_ = 0.0f;
    f32 strideSprint_ = 0.0f;  // sprint posture over the normal jog
    f32 strideRun_ = 0.0f;  // 0 a walk, 1 a run
    f32 strideSpeed_ = 0.0f;
    u32 strideSteps_ = 0;
    f32 crouchDrop_ = 0.0f;  // ours (co-op): the owner's crouch hips drop, m
    bool remoteRunning_ = false;  // ours (co-op): the owner's gait is the run (its steps' sounds the run's)
    bool strideArmsFree_ = true;
    bool remoteMasked_ = false;
    SupportGrip supportGrip_ = SupportGrip::None;
    OBJRef* remotePad_ = nullptr;
    bool remoteView_ = false;
    f32 reloadRelease_ = 0.0f;
    void remoteAimStance(f32 dt);
    f32 aimStance_ = 0.0f;
    f32 scopeBlend_ = 0.0f;
    f32 stockBlend_ = 0.0f;
    Gear::Vec3 reloadTurn_{};  // smoothed neck/head rotation in body space, radians
    f32 reloadReach_ = 0.0f;
    f32 mineGrip_ = 0.0f;
    f32 supportBlend_ = 0.0f;
    bool remoteOwnClip_ = false;
    Gear::Vec3 vaultOrigin_{};
    f32 vaultLanding_ = 0.0f;
    f32 remoteLadderPhase_ = -1.0f;
    bool remoteWholeClip_ = false;  // ours (co-op): remoteWholeClipSet's
    Gear::Mat4 chestInClip_;  // the clip's chest (Spine2) in the object's space, before the mask (remoteArmsBegin)
    f32 idleClock_ = 0.0f;  // s into the idle's clip while a weapon's clip has the arms
    f32 idleSpan_ = 0.0f;  // the idle loop's length
    f32 armsAim_ = 0.0f;  // 1 the arms follow the whole look (aimed), 0 as the spine does
    f32 armsAimWanted_ = 0.0f;
    bool remoteCanStep_ = false;
    bool facingInitialized_ = false;
    bool turnFading_ = false;
    i32 turnClip_ = -1;
    f32 turnClock_ = 0.0f;
    f32 turnSpan_ = 0.0f;
    f32 turnStartYaw_ = 0.0f;
    f32 turnWeight_ = 0.0f;
    bool remoteFaceLook_ = false;  // ours (co-op): remoteFaceLookSet
    f32 shouldersRaise_ = 0.0f;  // ours (co-op): 0 to 1, the bat's raised shoulders
    f32 shouldersRaiseWanted_ = 0.0f;
    f32 meleeReadyWanted_ = 0.0f;  // ours (co-op): remoteMeleeReadySet's, 0 or 1
    f32 meleeReady_ = 0.0f;  // ours (co-op): eased toward it at kShoulderRaiseRate
    bool idleKnown_ = false;  // the standing idle's locals of the masked bones were kept
    static constexpr int kMaskedBoneCount = 12;
    Gear::Mat4 idleLocal_[kMaskedBoneCount];  // ... (hips, spine, head, legs)
    Gear::Mat4 idleArm_[8];  // the idle's shoulders, upper arms, forearms and hands (a bare shove starts from them)
    f32 shoveTime_ = 0.0f;  // s into a bare shove's arms
    static constexpr int kFaceBoneCount = 33;
    Gear::Mat4
        idleFace_[kFaceBoneCount];  // the idle's face (the first person's clips move the jaw and the lips on their own)
    Gear::Mat4 idleFaceNow_
        [kFaceBoneCount]{};  // the idle's face as sampled this frame (remoteArmsBegin), which the mask keeps
    f32 faceClipMoved_ = 0.0f;
    f32 faceKept_ = 0.0f;
    f32 aimYawWanted_ = 0.0f;  // the look off the body's facing (remoteLook)
    f32 aimPitchWanted_ = 0.0f;

    struct StrideFoot {
        bool planted = false;
        bool stance = false;
        bool foleyDone = false;
        Gear::Vec3 plant{};
        Gear::Vec3 liftoff{};
        Gear::Vec3 world{};
        f32 roll = 0.0f;
    };
    StrideFoot strideFoot_[2];
    struct FootContact {
        Gear::Vec3 anchor{};
        Gear::Vec3 normal{0, 0, 1};
        f32 height = 0;
        f32 refresh = 0;
        f32 sampledHeight = 0;
        Gear::Vec3 sampledNormal{0, 0, 1};
        bool locked = false;
    };
    FootContact contacts_[2];
    Gear::Vec3 lastRoot_{};
    bool haveRoot_ = false;
    f32 airborne_ = 0;
    f32 pelvisOffset_ = 0;
    void resetStrideContacts();
    void fitStrideFeet(f32 dt, const Gear::Mat4& frame, const Gear::Mat4 (&feet)[2]);
    void updateStrideMotion(f32 dt, f32 speed);
    bool remoteAim_ =
        false;  // ours (co-op): a remote player's body: its head and spine follow its owner's look (remoteLook)
    bool ikRan_ = false;  // +0xADC: the aiming IK has run (never cleared)

    // +0xAE0: the room ahead along the aim, the IK's sphere sweep's hit distance (FLT_MAX while the
    // IK is off; growing back by dt, up to 2, while the sweep is clear)
    f32 aimRoom_ = 3.402822e+38f;  // FLT_MAX (0x7F7FFFF8)
    Gear::Mat4 frame_;  // +0xAE4: the body frame (rows X, sight, up, position)
    f32 frameRates_[2] = {0, 0};  // +0xB24: its sight steering's yaw and pitch rates
    Gear::Vec3 frameLook_;  // +0xB2C
    i32 viewMode_ = 0;  // +0xB3C
};

}  // namespace Rabbids
