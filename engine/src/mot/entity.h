#pragma once

#include <string>
#include <vector>

#include "core/types.h"

// A library entity (0x877D10 -> 0x8E4150, vtable 0xCB2984): a group of bodies, which the pair
// filter tells apart (two bodies of one entity also need their local groups and rules to pass,
// docs/formats/motion_library.md 8.2) and the queries' ignore lists name. The engine makes one per
// .mtn modifier (its physics entity, motion/physics_entity.h).
namespace mot {

class Body;
class World;

class Entity {
public:
    explicit Entity(std::string name) : name_(std::move(name)) {}
    Entity(const Entity&) = delete;
    Entity& operator=(const Entity&) = delete;

    const std::string& name() const { return name_; }
    // 0x8E43B0: the body joins (its index, its proxy's entity, the "local only" flag from +0x1E)
    void addBody(Body& body);
    void removeBody(Body& body);
    const std::vector<Body*>& bodies() const { return bodies_; }  // +0x20 / +0x24
    World* world() const { return world_; }  // +0x10 while in a world

private:
    friend class World;
    std::string name_;
    std::vector<Body*> bodies_;
    World* world_ = nullptr;
    // +0x1E bit 0: the bodies' "local only" flag (never set: docs/formats/motion_library.md 8.2)
    bool localOnly_ = false;
};

}  // namespace mot
