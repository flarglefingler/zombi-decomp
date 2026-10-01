#include "motion/physics_entity.h"

#include "mot/body.h"
#include "mot/world.h"
#include "motion/modifier.h"
#include "motion/motion_body.h"
#include "motion/physics.h"
#include "motion/physics_body.h"
#include "motion/physics_world.h"

namespace motion {

PhysicsEntity::PhysicsEntity(std::string name, u32 worldIndex) : library_(std::move(name)), worldIndex_(worldIndex) {}

PhysicsEntity::~PhysicsEntity() {
    removeFromWorld();
    for (auto& b : bodies_) library_.removeBody(b->library());
}

PhysicsWorld& PhysicsEntity::managerWorld() const { return Physics::instance()->world(worldIndex_); }

PhysicsBody& PhysicsEntity::addBody(std::unique_ptr<mot::Body> body) {
    mot::Body& b = *body;
    library_.addBody(b);  // 0x8E43B0
    bodies_.push_back(std::make_unique<PhysicsBody>(std::move(body), *this));
    return *bodies_.back();
}

void PhysicsEntity::addToWorld() {
    // 0x72CC50
    if (inWorld() || !Physics::instance()) return;
    world_ = &managerWorld();
    world_->library().addEntity(library_);  // 0x877A30
    updateLists();
    for (auto& b : bodies_) b->updateLists(false);  // 0x726470
}

void PhysicsEntity::removeFromWorld() {
    // 0x72E3F0: each body out of the lists (0x726490), the library's (0x877B30), then the lists
    if (!inWorld()) return;
    for (auto& b : bodies_) b->updateLists(true);
    library_.world()->removeEntity(library_);
    world_ = nullptr;
    updateLists();
    for (auto& b : bodies_) b->updateLists(false);
}

void PhysicsEntity::updateLists() {
    // 0x72F9A0
    if (frozen_ || !Physics::instance()) return;
    const bool in = inWorld();
    bool keyframed = false, keyframedNotBlending = false, dynamic = false, motorised = false;
    for (auto& b : bodies_) {
        if (!b->library().enabled() || b->isStatic()) continue;
        if (!b->keyframed()) {
            dynamic = true;
            if (b->parentJointMotorised()) motorised = true;  // +0x10, 0x726230
        } else {
            keyframed = true;
            if (b->motionBody && b->motionBody->evolutionType == 0) keyframedNotBlending = true;
        }
    }
    PhysicsWorld& w = managerWorld();
    if ((in && keyframed) || motorised)
        PhysicsWorld::listAdd(w.preFrame, this);  // 0x72C920
    else
        PhysicsWorld::listRemove(w.preFrame, this);  // 0x72E7F0
    if (in && (dynamic || keyframedNotBlending))
        PhysicsWorld::listAdd(w.postFrame, this);  // 0x72CA30
    else
        PhysicsWorld::listRemove(w.postFrame, this);
    if (in && dynamic && contactAnalyze)
        PhysicsWorld::listAdd(w.analysis, this);  // 0x72C700
    else
        PhysicsWorld::listRemove(w.analysis, this);
    if (in && dynamic && contactAnalyze && soundsOnContacts)
        PhysicsWorld::listAdd(w.sounds, this);  // 0x72C810
    else
        PhysicsWorld::listRemove(w.sounds, this);
    if (in && dynamic && !(skeletonExtractionPeriod < 0.0f))
        PhysicsWorld::listAdd(w.extraction, this);  // 0x72CB40
    else
        PhysicsWorld::listRemove(w.extraction, this);
}

void PhysicsEntity::prePhysics(f32 dt) {
    if (owner) owner->prePhysics(dt);  // 0x7521D0
}

physics::zd_Body* PhysicsEntity::zd_BodyGet(u32 i) { return i < bodies_.size() ? bodies_[i].get() : nullptr; }

void PhysicsEntity::zd_Command(i32 command, f32 value) {
    (void)command;
    (void)value;
}

}  // namespace motion
