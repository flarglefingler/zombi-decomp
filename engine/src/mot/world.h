#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/types.h"
#include "mot/world_desc.h"

// A library world (0x877890 -> 0x890A50, 0x40 bytes, vtable 0xCB2740; docs/formats/motion_library.md
// 2, 3): its description, its entities and their bodies, and the step (0x877990).
namespace mot {

class Body;
class Entity;

class World {
public:
    explicit World(std::string name);
    ~World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    const std::string& name() const { return name_; }
    WorldDesc& desc() { return desc_; }
    const WorldDesc& desc() const { return desc_; }
    // 0x877B90: the description's gravity
    void setGravity(Vec3 g) { desc_.gravity = g; }

    // 0x877A30 -> 0x890DA0: the entity enters the world, its enabled bodies with it
    void addEntity(Entity& entity);
    void removeEntity(Entity& entity);
    const std::vector<Entity*>& entities() const { return entities_; }

    // 0x877990: one step of h seconds. [I] Package 1: nothing is simulated yet (the bodies keep the
    // transforms the engine gives them); the collide and solve come with the library's package 2
    void step(f32 h);
    u32 stepCounter() const { return stepCounter_; }  // +0x24

    // The listeners' notice that a body moved or changed its shapes (DAT_00DB5AC0's event 0)
    void bodyChanged(Body& body);
    // 0x890C60: an enabled body in an island is woken
    void wakeBody(Body& body);
    // 0x8782E0's events 6 / 7: a body of an entity in the world enabled or disabled
    void bodyEnabled(Body& body, bool on);

private:
    std::string name_;
    WorldDesc desc_;
    std::vector<Entity*> entities_;
    u32 stepCounter_ = 1;
};

}  // namespace mot
