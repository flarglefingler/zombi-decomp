#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "gear/types.h"
#include "rabbids/reflx/reflection.h"

namespace rabbids {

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
    void zd_Reset() override;
    void zd_Update(f32 dt) override;

    BunnyActor* zombie() const;
    static const std::vector<PlayerZombieSpawner*>& zd_All();  // tools only

private:
    static void readyCallback(ai::Model* owner, Entity* model, Entity* ready, i32 param);
    void ready(Entity* entity);
    u32 actorModel_ = 0, bodyModel_ = 0;
    std::vector<i32> familySet_;
    bool pending_ = true;
    BunnyActor* zombie_ = nullptr;
    zd_OBJRef* zombieRef_ = nullptr;
};

}  // namespace rabbids
