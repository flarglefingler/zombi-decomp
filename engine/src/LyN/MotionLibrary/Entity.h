#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Gear/Core/Types.h"

// A library entity (0x877D10 -> 0x8E4150, vtable 0xCB2984): a group of bodies, which the pair
// filter tells apart (two bodies of one entity also need their local groups and rules to pass,
// docs/formats/motion_library.md 8.2) and the queries' ignore lists name. The engine makes one per
// .mtn modifier (its physics entity, Motion/physics_entity.h).
namespace LyN::MotionLibrary {

class Body;
class World;
struct Constraint;

class Entity {
public:
    explicit Entity(std::string name);
    ~Entity();
    Entity(const Entity&) = delete;
    Entity& operator=(const Entity&) = delete;

    const std::string& name() const { return name_; }

    // 0x8E43B0: the body joins (its index, its proxy's entity, the "local only" flag from +0x1E)
    void addBody(Body& body);
    void removeBody(Body& body);
    const std::vector<Body*>& bodies() const { return bodies_; }  // +0x20 / +0x24

    // 0x8E4420: a joint between two of its bodies joins its list (+0x3C) and its bodies' (with a
    // body B); in a world, into the islands (the listener's event 2, 0x8914F0) when its bodies are
    // enabled and A isn't keyframed or B moves and isn't
    Constraint& addConstraint(std::unique_ptr<Constraint> c);

    // 0x8E47E0: out of the islands (event 3) and the lists, freed
    void removeConstraint(Constraint& c);
    const std::vector<std::unique_ptr<Constraint>>& constraints() const { return constraints_; }
    World* world() const { return world_; }  // +0x10 while in a world

private:
    friend class World;
    std::string name_;
    std::vector<Body*> bodies_;
    std::vector<std::unique_ptr<Constraint>> constraints_;
    World* world_ = nullptr;

    // +0x1E bit 0: the bodies' "local only" flag (never set: docs/formats/motion_library.md 8.2)
    bool localOnly_ = false;
};

}  // namespace LyN::MotionLibrary
