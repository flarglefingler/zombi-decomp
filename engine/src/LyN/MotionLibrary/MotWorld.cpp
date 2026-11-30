#include "MotionLibrary/MotWorld.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Queries/Sweeps.h"
#include "MotionLibrary/Joints/Constraint.h"
#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/RigidBody.h"

namespace LyN::MotionLibrary {

namespace {

// Body::sleepState() of a body put to sleep (the proxy's state, low four bits; 0x890EB0, 0x88EF80)
constexpr u8 kBodySleeping = 2;

}  // namespace

World::World(std::string name) : name_(std::move(name)) {}

bool World::SerialLess::operator()(const Body* first, const Body* second) const {
    return first->proxy.serial < second->proxy.serial;
}

void World::ccdChanged(Body& body, bool flagged) {
    // 0x890EB0 cases 4 / 5: an enabled body only (proxy +0x4A bit 0 clear)
    if (!body.enabled()) return;

    if (flagged)
        ccdBodies_.insert(&body);
    else
        ccdBodies_.erase(&body);
}

void World::removeConstraint(Constraint& constraint) {
    // 0x891800: 0x892DB0, then (in an island) 0x88FCD0
    unlinkConstraint(constraint);
    if (constraint.island) islands_.removeConstraint(constraint);

    for (size_t i = 0; i < constraints_.size(); i++) {
        if (constraints_[i].get() != &constraint) continue;

        constraints_[i] = std::move(constraints_.back());
        constraints_.pop_back();
        return;
    }
}

World::~World() {
    for (Entity* entity : entities_) entity->world_ = nullptr;
}

Constraint& World::addConstraint(std::unique_ptr<Constraint> constraint) {
    Constraint& joint = *constraint;
    constraints_.push_back(std::move(constraint));
    linkConstraint(joint);
    if (joinsIslands(joint)) islands_.addConstraint(joint);

    return joint;
}

void World::constraintAdded(Constraint& constraint) { islands_.addConstraint(constraint); }

void World::constraintRemoved(Constraint& constraint) {
    if (constraint.island) islands_.removeConstraint(constraint);
}

void World::addEntity(Entity& entity) {
    // 0x890DA0
    if (entity.world_ == this) return;

    entity.world_ = this;
    entities_.push_back(&entity);

    for (Body* body : entity.bodies()) {
        if (!body->enabled()) continue;

        if (islands_.addBody(*body, false)) {
            broadphase_.add(*body);
            if (body->ccd()) ccdBodies_.insert(body);  // 0x892AE0
        }
    }

    // Its joints into the islands
    for (const auto& joint : entity.constraints())
        if (joinsIslands(*joint)) islands_.addConstraint(*joint);
}

void World::removeEntity(Entity& entity) {
    auto entityEntry = std::find(entities_.begin(), entities_.end(), &entity);
    if (entityEntry == entities_.end()) return;

    // 0x893050 then 0x88F220: the joints of its enabled bodies (those to other entities taken out
    // of the world's list, 0x892CC0; those with a disabled body freed) and its own, the ones in an
    // island first (0x891970), those out of their islands; the ones to other entities freed
    std::vector<Constraint*> joints;
    std::vector<std::unique_ptr<Constraint>> foreign;

    for (Body* body : entity.bodies()) {
        for (size_t k = 0; k < body->constraints.size(); k++) {
            Constraint* joint = body->constraints[k];
            if (!joint->bodyB || !joint->bodyB->entity() || joint->bodyA->entity() == joint->bodyB->entity()) continue;

            for (size_t i = 0; i < constraints_.size(); i++) {
                if (constraints_[i].get() != joint) continue;

                foreign.push_back(std::move(constraints_[i]));
                constraints_.erase(constraints_.begin() + i);
                break;
            }

            unlinkConstraint(*joint);

            // The joint left the body's list: the walk starts again from the first one (k++ makes it 0)
            k = size_t(-1);
            if (joint->bodyA->enabled() && joint->bodyB->enabled()) joints.push_back(joint);
        }
    }

    for (const auto& joint : entity.constraints())
        if (joint->bodyA->enabled() && (!joint->bodyB || joint->bodyB->enabled())) joints.push_back(joint.get());

    // 0x891970: the joints in an island first, in place. p walks up over the ones in an island, q
    // down over the ones in none; where both stop, p < q, the two swap and the walk goes on; the
    // result is p, the count in an island
    // (here p is lo and q is hi)
    i64 lo = 0;
    i64 hi = i64(joints.size()) - 1;
    while (lo <= hi) {
        while (lo <= hi && joints[size_t(lo)]->island) lo++;
        if (lo > hi) break;

        while (lo <= hi && !joints[size_t(hi)]->island) hi--;
        if (lo >= hi) break;  // (q below p: nothing to swap; the count is p)

        std::swap(joints[size_t(lo)], joints[size_t(hi)]);
        lo++;
        hi--;
    }

    joints.resize(size_t(lo));
    islands_.removeConstraints(joints);
    foreign.clear();
    islands_.removeBodies(entity.bodies());

    for (Body* body : entity.bodies()) {
        if (!body->enabled()) continue;

        std::vector<std::unique_ptr<ContactRecord>> records = narrowphase_.removeBody(*body);
        release(records);
        broadphase_.remove(*body);
        ccdBodies_.erase(body);  // 0x8934B0
    }

    entities_.erase(std::find(entities_.begin(), entities_.end(), &entity));
    entity.world_ = nullptr;
}

void World::release(std::vector<std::unique_ptr<ContactRecord>>& records) {
    for (std::unique_ptr<ContactRecord>& record : records) {
        for (Body* body : {record->bodyA, record->bodyB}) {
            auto recordEntry = std::find(body->records.begin(), body->records.end(), record.get());
            if (recordEntry != body->records.end()) body->records.erase(recordEntry);
        }
    }

    records.clear();
}

void World::collide() {
    // 0x891610
    state_ = 1;
    broadphase_.update();

    std::vector<std::unique_ptr<ContactRecord>> dropped = narrowphase_.drop(broadphase_.removed());
    std::vector<ContactRecord*> droppedList;
    for (auto& record : dropped) droppedList.push_back(record.get());

    islands_.split(droppedList);
    release(dropped);
    narrowphase_.run(broadphase_.pairs());

    stepCounter_++;
    broadphase_.step = stepCounter_;
    narrowphase_.step = stepCounter_;
    state_ = 2;
}

void World::solve(f32 dt) {
    // 0x891B50: [I] no callback constraints nor actions (docs/deviations.md T54); the CCD pass
    // (0x90E300, 0x90F150) casts the flagged bodies and adds its constraints before the islands
    // take the new contacts, and takes them out (0x90E700) after the solve
    state_ = 3;
    CcdPass ccd(*this, dt);
    ccd.run();
    islands_.addContacts(narrowphase_.newRecords());

    for (ContactRecord* record : islands_.revalidate())
        broadphase_.append({record->bodyA, record->bodyB, record->serialA, record->serialB});

    islands_.solve(dt);

    // 0x891C1C: with islands awake the bodies were integrated, so the broadphase is told (vt+0x54)
    if (!islands_.active().empty()) broadphase_.moved(false);

    ccd.removeConstraints();
    state_ = 0;
}

void World::step(f32 dt) {
    // 0x877990; the module's callback with the bodies put to sleep and woken (0x8831F0) has no
    // registrant traced
    collide();
    solve(dt);
    islands_.clearEvents();

    if (Gear::nanTraceOn()) {
        for (Entity* entity : entities_) {
            for (Body* body : entity->bodies()) {
                const Transform& transform = body->transform();
                const f32 values[12] = {transform.x.x, transform.x.y, transform.x.z, transform.y.x,
                                        transform.y.y, transform.y.z, transform.z.x, transform.z.y,
                                        transform.z.z, transform.t.x, transform.t.y, transform.t.z};

                if (!Gear::allFinite(values, 12)) Gear::nanTraceReport(entity->name().c_str(), values, 12);
            }
        }
    }
}

void World::dropContacts(Body& body) {
    // 0x8910B0: the body's records as lost pairs: dropped (the awake ones), their islands split
    std::vector<PairEntry> lostPairs;
    for (ContactRecord* record : body.records)
        lostPairs.push_back({record->bodyA, record->bodyB, record->serialA, record->serialB});

    if (lostPairs.empty()) return;

    std::vector<std::unique_ptr<ContactRecord>> dropped = narrowphase_.drop(lostPairs);
    std::vector<ContactRecord*> droppedList;
    for (auto& record : dropped) droppedList.push_back(record.get());

    islands_.split(droppedList);
    release(dropped);
}

void World::bodyChanged(Body& body) {
    if (body.world() != this) return;

    // 0x890EB0 case 0: the broadphase is told in every case (vt+0x54, 0x890FA3), after the body's own part
    if (body.proxy.movable()) {
        if (body.sleepState() == kBodySleeping) {
            wakeBody(body);
            dropContacts(body);
        }
    } else if (body.proxy.movedStep != stepCounter_) {
        body.proxy.movedStep = stepCounter_;
        dropContacts(body);
    }

    broadphase_.moved(!body.proxy.movable());
}

void World::wakeBody(Body& body) {
    if (!body.enabled() || !body.island) return;

    islands_.updateBody(body);
    body.activate();
}

void World::bodyKeyframed(Body& body, bool on) {
    if (body.world() != this) return;

    // [I] the move-to actions (0x90DA30, 0x892380) aren't run (docs/deviations.md T54)
    const std::vector<Constraint*> joints = body.constraints;
    if (on) {
        // 0x8919E0: its joints whose A is keyframed and B static or keyframed out of the islands
        for (Constraint* joint : joints) {
            if (!joint->bodyA->enabled() || !joint->bodyB->enabled() || !joint->bodyA->keyframed()) continue;
            if (joint->bodyB->proxy.movable() && !joint->bodyB->keyframed()) continue;

            if (joint->index != -1) islands_.removeConstraint(*joint);
        }
    } else {
        // 0x891AA0: its mass properties, then its joints back into the islands
        body.keyframedMassProperties();

        for (Constraint* joint : joints)
            if (joint->bodyA->enabled() && joint->bodyB->enabled() && joint->index == -1)
                islands_.addConstraint(*joint);
    }

    if (body.enabled()) islands_.keyframedChanged(body, on);
}

void World::bodyEnabled(Body& body, bool on) {
    if (body.world() != this) return;

    const std::vector<Constraint*> joints = body.constraints;
    if (on) {
        // 0x891300: its joints whose other body is enabled into the islands, when A isn't
        // keyframed or B moves and isn't
        broadphase_.add(body);
        if (body.ccd()) ccdBodies_.insert(&body);  // 0x892AE0

        islands_.addBody(body, false);
        if (body.enabled() && body.island) {
            islands_.updateBody(body);
            body.activate();
        }

        for (Constraint* joint : joints) {
            Body* other = joint->bodyA == &body ? joint->bodyB : joint->bodyA;
            if (!other || !other->enabled()) continue;

            if (joint->bodyA->keyframed() &&
                !(joint->bodyB && joint->bodyB->proxy.movable() && !joint->bodyB->keyframed()))
                continue;

            islands_.addConstraint(*joint);
        }

        return;
    }

    // 0x891220: its joints to another entity's enabled bodies out of their islands
    wakeBody(body);

    for (Constraint* joint : joints) {
        Body* other = joint->bodyA == &body ? joint->bodyB : joint->bodyA;
        if (!other || !other->enabled() || joint->bodyA->entity() == joint->bodyB->entity()) continue;

        if (joint->island) islands_.removeConstraint(*joint);
    }

    broadphase_.remove(body);
    ccdBodies_.erase(&body);  // 0x8934B0
    if (body.island) islands_.removeBody(body);

    std::vector<std::unique_ptr<ContactRecord>> records = narrowphase_.removeBody(body);
    release(records);
}

}  // namespace LyN::MotionLibrary
