#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::EnemyManager (Mng_Enemy.obj in _kit_interne; hash 0x0D0E422E, size 0x2A0, registration
// 0x10293ED0, constructor 0x10293E60): the zombies alive and dead, the music's stress and the
// enemies' globals. A zombie registers on its actor's first apply (rabbids::BunnyActor's start,
// 0x10291350). Only the registration is mirrored yet; the update (0x10292D70: MC_State, globals
// 1–3, the cadavers) is the perception's (docs/gameplay/zombies.md 5.9, 10 package 8).
// docs/gameplay/zombies.md 3.2.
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

    const std::vector<Enemy>& alive() const { return alive_; }  // +0x164
    i32 typeCount(i32 type) const { return type >= 0 && type < 32 ? typeCounts_[type] : 0; }  // +0x194
    u32 registrations() const { return registrations_; }  // +0x278

private:
    std::vector<Enemy> alive_;  // +0x164
    i32 typeCounts_[32] = {};   // +0x194
    u32 registrations_ = 0;     // +0x278
};

}  // namespace rabbids
