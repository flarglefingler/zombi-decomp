#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Rabbids/Zombies/Spawning/ZombiTunning.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::AI_Spawner_Template (hash 0x1AB0B55D, size 0x180, registration 0x1023DEF0, constructor
// 0x1023C600, vtable 0x103434C8; 1,304 in the data): a zombie's spawn. While its object applies it
// counts m_DelaiBeforeActivation, then spawns once (0x1023CF20: the characters manager makes the
// zombie, the entity manager places it on its next update, 0x1023D390), at most one spawner a frame
// across the level (the entity manager's lock). Scripts start the others by applying their object.
// docs/gameplay/zombies.md 3.1.
namespace Rabbids {

class BunnyActor;
class Entity;

class AI_Spawner_Template final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AI_Spawner_Template";

    explicit AI_Spawner_Template(const reflx::View& values);
    ~AI_Spawner_Template() override;

    // vt+0x10 (0x1023DD80): status −1, no zombie, the timer 0, the door's position 0; a copy doesn't
    // save (m_Save 0). (BeforeDestroy_CB on its AI modifier, 0xDFFFF: hooked, ai_spawner_template.cpp.)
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

    // 0x1023DEF0's methods (vt+0x28; Rabbids/Zombies/Spawning/ai_spawner_template_methods.cpp): of its fourteen,
    // all but BeforeDestroy_CB and CB_SpawnedObjDestroyed (the death and destruction delegates are
    // wired separately: docs/deviations.md T84)
    static void methodsRegister();

    // The methods' bodies (ai_spawner_template_methods.cpp)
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
