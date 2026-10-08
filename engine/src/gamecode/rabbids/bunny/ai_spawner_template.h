#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "rabbids/bunny/zombi_tunning.h"
#include "reflx/reflection.h"

// rabbids::AI_Spawner_Template (hash 0x1AB0B55D, size 0x180, registration 0x1023DEF0, constructor
// 0x1023C600, vtable 0x103434C8; 1,304 in the data): a zombie's spawn. While its object applies it
// counts m_DelaiBeforeActivation, then spawns once (0x1023CF20: the characters manager makes the
// zombie, the entity manager places it on its next update, 0x1023D390), at most one spawner a frame
// across the level (the entity manager's lock). Scripts start the others by applying their object.
// docs/gameplay/zombies.md 3.1.
namespace rabbids {

class BunnyActor;
class Entity;

class AI_Spawner_Template final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AI_Spawner_Template";

    explicit AI_Spawner_Template(const reflx::View& values);
    ~AI_Spawner_Template() override;

    // vt+0x10 (0x1023DD80): status −1, no zombie, the timer 0, the door's position 0; a copy doesn't
    // save (m_Save 0). (BeforeDestroy_CB on its AI modifier, 0xDFFFF: not hooked, the engine fires
    // no such event.)
    void zd_Reset() override;
    // vt+0x14 (0x1023DC60): its object's reference (+0x158); with m_Save and the save's
    // rabbids_save::SpawnerTemplate{dontRespawn} for its id, status 2. [I] No save: never.
    void zd_Init() override;
    // vt+0x1C (0x1023DCB0): the delay counted, the spawn when it's reached and the frame's lock is
    // free (then the lock taken), the status kept up (0x1023DBF0)
    void zd_Update(f32 dt) override;

    // 0x1023CF20: the zombie made (the characters manager's 0x102BCBE0 for a family's, 0x102BCC80
    // for a special), its items' policy, and its entity's ready callback
    // (0x1023D390) asked of the entity manager; the zombie's object, null when none
    zd_OBJ* spawn();

    // State, for the tools
    i32 status() const { return status_; }        // +0x144: −1 not spawned, 0 alive, 1 dead, 2 gone
    BunnyActor* zombie() const { return zombie_; } // +0x14C
    zd_OBJ* zombieObject() const;                  // +0x148 resolved
    // 0x1023CEF0: its zombie while it lives (status 0, its reference resolving), else none
    BunnyActor* liveZombie() const;
    // +0x16C: a screamer's copy (its zombie gets the aura for a while, BunnyActor's take)
    void screamerSpawnSet() { screamer_ = true; }
    f32 timer() const { return timer_; }           // +0x15C
    f32 delay() const { return delay_; }           // +0x30 m_DelaiBeforeActivation
    const zd_ZombiTunning& tuning() const { return tuning_; }
    // Tool only: make this placed spawner's next zombie evolved before its ready callback.
    void zd_EvolvedForCheckSet() { tuning_.evolved = true; }
    // Tools only (zd_player --zombies, rabbids/tools.cpp): the spawners alive, in the order they
    // were made. The DLL keeps no such list.
    static const std::vector<AI_Spawner_Template*>& zd_All();

private:
    // 0x1023D390: the ready callback (the entity manager's, on its next update)
    static void readyCallback(ai::Model* owner, Entity* model, Entity* ready, i32 param);
    void ready(Entity* entity);
    // 0x1023DBF0: the zombie's object gone: status 2; its health at 0 and not reviving (vt+0x180):
    // status 1
    void post();

    f32 delay_ = 0;            // +0x30 m_DelaiBeforeActivation
    zd_ZombiTunning tuning_;   // +0x34 zombi_type
    bool save_ = true;         // +0x140 m_Save
    i32 status_ = -1;          // +0x144
    zd_OBJRef* zombieRef_ = nullptr;  // +0x148
    BunnyActor* zombie_ = nullptr;    // +0x14C
    bool horde_ = false;       // +0x154: spawned by a horde (at the entity's own position)
    zd_OBJRef* self_ = nullptr;       // +0x158
    f32 timer_ = 0;            // +0x15C: −1 once it tried
    bool screamer_ = false;    // +0x16C: spawned by a screamer
};

}  // namespace rabbids
