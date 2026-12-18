#pragma once

// PlayableActor (header): the class of the player's actor, rabbids::PlayableActor (PC_Actor.obj's AI), the
// gamecode's most-included header. Its interface is grouped by what it serves (health, the HUD's gauges, the
// controller's input, the puppets, the weapons, the dropped items, the inventory, the interactions, the reload,
// the ladders, the blood, the torch); each group's heading names the .cpp file that defines it. The three plain
// records the class owns (the move and rotation tweaks and the controller's ControlInput) live in
// PlayableActorState.h, split off in wave 4 (4.3a). docs/player.md, Movement, Behaviours, Camera.

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Abi/Handles.h"
#include "Abi/UserManager.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Player/PadRumble.h"
#include "Rabbids/Player/PlayableActor/PlayableActorState.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayerController/PlayerController.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::PlayableActor (PC_Actor.obj's AI, size 0x1038, registration 0x100E88A0; base
// rabbids::Actor, Rabbids/Entity/Actor.h): the player.
// Each frame (0x10251910) its vt+0x48 resets its move command and starts the arms' behaviour, its
// vt+0x4C runs its controller (the machine that picks walk, run, idle or the crouch-in from the
// input) and then its behaviours, which command the first-person puppet, and its vt+0x50 resolves
// the command into the puppet's target. It also keeps the stamina, the torch and the running
// zoom. docs/player.md, Movement, Behaviours, Camera.
namespace Rabbids {

class CAM_BaseCamera;
class CAM_PlayableActorCamera;
class Inventory;
class PlayerManager;
class InteractiveTemplate;
class CrouchArea;
class Ladder;
class Weapon_Entity;
struct InventoryLayout;
struct Player;
struct WeaponModifiers;

class PlayableActor final : public Actor {
public:
    static constexpr const char* kClassName = "rabbids::PlayableActor";

    // The generic action a hit on the player plays (hitAction, vt+0x140, 0x100DF5C0): 80 Weapon_Hit
    static constexpr i32 kHitGenericAction = 0x80000;

    // The frames the corpse loot's frame is held after the interaction's exit (interactionFrameRestore, 0x100E0770)
    static constexpr i32 kInteractionFrameRestoreFrames = 6;

    // The byte mask a replication serializer starts with (+0x87C, +0x890: 0xFF from the constructors, 0x100D9454,
    // 0x100D9484, until the first write makes it from the kind, 0x1009FB80)
    static constexpr u8 kSerializerMaskAll = 0xFF;

    explicit PlayableActor(const reflx::View& actor);

    // The instance's end: its manager's game player forgets it and the torch's listener leaves the
    // user manager (vt+0xB4, 0x100E11A0, does the latter earlier, below, when the object is destroyed)
    ~PlayableActor() override;

    // vt+0xB4 (0x100E11A0): the BeforeDestroy_CB the Entity's reset hooks (0x1025B930) calls it
    // after the object's apply and render are off: the torch's copy destroyed (when its
    // reference still holds one) and its lights forgotten, the forced move deleted, the
    // modifier's world callbacks taken out and the listener out of the user manager. The
    // puppet is not released here (the Entity's teardown is not called)
    void teardown() override;

    // vt+0x10 (0x100E7C70, PlayableActorPuppets.cpp): the state the constructor leaves, set again
    // (the movement, the torch, the landing, the stamina, the HUD's timers, the weapons through
    // vt+0x218 = 0x100E66E0, the references let go), then the Actor's reset (0x10256AC0, which
    // runs the Entity's, 0x1025CE00). The fields the campaign has no user for are listed there.
    void reset() override;

    // vt+0x14 (0x100E72C0): the torch (flashLightCreate); the behaviour manager's mask (vt+0x104,
    // 0x100E00A0: 0xBF); the rest of the init isn't mirrored.
    void init() override;

    // vt+0x18 (0x100E7280): the base's (rabbids::Entity 0x10256290 -> 0x1025CA20: AfterPhysics_CB
    // hooked on the world's event 1), then its listener (+0x378) registered with the user manager
    // for the end of the object pass (event 0x2000), where the torch updates.
    void start() override;

    // vt+0x1C (0x10251910, rank 10, before its puppet): vt+0x48, vt+0x4C, vt+0x50.
    void update(f32 dt) override;

    // 0x10255A20's part (vt+0xB0, the placement the Entity's start and a spawn make): the puppet's
    // position kept (+0x188, what the next AfterPhysics_CB moves the actor by) and the fall's
    // reference height (+0x304) at the actor's.
    void placed();

    // The corpse loot's frame (docs/gameplay/loot.md): kept when the interaction starts a generic
    // action 0x1000008 (0x100F6900), put back by interactionFrameUpdate() six frames after its
    // exit (0x100E0770) or once the puppet's DYN has stopped iterating
    void interactionFrameKeep(const Gear::Mat4& frame) { interactionFrame_ = frame; }
    void interactionFrameRestore() { interactionFrameFrames_ = kInteractionFrameRestoreFrames; }

    // vt+0x60 (0x100E1670): the puppet's (vt+0x94(0): itself) look at the actor's sight
    // (OBJ_SightGet), Z up, the pitch 0 (vt+0x108)
    void lookReset(bool on) override;

    // vt+0x12C (0x100DF6B0): itself
    Entity* playableGet() override { return this; }

    // --- Health (PlayableActorHealth.cpp; docs/gameplay/melee.md 7, docs/player.md, Heartbeat) ---
    // vt+0x160 (0x100E16D0): a paf on the player: unless its type is 0x101, or the first-person
    // puppet ignores pafs (0x10273FC0); alive: the hit behaviour (8 in first person, 0x57 for types
    // 0x8020 / 0x1000) made (0x100D8740 / 0x100D86F0) and started directly with the paf's values
    // (0x100E26C0); the hit screen's time (+0xD74, m_HitScreen_Duration). [I] Not mirrored: the
    // hit indicator (0x100DF6C0). The burn timer +0xF80 drives third-person FX item 0 (0x100E1260).
    void pafReceive(const DamageInfo& paf) override;

    // vt+0x140 (0x100DF5C0): the generic 0x80000 (80 Weapon_Hit), no sound
    void hitAction(const DamageInfo& /*paf*/, HitReaction& reaction) override {
        reaction.generic = kHitGenericAction;
        reaction.sound = -1;
    }

    // vt+0x144 (0x100F69D0): none
    i32 deathGeneric() const override { return -1; }

    // vt+0x114 (0x100E2810): the health 0, or +0xCDC at 1 ([I] its writer isn't traced: 0)
    bool dead() const override { return healthOf(false) == 0.0f; }

    // vt+0x1A8 (0x100DD790): the death action by what the puppet plays (2 standing; 7 with +0xC94;
    // 3 to 6, 8 / 12 for the special actions; 9 / 11 / 12 in water); the view mode 2 over 0.2 s
    // (vt+0x1C8). [I] The game flow's part (the HUD, the music, the death camera, the weapon's
    // drop, the respawn) isn't mirrored
    void deathStart() override;

    // vt+0x1AC (0x100DDCC0), the dead update's first part: the death's one-second timer (+0xCA8,
    // armed with +0xCAC by the death's HUD part) and, when it runs out outside the Nightmare (the
    // game flow's map +0xA8 isn't 0x68), the score manager's remark (the AI manager's +0x64,
    // 0x102A8290). [I] The rest (the multiplayer's views and respawn, game flag bit 6) isn't mirrored
    void deadUpdate(f32 dt) override;

    // 0x1019AF50: the table's death (behaviour 2)
    std::unique_ptr<Behaviour> deathBehaviour() override;

    // --- The HUD's gauges and hit screen (PlayableActorHud.cpp; docs/formats/fire.md 7.5) ---
    // For the tools: the hit screen's time left (+0xD74), the health the bar last showed (+0xDA0)
    // and its time left (+0xDA4), the battery gauge's time left (+0xEA8) and whether it's held up
    // (+0xEAC)
    f32 hitScreenTimer() const { return hitScreenTimer_; }
    f32 healthBarHealth() const { return healthShown_; }
    f32 healthBarTimer() const { return healthBarTimer_; }

    // The exe's area load discards the actor copy (WOR_Reinit 0x601BC0) and makes a fresh one
    // (0x102D93A0). Until the host mirrors that whole copy lifecycle, reset its fresh-HUD cache.
    void hudNewActor() {
        healthShown_ = 0;
        healthBarTimer_ = 0;
        healthBarHeld_ = false;
    }

    f32 batteryGaugeTimer() const { return batteryTimer_; }
    bool batteryGaugeHeld() const { return batteryHeld_; }

    // The heartbeat's list (+0xD2C, its item +0xD3C), for the tools
    const SoundInstanceList& heartbeatSounds() const { return heartbeat_; }

    // The first-person puppet (+0xBC, rabbids::Entity's), the camera (+0xBC4) and the manager
    // whose bindings the controller reads, set when the player is made (PlayerManager).
    HumanPuppet* puppet() const { return static_cast<HumanPuppet*>(puppet_); }
    void setCamera(CAM_PlayableActorCamera* camera) { camera_ = camera; }

    void shakeAdd(i32 action, i32 channel, f32 duration, bool unique);  // 0x100E31B0
    void shakeUpdate();  // 0x100E34D0

    // 0x100AAD90 (the zombie's avoided grab, 0x100AAC50): the camera's shake by where the zombie is
    // against the player's sight and right (1 in front, 2 behind, 3 / 4 the sides), channel 1
    void grabNearlyShake(Gear::Vec3 zombiePosition);

    // (tools) the list's size and its first entry's action, 0 without one
    size_t shakeCount() const { return shakes_.size(); }
    i32 shakeFront() const { return shakes_.empty() ? 0 : shakes_.front().action; }

    // (tools) the hit marks kept, their copies, and the vomit screen's flag and time
    size_t hitMarkCount() const { return hitIndicators_.size(); }
    size_t hitMarkCopyCount() const { return hitIndicatorCopies_.size(); }
    bool vomiting() const { return vomiting_; }
    f32 vomitTime() const { return vomitTimer_; }

    f32 smellDistance() const { return m_Stimuli_SmellDistance; }  // +0x8C8, read by 0x100957C0
    CAM_PlayableActorCamera* camera() const { return camera_; }  // +0xBC4

    void setManager(PlayerManager* manager) { manager_ = manager; }
    PlayerManager* manager() const { return manager_; }

    // The water on the lens (PlayableActorHealth.cpp; docs/gameplay/water.md 4), which the
    // camera asks for while its view is under the puppet's water or the actor is under a water
    // curtain (0x10195AC0). 0x100E5130: m_Water_OnScreen's copy made (+0xF78) or its clock brought
    // back into its full part, `immediate` at the fade in's end; 0x100E5270: destroyed `now`, else
    // its clock on to the fade out
    void waterScreenStart(bool immediate);
    void waterScreenStop(bool now);

    // The copy (tools): alive, its clock
    bool waterScreenOn() const;
    f32 waterScreenTime() const { return waterScreenTime_; }

    // +0x328: its player (the PlayerManager's slot), which the interactions pass around
    void setPlayer(Player* player) { player_ = player; }
    Player* player() const { return player_; }

    // 0x1026DED0: the player's chosen DNA copied into this actor at creation (+0xFB4).
    // The cached other puppet may first be shown during death, after the profile has advanced.
    void survivorAppearanceSet(i32 family, i32 outfit, const Shape_Manager::SpawnData& look) {
        survivorFamily_ = family;
        survivorOutfit_ = outfit;
        survivorLook_ = look;
    }

    // The survivor's look as the puppets are set up with it (what a co-op guest tells the host of its own)
    i32 survivorFamily() const { return survivorFamily_; }
    i32 survivorOutfit() const { return survivorOutfit_; }
    const Shape_Manager::SpawnData& survivorLook() const { return survivorLook_; }

    // Ours (co-op, PlayableActorRemote.cpp; docs/after-finishing/coop.md 12.8): a remote player's body: the survivor's
    // third-person puppet of that look, standing at the actor, with none of the camera and views the local player's
    // set-up (0x100E47B0) needs
    void remoteBodySetup(i32 family, i32 outfit, const Shape_Manager::SpawnData& look);
    // ... and what its owner shows of itself each frame: how it moves (velocity, metres a second), its look, whether it lives, its
    // torch, the weapon it holds (a weapon type, 0 none) and whether it aims
    struct RemoteBodyShown {
        bool mounted = false;
        Gear::Vec3 velocity{};
        Gear::Vec3 sight{0, 1, 0};
        f32 pitch = 0;
        bool dead = false;
        bool torchOn = false;
        bool aiming = false;
        bool highBeam = false;  // the torch's high beam (its halo and flare are the third person's)
        static constexpr i16 kScopedAim = -5;  // keep the normal gun kit, ease into the optic
        static constexpr i16 kLowerForLadder = -4;
        static bool ladderAction(i32 action) { return action >= 310 && action <= 327; }
        static constexpr i16 kBedAction = 500;  // third person sleeps, first person gets up
        f32 clipPhase = -1.0f;
        static bool vaultAction(i32 action) { return action == 0xE8 || action == 0xE9; }  // JumpOver, ClimbOver
        static constexpr i16 kLowerForTraversal = -3;
        static constexpr i32 kSlideUnder = 349;
        static constexpr i16 kLowerForScanner = -2;  // owner is still playing Weapon_TakeIn
        bool scanning = false;  // the scanner (the pad) raised in its hands
        bool deepWater = false;  // in deep water (behaviour 0x58): the bag held over its head, the weapon away
        f32 crouchDrop = 0.0f;  // m: how far its hips are down for the crouch (its first person's crouch hips curves)
        bool running = false;  // its owner's gait is the run (its steps sound the run's)
        f32 facing = 0.0f;  // the yaw of its owner's body (which the scanner's clips turn)
        f32 scanAim = 0.0f;  // while it scans: the yaw its owner looks at through the pad (the scanner's sight)
        i32 thirdAction =
            -1;  // third-person action or first-person obstacle clip, -1 for ordinary movement
        i32 grabAction =
            -1;  // the action its owner's first person plays in a zombie's grab (its paired action), -1 none
        f32 health = 0.0f;  // its owner's health (the zombies' punch-or-grab roll reads the body's), 0 not known
        i32 weapon = 0;
    };
    void remoteBodyAnimate(const RemoteBodyShown& shown);
    // ... and the weapon in its hand (a weapon type, 0 or less none): the inventory's own pickup of that type armed by this body and
    // hung on its puppet's bone as the survivor's puppets hold a weapon (Puppet::weaponSet), with the kit merge
    void remoteWeaponSet(i32 type);
    i32 remoteWeaponType() const { return remoteWeaponType_; }
    i32 remoteWeaponAsked() const { return remoteWeaponAsked_; }
    // ... and the end of it: the weapon out of the hand and its own inventory (the pickups' objects and the inventory's) destroyed.
    // A body that goes (its owner left, its level ended) must not leave a weapon that still points at it
    void remoteWeaponRelease();
    // ... the Prepper pad in its hands while its owner scans: a copy of the pad's model hung on the third person's bone the original hangs
    // it on (behaviour 0x47, docs/gameplay/scanner.md), the scanner's take-out (350) and loop (351)
    void remoteScannerStop();
    void remoteScannerSet(bool on);
    // ... what its owner did with the weapon (the events the owner's machine sent): a shot (the attack's index) or a reload
    // (a Shot's argument is the attack's index for a gun, the arms' action for a blow or a throw: weapon types from kRemoteThrowableTypeFirst
    // on are the throwables and traps)
    static constexpr i32 kRemoteThrowableTypeFirst = 0x51;
    // (a Push's argument is its arms' action; a ReloadRound's the arms' action of a one-by-one reload's next round or its end)
    // (Blood: 1 on, 0 off; ReloadCancel: the arms' cancel action; Breath: the breath's voice item, -1 none; Anxious: 1 while it plays)
    enum class RemoteBodyEvent : u8 {
        Shot = 1,
        Reload = 2,
        Push = 3,
        ReloadRound = 4,
        Blood = 5,
        ReloadCancel = 6,
        Breath = 7,
        Anxious = 8,
        Finish = 9,  // ours (coop.md 12.67): its owner's finishing blow (the melee kit's FinishHim), played on the body
        Mash = 10,  // mashing kit feedback for shared actions
        DryClick = 11
    };
    void remoteBodyEvent(RemoteBodyEvent event, i32 argument);
    // The body is another machine's player (its Player is a remote one)
    bool remoteBody() const;
    // A sound of the local player the others hear too (not its heartbeat, its breath or its anxious voice: its own alone)
    bool soundShared(const SoundInstanceList* list) const;
    // ... and the sound its owner made, played at the remote body (`kind` 0 a sound, 1 an item; the puppet plays it as it plays its own;
    // 2 its owner's stop of a sound of that item it started: the last one played here for it is stopped, coop.md 12.67)
    void remoteSoundPlay(u8 kind, i32 item, i32 switchVariable, i32 switchValue, i32 kitRank);
    // ... and a sound signal of its owner's active puppet (CoopLink::signalSoundOut): its voice's from its owner's survivor's bank, the
    // others by its puppet as its owner's played them (Puppet::signalSoundMirror)
    void remoteSignalSound(bool start, bool held, i32 item, i32 rank, u32 bank);
    // The owner's breath or anxious voice at the body: `item` kept playing in `list` (-1 stops it)
    void remoteVoiceLoop(SoundInstanceList& list, i32 item);
    // Ours (co-op): the local player's breath item (-1 none) told to the others when it changes
    void breathTell(i32 item);
    // What this player shows the others (CoopLink): the weapon type in hand, 0 when none or lowered, and whether it aims
    i32 weaponTypeShown() const;
    // Ours (co-op): its puppet is in deep water (BehaviourDeepWater's flag, Puppet::deepWaterFlag, on either of its puppets)
    bool deepWaterShown() const;
    // Ours (co-op): how far its first person's hips are down for the crouch (HumanPuppetFPS::crouchHipsZ, metres, 0 standing)
    f32 crouchDropShown() const;
    // Ours (co-op): its first person's gait is the run (HumanPuppet::gait 1, what its footsteps' sounds follow, 0x10075D60)
    bool runningShown() const;
    bool aimingShown() const { return aiming_; }
    // ... and where its head, neck and hands are, traced (the checks)
    void remoteBodyBonesTrace() const;
    // ours (co-op, coop.md 12.72): one action of a survivor puppet's kit (by its kind) merged into the body's; a grab's first-person
    // clip put back to the body's own; a whole-body clip's feet and head traced (the checks)
    bool remoteKitSlotMerge(i32 kind, i32 action);
    void remoteClipRestore();
    void remoteWholeClipTrace(const char* what) const;
    void remoteBodyArmsTrace() const;  // each frame while the owner aims (coop.md 12.21)
    // ... and its walk's numbers, traced more often (the walk's check)
    void remoteBodyStrideTrace() const;

    // --- The controller (PlayableActor.cpp; docs/player.md, Behaviours) ---
    // The controller's leaf state (tools)
    i32 controllerState() const { return controller_.machine().leaf(); }
    const PlayerController& controller() const { return controller_; }

    // --- The controller's input and the locomotion behaviours' work (PlayableActorSenses.cpp) ---
    // 0x100EEBC0: the move input (+0x864), the run key and the U-turn
    void moveInput(f32 dt, const ControlInput& controlInput);

    // 0x100EEBC0's last argument: the stick as the move input leaves it (calibrated, dead-zoned, its angle
    // remapped, blended: the strafe tracking asks whether it's null)
    Gear::Vec3 blendedStick() const { return blendedStick_; }

    // 0x100E3290 / 0x100E33B0: the tweaks' calibration curve at the stick's direction (1 without a curve)
    static f32 calibrationFactor(MathCurve* curve, const Gear::Vec3& stick);

    // 0x100DD0E0 (called by the move input's full-stick branch with start = 1): the shot's latch on
    // the puppet's signal list 6012 (0x177C): once it has been live (+0xBC0) and is not now (+0xBC1)
    // the continuous attack's release (behaviour 0x21) is started once per latch (+0xBC2).
    // 0x100E22D0 clears the latch at a gun's shot start
    bool shotReleaseLatch(bool start);
    void shotReleaseLatchClear() {
        shotLatchSeen_ = false;
        shotLatchNow_ = false;
        shotLatchReleased_ = false;
    }

    // The look input is the controller's (PlayerController::lookInput, 0x100EFA70). These are what it gives
    // the actor and reads of it: +0x880 yaw and +0x894 pitch (the turn input), +0xC14 the pad's last non-zero
    // smoothed yaw
    // Each value sits behind a replication serializer (the scalar at +0x878 / +0x88C: its kind dword, then the byte
    // mask +0x87C / +0x890, 0xFF from the constructor until the first write makes it from the kind, 0x1009FB80);
    // lookSet and the reset (0x100E7C70) make them, as the DLL's writes do
    void lookSet(f32 yaw, f32 pitch);

    // 0x1009FB80: the byte mask of a serializer kind (0 none, 1..7 the low 1..7 bits, 8 all but the first, else all)
    static u8 serializerMask(u32 kind);
    u8 yawMask() const { return yawMask_; }  // +0x87C
    u8 pitchMask() const { return pitchMask_; }  // +0x890
    void lastPadYawSet(f32 yaw) { lastPadYaw_ = yaw; }

    // +0xC24: the pad's look as the controller last read it (its +0x180, copied at the end of the
    // explore's and the locked state's updates, 0x100ED5D1 / 0x100EE523): the stick (the game
    // player's controller vt+0x18 in 0x100EFA70) times 0x100E33B0's calibration curve (the view
    // tweaks' CalibrationCurve, none in PC_Actor's data: 1). The player camera's lag reads it.
    void rawLookSet(const Gear::Vec3& look) { rawLook_ = look; }
    Gear::Vec3 rawLook() const { return rawLook_; }

    // The rotation tweaks (+0x4C0, element 0), the view tweaks' curves and the assist's numbers 0x100EFA70 reads
    const RotationTweakData& rotationTweak() const { return rotationTweak_; }

    // m_ViewTweaks[0].CalibrationCurve (+0x6F4)
    MathCurve* viewCalibration() const { return viewCalibration_; }

    // ...aimingHelperSnapSpeed (+0x6E4)
    MathCurve* aimingHelperSnapSpeed() const { return aimingHelperSnapSpeed_; }
    f32 aimingHelperBlendSpeed() const { return aimingHelperBlendSpeed_; }  // +0x8AC
    f32 noAimingHelperBlendSpeed() const { return noAimingHelperBlendSpeed_; }  // +0x8B0
    f32 aimingHelperNoAimRotationFactor() const { return noAimRotationFactor_; }  // +0x8B4
    f32 aimingHelperNoAimStrafeFactor() const { return noAimStrafeFactor_; }  // +0x8B8
    f32 aimingHelperSnapTime() const { return snapTime_; }  // +0x8BC
    f32 aimingHelperSnapDistance() const { return snapDistance_; }  // +0x8C0

    // +0x82C..+0x834: the front kick's pitch limits (degrees) and blend speed (rad/s), read when it's out (+0xE20)
    f32 footkickMinPitch() const { return footkickMinPitch_; }
    f32 footkickMaxPitch() const { return footkickMaxPitch_; }
    f32 footkickBlendSpeed() const { return footkickBlendSpeed_; }
    bool kickOut() const { return kickOut_; }

    // vt+0x1CC's weapon in use's m_AimRotationCoef (+0x2E8; 1 without a weapon: 0x100F0D46, 0x100F1065)
    f32 aimRotationCoef() const;

    // The product of the controller's turn factors (+0x68's list: the shove's), 1 for none (0x100EFA70)
    f32 rotationModifier() const {
        f32 product = 1.0f;
        for (f32 factor : rotationModifiers_) {
            product = product * factor;
        }

        return product;
    }

    // 0x100F5A50: the walk's command (the move ×0.5 while Crouched 0x46 runs, the turn and the look)
    void walkCommand();

    // 0x10024290 / +0x1010: event tracks merge a command for this frame;
    // behaviour 0x19 submits it, then frees it (0x10100E90).
    void forcedMoveSet(const EntityCommand& command) {
        if (!forcedMove_)
            forcedMove_ = std::make_unique<EntityCommand>(command);
        else
            forcedMove_->merge(command);
    }

    bool forcedMovePending() const { return bool(forcedMove_); }
    void forcedMoveApply() {
        commandSubmit(forcedMove_ ? *forcedMove_ : EntityCommand{});
        forcedMove_.reset();
    }

    // 0x100F6020: the run's command
    void runCommand();

    // 0x100E0780: the gait (the running zoom's curve follows it)
    void setGait(int gait);

    // 0x100E0870: 0 running, 1 push-back (the shove), 2 hand-to-hand bash (the swing), 3 refill
    void updateStamina(int kind, f32 dt);

    // vt+0x5C (0x100534E0): the eye, the puppet's cached CamProp1 position (vt+0xF0)
    Gear::Vec3 eye() const override;

    // vt+0x64 (0x10053A20): the puppet's maximum speed (vt+0xA4)
    f32 maxSpeed() const override;

    // --- The puppets (PlayableActorPuppets.cpp; docs/player.md, The survivor's puppets) ---
    // 0x100E47B0 (SetupPuppets, from the init 0x100E2BD0 and every frame from vt+0x50): the actor's
    // puppet the kind the views manager sees its game player's camera in (0x102DF700: a first-person
    // view, the first person's; else the third person's), the other kind's its other puppet while a
    // view needs it; after a change, set up (its outfit, its views, its weapon, what it takes over)
    void setupPuppets();

    // 0x100DF330: the game player's camera (its slots, +0x38, +0x3C) of the screen (4: any), none
    CAM_BaseCamera* gamePlayerCamera(i32 screen) const;

    // vt+0xC8 (0x100E12F0)
    void puppetChanged(Puppet* oldPuppet) override;

    // The puppets' objects it made (m_PuppetsContext's copies, 0 first person, 1 third person),
    // null before (the session's teardown)
    OBJ* puppetContextObject(int index) const;

    // 0x100E35F0: the backpack part of the puppet's outfit while the quest items hold one
    void backpackShow();

    // --- The weapons (PlayableActorWeapons.cpp; docs/gameplay/melee.md 2.3, 3) ---
    // 0x100E2BD0's part: the front kick's weapon (m_Weapon_FrontKick_Template's copy, +0xE10 /
    // +0xE18), made with the player
    void frontKickCreate();

    // vt+0x1D4 (0x100E5A00): the weapon in hand
    Weapon_Entity* weaponInHand() const;
    Weapon_Entity* weaponInUse() const { return weaponInUse_; }  // +0xDE0

    // 0x100E1EC0 / 0x100E1EF0: rain channels and emitters on the held weapon.
    void weatherWeaponSet(bool exposed, i32 weatherState);

    // 0x100E1EF0(+0xF89): the held weapon's puppet given the stored state again (the swap's end,
    // 0x100E47B0, for the weapon puppet the new main puppet holds)
    void weatherWeaponApply(bool exposed);
    Weapon_Entity* frontKick() const { return frontKick_; }  // +0xE18

    // 0x100E6890: the weapon in use lowered, then the weapon in hand taken out
    void switchWeapon();

    // 0x100E6170: the weapon in hand in use, held and drawn (30 Weapon_TakeOut unless `how` is 2)
    void takeOut(i32 action, i32 how);

    // 0x100E5E00: the weapon in use armed by the actor and held by the puppet
    void reEquip();

    void throwableFinished(i32 type, i32 count, bool forced);  // 0x100E5060

    // 0x100E5A40: lowered (49 Weapon_TakeIn, 54 from the aim, 52 Weapon_StandToCrouch in a crouch
    // area) at `speed`
    void lowerWeapon(f32 speed);

    // 0x100E5870: raised (30 Weapon_TakeOut); with `wait`, behaviour 0x48 started
    void raiseWeapon(bool wait);

    // 0x100E62B0, the lowering's end: the weapon put away, +0xE0C = 4 and the body's depth range off
    void weaponLowered();

    // vt+0x1D8 (0x100E6760 -> 0x10255FD0): a shot of the weapon in hand's attack with the hits found
    // at the press
    void shoot(i32 attack, const WeaponHits& hits);

    // 0x100DC4B0: the aim asked for (action 7 held, a weapon in hand, not in a crouch area or deep
    // water)
    bool aimWanted() const;

    // 0x100DC1F0: aiming (+0xCAD), the behaviours' channel 0x40 with it, the HUD's crosshair
    // hidden (unless m_Aiming_CrosshairActivate), the sound global 22, the weapon's aim sound and
    // its zoom curve into the running zoom's slot at the handling level's speed
    void aimSet(bool on);

    bool aiming() const { return aiming_; }  // vt+0x1CC (0x100E7BE0)

    // The running zoom's slot (+0xBB4 / +0xBB8): its curve's time over its last x (0x100DCDC0), 1
    // without a curve; the aim behaviour waits for it
    f32 zoomDone() const;
    MathCurve* zoomCurve() const { return zoomCurve_; }

    // A weapon's handling modifiers at the game player's level in its category (0x1019ABE0 on
    // +0x328, then the game manager's 0x10289D90), null for none (the melee weapons)
    const WeaponModifiers* handlingModifiers(const Weapon_Entity* weapon) const;

    // The invincibility's timer (+0xE64): the push's and the swing's enters raise it to
    // m_TimePushBack_Invicibility / m_TimeMeleeAttack_Invicibility; 0x100DB340 counts it down;
    // nothing reads it (docs/gameplay/melee.md 7.1)
    void invincibilityRaise(f32 time) { invincibility_ = invincibility_ - time < 0.0f ? time : invincibility_; }

    f32 pushInvincibility() const { return pushInvincibility_; }  // +0x948
    f32 meleeInvincibility() const { return meleeInvincibility_; }  // +0x94C

    // --- What the zombies' attacks use (PlayableActor.cpp; docs/gameplay/zombies.md 4.4) ---
    // 0x100DCF70: `zombie` may grab or punch it: not held already (+0xE4F), its grabber (+0xE50)
    // and puncher (+0xE54), when it has one, `zombie` itself, the time since the last grab (+0xE60)
    // at least m_TimeAfterGrab_Invicibility (+0x944), and its first-person puppet open to pafs
    // (0x10273FC0)
    bool attackable(OBJ* zombie) const;

    // +0xE4F, written every frame by the human puppets' signals (0x10071D10): signal list 6002 live
    // (the shove, the melee swing's loose part, the weapon's select-out and the throwables' shot)
    void heldSet(bool held) { held_ = held; }

    // +0xE58: signal list 1013 is live (0x10071D10): the throw's and the mine's release windows. The
    // update (0x100DB340) shows the weapon in hand's object only while it's clear
    void weaponHiddenSet(bool hidden) { weaponHidden_ = hidden; }

    // 0x100DB340's step after the spoolable timers: the weapon in hand's puppet's object not rendered
    // while +0xE58 is set (and rendered again when it's clear)
    void weaponRenderFollow();

    // 0x100DB340's step after that: the arms follow the weapon in use's depth range every frame
    // (0x100DBFC7..0x100DC0B4; PlayableActorWeapons.cpp)
    void armsDepthRangeFollow();

    // +0xE50 / +0xE54: the zombie that holds its grabber / puncher slot (0x1000B810's handle; null
    // for none)
    OBJ* grabber() const;
    OBJ* puncher() const;
    void grabberSet(OBJ* zombie);
    void puncherSet(OBJ* zombie);

    // 0x100E3130 / 0x100DF170: the dodge's window opened / closed (+0xE4C as a word: +0xE4D the
    // window, +0xE4C its success cleared) and the HUD's "Avoid" text shown / hidden (0x1012E530,
    // icon 4 for the device type 1, else 5)
    void avoidWindowOpen();
    void avoidWindowClose();

    // 0x100DF320 then 0x100E2460(0): the dodge's success (+0xE4C) taken
    bool avoidTake();

    // 0x100F9B20's part, when the player's paired action lets a grab go: the grabber released
    // (+0xE50), the grab's level (+0xE5C) up, at most the last of m_grabBiteParams, the time since
    // the last grab (+0xE60) 0 (and +0xE4E = 1, which nothing reads)
    void grabLetGo();
    u32 grabLevel() const { return grabLevel_; }  // +0xE5C

    // 0x100DF1E0: the push's speed without a weapon's curve: (m_Footkick_AnimSpeedRatioCurve(ratio)
    // − 1) × strain + 1
    f32 footkickSpeed(f32 ratio, f32 strain) const;

    // hthCoefFromTime_Move / _Rotate (+0x4B0 / +0x6AC): the push's move and turn factors by its time
    MathCurve* hthCoefMove() const { return hthMove_; }

    // m_UturnCurveAngularSpeed (+0x4B8): the U-turn's angular speed (rad/s) by the angle turned
    MathCurve* uturnCurve() const { return m_UturnCurveAngularSpeed; }

    // +0xC14: the pad's last non-zero smoothed yaw (0x100EFA70 writes it when it isn't 0, the
    // U-turn's behaviour 0x2F turns the way it points, left when positive, right otherwise)
    f32 lastPadYaw() const { return lastPadYaw_; }

    // +0xC4C: the angle the U-turn turned this frame (0x10104300)
    void uturnStepSet(f32 step) { uturnStep_ = step; }
    f32 uturnStep() const { return uturnStep_; }
    MathCurve* hthCoefRotate() const { return hthRotate_; }

    // The controller's per-frame factors (its +0x78 move list, +0x68 turn list), which the push
    // fills and the explore's update empties after the weapon's part
    void moveModifierPush(f32 factor) { speedModifiers_.push_back(factor); }
    void rotationModifierPush(f32 factor) { rotationModifiers_.push_back(factor); }
    void modifiersClear() {
        speedModifiers_.clear();
        rotationModifiers_.clear();
    }

    // m_Shoot_MaxInputTimeWhenInteraction (+0x828), m_Footkick_MaxInputTimeWhenInteraction (+0x84C)
    f32 shootMaxInputInteraction() const { return shootMaxInputInteraction_; }
    f32 footkickMaxInputInteraction() const { return footkickMaxInputInteraction_; }

    // 0x100E5C30(0): the weapon in hand's action for the attack (its vt+0x118: −1 for a
    // Weapon_Entity, so 40 IronSight_Shoot; 41 IronSight_ShootBlank with an empty clip), −1 without
    i32 attackAction() const;

    // 0x100E0690: the puppet plays the attack action (−1 without a weapon in hand)
    bool attackActionPlaying() const;

    // vt+0x1F8 (0x10255E70): no weapon in hand, or it may chain into its next shot (its vt+0x134)
    bool chainReady() const;

    // 0x100E19E0, behaviour 0x5F's enter: unless the attack action plays already, it played again
    // from 0.15 of it (weapon types 0x11, 0x12) or 0.3 (type 2), and the weapon in use's puppet's 1
    // Shoot from the same ratio: their chambering part
    void refireStart();

    // --- The inventory (PlayableActorInventory.cpp; docs/gameplay/inventory.md 3, 4) ---
    // 0x100E2BD0's start: the inventory (m_BackPack_Inventory_Template's copy, +0xDAC / +0xDB0) and
    // its game player (Inventory 0x1024A5F0)
    void inventoryCreate();
    Inventory* inventory() const { return inventory_; }  // +0xDB0

    // 0x100E2BD0's part after the front kick: the save's state applied (the save manager's
    // 0x101BE380: its inventory part, Inventory 0x1024A7A0), then after the placement behaviour 0x26
    // with the Browning when the inventory has one. [I] The save manager isn't mirrored: the tools
    // hand the state (docs/deviations.md T71)
    void inventoryLoad(const InventoryLayout& layout);
    void inventorySpawned();

    // --- The dropped items (PlayableActorWeapons.cpp; docs/gameplay/inventory.md 7.3) ---
    // 0x100DEA90(type, count, countMax): an item put on the ground: thrown from the DYN's first
    // shape (its world centre) along the puppet's sight turned 45° about the actor's X axis and a
    // random turn about its banking (the random table), 2 m long (straight down 1 m without a DYN)
    OBJ* itemDrop(i32 type, i32 count, i32 countMax);

    // 0x100DECD0(from, along, type, count, countMax): the type's pickup (the inventory's template,
    // 0x1024A530) copied (OBJ_DuplicatePosSet) where a ray from `from` along `along` meets the world
    // (1 cm back), else at its end, laid on the surface (0x100DEFC0), its count and, when not
    // negative, its maximum set, its drop sound, applied and rendered; null without a template pickup
    OBJ* itemThrow(const Gear::Vec3& from, const Gear::Vec3& along, i32 type, i32 count, i32 countMax);

    // 0x100DEC20(type, count, countMax, matrix): an add's leftover (0x101F77A0) as its pickup at the
    // matrix (OBJ_Duplicate and the copy's matrix), its count and maximum, its drop sound, applied
    // and rendered
    OBJ* itemLeftover(i32 type, i32 count, i32 countMax, const Gear::Mat4& matrix);

    // 0x100DEFC0(type, normal, object): a weapon (1..0x16) laid: the crossbow (4) with its X axis
    // the puppet's sight and its banking the normal, the others with their X axis the normal (or its
    // opposite, at the random table's draw) and their banking the sight; 3 cm off the surface
    void itemLay(i32 type, Gear::Vec3 normal, OBJ* copy);

    // 0x100E6BE0: a type's weapon selected (its instance's weapon, the clip from its slot, the
    // current type, PA+0xDD0 / +0xDCC / +0xDDC / +0xDD8), then the switch (0x100E6890)
    void selectWeapon(i32 type, bool forward);

    // 0x100E66C0: lower the selected weapon before its inventory instance is removed.
    void weaponRemove(i32 index);

    // vt+0x208 (0x100DF670): the characters manager's player fixed part of a puppet kind (the AI
    // manager's +0x8C: +0x88 the third person's for kind 2, +0x90 the first person's for any other),
    // null when unset. The first-person puppet's kit merge takes its unarmed actions from it.
    // [I, T292] A copy of it, kept (the engine's models never enter the world, so their
    // action tables are empty: docs/deviations.md T42 (1); a copy does, with its kit's actions).
    OBJ* puppetFixedPart(i32 kind);

    // 0x100E6B20 / 0x100E6B80: the next melee weapon's / previous gun's selection (the first weapon
    // first, 0x1024A320, when none was ever selected)
    void selectNextMelee();
    void selectPreviousGun();

    // 0x100E5740(type, select, sound): the weapon in hand's slot holding `type`: its HUD state
    // (0x10051050), a gun kept; else with `select` its selection; with `sound` the effects kit's 0x14
    void weaponPrepare(i32 type, bool select, bool sound);

    // 0x100E6AC0: the switch is over (neither 49 nor 54 playing; 30 neither pending nor playing)
    bool switchOver() const;

    // +0xDF8: the weapon type in use when behaviour 0x25 entered
    void lastWeaponTypeSet(i32 type) { lastWeaponType_ = type; }

    // m_SpoolableActions (+0xB7C, 3 x rabbids::PlayableActor::SpoolableAction, registration
    // 0x100EB130: delay +0, timer +4): a press kept for its delay while what it asks for can't
    // start; [1] the wheel up's (action 23: +0xB84 / +0xB88), [2] the wheel down's (action 30:
    // +0xB8C / +0xB90). The constructor clears the timers (0x100E7C70), the actor's update counts
    // them down (0x100DB340), the controller arms and uses them (0x100F1A90)
    struct SpoolableAction {
        f32 delay = 0;
        f32 timer = 0;
    };

    SpoolableAction& spoolableAction(size_t index) { return m_SpoolableActions[index]; }

    // The load's torch (0x101F9610): on (503) or off (502) without the drain (0x100E2470) and its
    // battery (+0xEC0)
    // 0x10263490: override one torch update with this world frame (its only caller is the death
    // behaviour's update, 0x10262D80, DeathBehaviours.cpp).
    void flashLightMatrixSet(const Gear::Mat4& frame) {
        savedMatrix_ = frame;
        overrideMatrix_ = true;
    }

    void flashLightLoad(bool on, f32 battery);

    // 0x100E2650: `count` the count of the torch's slots in the GamePad's inventory (application
    // 0xC): its type on (0x1F7) when a slot holds it (0x101F6B20 forward), else off (0x1F6); every
    // slot of the type (0x101FA410)
    void torchCountSet(i32 count);

    // 0x1001E290 (the bed's sleep, 0x100F5150): the health its maximum (vt+0xE0 with
    // 0x10255240(0), 0, 0), the battery (+0xEC0) 99 and the torch's slots' count 99 (0x100E2650);
    // the torch stays as it is
    void refill();

    // 0x100E2470: the torch on or off (its sound), the drain while off (+0xECD), the battery shown
    // (the inventory's use of a torch slot, 0x101F8B30, too)
    void flashLightSetOn(bool on, bool drain);

    // Tools only (docs/deviations.md 7): a weapon given through the inventory, as a save's layout
    // loaded would hold it (the headless mode / ZOMBI --give): its type's slot with `clip` rounds (−1:
    // full) and `reserve` rounds of its ammunition after it, the weapon selected and taken out at
    // once (the selection and the switch, 0x100E6BE0)
    bool weaponGive(u32 entityKey, i32 clip, i32 reserve);

    // 0x100E6DC0 / 0x100E6D90 / 0x100E6D30: the lowering asked for and not set yet, being lowered,
    // lowered (or never)
    bool lowerPending() const;
    bool lowering() const;
    bool loweredOrNone() const;

    // --- The interactions (PlayableActorSenses.cpp; docs/player.md, Interactions) ---
    // 0x100E0190: the use of a template starts the actor's interaction behaviour for its type (2 the
    // crouch area's 0x34, 4 the obstacle's 0x4B), and the template is the current one (+0xE40)
    void startInteraction(InteractiveTemplate* interactiveTemplate);

    // 0x100E00D0: the current template (+0xE40) while its behaviour (+0xE44) hasn't ended, else none
    // (the handle forgotten)
    InteractiveTemplate* currentInteraction();

    // 0x100DD070: the interaction manager may select for the actor: no DRC app 7 up, behaviours 0x3D
    // and 0x43 not running, interactions allowed (+0xF60), no current interaction
    bool canSelectInteraction();

    // vt+0x134 (0x100E0680): in a crouch area's interaction (+0xC90)
    bool inCrouchArea() const { return crouchArea_ != nullptr; }

    // 0x100DD6C0 / 0x100DD6E0: +0xC90 and +0xC98 set to the area / cleared
    // (a chained assignment: the name census reads a statement that starts with `name_ =` as a new member)
    void crouchAreaSet(CrouchArea* area) { crouchArea_ = crouchAreaIn_ = area; }
    void crouchAreaClear() { crouchArea_ = crouchAreaIn_ = nullptr; }

    void crouchAreaInSet(CrouchArea* area) { crouchAreaIn_ = area; }
    CrouchArea* crouchArea() const { return crouchArea_; }  // +0xC90
    CrouchArea* crouchAreaIn() const { return crouchAreaIn_; }  // +0xC98: the area whose volume the player is in
    const InteractiveTemplate* currentTemplate() const { return currentTemplate_; }  // +0xE40 as it is

    // Tools: +0xE40's template still exists (the original keeps the pointer after a pickup's
    // template is gone, and reads it only behind its interaction's handle)
    bool currentTemplateAlive() const { return currentTemplate_ && !currentTemplateLife_.expired(); }
    void interactionsAllow(bool on) { interactionsAllowed_ = on; }  // +0xF60

    // +0xCAE: the scanner raised (behaviour 0x47's enter and exit, docs/gameplay/scanner.md 3)
    bool scannerRaised() const { return scannerRaised_; }
    void scannerRaisedSet(bool on) { scannerRaised_ = on; }

    // +0xC70: the landing's reactions (shake, sound, the puppet's landing IK); the vault and the
    // ladder turn them off, the next landing turns them back on
    bool landingReactions() const { return landingReactions_; }
    void landingReactionsSet(bool on) { landingReactions_ = on; }

    // --- The reload (PlayableActorInventory.cpp; docs/gameplay/firearms.md 6, 9.2) ---
    void weaponFlagsSet(u32 bits);  // 0x100594B0: and the prompt refreshed when they block it
    void weaponFlagsClear(u32 bits);  // 0x100594F0: and the prompt refreshed when they no longer do
    bool weaponUsable() const { return weaponDisabled_ == 0; }  // vt+0x1E4 (0x100E5980)
    u32 weaponFlags() const { return weaponDisabled_; }  // +0xDE8 (6.5)

    void reloadPromptUpdate();  // 0x100E6330: the RELOAD prompt
    void reloadStart(f32 length, f32 speed);  // vt+0x1DC (0x100E64C0): the arms' reload, the weapon's

    // 0x100E5F50: the end callback of a one-by-one reload's arms actions (34 / 64 / 81 / 82, then
    // each 35 / 83): the next round (35, 83 expert) or the end (36, 84)
    void reloadRoundEnded(i32 action, i32 reason);
    void weaponReloadStart(f32 length, f32 speed);  // the Actor's 0x10255F50: the weapon's reload

    bool reloadDone() const;  // vt+0x1EC (0x100E5CF0)
    void reloadCancel();  // vt+0x1E0 (0x100E5990)
    bool reloadAllowed() const;  // vt+0x1F0 (0x100E5CB0)
    bool expertReload(i32 level) const;  // vt+0x210 (0x100E5C90)

    bool reloadRequested() const { return reloadRequested_; }  // 0x100E6880: the automatic request (+0xDF4)

    // 0x100E6AB0
    void reloadRequestClear() {
        reloadRequested_ = false;
        emptyClip_ = false;
    }

    // 0x10105E50: the pad's rumble m_Rumble_ClimbObstacle.
    void rumbleClimbObstacle() { PadRumble::queue(rumbleClimbObstacle_); }

    // 0x10194510: the third-person camera transition's m_Rumble_Decorpo.
    void rumbleDecorpo() { PadRumble::queue(rumbleDecorpo_); }

    // 0x100E7890: the first-person puppet's effect signal 0 gets m_Rumble_Default.
    void rumbleDefault() { PadRumble::queue(rumbleDefault_); }

    // Entry points for the actor/zombie call sites owned by the concurrent AI work.
    void rumbleHit() { PadRumble::queue(rumbleHit_); }  // 0x102558A0
    void rumbleGrabEnter() { PadRumble::queue(rumbleGrabEnter_); }  // 0x100A3300
    void rumbleGrabNearly() { PadRumble::queue(rumbleGrabNearly_); }  // 0x100AAC50

    // --- The ladders (docs/player.md, Vault and ladders; the follow mode is rabbids::Entity's) ---
    // +0xC8C: the ladder the player is on (0x100E0750 / 0x100E0760); vt+0x138 (0x100E0670): on one
    Ladder* ladder() const { return ladder_; }

    f32 ladderGrabFallDamage(f32 bottomZ) const;
    bool fatalFall() const;  // 0x100E7BF0 / 0x100ED9B0: airborne height and lethal curve damage

    void ladderSet(Ladder* newLadder) { ladder_ = newLadder; }

    // +0xC74: the move stick on a ladder after its dead zone; +0xC80: the look offsets (yaw, pitch
    // in rad, through the view tweaks' ladder curves); both from the controller's state 7
    Gear::Vec3 ladderMove() const { return ladderMove_; }
    Gear::Vec3 ladderLook() const { return ladderLook_; }
    void ladderInputSet(Gear::Vec3 move, Gear::Vec3 look) {
        ladderMove_ = move;
        ladderLook_ = look;
    }

    // The view tweaks' ladder curves (m_ViewTweaks[0]: ladder_Climb{Up,Down}_Input_Offset_{Hor,Ver})
    MathCurve* ladderCurve(bool down, bool vertical) const { return ladderCurves_[down ? 1 : 0][vertical ? 1 : 0]; }

    // +0x8F8 m_ViewDetection_OpeningAngleDegree_Max: the opening of the view a horde's scripted spawn
    // search treats as seen (degrees; rabbids::EnemyInWave 0x10172780)
    f32 viewDetectionAngleMax() const { return m_ViewDetection_OpeningAngleDegree_Max; }

    // State, for logging and checks
    Gear::Vec3 moveVelocity() const { return moveVelocity_; }  // +0x864
    f32 yawInput() const { return yaw_; }  // +0x880
    f32 pitchInput() const { return pitch_; }  // +0x894
    bool runRequested() const { return run_; }  // the run key this frame
    const ControlInput& input() const { return input_; }  // this frame's input (its move stick)
    bool uturnRequested() const { return uturn_; }

    f32 stamina() const { return stamina_; }  // +0xC34
    bool staminaLow() const { return staminaLow_; }  // +0xC30
    f32 crouchSpeedFactor() const { return m_Crouch_SpeedFactor; }  // +0x8E4 m_Crouch_SpeedFactor
    f32 firstMoveSpeed() const { return m_FoleyWalkFirstMoveTime; }  // +0x8A4 m_FoleyWalkFirstMoveSpeed
    f32 firstMoveTime() const { return firstMoveTime_; }  // +0x8A8 m_FoleyWalkFirstMoveTime

    // The breath's instance list (+0xC38: the run or recovery breath) and the wall bump's latch
    // (+0xC50), for the tools
    const SoundInstanceList& breathSounds() const { return breath_; }
    bool wallBumped() const { return wallBumped_; }

    // 0x100B2DA0, from a chasing zombie's engage decision (0x100B3160): the anxious voice asked for
    // (+0xCC4) when that enemy is within m_Stimuli_EnemyAttackFeedbackDistance; its list (+0xCB0),
    // for the tools
    void enemyAttackFeedback(const Entity& enemy);
    const SoundInstanceList& anxiousSounds() const { return anxiousSounds_; }

    bool inAir() const { return inAir_; }  // +0xC68
    f32 landingAirTime() const { return airTime_; }  // +0xC6C
    f32 timerSinceMoved() const { return timerSinceMoved_; }  // controller +0x44

    // --- The close headshot's blood (PlayableActorHealth.cpp; docs/gameplay/gore.md 8.1) ---
    // 0x100DC660, from a zombie's hit (0x10260650) by a headshot kill or a bat, within
    // m_Headshot_ProjectionDistance: m_Headshot_BloodScreen copied onto the camera's list, the
    // arms' blood channel 0xE restarted (the first-person puppet's Shape_Manager, region 4) and the
    // weapon in hand's blood group 0xE (its weapon puppet's first visual)
    void headshotBlood();
    f32 headshotProjectionDistance() const { return m_Headshot_ProjectionDistance; }  // +0xB68

    // An explosion's knock-back (behaviour 0x57) by m_Hit_MoveAnim (+0xB6C, Paf_MoveAnim.crv):
    // 0x100DF5E0, its length (MTH_FloatCurveMaxXGet; 0 without one); 0x100DF610, its speed at the
    // time left (MTH_FloatCurve; 0 without one)
    f32 hitMoveTime() const;
    f32 hitMoveSpeed(f32 timeLeft) const;

    // The blood's state, for the tools: on (+0xF88), the zero reads left (+0xF84), the channel (+0xF90)
    bool bloodOn() const { return bloodOn_; }
    i32 bloodCount() const { return bloodCount_; }
    i32 bloodChannel() const { return bloodChannel_; }

    // --- The torch (PlayableActorFlashLight.cpp; docs/player.md, Flashlight) ---
    OBJ* flashLightObject() const;  // +0xE68: the torch's object

    void torchHaloSet(OBJRef* effect) { torchHalo_ = effect; }  // 0x101806C0
    void torchFlareSet(OBJRef* effect) { torchFlare_ = effect; }  // 0x10180740
    OBJ* torchHalo() const;
    OBJ* torchFlare() const;

    bool flashLightHighLit() const;  // 0x10180670: the high beam lit
    bool flashLightOn() const { return m_displayFlashLight; }  // +0x950 m_displayFlashLight
    // Ours (co-op): a remote body's torch as its owner has it, with no sound and no battery
    void flashLightRemoteSet(bool on) { m_displayFlashLight = on; }
    bool flashLightHighBeam() const { return highBeam_; }  // +0xEA0
    f32 flashLightBattery() const { return battery_; }  // +0xEC0, 0..99
    f32 sleepTime() const { return m_SleepTime; }  // +0x384 m_SleepTime

    // +0xA70 m_flashLight_BatterieMinToBlink, +0xA74 m_flashLight_BatterieMinToOrange (the inventory
    // screen's torch counts, 0x101FCFD0)
    f32 batteryMinToBlink() const { return m_flashLight_BatterieMinToBlink; }
    f32 batteryMinToOrange() const { return m_flashLight_BatterieMinToOrange; }
    f32 flashLightFactor() const { return flashLightFactor_; }  // the last update's intensity factor
    bool flashLightThirdPerson() const { return thirdPerson(); }  // 0x100E0700: tools

    // Exec_SwitchPlayerFlashLightMode (0x10022F90), the scripts' way to drive the torch: 0 clears
    // the curve modes, 1 fades in, 2 fades out, 3..12 blink curve 0..9, 13..22 cinematic curve
    // 0..9, 23 switches it off.
    void switchFlashLightMode(int mode);

    // The radar jammer's torch curves (PlayableActorFlashLight.cpp; docs/gameplay/zombie_types.md
    // 8.3): 0x100962C0 starts curve `curveIndex` of m_flashLight_JammerCurve (the other modes off, +0xEB8 = i,
    // its clock +0xEBC 0); 0x10096300 clears it (+0xEB8 −1, the clock 0 when one was set);
    // 0x10097A20: one is set and its clock is still short of its curve's end
    void jammerCurveStart(i32 curveIndex);
    void jammerCurveClear();
    bool jammerCurveRunning() const;

protected:
    // vt+0xC4 (0x1017B820): 10
    i32 rank() const override { return 10; }

private:
    // The sizes of the array members below
    static constexpr size_t kTorchCurveCount = 10;  // blink and cinematic curves (+0x994, +0x9E4)
    static constexpr size_t kJammerCurveSlots = 3;  // the radar jammer's torch curves (+0xA34)
    static constexpr size_t kSpoolableActionSlots = 3;  // m_SpoolableActions (+0xB7C)
    static constexpr size_t kBeamLightCount = 3;  // the lights of one beam: the spot and the two fills (+0xE88, +0xE94)
    static constexpr size_t kApplySectorCapacity = 8;  // the actor's last applied sectors (+0xD7C)

    // The starting values of members the constructor or the data sets later
    // [I] survivorFamily_ and survivorOutfit_ before survivorAppearanceSet (the defaults are not traced)
    static constexpr i32 kDefaultSurvivorFamily = 12;
    static constexpr i32 kDefaultSurvivorOutfit = 1;

    static constexpr i32 kDefaultExpertReloadHandlingLevel = 3;  // +0x910, the handling level the expert reload needs
    static constexpr f32 kBatteryFull = 99;  // +0xEC0, the torch's battery at the load and after a refill (0x1001E290)

    std::unique_ptr<EntityCommand> forcedMove_;  // +0x1010

    // The listener the actor registers with the user manager (+0x378, vtable 0x10329508): its
    // event 0x2000 (vt+0x40, 0x100E7C30) runs the torch's update with TIME's dt.
    struct FlashLightUser final : LyNUser {
        PlayableActor* actor = nullptr;
        void objectPassEnd() override;
    };

    // --- The stimuli for the zombies (PlayableActorPuppets.cpp) ---
    void stimuliLoad(const reflx::View& actor);
    void activated() override;  // vt+0xB8 (0x100E1020)
    void noiseUpdate();  // 0x100DC590

    f32 m_Stimuli_SmellDistance = 0;  // +0x8C8 m_Stimuli_SmellDistance
    f32 m_Stimuli_SmellNemesisDistance = 0;  // +0x8CC m_Stimuli_SmellNemesisDistance
    f32 m_Stimuli_AudioDistanceOnRun = 0;  // +0x8D0 m_Stimuli_AudioDistanceOnRun
    f32 m_Stimuli_EnemyAttackFeedbackDistance = 0;  // +0x8D4 m_Stimuli_EnemyAttackFeedbackDistance
    f32 noise_ = 0;  // +0xE48: the noise's radius

    // --- The zombies' attacks (PlayableActor.cpp) ---
    void attackedLoad(const reflx::View& actor);

    f32 m_TimeAfterGrab_Invicibility = 0;  // +0x944 m_TimeAfterGrab_Invicibility
    bool avoided_ = false;  // +0xE4C: the dodge succeeded (the push in the window, [I] its writer isn't traced)
    bool avoidWindow_ = false;  // +0xE4D
    bool held_ = false;  // +0xE4F: signal list 6002 is live (0x10071D10)
    bool weaponHidden_ = false;  // +0xE58: signal list 1013 is live (0x10071D10)
    OBJRef* grabber_ = nullptr;  // +0xE50
    OBJRef* puncher_ = nullptr;  // +0xE54
    f32 sinceGrab_ = 0;  // +0xE60: the time since the last grab (0x100DB340 adds dt)

    // m_grabBiteParams (+0x934: +0x938 the data, +0x93C the count), GrabBiteParams of 0x3C bytes
    // (registration 0x100E8440): m_timeToReturnToPreviousLevel (+0x34), m_displayBloodScreen
    // (+0x38); m_delayStrugglingTime (+0) and m_repelZombieParam (+4) are the struggle's (not read)
    struct GrabBiteParams {
        f32 returnTime = 0;
        bool bloodScreen = false;
    };

    std::vector<GrabBiteParams> grabBiteParams_;
    u32 grabLevel_ = 0;  // +0xE5C: the grabs survived lately (0 from the constructor 0x100E7E7E)

    // 0x100DB340's part after the invincibility: the level down once the time since the last grab
    // passes its m_timeToReturnToPreviousLevel (while attackable), the blood screen (the hit screen's
    // time 10) held at a level with m_displayBloodScreen
    void grabLevelUpdate();

    // vt+0x218 (0x100E66E0): the weapon state the reset clears (PlayableActorPuppets.cpp)
    void weaponsReset();

    // 0x100DB340's end (PlayableActorPuppets.cpp): the frames of +0xC08 counted, the actor placed
    // at the kept frame
    void interactionFrameUpdate();

    void flashLightCreate();  // 0x100E72C0's torch part
    void flashLightUpdate(f32 dt);  // 0x100E36F0
    void flashLightSetBeam(bool high);  // 0x100E2550
    bool thirdPerson() const;  // 0x100E0700
    Gear::Mat4 flashLightFrame() const;  // the frame the torch follows

    void applyStamina(f32 delta);  // 0x100E09F0

    // PlayableActor.cpp: 0x100E0D60, from vt+0x48 after the Entity's update: the run and
    // recovery breaths with the stamina as their instance parameter 5, and the voice of running
    // into a wall
    void breathe();
    void runCollision();

    // 0x100DB340's anxious voice (after the noise): voice item 4 while asked for, else stopped
    void anxiousVoice();
    void updateRunningZoom(f32 dt);  // vt+0x204 (0x100DCE10)

    // PlayableActor.cpp: vt+0x48's end, the arms' behaviour (0x12) started when it may
    void armsStart();

    // PlayableActorPuppets.cpp: 0x100DB340's landing (the air time, the ground ray, the fall's
    // height as sound global 10, the Land_SWITCH item) and 0x10253210's fall reference
    void landing(f32 dt);

    // PlayableActorHealth.cpp: 0x100DB340's heartbeat (the start of every frame) and its fall's
    // damage (after the landing)
    void heartbeat();
    void fallDamage();

    // 0x100E77D0: the damage of a fall from that height (m_Fall_DamageFromHeight, 0 below 0). [I]
    // The game flow's flags (DAT_10379DEC +0x40's protections, +0x106C's at least 1) are taken as 0
    f32 fallDamageOf(f32 height) const;

    // PlayableActorHud.cpp: 0x100DB340's HUD part, after the breath (with no network replica at
    // +0x18): the hit screen (0x100DFFD0), then the gauges (0x100E4220)
    void hitScreenUpdate(f32 dt);  // 0x100DFFD0

    // PlayableActorHealth.cpp (0x100DB340's hit part, before the hit screen): the
    // directional marks of the last hits, copies of m_HitIndicators_TemplateObject (HIT_DIR.obj)
    // on the view, and the vomit screen's time (+0xD78) with its flag (+0x32C)
    void hitIndicatorAdd(Gear::Vec3 where, f32 time);  // 0x100DF6C0
    void hitIndicatorsUpdate(f32 dt);  // 0x100DF7B0
    void vomitUpdate(f32 dt);  // 0x100DB7F7..0x100DB849

    void hudUpdate(f32 dt);  // 0x100E4220: the health bar, the battery gauge, the ammunition's
    void batteryDisplay();  // 0x100E2AB0: displayBatteryEvent with the torch's state, the gauge up for 8 s
    void ammoUpdate();  // 0x100E20C0: the ammunition gauge of the weapon in use
    void ammoDisplay();  // 0x100E2860: displayAmmoEvent for the weapon in use
    void hudDeath();  // 0x100DD790's HUD part
    bool gamePlayerAlive() const;  // 0x1019A350 on +0x328: its actor (+0x44) alive
    void crosshairHide();  // 0x100DC1F0's: the HUD's current crosshair hidden

    MoveTweakData tweak_;
    RotationTweakData rotationTweak_;

    PadRumbleDescriptor rumbleClimbObstacle_, rumbleDecorpo_, rumbleDefault_, rumbleStamina_;
    PadRumbleDescriptor rumbleHit_, rumbleGrabEnter_, rumbleGrabNearly_;

    struct Shake {
        i32 action, channel;
        f32 start, duration;
    };

    std::vector<Shake> shakes_;  // +0xC0C, newest first (0x100D8CF0)
    bool staminaRumbleQueued_ = false;  // +0xC51, 0x100E7C70

    bool shotLatchSeen_ = false;  // +0xBC0 (0x100DD0E0)
    bool shotLatchNow_ = false;  // +0xBC1
    bool shotLatchReleased_ = false;  // +0xBC2

    f32 lastPadYaw_ = 0;  // +0xC14
    f32 uturnStep_ = 0;  // +0xC4C

    // 0x100DC8B0 (vt+0x50's, 0x100DB2E0): the listed blood effects fathered to the camera's object,
    // 0.15 m along its sight, and switched on; the arms' blood read until it has been 0 four times,
    // then the arms' and the weapon's channels off
    void headshotBloodUpdate();

    // 0x100E5300 (vt+0x50's): the copy fathered to the camera's object 0.15 m along its sight,
    // switched on and faded by its clock (in, held, out: +0xB54..+0xB5C) on its visual's material
    // animations, destroyed past it (and this update then ends); then the water curtain's part
    void waterScreenUpdate(f32 dt);

    // 0x100E5300's end: the third-person puppet (the puppet's vt+0x94(2)) whose water curtain item
    // (FX item 2, +0x664) differs from the actor's +0x310 started (0x1007E9E0(2)) or stopped
    // (0x1007EAB0(2))
    void waterCurtainUpdate();

    u32 m_Water_OnScreen = 0;  // +0xB4C m_Water_OnScreen (VFX_Camera_Water_OnLens.obj)
    f32 m_Water_FadeInTime = 0;  // +0xB54 m_Water_FadeInTime
    f32 m_Water_DurationTime = 0;  // +0xB58 m_Water_DurationTime
    f32 m_Water_FadeOutTime = 0;  // +0xB5C m_Water_FadeOutTime
    OBJRef* waterScreenFx_ = nullptr;  // +0xF78
    f32 waterScreenTime_ = 0;  // +0xF7C

    // The spitter's slime on the view (PlayableActorHealth.cpp; docs/gameplay/
    // zombie_types.md 5.3). 0x100E2DF0 (a paf 0x10001): with m_SpitterScreen loaded, the previous
    // copy destroyed and a new one kept (+0xF74), in the viewports 0x200020 / 0x300070; 0x100E2EE0
    // (vt+0x50's): the copy fathered to the camera's object 0.15 m along its sight, turned as it,
    // and switched on
    void spitScreen();
    void spitScreenUpdate();

    void burnUpdate(f32 dt);  // 0x100E1260
    f32 burnTime_ = 0;  // +0xF80, constructor 0x100DA0DE

    u32 m_SpitterScreen = 0;  // +0xB44 m_SpitterScreen (VFX_Zombies_Spitter_SpitOnCam.obj)
    OBJRef* spitScreenFx_ = nullptr;  // +0xF74

    u32 m_Headshot_BloodScreen = 0;  // +0xB60 m_Headshot_BloodScreen (VFX_Zombies_Generic_BloodOnCam.obj)
    f32 m_Headshot_ProjectionDistance = 0;  // +0xB68 m_Headshot_ProjectionDistance (2 m)
    MathCurve* m_Hit_MoveAnim = nullptr;  // +0xB6C m_Hit_MoveAnim

    std::vector<OBJRef*> bloodOnCam_;  // +0xF68 (count +0xF6C): the copies' references
    i32 bloodCount_ = 0;  // +0xF84
    bool bloodOn_ = false;  // +0xF88
    i32 bloodChannel_ = 0;  // +0xF90

    f32 m_HealthMax_Story = 0;  // +0x37C m_HealthMax_Story
    f32 m_SleepTime = 0;  // +0x384 m_SleepTime
    f32 m_Fall_ToDeathMinHeight = 0.0f;  // +0x8F0 m_Fall_ToDeathMinHeight
    f32 fallHeightFactorInGrab_ = 0.0f;  // +0x8F4
    f32 m_ViewDetection_OpeningAngleDegree_Max = 0.0f;  // +0x8F8 m_ViewDetection_OpeningAngleDegree_Max

    MathCurve* m_Fall_DamageFromHeight = nullptr;  // +0x8E8 m_Fall_DamageFromHeight
    SoundInstanceList heartbeat_;  // +0xD2C (its item +0xD3C)
    f32 m_Crouch_SpeedFactor = 0;  // m_Crouch_SpeedFactor

    // Stamina (normal, easy)
    f32 staminaLowThreshold_[2]{}, staminaNormalThreshold_[2]{}, staminaDrainRunning_[2]{};
    f32 staminaDrainBash_[2]{}, staminaDrainPush_[2]{};  // the swing's and the shove's (0x100E0B50, 0x100E0BA0)
    f32 staminaRefill_[2]{}, staminaRefillLow_[2]{}, staminaDelay_[2]{}, staminaDelayLow_[2]{};

    MathCurve* m_ViewTweaks_RunningStartZoomCurve = nullptr;  // m_ViewTweaks_RunningStartZoomCurve
    MathCurve* m_ViewTweaks_RunningEndZoomCurve = nullptr;  // m_ViewTweaks_RunningEndZoomCurve

    MathCurve* ladderCurves_[2][2]{};  // m_ViewTweaks[0]: [up, down][hor, ver] (+0x10..+0x28)
    Ladder* ladder_ = nullptr;  // +0xC8C
    Gear::Vec3 ladderMove_, ladderLook_;  // +0xC74, +0xC80

    CAM_PlayableActorCamera* camera_ = nullptr;
    PlayerManager* manager_ = nullptr;
    Player* player_ = nullptr;  // +0x328

    // The controller (+0x2F0, rabbids::Actor's slot)
    PlayerController controller_{*this};
    ControlInput input_;  // this frame's (the controller's reads)

    // The interactions
    InteractiveTemplate* currentTemplate_ = nullptr;  // +0xE40
    std::weak_ptr<const char> currentTemplateLife_;  // (tools, currentTemplateAlive)
    BehaviourHandle interaction_;  // +0xE44: its behaviour

    // The frame a corpse's loot action 0x1000008 started at (+0xBC8, the actor's object matrix,
    // 0x100F6900 from the interaction's enter 0x100F8520), and the frames left (+0xC08) before the
    // exit puts the actor back there (0x100E0770 from 0x100FA480 arms 6; 0x100DB340's end)
    Gear::Mat4 interactionFrame_;  // +0xBC8
    i32 interactionFrameFrames_ = 0;  // +0xC08

    CrouchArea* crouchArea_ = nullptr;  // +0xC90
    CrouchArea* crouchAreaIn_ = nullptr;  // +0xC98
    bool interactionsAllowed_ = true;  // +0xF60
    bool scannerRaised_ = false;  // +0xCAE

    // +0xDE8: the reasons the weapon can't be used (docs/gameplay/firearms.md 6.5: 1 no reserve, 4
    // crouched, 8 deep water, 0x10 reloading, 0x40 the clip full, 0x100 no weapon, 0x200 a ladder)
    u32 weaponDisabled_ = 0;  // +0xDE8

    // +0xE0C: the weapon in use's handling level (0x100E5E00), 4 once lowered (0x100E62B0)
    i32 weaponState_ = 0;

    // Controller state
    Gear::Vec3 rawStick_;  // +0x174
    Gear::Vec3 blendedStick_;  // 0x100EEBC0's output (the caller's local)
    Gear::Vec3 rawLook_;  // +0xC24 (the controller's +0x180)
    f32 blendX_ = 0, blendY_ = 0;  // +0xAC, +0xB0: the stick blended toward the input
    f32 timerSinceMoved_ = 0;  // +0x44
    std::vector<f32> speedModifiers_;  // the controller's +0x78: per-frame move factors (the push's)

    // the controller's +0x68: per-frame turn factors (the push's; the pad's look reads them)
    std::vector<f32> rotationModifiers_;

    // The weapons
    void weaponAimUpdate(f32 dt);  // 0x100E6DF0
    void reloadRequestUpdate(f32 dt);  // 0x100E6DF0's reload part

    f32 m_Delay_AutoReload = 0.5f;  // +0x90C m_Delay_AutoReload
    i32 m_WeaponMinimumHandlingLevelToHaveToLaunchExpertReloadAnims =
        kDefaultExpertReloadHandlingLevel;  // +0x910 m_WeaponMinimumHandlingLevelToHaveToLaunchExpertReloadAnims

    i32 blankShotBeforeForced_ = 0;  // +0xDE4
    bool reloadAimLock_ = false;  // +0xDEC: cleared by the reload's start ([I] its readers aren't traced)
    f32 reloadRequestTimer_ = 0;  // +0xDF0
    bool reloadRequested_ = false;  // +0xDF4: the automatic request

    u32 m_Weapon_FrontKick_Template = 0;  // +0x91C m_Weapon_FrontKick_Template
    OBJ* frontKickObject_ = nullptr;  // +0xE10
    Weapon_Entity* frontKick_ = nullptr;  // +0xE14 / +0xE18
    bool kickOut_ = false;  // +0xE20 ([I] its writer isn't traced: never)

    Weapon_Entity* weaponInUse_ = nullptr;  // +0xDE0

    // +0x924 m_PuppetsContext (rabbids::PuppetsContextData): the survivor's puppets' objects, the
    // first person's (+0x924) and the third person's (+0x92C), templates then the copies made
    // (PC_Actor: Puppet_HM_First.obj, Puppet_Daren_Third.obj)
    OBJ* puppetsContext_[2] = {};
    OBJRef* fixedPartCopy_[2] = {};  // [I, T292] puppetFixedPart's copies, by kind - 1

    i32 survivorFamily_ = kDefaultSurvivorFamily, survivorOutfit_ = kDefaultSurvivorOutfit;
    Shape_Manager::SpawnData survivorLook_;
    bool survivorAppearanceBound_ = false;
    i32 remoteThirdAction_ = -1;  // ours (co-op): the third-person action of its owner this body plays
    u32 remoteThirdTraceClock_ = 0;  // ours (co-op): the third-person action's trace, every tenth frame
    f32 remoteLife_ = 0;  // ours (co-op): a remote body's health while it lives (restored when its owner is reborn)
    i32 remoteWeaponType_ = 0;  // ours (co-op): the weapon type in a remote body's hand (0 none)
    i32 remoteWeaponAsked_ =
        0;  // ... and the one its owner holds (a type without a pickup is held by nobody: asked once)
    OBJRef* remoteInventoryRef_ = nullptr;  // ours (co-op): a remote body's own inventory object, as long as it exists
    bool remoteScanner_ = false;  // ours (co-op): a remote body's owner has the scanner raised
    OBJRef* remoteScannerRef_ = nullptr;  // ... its copy of the pad's model
    OBJRef* remoteScannerLight_ = nullptr;  // ... and of its blue light
    SoundInstanceList remoteScannerLoop_;  // ... and the scanner's loop at the pad
    i32 remoteScannerLink_ = -1;  // ... and its link on the puppet's table
    bool remoteAimEdge_ =
        false;  // ours (co-op): the aim the body was last shown in (its raise 47 and release 48 play on the change)
    bool remoteCrouchEdge_ =
        false;  // ours (co-op): the crouch the body was last shown in (the weapon's StandToCrouch on the change)
    f32 remoteShellSpeed_ = 1.0f;  // shared by the opening, each shell and the closing action
    f32 remoteBusyTime_ =
        0.0f;  // ours (co-op): seconds the busy action has been playing (a bare shove's clip never ends)
    f32 remoteBloodTime_ =
        -1.0f;  // ours (co-op): seconds its owner's blood has been shown on it, -1 none (coop.md 12.55)
    // ours (co-op, coop.md 12.56): its owner's breath's and anxious voice's items (-1 none), kept playing at the body as the owner's
    // lists play them (not restarted while one plays), and the voice's held signal sounds; on the owner's side what was last told
    i32 remoteBreathItem_ = -1;
    i32 remoteAnxiousItem_ = -1;
    SoundInstanceList remoteBreath_;
    SoundInstanceList remoteAnxious_;
    std::vector<SoundInstanceList> remoteVoiceSignals_;
    std::map<i32, i32>
        remoteSoundLast_;  // ours (co-op): the last instance each item's sound played here (remoteSoundPlay's stop)
    i32 breathTold_ = -1;
    bool anxiousTold_ = false;
    i32 remoteClipSwapped_ =
        -1;  // ours (co-op): the action whose slot holds the first person's clip (a grab's, a finishing blow's), -1 none
    i32 remoteGrabAction_ = -1;  // ours (co-op): its owner's grab action it plays (coop.md 12.72), -1 none
    i32 remoteFinishAction_ = -1;  // ours (co-op): the finishing blow's action while the body plays it (coop.md 12.72)
    i32 remoteBusyAction_ = -1;  // ours (co-op): the action of an event a remote body plays (a shot, a reload), -1 none
    bool remoteAimingNow_ = false;  // ours (co-op): the owner aims (its aim's own pose)
    // ours (co-op): a remote body's bag over its head in deep water (BehaviourDeepWater's states: 0 none, 1 the take-out, 2 held,
    // 3 the take-in), its copy of the backpack shown and its link on the puppet's table
    i32 remoteBagState_ = 0;
    i32 remoteBagLink_ = -1;
    bool remoteBagKit_ = false;  // ... the first person's bag actions (120 to 123) merged into its kit
    void remoteBagShow(bool on);  // (PlayableActorRemote.cpp)
    // ours (co-op): the object of a remote body whose sounds are heard by distance (slib::ai::objectFalloffSet, coop.md 12.44)
    OBJ* remoteFalloffObject_ = nullptr;
    // ours (co-op): the backpack a remote body wears (the party's, coop.md 12.40), as backpackShow last showed it; -2 not yet
    i32 remoteBackpackShown_ = -2;
    // ours (co-op): a remote body's bag in its hands while its owner searches it (the backpack's kneel, coop.md 12.47), and its link
    bool remoteSearchBag_ = false;
    i32 remoteSearchBagLink_ = -1;
    void remoteSearchBagShow(bool on);  // (PlayableActorRemote.cpp)
    void remoteFalloffSet(OBJ* object);  // (PlayableActorRemote.cpp; nullptr lets the last one go)

    void remoteShotShow(i32 attack);  // ours (co-op): a gun's shot shown on a remote body (PlayableActorRemote.cpp)

    HumanPuppet* puppetOfContext(i32 kind, bool* made);

    Weapon_Entity* weaponSelected_ = nullptr;  // +0xDD8
    i32 weaponIndex_ = -1;  // +0xDDC: its inventory instance's index
    Weapon_Entity* weaponPicked_ = nullptr;  // +0xDCC: the last weapon selected of types 1..0x16
    i32 weaponPickedIndex_ = -1;  // +0xDD0
    i32 lastWeaponType_ = -1;  // +0xDF8

    SpoolableAction m_SpoolableActions[kSpoolableActionSlots] = {};  // +0xB7C m_SpoolableActions

    // +0xDB8 (count +0xDBC) and +0xDC4: the respawn's weapon list (0x100E13A0 → 0x100E5E90, the
    // versus modes'), empty in the campaign
    std::vector<Weapon_Entity*> weaponList_;
    i32 weaponListIndex_ = -1;

    // The inventory (0x100E2BD0)
    u32 m_BackPack_Inventory_Template = 0;  // +0x914 m_BackPack_Inventory_Template (PlayerInventory.obj)
    OBJ* inventoryObject_ = nullptr;  // +0xDAC
    Inventory* inventory_ = nullptr;  // +0xDB0

    bool weaponReEquipped_ = false;  // +0xE0A: the ammunition's display done (0x100E5E00 skips it once)
    bool throwableReplacing_ = false;  // +0xDFC: don't lower an item already thrown
    bool emptyClip_ = false;  // +0xDEF
    bool aiming_ = false;  // +0xCAD

    f32 invincibility_ = 0;  // +0xE64
    f32 pushInvincibility_ = 0, meleeInvincibility_ = 0;  // +0x948, +0x94C

    MathCurve* m_Footkick_AnimSpeedRatioCurve = nullptr;  // +0x83C m_Footkick_AnimSpeedRatioCurve
    f32 footkickMinPitch_ = 0, footkickMaxPitch_ = 0, footkickBlendSpeed_ = 0;  // +0x82C, +0x830, +0x834

    MathCurve* viewCalibration_ = nullptr;  // m_ViewTweaks[0].CalibrationCurve
    MathCurve* aimingHelperSnapSpeed_ = nullptr;  // m_ViewTweaks[0].aimingHelperSnapSpeed
    f32 aimingHelperBlendSpeed_ = 0, noAimingHelperBlendSpeed_ = 0, noAimRotationFactor_ = 0;  // +0x8AC, +0x8B0, +0x8B4
    f32 noAimStrafeFactor_ = 0, snapTime_ = 0, snapDistance_ = 0;  // +0x8B8, +0x8BC, +0x8C0

    MathCurve* hthMove_ = nullptr;  // +0x4B0 hthCoefFromTime_Move
    MathCurve* hthRotate_ = nullptr;  // +0x6AC hthCoefFromTime_Rotate
    MathCurve* m_UturnCurveAngularSpeed = nullptr;  // +0x4B8 m_UturnCurveAngularSpeed (Uturn.crv)
    f32 shootMaxInputInteraction_ = 0, footkickMaxInputInteraction_ = 0;  // +0x828, +0x84C

    // Actor state
    Gear::Vec3 moveVelocity_;  // +0x864
    f32 yaw_ = 0, pitch_ = 0;  // +0x880, +0x894

    u32 yawKind_ = 0, pitchKind_ = 0;  // +0x878, +0x88C (the constructors' 0: 0x100D9454, 0x100D9484)
    u8 yawMask_ = kSerializerMaskAll, pitchMask_ = kSerializerMaskAll;  // +0x87C, +0x890 (the constructors' 0xFF)

    bool run_ = false, uturn_ = false;
    f32 stamina_ = 1;  // +0xC34
    bool staminaLow_ = false;  // +0xC30
    f32 refillDelay_ = 0;  // +0xC54: time left before the refill

    // The breath (0x100E0D60): its list (+0xC38, empty with item −1 from the constructor 0x100D92A0)
    // and the wall bump's latch (+0xC50: bumped, until the DYN has no wall report)
    SoundInstanceList breath_;
    bool wallBumped_ = false;

    // The anxious voice: asked for this frame (+0xCC4, by 0x100B2DA0) and its list (+0xCB0)
    bool anxious_ = false;
    SoundInstanceList anxiousSounds_;

    // The walk's first-move foley's tuning (m_FoleyWalkFirstMoveSpeed +0x8A4,
    // m_FoleyWalkFirstMoveTime +0x8A8; the walk behaviour keeps its clock)
    f32 m_FoleyWalkFirstMoveTime = 0, firstMoveTime_ = 0;

    // The landing (0x100DB340); the fall reference (rabbids::Actor +0x304) is kept by 0x10253210
    bool inAir_ = false;  // +0xC68
    f32 airTime_ = 0;  // +0xC6C
    bool landingReactions_ = true;  // +0xC70: some states clear it, which silences the next landing
    i32 landingMaterial_ = -1;  // +0xC5C: the landing ray's surface, −1 on other frames

    std::array<u32, kApplySectorCapacity> applySectors_{};  // +0xD7C in the PC object: actor's last applied sectors
    u32 applySectorCount_ = 0;  // +0xD9C, DLL 0x100DB340

    // The running zoom's curve and clock (+0xBB4, +0xBB8, +0xBBC)
    MathCurve* zoomCurve_ = nullptr;
    f32 zoomT_ = 0;
    f32 zoomRate_ = 1;

    // --- The torch ---
    // Tuning (PC_Actor.reflx over rabbids_PlayableActor.rflxi; the registration 0x100E88A0)
    bool m_displayFlashLight = false;  // +0x950 m_displayFlashLight: the torch is on
    u32 m_flashLightTemplate = 0;  // +0x954 m_flashLightTemplate: PC_SpotLight.obj
    Gear::Vec3 offsetPos_[2], offsetRotations_[2];  // +0x95C / +0x968, _Third +0x978 / +0x984
    f32 blendCoef_[2] = {};  // +0x974, _Third +0x990

    MathCurve* m_flashLight_BlinkCurve[kTorchCurveCount] = {};  // +0x994 m_flashLight_BlinkCurve
    MathCurve* m_flashLight_CinematicCurve[kTorchCurveCount] = {};  // +0x9E4 m_flashLight_CinematicCurve
    MathCurve* m_flashLight_JammerCurve[kJammerCurveSlots] = {};  // +0xA34 m_flashLight_JammerCurve

    MathCurve* fadeInCurve_ = nullptr;  // +0xA4C
    MathCurve* fadeOutCurve_ = nullptr;  // +0xA54

    f32 m_flashLight_BatterieConsumeSpeed = 0;  // +0xA5C m_flashLight_BatterieConsumeSpeed (high beam)
    f32 consumeSpeedLowBeam_ = 0;  // +0xA60
    f32 highBeamToggleHoldTime_ = 0;  // +0xA64
    f32 m_flashLight_BatterieFillinSpeed = 0;  // +0xA68 m_flashLight_BatterieFillinSpeed
    f32 m_flashLight_BatterieTimeout = 0;  // +0xA6C m_flashLight_BatterieTimeout
    f32 m_flashLight_BatterieMinToBlink = 0;  // +0xA70 m_flashLight_BatterieMinToBlink
    f32 m_flashLight_BatterieMinToOrange = 0;  // +0xA74 m_flashLight_BatterieMinToOrange

    MathCurve* m_flashLight_BatterieBlink = nullptr;  // +0xA78 m_flashLight_BatterieBlink

    // State (the constructor 0x100D92A0 and the spawn 0x100E72C0)
    OBJRef* torchHalo_ = nullptr;  // +0xF5C
    OBJRef* torchFlare_ = nullptr;  // +0xF58
    OBJ* flashLight_ = nullptr;  // +0xE68: the torch, a copy of the template
    OBJRef* flashLightRef_ = nullptr;  // +0xE68's reference (valid while the copy lives)

    // The lights of the two beams and their base intensities (MDF_Getf param 1 at the spawn): the
    // spot, the third-person fill and the first-person fill. High: components 0, 1, 2 (+0xE88..,
    // bases +0xE70..); low: 4, 5, 6 (+0xE94.., bases +0xE7C..). Component 3, the specular-only
    // light, is never fetched.
    MDF* highLights_[kBeamLightCount] = {};
    MDF* lowLights_[kBeamLightCount] = {};
    f32 highBase_[kBeamLightCount] = {}, lowBase_[kBeamLightCount] = {};

    bool highBeam_ = false;  // +0xEA0
    bool togglePending_ = false;  // +0xEA1: F held while on, waiting for release or the hold
    f32 pressTime_ = 0;  // +0xEA4: TIME_Get at that press
    bool fadeIn_ = false, fadeOut_ = false;  // +0xEAD, +0xEAE
    i32 blinkMode_ = -1, cinematicMode_ = -1, jammerMode_ = -1;  // +0xEB0, +0xEB4, +0xEB8: curve index, -1 none
    f32 curveTime_ = 0;  // +0xEBC

    f32 battery_ = kBatteryFull;  // +0xEC0
    f32 blinkTime_ = 0;  // +0xEC4: the low-battery flicker's clock
    f32 timeSinceOff_ = 0;  // +0xEC8

    bool glitchSound_ = false;  // +0xECC: only ever written 0, so the Glitch sound never plays
    bool drainWhileOff_ = false;  // +0xECD: SetOn's third argument (0 in every caller)
    bool overrideMatrix_ = false;  // +0xECE: place it at +0xED0 once (set with it by 0x10263490,
    Gear::Mat4 savedMatrix_;  // +0xED0   called by the death behaviour's update)

    f32 glitchLast_ = 0;  // +0xF54: the factor the last Glitch check saw
    f32 flashLightFactor_ = 0;  // (the update's local, kept for the tools)
    FlashLightUser flashLightUser_;  // +0x378

    // --- The HUD (PlayableActorHud.cpp). Tuning (0x100E88A0):
    bool m_Aiming_CrosshairActivate = false;  // +0x8C4 m_Aiming_CrosshairActivate (0: the aim hides it)
    f32 m_HitScreen_Duration = 0;  // +0x900 m_HitScreen_Duration (2)
    f32 m_ammoIndicator_lowPercentage = 0;  // +0xBAC m_ammoIndicator_lowPercentage (0.25)
    f32 m_healthbar_lowPercentage = 0;  // +0xBB0 m_healthbar_lowPercentage (0.999)

    // State (the constructor 0x100D92A0 sets +0xD74, +0xDA0, +0xE00, +0xE08 / +0xE09, +0xE0A,
    // +0xEA8, +0xEAC; [I] +0xDA4, +0xDA9 and +0xE04 are never set before they're read: the
    // allocator's memory, taken as 0)
    f32 hitScreenTimer_ = 0;  // +0xD74
    f32 m_VomitoScreen_Duration = 0;  // +0x904 m_VomitoScreen_Duration
    f32 vomitTimer_ = 0;  // +0xD78
    bool vomiting_ = false;  // +0x32C: set by a paf with its +0x2C, then follows the timer (no reader known)

    u32 m_HitIndicators_TemplateObject = 0;  // +0x388 m_HitIndicators_TemplateObject (HIT_DIR.obj)

    struct HitIndicator {  // 0x10 bytes at +0xD58 (the newest last, 8 at most): where, and the seconds left
        Gear::Vec3 where;
        f32 time = 0;
    };

    std::vector<HitIndicator> hitIndicators_;
    struct HitIndicatorCopy {  // 0x20 bytes at +0xD68: the copy and its material animation instance
        OBJ* object = nullptr;
        i64 matanim = 0;
    };

    std::vector<HitIndicatorCopy> hitIndicatorCopies_;

    f32 deathDialogTimer_ = 0;  // +0xCA8: the dead update's one-second timer
    bool deathDialogPending_ = false;  // +0xCAC: armed by the death's HUD part (0x100DD790)

    f32 healthShown_ = 0;  // +0xDA0: the health at the bar's last change
    f32 healthBarTimer_ = 0;  // +0xDA4: up for 8 s from a change, fading over the last second
    bool healthBarHeld_ = false;  // +0xDA9: held up last frame (the GamePad's, or the health under the low mark)

    f32 ammoRatio_ = -1;  // +0xE00: the clip's ratio last sent
    f32 ammoTimer_ = 0;  // +0xE04
    bool ammoLow_ = false;  // +0xE08
    bool ammoGamePad_ = false;  // +0xE09: last frame's GamePad state

    f32 batteryTimer_ = 0;  // +0xEA8
    bool batteryHeld_ = false;  // +0xEAC: held up (low, the drain while off, or the GamePad's)

    bool weatherWeaponOn_ = false;  // +0xF89: last wet-weapon state
    i32 weatherWeaponState_ = 0;  // +0xF8C: last rain state
};

}  // namespace Rabbids
