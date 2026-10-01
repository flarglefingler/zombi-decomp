#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::EnemyManager (Mng_Enemy.obj in _kit_interne; hash 0x0D0E422E, size 0x2A0, registration
// 0x10293ED0, constructor 0x10293E60): the zombies alive and dead, the music's stress and the
// enemies' globals. A zombie registers on its actor's first apply (rabbids::BunnyActor's start,
// 0x10291350). Its update (0x10292D70) rates each one (0 calm, 1 aware, 2 attacking, 3 dead: then
// it leaves the list) and sets the music's MC_State (Stress while an aware or attacking zombie is
// within ms_StressMusicZombieDistance of player 0) and the global sound parameters 1–3 (the
// nearest threat, the zombies alive, the threats). docs/gameplay/zombies.md 3.2, 5.9.
namespace rabbids {

class Entity;

class EnemyManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::EnemyManager";

    // An alive enemy (+0x164's 0x18-byte entries): its object, its position, its state (1 at the
    // registration; 0 calm, 1 aware, 2 attacking, 3 dead in the update)
    struct Enemy {
        zd_OBJ* object = nullptr;
        zd_MDF* modifier = nullptr;  // +4: its AI modifier (OBJ_MDFGet class 0x45)
        core::Vec3 position;
        i32 state = 1;
        zd_OBJRef* ref = nullptr;    // +0: the object's handle (null once it's destroyed)
    };

    explicit EnemyManager(const reflx::View& values);
    ~EnemyManager() override;
    // vt+0x0C (0x10293B75): the AI manager's +0x54
    void zd_Init() override;

    // [I] Through the AI manager's +0x54; null without one
    static EnemyManager* instance();

    // 0x10291350: an actor's object registered when its rabbids::Actor's m_type (+0x54) isn't −1:
    // {its object, its position (vt+0x18), state 1} into the alive list (0x10293DE0), the count of
    // its type (+0x194 + type·4) + 1 unless it's a player's zombie (BunnyActor +0xE7A), and the
    // registrations' count (+0x278) + 1. (0x10292CE0's part, the object's sorted list +0x188, isn't
    // mirrored.)
    void registerEnemy(zd_OBJ* object, i32 type, bool playerZombie);

    // 0x10291D10: the alive entries' AI instances that are rabbids::Actors (the class registrator's
    // test, [I] C++'s here) whose object is within `range` of `position` horizontally, into `out`
    // (emptied first)
    void actorsWithin(core::Vec3 position, f32 range, std::vector<Entity*>& out) const;
    // 0x10291FC0(position, &distance, any): the alive entry's rabbids::Actor nearest to `position`
    // horizontally (with `any`, else only those whose vt+0x10C is false: the zombies' 0x1000B910
    // always is) and its distance; null and FLT_MAX without one
    Entity* nearest(core::Vec3 position, f32* distance, bool any) const;

    // vt+0x4C (0x10292D70)
    void update(f32 dt);

    const std::vector<Enemy>& alive() const { return alive_; }  // +0x164
    i32 maxState() const { return maxState_; }          // +0x274
    f32 nearestThreat() const { return eased_; }        // +0x134: global 1's last value
    i32 threats() const { return threats_; }
    i32 typeCount(i32 type) const { return type >= 0 && type < 32 ? typeCounts_[type] : 0; }  // +0x194
    u32 registrations() const { return registrations_; }  // +0x278
    // The ragdolls: how many run (+0x298) and the cap (+0x29C, physics::Interface vt+0x10C's
    // RagdollMaxCount, read by the reset 0x10292110), which the puppets' 0x10276530 compare
    u32 ragdolls() const { return ragdolls_; }
    u32 ragdollMax() const { return ragdollMax_; }

private:
    f32 stressDistance_ = 30;   // +0x38 ms_StressMusicZombieDistance
    zd_OBJ* tracked_ = nullptr; // +0x12C: the threatening zombie followed
    f32 sinceThreat_ = 0;       // +0x130
    f32 eased_ = 100;           // +0x134
    i32 trackedState_ = 0;      // +0x160
    f32 calm_ = 0;              // +0x234: the time without an aware zombie in range
    i32 maxState_ = 0;          // +0x274
    i32 threats_ = 0;
    std::vector<Enemy> alive_;  // +0x164
    std::vector<Enemy> dead_;   // +0x174
    i32 typeCounts_[32] = {};   // +0x194
    u32 registrations_ = 0;     // +0x278
    u32 ragdolls_ = 0;          // +0x298
    u32 ragdollMax_ = 0;        // +0x29C
};

}  // namespace rabbids
