#include "MotionLibrary/Entity.h"

#include <algorithm>

#include "MotionLibrary/body.h"
#include "MotionLibrary/Joints/constraint.h"
#include "MotionLibrary/world.h"

namespace LyN::MotionLibrary {

Entity::Entity(std::string name) : name_(std::move(name)) {}

// The joints left (their bodies may be gone) are freed without unlinking: the engine removes its
// bodies, and so their joints (0x8E46E0), first
Entity::~Entity() = default;

Constraint& Entity::addConstraint(std::unique_ptr<Constraint> c) {
    Constraint& joint = *c;
    constraints_.push_back(std::move(c));
    if (joint.bodyB) linkConstraint(joint);
    if (world_ && joinsIslands(joint)) world_->constraintAdded(joint);

    return joint;
}

void Entity::removeConstraint(Constraint& c) {
    if (world_ && c.island) world_->constraintRemoved(c);
    if (c.bodyB) unlinkConstraint(c);
    for (size_t i = 0; i < constraints_.size(); i++) {
        if (constraints_[i].get() != &c) continue;
        constraints_[i] = std::move(constraints_.back());
        constraints_.pop_back();
        return;
    }
}

void Entity::addBody(Body& body) {
    // 0x8E43B0
    body.proxy.entity = this;
    body.indexInEntity = u32(bodies_.size());
    body.proxy.flags = u8(localOnly_ ? body.proxy.flags | Proxy::LocalOnly : body.proxy.flags & ~Proxy::LocalOnly);
    bodies_.push_back(&body);
}

void Entity::removeBody(Body& body) {
    // 0x8E46E0: [I] the body's events in a world (3, and the entity listener's 1: 0x8916F0, the
    // body out of the world) aren't mirrored (docs/deviations.md T55 (3)): the engine takes its
    // entity out of the world first.
    // Its joints of this entity out of the islands (event 3) and freed, its links undone, the last
    // body into its slot
    if (std::find(bodies_.begin(), bodies_.end(), &body) == bodies_.end()) return;
    for (size_t i = 0; i < constraints_.size(); i++) {
        Constraint& c = *constraints_[i];
        if (c.bodyA != &body && c.bodyB != &body) continue;
        if (world_ && c.island) world_->constraintRemoved(c);
        if (c.bodyB) unlinkConstraint(c);
        constraints_[i] = std::move(constraints_.back());
        constraints_.pop_back();
        i--;
    }
    while (!body.constraints.empty()) unlinkConstraint(*body.constraints.front());
    const u32 at = body.indexInEntity;
    bodies_[at] = bodies_.back();
    bodies_.pop_back();
    if (at < bodies_.size()) bodies_[at]->indexInEntity = at;
    body.proxy.entity = nullptr;
    body.indexInEntity = ~0u;
}

}  // namespace LyN::MotionLibrary
