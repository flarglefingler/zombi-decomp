#pragma once

#include "rabbids/actor_detector.h"
#include "rabbids/zombi_tunning.h"

// rabbids::BunnyActor (Zombie_Actor.obj's AI, Zombie_Actor.reflx; hash 0xDDE20F06, size 0xEF8,
// registration 0x1009BF30, constructor 0x100933C0, vtable 0x10324760; base rabbids::ActorDetector):
// a zombie's actor, the brain over its body (rabbids::BunnyPuppet). A spawner makes it (rabbids::
// AI_Spawner_Template) and hands it its tuning (0x100994A0). Mirrored so far: its life cycle (the
// reset with its rank 30 and its health, the init, the start's registration with the enemy manager),
// the frame's Entity part, the speed category's draw and the command's resolution; its controller
// (the brain), behaviours, perception and specials are the next packages' (docs/gameplay/
// zombies.md 4, 5, 10). docs/gameplay/zombies.md 2.
namespace rabbids {

class BunnyActor final : public ActorDetector {
public:
    static constexpr const char* kClassName = "rabbids::BunnyActor";

    explicit BunnyActor(const reflx::View& values);

    // vt+0x10 (0x1009B940): the ActorDetector's reset (0x10259420 -> the Actor's 0x10256AC0 -> the
    // Entity's 0x1025CE00: its ranks 30, vt+0xC4 = 0x100A09B0), its own state, then the health: the
    // maximum (+0x2C0) × m_Health_EasyCoef in Easy, × m_Health_SurvivorCoef in Survivor (the game
    // flow's bytes +0xAFD / +0xAFE, 0x101BD080 / 0x101BD280), else × 1 (vt+0xE0). [I] No game flow:
    // Normal (docs/deviations.md T5).
    void zd_Reset() override;
    // vt+0x14 (0x102562C0, the Actor's): the Entity's init (0x1025CAA0), the behaviours' mask
    // (vt+0x104, 0x10097960: 0xBF), +0x2B0..+0x2B8 = −1
    void zd_Init() override;
    // vt+0x18 (0x1009B4D0): the Actor's start (0x10256290: the Entity's, AfterPhysics_CB and the puppet
    // placed at the actor; [I] the controller it makes, vt+0x100, isn't mirrored: the brain), the
    // registration with the enemy manager (0x10291350), the interest points' capacity dropped for a
    // zombie that doesn't roam (0x10258BC0(capacity & ~0x1000, 1)). [I] The behaviour vt+0x208
    // starts (0x10095C00), the damage types' lists (0x100975C0) and 0x10097840 aren't mirrored.
    void zd_Start() override;

    // 0x100994A0: the spawner's tuning (rabbids/zombi_tunning.h): the speed category (+0x46C), the
    // sleeper's distance, the roaming radius (+0xC10), the perception's capacity (+0x3D8,
    // 0x10258BC0) and omniscience (vt+0x150), sectors ignored (OBJ_ControlSet 0x40000 on the actor's
    // and the puppet's objects), the cadaver kept (+0x234), one scripted phase from the stance, and
    // last the health (as the reset's). [I] The specials (tank, armored, jammer, explosive, spitter,
    // evolved, super, stuck, screamer, doctor), the scripted phases' list, the rope constraint and
    // m_Offset aren't mirrored.
    void tuningTake(const zd_ZombiTunning& t);
    // +0xEDC m_ItemPolicy (0x1023CF20)
    void itemPolicySet(i32 policy) { itemPolicy_ = policy; }
    // +0xD18 (a screamer's spawn)
    void screamerSpawnedSet() { screamerSpawned_ = true; }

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
    bool registered() const { return registered_; }        // with the enemy manager
    // The first scripted phase (m_ScriptPhases, +0x5C4: 0xB0-byte entries): the stance (+8)
    i32 phaseStance() const { return phaseStance_; }
    bool hasPhase() const { return hasPhase_; }

protected:
    i32 rank() const override { return 30; }  // vt+0xC4 (0x100A09B0)
    // vt+0x48 (0x10094AC0): (frozen, +0x2C8: nothing) the skeleton cached (+0xE9C); [I] 0x10097840
    // not mirrored; with a puppet, the speed category drawn once when 0 (the generator: 1..3); then
    // the Entity's update (0x10253210 -> 0x1025B790). [I] Its sleeper, rage, eye point, detector,
    // interactive callbacks, sniff and specials' timers aren't mirrored.
    void zd_Update1(f32 dt) override;
    // vt+0x4C (0x10257C80 -> 0x10253CB0): when the AI may think (vt+0x130), the controller's tick,
    // then the behaviour manager. [I] No controller yet: the manager only.
    void zd_Update2(f32 dt) override;
    // vt+0x50 (0x10094640): (frozen: nothing) the command resolved into the puppet's target
    // (0x102531D0 -> 0x1025B300); [I] its sounds and flicker aren't mirrored
    void zd_Update3(f32 dt) override;

private:
    // [I] The brain's Idle state's behaviour 0 stood in for (docs/deviations.md T32): the puppet's
    // generic idle (0x10000 + its speed category) played whenever the last one is done
    void idleStandIn();

    // The reflected fields this code reads (0x1009BF30)
    i32 speedCategoryInit_ = 0;  // m_SpeedCategory as the data has it
    f32 healthEasyCoef_ = 1;     // +0xBE0 m_Health_EasyCoef
    f32 healthSurvivorCoef_ = 1; // +0xBF4 m_Health_SurvivorCoef
    f32 sleeperDistance_ = 0;    // +0xC34 m_sleeperDetectionDistance
    f32 sleeperImmediate_ = 0;   // +0xC38 m_sleeperImmediateDetectionDistance
    // State
    i32 speedCategory_ = 0;      // +0x46C
    f32 roamingRadius_ = 0;      // +0xC10
    bool keepCadaver_ = false;   // +0x234 m_KeepCadaver
    i32 itemPolicy_ = 0;         // +0xEDC
    bool screamerSpawned_ = false;  // +0xD18
    bool registered_ = false;
    bool hasPhase_ = false;
    i32 phaseStance_ = 0;
    zd_ZombiTunning tuning_;     // +0xD30: the spawner's, copied (0x10094350)
    bool hitReceived_ = false;   // +0xEA8 (vt+0x120)
    zd_LastHit lastHit_;
};

}  // namespace rabbids
