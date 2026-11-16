#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Types.h"
#include "Rabbids/Reflection/Reflection.h"

// The two gamecode classes of the player's dead survivor coming back as a zombie
// (docs/gameplay/flow/death.md 4):
//   PlayerZombieSpawner      the kit object (PlayerZombieSpawner.obj, _kit_interne) that, on its first update,
//                            makes the previous survivor's zombie in the map the survivor died in
//   ProhibitedPlayerZombie   (hash 0xE77EFB0F) a zone where he doesn't come back (the 98 AI_NoRespawn objects)
// Was: PlayerZombieSpawner.h, prohibited_player_zombie.h (wave 4.2); the .cpp: PlayerZombieSpawner.cpp,
// prohibited_player_zombie.cpp.

namespace Rabbids {

class BunnyActor;
class Entity;

// PlayerZombieSpawner.obj in _kit_interne. On its first update, 0x10237C10 offers the
// SaveManager's lastZombie only when its world is this map (0x101BCD00); 0x10236ED0 makes
// Zombie_Actor with the old survivor's body, and 0x102373B0 places it and gives it loot.
class PlayerZombieSpawner final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::PlayerZombieSpawner";
    explicit PlayerZombieSpawner(const reflx::View& values);
    ~PlayerZombieSpawner() override;
    void reset() override;
    void update(f32 dt) override;

    BunnyActor* zombie() const;
    static const std::vector<PlayerZombieSpawner*>& allInstances();  // tools only

private:
    static void readyCallback(ai::Model* owner, Entity* model, Entity* ready, i32 param);
    void ready(Entity* entity);
    u32 actorModel_ = 0, bodyModel_ = 0;
    std::vector<i32> familySet_;
    bool pending_ = true;
    BunnyActor* zombie_ = nullptr;
    OBJRef* zombieRef_ = nullptr;
};

// rabbids::ProhibitedPlayerZombie (hash 0xE77EFB0F, size 0x24, registration 0x1018D910, constructor
// 0x1018D8B0, vtable 0x10335098; the 98 AI_NoRespawn objects of the revisit worlds, each a zone): a
// place where the player's dead survivor doesn't come back as a zombie. Its object is on the game
// manager's list (+0x4FC) from the class's init (vt+0x14, 0x1018D870) until its destructor
// (0x1018D810); a death inside one of its zones is moved to the object's position
// (rabbids::GameManager::prohibitedZoneMove, docs/gameplay/flow/death.md 4). It has no fields.
class ProhibitedPlayerZombie final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::ProhibitedPlayerZombie";

    explicit ProhibitedPlayerZombie(const reflx::View&) {}
    ~ProhibitedPlayerZombie() override;

    // vt+0x14 (0x1018D870): with the game manager (the AI manager's +0x44), the object added to its list
    void init() override;
};

}  // namespace Rabbids
