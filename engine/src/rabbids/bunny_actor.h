#pragma once

#include <memory>
#include <vector>

#include "rabbids/actor_detector.h"
#include "rabbids/zombi_tunning.h"

// rabbids::BunnyActor (Zombie_Actor.obj's AI, Zombie_Actor.reflx; hash 0xDDE20F06, size 0xEF8,
// registration 0x1009BF30, constructor 0x100933C0, vtable 0x10324760; base rabbids::ActorDetector):
// a zombie's actor, the brain over its body (rabbids::BunnyPuppet). A spawner makes it (rabbids::
// AI_Spawner_Template) and hands it its tuning (0x100994A0). Mirrored: its life cycle (the reset
// with its rank 30 and its health, the init with the zombies' behaviour table, the start with its
// controller, the enemy manager's registration and its start behaviour), its frame (vt+0x48: the
// speed category's draw, the sleeper switch, the rage; the Entity's update and the detector;
// vt+0x4C: the controller's tick and the behaviours; vt+0x50: the command's resolution), the
// scripted phases, and what its brain reads of it (rabbids/bunny_controller.h). Its specials (the
// jammer, the screamer, the spitter, the explosive, the armored), its interactive callbacks, the
// auto-injector and the sniff pose aren't mirrored (docs/deviations.md T32). docs/gameplay/
// zombies.md 2, 4.
namespace rabbids {

class zd_BunnyController;
class BaseEnemy_Puppet;

// A scripted phase (m_ScriptPhases' 0xB0-byte entries, registration 0x1009E1B0; zd_: the struct's
// name isn't known): where to go and how fast, the stance, the wait animations to pick from, the
// end's trigger, the cut on a hit, the ragdoll.
struct zd_ScriptPhase {
    zd_OBJRef* destination = nullptr;  // +0 m_Move_DestObj
    i32 stance = -1;                   // +8 m_stance
    f32 speed = 0;                     // +0xC m_Move_Speed
    std::vector<i32> waitAnims;        // +0x10 m_Wait_Anim
    bool checkAtDestination = false;   // +0x20 m_Trigger_CheckAtDestination
    bool hasTrigger = false;           // +0x28 m_Trigger_ToCheck (its tests: +0x50)
    bool cutAnimOnHit = false;         // +0xA8 m_Phase_CutAnimOnHit
    bool ragdoll = false;              // +0xA9 m_Ragdoll
};

class BunnyActor final : public ActorDetector {
public:
    static constexpr const char* kClassName = "rabbids::BunnyActor";

    explicit BunnyActor(const reflx::View& values);
    ~BunnyActor() override;

    // vt+0x10 (0x1009B940): the ActorDetector's reset (0x10259420 -> the Actor's 0x10256AC0 -> the
    // Entity's 0x1025CE00: its ranks 30, vt+0xC4 = 0x100A09B0), its own state (+0xE54 = 1, +0xD2C =
    // 1), then the health: the maximum (+0x2C0) × m_Health_EasyCoef in Easy, × m_Health_SurvivorCoef
    // in Survivor (the game flow's bytes +0xAFD / +0xAFE, 0x101BD080 / 0x101BD280), else × 1
    // (vt+0xE0). [I] No game flow: Normal (docs/deviations.md T5).
    void zd_Reset() override;
    // vt+0x14 (0x102562C0, the Actor's): the Entity's init (0x1025CAA0), vt+0x104 (0x10097960: the
    // zombies' table, mask 0xBF), +0x2B0..+0x2B8 = −1
    void zd_Init() override;
    // vt+0x18 (0x1009B4D0)
    void zd_Start() override;

    // 0x100994A0: the spawner's tuning (rabbids/zombi_tunning.h)
    void tuningTake(const zd_ZombiTunning& t);
    // +0xEDC m_ItemPolicy (0x1023CF20)
    void itemPolicySet(i32 policy) { itemPolicy_ = policy; }
    // +0xD18 (a screamer's spawn)
    void screamerSpawnedSet() { screamerSpawned_ = true; }

    // --- What the brain and the behaviours read (docs/gameplay/zombies.md 4) ---
    zd_BunnyController* controller() const { return controller_.get(); }  // +0x2F0
    // 0x10097A00: attacking, its controller holding the player's grabber slot (C+0x157), unless
    // m_WhichController (+0x658) is 3 (0 in every zombie: the default controller)
    bool attacking() const;
    BaseEnemy_Puppet* body() const;                        // vt+0xA4
    // --- Damage (bunny_actor_damage.cpp; docs/gameplay/melee.md 5.3) ---
    // vt+0x160 (0x10097F20): the special zombies' immunities and the ground's (+0x478, +0xD26,
    // +0xE94: none here), then the ActorDetector's (0x10258810): the dispatch by type (0x10255510),
    // and the detector learns its attacker. [I] The learning (0x102583B0, the detection of a player
    // attacker, +0x410) is the perception's (docs/gameplay/zombies.md 10, package 8): not mirrored
    void pafReceive(const zd_Paf& paf) override;
    // vt+0x120 (0x10095BF0): +0xEA8 set, then the Actor's 0x10254630, which picks the hit behaviour
    // (7 standing and alive, 8, 9 ragdolled). [I] The zombie's table (0x10090620) and its hit
    // behaviours are the next package's: the stand-in runs the damage part of 7's enter at once
    // (rabbids/behaviour_hit_reaction.h; docs/deviations.md T38) and starts nothing
    std::unique_ptr<zd_Behaviour> hitBehaviour(const zd_Paf& paf) override;
    // vt+0xA4 (0x101A69D0): its puppet
    Puppet* enemyPuppet() const override { return puppet_; }
    // vt+0x144 (0x100967A0): 0x100011
    i32 deathGeneric() const override { return 0x100011; }
    // Tools: the stand-in's last hit (its bone, the damage after the headshot's multiplier, the
    // combo's grade and overflow) and how many it took
    struct zd_LastHit {
        u32 count = 0;
        u32 bone = 0;
        f32 damage = 0;
        i32 level = 0;
        bool down = false;
        bool headshot = false;
    };
    const zd_LastHit& zd_lastHit() const { return lastHit_; }

    // State, for the tools
    i32 speedCategory() const { return speedCategory_; }  // +0x46C m_SpeedCategory
    f32 roamingRadius() const { return roamingRadius_; }  // +0xC10 m_RoamingRadius
    // The engage state's: m_RoamingRadius = m_RoamingRadiusAfterAttack (+0xC14)
    void roamingRadiusAfterAttack() { roamingRadius_ = roamingRadiusAfterAttack_; }
    // 0x10097810: m_RoamingCenter (+0xC1C) at the actor's position
    void roamingCenterReset();
    // 0x10096480: a roaming destination for the detector (+0x428 / +0x463)
    void roam();
    f32 aggressiveRadius() const { return aggressiveRadius_; }  // +0x588 m_AggressiveRadius
    f32 normalRadius() const { return normalRadius_; }          // +0x58C m_NormalRadius
    f32 distanceFarSee() const { return distanceFarSee_; }      // +0xC28 m_DistanceFarSee
    f32 idleExtra() const { return idleExtra_; }                // +0xE54
    void idleExtraSet(f32 t) { idleExtra_ = t; }
    // 0x10098400: +0xE44, the target within the speed category's m_RageSettings radius
    void rageRadiusSet(f32 distance);
    // 0x100983C0: the rage full, or the puppet in the run's category (0x1B)
    bool runningRage() const;
    f32 rage() const { return rage_; }  // +0xE40
    // 0x100972A0(direction, alerted, &turn, &angle): the generic action that turns the body toward
    // `direction` (0x6000001, or 0x5000002 alerted; + 1 / 3 by 90°, + 2 / 4 by 180° past 60° / 150°
    // when the puppet has it), the turn it makes (±π/2, ±π, 0) and the angle; −1 without one
    i32 turnGeneric(core::Vec3 direction, bool alerted, f32* turn, f32* angle) const;
    // The attack's decision's values (0x100B3160)
    f32 prepareGrabDistance() const { return prepareGrabDistance_; }  // +0xB6C m_DistanceThresholdForPrepareGrab
    f32 avoidHeightMinGrab() const { return avoidHeightMinGrab_; }    // +0xB60 m_AvoidHeightMin_Grab
    f32 avoidHeightMinPunch() const { return avoidHeightMinPunch_; }  // +0xBB8 m_AvoidHeightMin_Punch
    f32 forbiddenGrabAngle() const { return forbiddenGrabAngle_; }    // +0xBA8 m_ForbiddenGrabAngle
    f32 distanceToLaunch() const { return distanceToLaunch_; }        // +0x5B0 m_DistanceToLaunchFirstattack
    f32 margeToLaunch() const { return margeToLaunch_; }              // +0x5B4 m_MargeToLaunchFirstattack
    // 0x10096730: m_DamageFirstattack_Punch (+0xBC8) × the difficulty's coefficient ([I] Normal: 1)
    f32 punchDamage() const { return punchDamage_; }
    // The punch's chance by the target's health (+0xBD0, Easy +0xBD8, Survivor +0xBEC: [I] Normal)
    zd_MTH_tt_Curve* punchCurve() const { return punchCurve_; }
    // 0x100B2D30: the attack must be a punch (the first one, +0xD2C, unless Survivor without
    // m_ForceFirstPunch_Survivor; a jammer's that wouldn't kill; an explosive or armored zombie
    // that can't grab)
    bool forcePunch(bool lethal) const;
    // 0x100B2D10: a jammer's lethal punch (+0x478)
    bool jammerLethal(bool lethal) const { return jammer_ && lethal; }
    // The prepares' dodge settings: the type (1 distance, 2 angle, 3 both, 4..7 with the push), the
    // distance, the angle (degrees), the height, the window, the dodge prompt's start and the
    // debug display. The grab's m_AvoidGrabType, m_AvoidDistanceMin, m_AvoidAngleMin,
    // m_AvoidHeightMin_Grab, m_AvoidIsPossibleTime, m_StartQTETime, m_DebugPrepareGrab (+0xB54..);
    // the punch's m_AvoidPunchType, m_AvoidDistanceMin_Punch, ... (+0xBAC..)
    struct zd_Avoid {
        i32 type = 0;
        f32 distance = 0, angle = 0, height = 0, window = 0, qteStart = 0;
        bool debug = false;
    };
    const zd_Avoid& avoidGrab() const { return avoidGrab_; }
    const zd_Avoid& avoidPunch() const { return avoidPunch_; }
    f32 prepareGrabCoolDown() const { return prepareGrabCoolDown_; }        // +0xB74 m_PrepareGrabCoolDownTime
    f32 repelCoolDown() const { return repelCoolDown_; }                    // +0xB78 m_PrepareGrab_RepelCooldown
    f32 biteDamage() const { return biteDamage_; }                          // +0x59C m_DamageFirstattack
    zd_MTH_tt_Curve* prepareTurnCurve() const { return prepareTurnCurve_; }  // +0xBA0 m_PrepareGrab_RotationSpeedCoeffCurve
    f32 jammerPunchDamage() const { return jammerPunchDamage_; }            // +0x49C m_JammerDamageFirstattack_Punch
    bool jammer() const { return jammer_; }                                  // +0x478 m_RadarJammer_Enabled
    // +0xD2C: the next attack is the first (cleared by the punch state's exit, 0x100B68D0)
    void firstAttackClear() { firstAttackPunch_ = false; }
    // +0xD2D: a jammer's punch found the player's health under its damage (0x100A0500)
    bool lethalPunch() const { return lethalPunch_; }
    void lethalPunchSet(bool on) { lethalPunch_ = on; }
    // +0xE58: a missed grab's cool-down over (0x100AAD00)
    bool grabCoolDownOver() const { return grabCoolDownOver_; }
    void grabCoolDownOverSet(bool on) { grabCoolDownOver_ = on; }
    // 0x10098380: a missed grab's rage, 1 / m_MissedGrabsToEnrage of the speed category's settings
    void rageMissedGrab();
    const std::vector<zd_ScriptPhase>& phases() const { return phases_; }  // +0x5C4
    std::vector<zd_ScriptPhase>& phasesMutable() { return phases_; }
    bool phasesLoop() const { return tuning_.scriptedPhaseMode != 0; }     // +0xD7C (the tuning's m_ScriptedPhaseMode)
    f32 sleeperImmediate() const { return sleeperImmediate_; }   // +0xC38
    f32 sleeperAngleMax() const { return sleeperAngleMax_; }     // +0xC3C
    f32 sleeperDuration(i32 i) const { return sleeperDuration_[i]; }  // +0xC44 / +0xC48
    f32 habituationTime() const { return habituationTime_; }     // +0xC2C m_TimeBeforeDecrementProba
    f32 habituationRate() const { return habituationRate_; }     // +0xC30 m_ProbaDecrementation

    // Entity's and Actor's virtuals
    core::Vec3 eye() const override;     // vt+0x5C (0x100534E0 -> the puppet's vt+0xF0)
    f32 maxSpeed() const override;       // vt+0x64 (0x10097490 -> the puppet's vt+0xA4)
    bool blocked(bool walls, bool actors, bool strict) const override;  // vt+0x17C (0x100974B0)

    // State, for the tools
    bool registered() const { return registered_; }        // with the enemy manager
    i32 phaseStance() const { return phases_.empty() ? 0 : phases_[0].stance; }
    bool hasPhase() const { return !phases_.empty(); }
    bool sleeping() const { return sleeper_; }             // +0xE89

protected:
    i32 rank() const override { return 30; }  // vt+0xC4 (0x100A09B0)
    // vt+0x48 (0x10094AC0)
    void zd_Update1(f32 dt) override;
    // vt+0x4C (0x10257C80 -> 0x10253CB0): when the AI may think (vt+0x130), the controller's tick,
    // then the behaviour manager
    void zd_Update2(f32 dt) override;
    // vt+0x50 (0x10094640): (frozen: nothing) the command resolved into the puppet's target
    // (0x102531D0 -> 0x1025B300); [I] its sounds and flicker aren't mirrored
    void zd_Update3(f32 dt) override;
    void controllerForget() override;
    // vt+0x1A8 (0x10095D50), the death behaviour's start: the Entity's (0x10254C90: the +0x18
    // gate's vt+8, none here), the stimuli meant for this zombie only dropped (0x102959F0), the
    // run-time control bit 0x40000 cleared on its object and its puppet's (OBJ_ControlSet). [I] Not
    // mirrored: the puppet's effects (0x10266250, 0x1026AA80, 0x1026A250, 0x10269D90 / 0x10269D20)
    // and the hanged one's rope (+0xE7A without +0xE8A, 0x10098600)
    void deathStart() override;

private:
    // 0x10098940: the sleeper's perception switched on (detector type 0, m_sleeperDetectionDistance,
    // vision and hearing only, m_SleeeperDetection_TargetLifeTime) or back
    void sleeperSet(bool on);
    // 0x10098430: the rage by the speed category, and the run's start at full rage
    void rageUpdate(f32 dt);

    // The reflected fields this code reads (0x1009BF30)
    i32 speedCategoryInit_ = 0;  // m_SpeedCategory as the data has it
    f32 healthEasyCoef_ = 1;     // +0xBE0 m_Health_EasyCoef
    f32 healthSurvivorCoef_ = 1; // +0xBF4 m_Health_SurvivorCoef
    f32 aggressiveRadius_ = 0;   // +0x588
    f32 normalRadius_ = 0;       // +0x58C
    f32 distanceToLaunch_ = 0;   // +0x5B0
    f32 margeToLaunch_ = 0;      // +0x5B4
    f32 avoidHeightMinGrab_ = 0; // +0xB60
    f32 prepareGrabDistance_ = 0;  // +0xB6C
    f32 forbiddenGrabAngle_ = 0; // +0xBA8
    f32 avoidHeightMinPunch_ = 0;  // +0xBB8
    f32 punchDamage_ = 0;        // +0xBC8 m_DamageFirstattack_Punch
    zd_MTH_tt_Curve* punchCurve_ = nullptr;  // +0xBD0 m_CurveToPunchFromPlayerHealth
    f32 roamingRadiusAfterAttack_ = 0;  // +0xC14
    core::Vec3 roamingCenter_;   // +0xC1C
    f32 distanceFarSee_ = 0;     // +0xC28
    f32 habituationTime_ = 0;    // +0xC2C
    f32 habituationRate_ = 0;    // +0xC30
    f32 sleeperDistance_ = 0;    // +0xC34 m_sleeperDetectionDistance
    f32 sleeperImmediate_ = 0;   // +0xC38 m_sleeperImmediateDetectionDistance
    f32 sleeperAngleMax_ = 0;    // +0xC3C m_sleeperPlayerAngleMax
    f32 sleeperLifeTime_ = 0;    // +0xC40 m_SleeeperDetection_TargetLifeTime
    f32 sleeperDuration_[2] = {};  // +0xC44 / +0xC48
    struct Rage {
        f32 radius = 0, timeToEnrage = 0, timeToCoolDown = 0, headshotsToEnrage = 0, missedGrabsToEnrage = 0;
    } rageSettings_[3];          // +0xC4C m_RageSettings (0x14 each)
    zd_Avoid avoidGrab_;         // +0xB54..+0xB70
    zd_Avoid avoidPunch_;        // +0xBAC..+0xBC4
    f32 prepareGrabCoolDown_ = 0;           // +0xB74
    f32 repelCoolDown_ = 0;                 // +0xB78
    f32 biteDamage_ = 0;                    // +0x59C
    zd_MTH_tt_Curve* prepareTurnCurve_ = nullptr;  // +0xBA0
    f32 jammerPunchDamage_ = 0;  // +0x49C
    bool lethalPunch_ = false;   // +0xD2D
    bool grabCoolDownOver_ = false;  // +0xE58
    bool jammer_ = false;        // +0x478 m_RadarJammer_Enabled
    // State
    std::unique_ptr<zd_BunnyController> controller_;  // +0x2F0
    i32 speedCategory_ = 0;      // +0x46C
    f32 roamingRadius_ = 0;      // +0xC10
    bool keepCadaver_ = false;   // +0x234 m_KeepCadaver
    bool firstAttackPunch_ = true;  // +0xD2C
    f32 rage_ = 0;               // +0xE40
    bool inRageRadius_ = false;  // +0xE44
    f32 idleExtra_ = 1;          // +0xE54
    bool sleeper_ = false;       // +0xE89
    i32 itemPolicy_ = 0;         // +0xEDC
    bool screamerSpawned_ = false;  // +0xD18
    bool registered_ = false;
    std::vector<zd_ScriptPhase> phases_;  // +0x5C4
    zd_ZombiTunning tuning_;     // +0xD30: the spawner's, copied (0x10094350)
    bool hitReceived_ = false;   // +0xEA8 (vt+0x120)
    zd_LastHit lastHit_;
};

}  // namespace rabbids
