#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Triggers/Trigger.h"

// A zombie spawner and the tuning of the zombie it makes.
// ZombiTunning is the spawner's zombi_type struct (registration 0x1023EBD0, 0x10C bytes): the zombie's speed, jammer,
// perception, special types, items and scripted phases, which spawn() hands to the zombie (BunnyActor::tuningTake).
// rabbids::AI_Spawner_Template (hash 0x1AB0B55D, size 0x180, registration 0x1023DEF0, constructor 0x1023C600) counts
// its delay, spawns once and answers the level scripts' methods (AI_Spawner_Template.cpp has the bodies).
// Was: AI_Spawner_Template.h, ZombiTunning.h (wave 4.2)
// Specified by docs/gameplay/zombies.md 3.1 and docs/gameplay/zombie_types.md (the special types).

namespace Rabbids {

class BunnyActor;
class Entity;

// rabbids::AI_Spawner_Template::ZombiTunning (registration 0x1023EBD0, 0x10C bytes): a spawner's
// zombie, its zombi_type (+0x34), which the spawn reads (0x1023CF20) and the zombie takes
// (rabbids::BunnyActor 0x100994A0, which copies it to its +0xD30). The offsets are the struct's.
// docs/gameplay/zombies.md 3.1.
struct ZombiTunning {
    // The defaults of the registration's fields that are not 0 (0x1023EBD0), for the member and for the read
    static constexpr i32 kDefaultJammerType = 3;
    static constexpr u32 kDefaultScreamerMax = 6;
    static constexpr i32 kDefaultSpecialType = 4;

    // 0x1023EA20: rabbids::AI_Spawner_Template::SpanwerScriptedPhases (0xA0 bytes).
    struct ScriptedPhase {
        u32 destination = 0;
        i32 stance = -1;
        i32 animation = -1;
        bool checkAtDestination = false;
        ai::Trigger trigger;
        bool cutAnimOnHit = false;
        bool ragdoll = false;
    };

    i32 speedCategory = 0;          // +0x00 m_SpeedCategory
    bool radarJammer = false;       // +0x04 m_RadarJammer_Enabled (an int)
    i32 jammerType = kDefaultJammerType;             // +0x08 m_JammerType
    f32 jamRadius = 0;              // +0x0C m_JamRadius
    std::vector<u32> jammerTeleportPoints;  // +0x10 m_JammerTeleportPoints (objects' keys)
    bool jammerNeedBooh = false;    // +0x20 m_Jammer_NeedBooh
    f32 sleeperWakeDistance = 0;    // +0x24 m_sleeper_distance_reveil
    f32 roamingRadius = 0;          // +0x28 m_RoamingRadius
    i32 stance = 0;                 // +0x2C Stance
    i32 animation = -1;             // +0x30 Animation
    bool ragdoll = false;           // +0x34 m_Ragdoll
    i32 scriptedPhase = 0;          // +0x38 m_ScriptedPhase
    std::vector<ScriptedPhase> scriptedPhases;  // +0x3C m_SciptedPhasesList
    i32 scriptedPhaseMode = 0;      // +0x4C m_ScriptedPhaseMode (the zombie's +0xD7C: the phases loop)
    i32 omniscient = 0;             // +0x50 Omniscient
    u32 perceptionCapacity = 0;     // +0x54 m_PerceptionCapacity (overwritten by the ready callback)
    bool stimulusVision = true;     // +0x58 m_Stimulus_vision
    bool stimulusAudition = true;   // +0x59 m_Stimulus_Audition
    bool stimulusSmell = true;      // +0x5A m_Stimulus_Smell
    bool stimulusFlashLight = true; // +0x5B m_Stimulus_FlashLight
    bool stimulusLastKnown = true;  // +0x5C m_Stimulus_LastKnownPosition

    // (the special types: docs/gameplay/zombie_types.md; the flags are ints, tested != 0)
    bool spitter = false;           // +0x60 m_Spitter
    bool explosif = false;          // +0x64 m_Explosif
    bool tank = false;              // +0x68 m_Tank
    i32 weakPoint = 0;              // +0x6C m_WeakPoint
    bool armored = false;           // +0x70 m_Armored
    bool armoredWithHelmet = true;  // +0x74 m_Armored_WithHelmet
    bool evolved = false;           // +0x78 m_Evolved
    bool superZombie = false;       // +0x7C m_SuperZombie
    bool stuckZombie = false;       // +0x80 m_StuckZombie
    i32 stuckType = 0;              // +0x84 m_StuckZombie_Type
    bool screamer = false;          // +0x88 m_Screamer
    std::vector<u32> screamerList;  // +0x8C m_ScreamerListToSpawn (spawner objects' keys)
    u32 screamerMax = kDefaultScreamerMax;            // +0x9C m_Screamer_MaxNbZombie
    bool doctor = false;            // +0xA0 m_bIsDoctor
    u32 constraint = 0;             // +0xA4 m_Constraint (an object's key)
    f32 constraintLength = 1;       // +0xAC m_ConstraintLength
    bool ignoreSecto = false;       // +0xB0 m_IgnoreSecto
    bool keepCadaver = false;       // +0xB1 m_KeepCadaver
    u32 door = 0;                   // +0xB4 m_Door
    u32 zombiActor = 0;             // +0xBC m_ZombiActor (an object's key)
    i32 zombieType = 0;             // +0xC4 m_ZombieType: 0 a family's, 1 a special
    i32 outfit = 0;                 // +0xC8 m_Template (its m_value: 0 any)
    std::vector<i32> familySet;     // +0xD0 m_FamilySet
    i32 specialType = kDefaultSpecialType;            // +0xE0 m_ZombieSpecialType
    i32 itemPolicy = 0;             // +0xE4 m_ItemPolicy
    struct Item {
        i32 type = 0;
        i32 quantity = 0;
    };

    std::vector<Item> items;        // +0xE8 m_Items (rabbids::...::ItemData: m_Type, m_Quantity)
    i32 virucidePolicy = 0;         // +0xF8 m_VirucidePolicy
    bool removeFromMusicSystem = false;  // +0xFC
    Gear::Vec3 offset;              // +0x100 m_Offset

    // Read from the spawner's zombi_type struct (its instance over the class defaults)
    static ZombiTunning read(const reflx::View& values);
};

// rabbids::AI_Spawner_Template (hash 0x1AB0B55D, size 0x180, registration 0x1023DEF0, constructor
// 0x1023C600, vtable 0x103434C8; 1,304 in the data): a zombie's spawn. While its object applies it
// counts m_DelaiBeforeActivation, then spawns once (0x1023CF20: the characters manager makes the
// zombie, the entity manager places it on its next update, 0x1023D390), at most one spawner a frame
// across the level (the entity manager's lock). Scripts start the others by applying their object.
// docs/gameplay/zombies.md 3.1.
class AI_Spawner_Template final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AI_Spawner_Template";

    explicit AI_Spawner_Template(const reflx::View& values);
    ~AI_Spawner_Template() override;

    // vt+0x10 (0x1023DD80): status −1, no zombie, the timer 0, the door's position 0; a copy doesn't
    // save (m_Save 0). (BeforeDestroy_CB on its AI modifier, 0xDFFFF: hooked, AI_Spawner_Template.cpp.)
    void reset() override;

    // vt+0x14 (0x1023DC60): its object's reference (+0x158); with m_Save and the save's
    // rabbids_save::SpawnerTemplate{dontRespawn} for its id, status 2 (the save manager's record).
    void init() override;

    // vt+0x1C (0x1023DCB0): the delay counted, the spawn when it's reached and the frame's lock is
    // free (then the lock taken), the status kept up (0x1023DBF0)
    void update(f32 dt) override;

    // 0x1023CF20: the zombie made (the characters manager's 0x102BCBE0 for a family's, 0x102BCC80
    // for a special), its items' policy, and its entity's ready callback
    // (0x1023D390) asked of the entity manager; the zombie's object, null when none
    OBJ* spawn();

    // Ours (co-op, CoopLink): a guest's spawner makes its zombie when the host says it has one, and not by itself (update); the
    // spawn is its own update's, as the original's, so the copy it makes is its own and is dropped with it
    void coopSpawnAsk(const ZombieLook& look) {
        coopSpawnAsked_ = true;
        coopForced_ = look;
    }

    bool coopSpawnPending() const { return coopSpawnAsked_; }
    void coopSpawnProcess();

    // ... and a horde's zombie (one spawner makes many: coop.md 12.66) made at once in the host's look, as the horde makes it
    // (EnemyInWave::spawn, 0x10171F8A: spawn, then hordeSpawnSet): a horde's spawner is a template the level does not apply, so its
    // update never runs. Its object, null when none
    OBJ* coopHordeSpawn(const ZombieLook& look) {
        coopForced_ = look;
        OBJ* made = spawn();
        hordeSpawnSet();
        coopForced_ = ZombieLook{};
        return made;
    }

    // ... and the look its last zombie was made with (the host names it to the guests)
    const ZombieLook& zombieLook() const { return look_; }

    // State, for the tools
    i32 status() const { return status_; }        // +0x144: −1 not spawned, 0 alive, 1 dead, 2 gone
    BunnyActor* zombie() const { return zombie_; } // +0x14C

    // 0x1023D870 (Test_JammerDeathIsFinsihed): spawned and its zombie gone or her death handled
    bool jammerDeathFinished() const;
    OBJ* zombieObject() const;                  // +0x148 resolved

    // 0x1023CEF0: its zombie while it lives (status 0, its reference resolving), else none
    BunnyActor* liveZombie() const;

    // +0x16C: a screamer's copy (its zombie gets the aura for a while, BunnyActor's take)
    void screamerSpawnSet() { screamer_ = true; }

    // A horde's spawn (rabbids::EnemyInWave, 0x10171F8A after spawn()): its zombie placed at its
    // entity's own position (+0x154 1), the spawner not saved (+0x140 m_Save 0)
    void hordeSpawnSet() {
        horde_ = true;
        m_Save = false;
    }
    bool horde() const { return horde_; }  // (+0x154)

    f32 timer() const { return timer_; }           // +0x15C
    f32 delay() const { return m_DelaiBeforeActivation; }           // +0x30 m_DelaiBeforeActivation
    const ZombiTunning& tuning() const { return tuning_; }

    // Tool only: make this placed spawner's next zombie evolved before its ready callback.
    void evolvedForCheckSet() { tuning_.evolved = true; }

    // Tool only: the roaming radius the next zombie takes (ZOMBI --headless --zroam).
    void roamingRadiusForCheckSet(f32 radius) { tuning_.roamingRadius = radius; }

    // Tool only: an item the next zombie's loot is given (ZOMBI --headless --zitem), as m_ItemPolicy 1 with an m_Items entry.
    void itemForCheckAdd(i32 type, i32 count) {
        tuning_.itemPolicy = 1;
        ZombiTunning::Item item;
        item.type = type;
        item.quantity = count;
        tuning_.items.push_back(item);
    }

    // Tools only (ZOMBI --headless --zombies, Rabbids/Library/Tools/Tools.cpp): the spawners alive, in the order they
    // were made. The DLL keeps no such list.
    static const std::vector<AI_Spawner_Template*>& allInstances();

    // 0x1023DEF0's methods (vt+0x28; Rabbids/Bunnies/Spawning/AI_Spawner_Template.cpp): of its fourteen,
    // all but BeforeDestroy_CB and CB_SpawnedObjDestroyed (the death and destruction delegates are
    // wired separately: docs/deviations.md T84)
    static void methodsRegister();

    // The methods' bodies (AI_Spawner_Template.cpp)
    // 0x1023CA30: its live zombie's perception (vt+0x150: the omniscience mode for a duration), or
    // kept for its next one (+0x178, +0x170, +0x174)
    void perceptionChange(i32 mode, f32 duration);

    // 0x1023D8F0: its status (0x1023DBF0 first) is `value`, or gone (2) for dead (1)
    bool statusIs(i32 value);

    // 0x1023CCF0: its zombie's object destroyed (OBJ_DestroyRequest); false without one
    bool zombieRemove();

    // 0x1023CDF0: its zombie (its object's first AI instance) woken as a scream wakes a sleeper
    // (0x100963E0)
    bool sleeperWake();

    // 0x1023D960: it spawned, its zombie is there and its brain holds a target (+0x2F0's +0x5C)
    bool zombieHasTarget() const;

    // 0x1023CD30: its live zombie, a screamer, made to scream at the first live player
    bool screamForce();

    // 0x1023DA30: spawned, its zombie there, and its health at most `ratio` percent of its maximum
    bool zombieHealthAtMost(i32 ratio) const;

    // 0x1023CAE0 (Exec_DoHeadShot): its zombie's forced head hit
    void headShot();

    // 0x1023CC20: its zombie (its object's first AI instance) plays the generic action `generic`
    // (behaviour 0x51)
    void animationPlay(i32 generic);

private:
    bool coopSpawnAsked_ = false;  // ours: CoopLink asked for the zombie (update spawns it)
    ZombieLook coopForced_;        // ours: the look the host's zombie has, which the asked one is made with
    ZombieLook look_;              // ours: the look the last zombie was made with
    static void spawnedGone(ai::Model* owner);  // 0x1023D7B0, actor death or object deletion
    static void beforeDestroy(ai::Model* owner); // 0x1023DB70
    void callbacksRemove();
    bool callbacksHooked_ = false;

    // 0x1023D390: the ready callback (the entity manager's, on its next update)
    static void readyCallback(ai::Model* owner, Entity* model, Entity* ready, i32 param);
    void ready(Entity* entity);

    // 0x1023DBF0: the zombie's object gone: status 2; its health at 0 and not reviving (vt+0x180):
    // status 1
    void post();

    f32 m_DelaiBeforeActivation = 0;            // +0x30 m_DelaiBeforeActivation
    ZombiTunning tuning_;   // +0x34 zombi_type
    bool m_Save = true;         // +0x140 m_Save
    i32 status_ = -1;          // +0x144
    OBJRef* zombieRef_ = nullptr;  // +0x148
    BunnyActor* zombie_ = nullptr;    // +0x14C
    bool horde_ = false;       // +0x154: spawned by a horde (at the entity's own position)
    OBJRef* self_ = nullptr;       // +0x158
    f32 timer_ = 0;            // +0x15C: −1 once it tried
    bool screamer_ = false;    // +0x16C: spawned by a screamer
    i32 m_VisionCapacity = 0;   // +0x170: Exec_ChangeZombiPerception's m_VisionCapacity, pending
    f32 m_DurationOnlyForOmniscient = 0;  // +0x174: its m_DurationOnlyForOmniscient
    bool perceptionPending_ = false;  // +0x178
};

}  // namespace Rabbids
