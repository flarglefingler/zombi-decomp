#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// EnemyManager.h: the manager of all the zombies in the world. It keeps the alive, the dead and the cadavers, the
// music's stress, the global sound parameters of the threats and the water-curtain zones; its script methods
// (EnemiesZombiSeePlayer...) are in EnemyManager.cpp. Was: enemy_manager.h (the header kept its name in wave 4.2).
// Specified in docs/gameplay/zombies.md 3.2 and 5.9, docs/formats/motion.md 5.3 and 5.4.
//
// rabbids::EnemyManager (Mng_Enemy.obj in _kit_interne; hash 0x0D0E422E, size 0x2A0, registration
// 0x10293ED0, constructor 0x10293E60): the zombies alive and dead, the music's stress and the
// enemies' globals. A zombie registers on its actor's first apply (rabbids::BunnyActor's start,
// 0x10291350). Its update (0x10292D70) rates each one (0 calm, 1 aware, 2 attacking, 3 dead: then
// it leaves the list for the dead) and sets the music's MC_State (Stress while an aware or
// attacking zombie is within ms_StressMusicZombieDistance of player 0) and the global sound
// parameters 1–3 (the nearest threat, the zombies alive, the threats); then the dead whose death
// is over become cadavers, which it keeps at most ms_MaxCadaverCount of, the nearest players' first,
// ms_MaxNonCheapCadaverCount of them full ragdolls and the others cheap. docs/gameplay/zombies.md
// 3.2, 5.9; docs/formats/motion.md 5.3, 5.4.
namespace Rabbids {

class Actor;

class Entity;

class EnemyManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::EnemyManager";

    // An alive enemy (+0x164's 0x18-byte entries): its object, its position, its state (1 at the
    // registration; 0 calm, 1 aware, 2 attacking, 3 dead in the update: kStateCalm... in EnemyManager.cpp)
    struct Enemy {
        OBJ* object = nullptr;
        MDF* modifier = nullptr;  // +4: its AI modifier (OBJ_MDFGet class 0x45)
        Gear::Vec3 position;
        i32 state = 1;
        OBJRef* ref = nullptr;    // +0: the object's handle (null once it's destroyed)
    };

    explicit EnemyManager(const reflx::View& values);
    ~EnemyManager() override;

    // vt+0x0C (0x10293B75): the AI manager's +0x54
    void init() override;

    // vt+0x18 (0x10292110), at the first apply after each reset (a world's reinit: an area's commit,
    // a rebirth): the lists, the counts, the followed zombie and the zones made again
    void start() override;

    // [I] Through the AI manager's +0x54; null without one
    static EnemyManager* instance();

    // 0x10293ED0: the class's script methods registered (vt+0x28), those mirrored
    // (Rabbids/Zombies/EnemyManager.cpp)
    static void methodsRegister();

    // 0x10291350: an actor's object registered when its rabbids::Actor's m_type (+0x54) isn't −1:
    // {its object, its position (vt+0x18), state 1} into the alive list (0x10293DE0), the count of
    // its type (+0x194 + type·4) + 1 unless it's a player's zombie (BunnyActor +0xE7A), and the
    // registrations' count (+0x278) + 1. (0x10292CE0's part, the object's sorted list +0x188, isn't
    // mirrored.)
    void registerEnemy(OBJ* object, i32 type, bool playerZombie);

    // 0x10291AB0 (Exec_RemoveAllPlayerZombies): every former survivor's zombie, alive, dead or a cadaver,
    // queued for destruction (the entity manager's destroy list, 0x102A7010)
    void playerZombiesRemove();

    // 0x10292900: remember a weather/material channel and broadcast it to the
    // registered enemies. 0x10292CE0 applies live channels to a new arrival.
    void weatherChannelSet(i32 channel, bool on);

    // 0x10292B70 (a zombie's teardown, 0x10097E10): the object's entries out of the alive list (its
    // actor's type's count − 1 unless it's a player's zombie, BunnyActor +0xE7A), the dead and the
    // cadavers. (The original matches each entry's handle's object; the object it's handed is still
    // whole there.)
    void unregisterEnemy(OBJ* object);

    // 0x10291D10: the alive list's Actors (their AI modifier's model, hash 0xF3DCCF95) whose object
    // is within `radius` of `position` in 2D (dx² + dy² < radius²), in the list's order
    std::vector<Actor*> actorsWithin(Gear::Vec3 position, f32 radius) const;

    // 0x10291D10: the alive entries' AI instances that are rabbids::Actors (the class registrator's
    // test, [I] C++'s here) whose object is within `range` of `position` horizontally, into `out`
    // (emptied first)
    void actorsWithin(Gear::Vec3 position, f32 range, std::vector<Entity*>& out) const;

    // 0x10291E90(type, out): `out` emptied (room for 4), then the alive entries' AI instances that are
    // rabbids::Entities (hash 0x4C7B0298) of that m_type (+0x54: 9 the zombies)
    void entitiesOfType(i32 type, std::vector<Entity*>& out) const;

    // 0x10291550 / 0x10291480: the dead's (+0x174) / the cadavers' (+0x184) AI instances that are
    // rabbids::Actors (hash 0xF3DCCF95) appended to `out`
    void deadActorsAppend(std::vector<Entity*>& out) const;
    void cadaverActorsAppend(std::vector<Entity*>& out) const;

    // 0x10291FC0(position, &distance, any): the alive entry's rabbids::Actor nearest to `position`
    // horizontally (with `any`, else only those whose vt+0x10C is false: the zombies' 0x1000B910
    // always is) and its distance; null and FLT_MAX without one
    Entity* nearest(Gear::Vec3 position, f32* distance, bool any) const;

    // vt+0x4C (0x10292D70)
    void managerUpdate(f32 dt);

    // 0x10292A50 (the reset 0x10292110's end, and the loading manager's 0x10284D70 once a streamed
    // load commits): the zones list (+0x13C, count +0x140) made again from LST list 7 (its count &
    // 0xFF): each object's handle and its zone (OBJ_MDFGet class 19), null without one. The shipped
    // list-7 objects are the LD_ZDE_FlashUnderwater zones of MBukPaBRQ_Topo_LD and Thames_Mission_Gen
    // (the water curtains, docs/gameplay/weather.md 2)
    void zonesRebuild();

    // 0x10291840: the position in one of the zones of a live object (ZDE_OverlapBvPos), in order
    bool inZone(Gear::Vec3 position) const;
    size_t zoneCount() const { return zones_.size(); }

    const std::vector<Enemy>& alive() const { return alive_; }  // +0x164
    i32 maxState() const { return maxState_; }          // +0x274
    f32 calm() const { return calm_; }                  // +0x234
    i32 trackedState() const { return trackedState_; }  // +0x160
    f32 nearestThreat() const { return eased_; }        // +0x134: global 1's last value
    i32 threats() const { return threats_; }
    i32 typeCount(i32 type) const { return type >= 0 && type < kTypeSlots ? typeCounts_[type] : 0; }  // +0x194
    u32 registrations() const { return registrations_; }  // +0x278

    // A zombie took the virucide (0x10097840): the registrations counted again from 0
    void registrationsReset() { registrations_ = 0; }

    // The ragdolls: how many run (+0x298) and the cap (+0x29C, physics::Interface vt+0x10C's
    // RagdollMaxCount, read by the reset 0x10292110), which the puppets' 0x10276530 compare
    u32 ragdolls() const { return ragdolls_; }

    // +0x174 / +0x184: the dead and the cadavers (the tools)
    const std::vector<Enemy>& dead() const { return dead_; }
    const std::vector<Enemy>& cadavers() const { return cadavers_; }
    u32 ragdollMax() const { return ragdollMax_; }

    // A puppet's ragdoll woke (+0x298 + 1) or went idle (− 1; 0x10275F30). [I] A reset while some
    // are awake lets the count wrap, as the original's unsigned field does
    void ragdollAwake(bool awake) { ragdolls_ = awake ? ragdolls_ + 1 : ragdolls_ - 1; }

private:
    // How many entity types the manager counts (the +0x194 array of 0x20 counts, 0x10291350)
    static constexpr i32 kTypeSlots = 32;

    // The update's end (0x10292D70, from 0x1029361A): the dead whose actor's death is over (vt+0x18C)
    // to the cadavers (0x10293DE0), those without an actor dropped; the cadavers sorted (0x102902C0
    // with 0x10291710); each one past ms_MaxCadaverCount made full (vt+0x1A0(0)), released
    // (0x10254CB0) and dropped, the others cheap (vt+0x1A0(1)) when they may (0x10254F20) once
    // ms_MaxNonCheapCadaverCount aren't, else full; (the multiplayer's auto-death, 0x10254BE0 with
    // 0x10254C00: the game flags' bit 6, [I] clear)
    void cadaversUpdate();

    // The Universe's m_DebugMode_EnemyCount text (0x10292D70's tail): the counts of the lists
    void countsDisplay() const;

    // 0x102902C0 (MSVC's std::sort: an insertion sort, 0x1028FD60, up to 32 entries) with
    // 0x10291710: the nearer to a player first (0x102DB110), a cheap one's distance × 1.1; an entry
    // without an actor compares first. [I] Past 32 entries the introsort's partitions aren't
    // mirrored (the insertion sort's order is kept)
    void cadaversSort();

    // [I] The followed zombie's object still the one it was (T178)
    bool trackedLive() const;

    // A water-curtain zone (+0x13C's entries): its object's reference and its ZDE modifier
    struct Zone {
        OBJRef* ref = nullptr;
        MDF* zde = nullptr;
    };

    std::vector<Zone> zones_;  // +0x13C

    u32 maxCadavers_ = 8;          // +0x30 ms_MaxCadaverCount
    u32 maxNonCheapCadavers_ = 2;  // +0x34 ms_MaxNonCheapCadaverCount
    f32 stressDistance_ = 30;      // +0x38 ms_StressMusicZombieDistance

    OBJ* tracked_ = nullptr;  // +0x12C: the threatening zombie followed

    // [I] Its object's reference, which stops resolving once it's destroyed: a new zombie made at a
    // freed one's address isn't taken for it (docs/deviations.md T178)
    OBJRef* trackedRef_ = nullptr;

    f32 sinceThreat_ = 0;   // +0x130: the time without a threat in range
    f32 eased_ = 100;       // +0x134: global 1's value (the nearest threat, eased back to 100)
    i32 trackedState_ = 0;  // +0x160
    f32 calm_ = 0;          // +0x234: the time without an aware zombie in range
    i32 maxState_ = 0;      // +0x274
    i32 threats_ = 0;       // the aware or attacking zombies in range (global 3)

    std::vector<Enemy> alive_;          // +0x164
    std::vector<i32> weatherChannels_;  // +0x288 (the live material channels)
    std::vector<Enemy> dead_;           // +0x174
    std::vector<Enemy> cadavers_;       // +0x184
    i32 typeCounts_[kTypeSlots] = {};   // +0x194: the alive of each entity type

    u32 registrations_ = 0;  // +0x278
    u32 ragdolls_ = 0;       // +0x298
    u32 ragdollMax_ = 0;     // +0x29C
    u32 cadaversFull_ = 0;   // the cadavers not made cheap by the last pass (0x10292D70's local_14)
};

}  // namespace Rabbids
