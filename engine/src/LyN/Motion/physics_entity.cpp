#include "Motion/physics_entity.h"

#include "MotionLibrary/Body.h"
#include "MotionLibrary/MotWorld.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Objects/GameObject.h"
#include "Zones/ZoneModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/physics.h"
#include "Motion/physics_body.h"
#include "Motion/physics_world.h"

namespace LyN::Motion {

PhysicsEntity::PhysicsEntity(std::string name, u32 worldIndex) : library_(std::move(name)), worldIndex_(worldIndex) {}

PhysicsEntity::~PhysicsEntity() {
    if (Physics::instance()) managerWorld().forgetPairsOf(*this);  // [I] T51 (8)
    removeFromWorld();
    for (auto& b : bodies_) library_.removeBody(b->library());
}

PhysicsWorld& PhysicsEntity::managerWorld() const { return Physics::instance()->world(worldIndex_); }

void PhysicsEntity::enabledBox(Gear::Vec3 minMax[2]) const {
    // 0x72DBB0: the first body enabled in the library (0x878B10) gives its box (vt+0x1C), each later
    // one widens it (0x72E010: a min kept while the other's minus it isn't negative, a max kept
    // while it minus the other's isn't)
    bool first = true;
    for (const auto& b : bodies_) {
        if (!b->library().enabled()) continue;
        Gear::Vec3 box[2];
        b->boxGet(box);
        if (first) {
            minMax[0] = box[0];
            minMax[1] = box[1];
            first = false;
            continue;
        }

        for (int i = 0; i < 3; i++) {
            f32& lo = (&minMax[0].x)[i];
            f32& hi = (&minMax[1].x)[i];
            const f32 blo = (&box[0].x)[i], bhi = (&box[1].x)[i];

            lo = 0.0f <= blo - lo ? lo : blo;
            hi = 0.0f <= hi - bhi ? hi : bhi;
        }
    }
}

PhysicsBody& PhysicsEntity::addBody(std::unique_ptr<LyN::MotionLibrary::Body> body) {
    LyN::MotionLibrary::Body& b = *body;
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
    // 0x72E3F0: each body's 0x726490, out of the library's world (0x877B30), then the lists
    // (0x72F9A0, each body's 0x726470)
    if (!inWorld()) return;
    for (auto& b : bodies_) b->leaveWorld();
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
    if (in && dynamic && analysis.on)
        PhysicsWorld::listAdd(w.analysis, this);  // 0x72C700
    else
        PhysicsWorld::listRemove(w.analysis, this);
    if (in && dynamic && analysis.on && analysis.sounds)
        PhysicsWorld::listAdd(w.sounds, this);  // 0x72C810
    else
        PhysicsWorld::listRemove(w.sounds, this);
    if (in && dynamic && !(skeletonExtractionPeriod < 0.0f))
        PhysicsWorld::listAdd(w.extraction, this);  // 0x72CB40
    else
        PhysicsWorld::listRemove(w.extraction, this);
}

void PhysicsEntity::prePhysics(f32 dt) {
    // 0x731070: an MTN's drive (vt+4, 0x7521D0), else a ZDE's (vt+8, 0x75E4E0)
    if (owner) {
        owner->prePhysics(dt);
    } else if (zone) {
        zone->prePhysics();
    }
}

LyN::Objects::GameObject* PhysicsEntity::ownerObject() const {
    if (owner) return owner->owner();
    if (zone) return zone->owner();
    return nullptr;
}

physics::Body* PhysicsEntity::bodyGet(u32 i) { return i < bodies_.size() ? bodies_[i].get() : nullptr; }

void PhysicsEntity::resetBodiesToTargets() {
    // 0x72CD10: its owner when it's an MTN (vt+4), then 0x7508E0
    if (owner) owner->resetBodiesToTargets();
}

void PhysicsEntity::command(i32 command, f32 value) {
    // 0x72CD40: its MTN modifier's (vt+4) 0x7A0DA0
    if (owner) owner->command(command, value);
}

void PhysicsEntity::setContactAnalyze(bool on) {
    // 0x72EEE0: +0x18, each analysed body's contact reports (vt+0xEC), the owner's 0x72FCB0, the lists
    analysis.on = on;
    for (u32 i : analysis.bodies)
        if (i < bodies_.size()) bodies_[i]->setContactReports(on);
    updateLists();
}

void PhysicsEntity::addAnalysedBody(u32 index) {
    // 0x72C580: appended (0x857EC0), its contact reports on (vt+0xEC(1)), the owner's 0x72FC10
    analysis.bodies.push_back(index);
    if (index < bodies_.size()) bodies_[index]->setContactReports(true);
}

}  // namespace LyN::Motion
