#include "MotionLibrary/Solver/Islands.h"

#include "CRuntime/Libm.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Joints/Constraint.h"
#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/RigidBody.h"
#include "CRuntime/Qsort.h"
#include "MotionLibrary/Solver/Solver.h"
#include "MotionLibrary/MotWorld.h"

// Islands (source): the island lists and the island manager.
// Island: the list edits (a body, a contact record or a joint joins or leaves; one island absorbs another; a split
// hands bodies, pairs and joints to the islands they now belong to), the sleep test and the scalar integration of
// an island that has no rows. IslandManager: the static and the keyframed island, the active and the sleeping lists,
// bodies and joints in and out, the merge and the split of islands, and the solve of every island in order.
//
// Was: island.cpp (Island), island_manager.cpp (IslandManager).
// Specified in docs/formats/motion_library.md 3 and 6.

namespace LyN::MotionLibrary {

namespace {

// 0x8FB700, 0x8FB790: an island holds at most this many bodies, and at most this many joints (their slot is a u16)
constexpr size_t kMaxBodiesPerIsland = 0xFFFF;
constexpr size_t kMaxConstraintsPerIsland = 0xFFFF;

// The body's sleep state (Body::sleepState, the proxy state's low nibble): the still timer ran past the duration, and
// asleep (0x8EBB80, 0x8EC160, 0x8ED270)
constexpr u8 kSleepStateReadyToSleep = 1;
constexpr u8 kSleepStateAsleep = 2;

}  // namespace

bool Island::addBody(Body& body) {
    if (kMaxBodiesPerIsland <= bodies.size()) return false;

    body.island = this;
    body.islandSlot = u16(bodies.size());
    bodies.push_back(&body);

    return true;
}

void Island::removeBody(Body& body) {
    removePairsOf(body);

    // The last body moves into the gap and takes its slot
    const u16 slot = body.islandSlot;
    bodies[slot] = bodies.back();
    bodies.pop_back();
    if (slot < bodies.size()) {
        bodies[slot]->island = this;
        bodies[slot]->islandSlot = slot;
    }

    body.island = nullptr;
    body.islandSlot = Body::kNoIslandSlot;
}

void Island::removePairsOf(Body& body) {
    // The contact records, last to first (0x8FC0E0)
    for (size_t k = pairs.size(); k-- > 0;) {
        ContactRecord* record = pairs[k];
        if (record->bodyA != &body && record->bodyB != &body) continue;

        record->clear();  // 0x8FC7E0

        // The last record moves into the gap
        const i32 slot = record->island;
        pairs[size_t(slot)] = pairs.back();
        pairs.pop_back();
        record->island = -1;
        if (size_t(slot) < pairs.size()) pairs[size_t(slot)]->island = slot;
    }

    // Then the joints, last to first
    for (size_t k = constraints.size(); k-- > 0;) {
        Constraint* constraint = constraints[k];
        if (constraint->bodyA != &body && constraint->bodyB != &body) continue;

        constraints[k] = constraints.back();
        constraints.pop_back();
        constraint->island = nullptr;
        constraint->index = -1;
        if (k < constraints.size()) {
            constraints[k]->island = this;
            constraints[k]->index = i32(k);
        }
    }
}

void Island::addPair(ContactRecord& record) {
    record.island = i32(pairs.size());
    pairs.push_back(&record);
}

bool Island::addConstraint(Constraint& constraint) {
    if (kMaxConstraintsPerIsland <= constraints.size()) return false;

    constraint.island = this;
    constraint.index = i32(constraints.size());
    constraints.push_back(&constraint);

    return true;
}

void Island::removeConstraint(Constraint& constraint) {
    // The last joint moves into the gap
    const size_t slot = size_t(constraint.index);
    constraints[slot] = constraints.back();
    constraints.pop_back();
    constraint.island = nullptr;
    constraint.index = -1;
    if (slot < constraints.size()) {
        constraints[slot]->island = this;
        constraints[slot]->index = i32(slot);
    }
}

void Island::removePair(ContactRecord& record) {
    // The last record moves into the gap
    const i32 slot = record.island;
    pairs[size_t(slot)] = pairs.back();
    pairs.pop_back();
    record.island = -1;
    if (size_t(slot) < pairs.size()) pairs[size_t(slot)]->island = slot;
}

void Island::absorb(Island& other) {
    for (Body* body : other.bodies) {
        body->islandSlot = u16(bodies.size());
        body->island = this;
        bodies.push_back(body);
    }

    for (ContactRecord* record : other.pairs) {
        record->island = i32(pairs.size());
        pairs.push_back(record);
    }

    for (Constraint* constraint : other.constraints) {
        constraint->index = i32(constraints.size());
        constraint->island = this;
        constraints.push_back(constraint);
    }

    other.bodies.clear();
    other.pairs.clear();
    other.constraints.clear();
    other.asleep = false;
}

void Island::activateBodies() {
    for (Body* body : bodies) {
        body->activate();
    }

    asleep = false;
}

void Island::deactivateBodies() {
    for (Body* body : bodies) {
        body->deactivate();
    }

    asleep = true;
}

void Island::redistribute(std::vector<Island*>& labels) {
    // The bodies whose label is another island move there; the label array shrinks with the body list, the last
    // label moving into the gap as the last body does
    size_t count = labels.size();
    for (size_t i = 0; i < count; i++) {
        Island* target = labels[i];
        if (target == this) continue;

        Body* body = bodies[i];
        bodies[i] = bodies.back();
        bodies.pop_back();
        if (i < count - 1) {
            bodies[i]->island = this;
            bodies[i]->islandSlot = u16(i);
            labels[i] = labels[count - 1];
        }

        count--;
        body->island = target;
        body->islandSlot = u16(target->bodies.size());
        target->bodies.push_back(body);
        i--;
    }

    labels.resize(count);

    // The pairs whose body A left go to body A's island
    for (size_t k = 0; k < pairs.size(); k++) {
        ContactRecord* record = pairs[k];
        if (record->bodyA->island == this) continue;

        removePair(*record);
        record->bodyA->island->addPair(*record);
        k--;
    }

    // The joints whose body A left go to body A's island (unless it is full: then the joint is in no island)
    for (size_t k = 0; k < constraints.size(); k++) {
        Constraint* constraint = constraints[k];
        if (constraint->bodyA->island == this) continue;

        constraints[k] = constraints.back();
        constraints.pop_back();
        if (k < constraints.size()) {
            constraints[k]->island = this;
            constraints[k]->index = i32(k);
        }

        constraint->island = nullptr;
        constraint->index = -1;
        Island* destination = constraint->bodyA->island;
        if (destination->constraints.size() < kMaxConstraintsPerIsland) {
            constraint->island = destination;
            constraint->index = i32(destination->constraints.size());
            destination->constraints.push_back(constraint);
        }

        k--;
    }
}

void Island::trySleep(f32 timeStep, f32 duration, f32 linearThreshold, f32 angularThreshold) {
    bool ready = true;
    for (Body* body : bodies) {
        body->updateSleepTimer(timeStep, duration, linearThreshold, angularThreshold);
        ready = ready && body->sleepState() == kSleepStateReadyToSleep;
    }

    if (!bodies.empty() && !ready) return;

    for (Body* body : bodies) {
        body->deactivate();
    }

    asleep = true;
}

void Island::finish(f32 timeStep, bool deactivation, f32 duration, f32 linearThreshold, f32 angularThreshold) {
    if (deactivation) trySleep(timeStep, duration, linearThreshold, angularThreshold);
    if (asleep) return;

    for (Body* body : bodies) {
        body->integrate(timeStep);
    }

    for (Body* body : bodies) {
        body->updateAabb();
    }
}

void Island::integrateVelocities(f32 timeStep, Vec3 gravity) {
    const Vec3 gravityStep{gravity.x * timeStep, gravity.y * timeStep, gravity.z * timeStep};

    for (Body* body : bodies) {
        if (body->keyframed()) continue;

        auto& rigid = static_cast<RigidBody&>(*body);

        // The damping factors (x, y, z, angular): 1 unless the step is not zero (or is NaN), then (1 - damping)^step
        f32 dampingFactor[4] = {1, 1, 1, 1};
        if (timeStep != 0.0f || timeStep != timeStep) {
            const f32 damping[4] = {rigid.linearDamping[0], rigid.linearDamping[1], rigid.linearDamping[2],
                                    rigid.angularDamping};
            for (int i = 0; i < 4; i++) {
                dampingFactor[i] = LyN::CRuntime::libm_sse2_powf(1.0f - damping[i], timeStep);
            }
        }

        const Vec3 gravityDelta = rigid.gravityDisabled() ? Vec3{0, 0, 0} : gravityStep;
        const Vec3 linear = rigid.linearVelocity;
        const Vec3 angular = rigid.angularVelocity;

        rigid.linearVelocity = {dampingFactor[0] * (linear.x + gravityDelta.x),
                                dampingFactor[1] * (linear.y + gravityDelta.y),
                                dampingFactor[2] * (linear.z + gravityDelta.z)};
        rigid.angularVelocity = {angular.x * dampingFactor[3], angular.y * dampingFactor[3],
                                 angular.z * dampingFactor[3]};
    }
}

namespace {

// 0x88F390: the rows' difference, (right.joints - left.joints - left.pairs) + right.pairs (the most rows first)
// (the original's letters: (b.c − a.c − a.p) + b.p)
int compareRows(const void* leftItem, const void* rightItem) {
    const Island* left = *static_cast<Island* const*>(leftItem);
    const Island* right = *static_cast<Island* const*>(rightItem);

    return int(((u32(right->constraints.size()) - u32(left->constraints.size())) - u32(left->pairs.size())) +
               u32(right->pairs.size()));
}

}  // namespace

IslandManager::IslandManager(const WorldDesc& desc) : desc_(desc) {}

IslandManager::~IslandManager() {
    for (Island* island : active_) {
        delete island;
    }

    for (Island* island : sleeping_) {
        delete island;
    }
}

bool IslandManager::still(const Body& body) const {
    const auto& rigid = static_cast<const RigidBody&>(body);
    const Vec3 linear = rigid.linearVelocity;
    const Vec3 angular = rigid.angularVelocity;
    const f32 linearThreshold = desc_.keyframedStillLinearVelocity;
    const f32 angularThreshold = desc_.keyframedStillAngularVelocity;

    return !(linearThreshold * linearThreshold <= (linear.x * linear.x + linear.y * linear.y) + linear.z * linear.z) &&
           !(angularThreshold * angularThreshold <=
             (angular.x * angular.x + angular.y * angular.y) + angular.z * angular.z);
}

bool IslandManager::stillKeyframed(const Body& body) const {
    if (!body.keyframed() || !still(body)) return false;

    // 0x8E5190: no joint, and no contact record in an island (0x8E5090)
    if (!body.constraints.empty()) return false;

    for (const ContactRecord* record : body.records) {
        if (record->island != -1 || (record->flags & ContactRecord::Flag2)) return false;
    }

    return true;
}

Island* IslandManager::newActive() {
    Island* island = new Island(u32(active_.size()));
    active_.push_back(island);

    return island;
}

Island* IslandManager::newSleeping() {
    Island* island = new Island(u32(sleeping_.size()));
    island->deactivateBodies();
    sleeping_.push_back(island);

    return island;
}

void IslandManager::removeIsland(Island* island) {
    // The last island of its list moves into the gap
    std::vector<Island*>& list = island->asleep ? sleeping_ : active_;
    const u32 slot = island->index;
    list[slot] = list.back();
    list.pop_back();
    if (slot < list.size()) list[slot]->index = slot;

    delete island;
}

bool IslandManager::addBody(Body& body, bool asleep) {
    if (!body.proxy.movable()) return statics_.addBody(body);
    if (stillKeyframed(body)) return keyframed_.addBody(body);

    Island* island;
    if (!asleep) {
        island = newActive();
        if (body.sleepState() == kSleepStateAsleep) body.activate();
    } else {
        island = newSleeping();
        if (body.sleepState() != kSleepStateAsleep) body.deactivate();
    }

    return island->addBody(body);
}

void IslandManager::removeBody(Body& body) {
    Island* island = body.island;
    if (!island) return;

    island->removeBody(body);
    if (island == &statics_) {
        for (Island* other : active_) {
            other->removePairsOf(body);
        }

        for (Island* other : sleeping_) {
            other->removePairsOf(body);
        }
    } else if (island != &keyframed_) {
        splitIsland(island);
    }
}

void IslandManager::removeBodies(const std::vector<Body*>& bodies) {
    Island* previous = nullptr;
    Island* current = nullptr;
    auto ordinary = [&](Island* island) { return island && island != &statics_ && island != &keyframed_; };

    for (Body* body : bodies) {
        if (!body->enabled()) continue;

        current = body->island;
        if (!current) continue;

        if (current != previous && ordinary(previous)) splitIsland(previous);

        current->removeBody(*body);
        previous = current;
        if (current == &statics_) {
            for (Island* other : active_) {
                other->removePairsOf(*body);
            }

            for (Island* other : sleeping_) {
                other->removePairsOf(*body);
            }
        }
    }

    if (ordinary(current)) splitIsland(current);
}

void IslandManager::keyframedChanged(Body& body, bool keyframed) {
    if (!keyframed) {
        if (body.island != &keyframed_) return;
    } else if (!stillKeyframed(body)) {
        return;
    }

    removeBody(body);
    addBody(body, false);
}

void IslandManager::updateBody(Body& body) {
    Island* island = body.island;
    if (body.keyframed()) {
        const bool belongsInKeyframedIsland = stillKeyframed(body);
        if (belongsInKeyframedIsland != (island == &keyframed_)) {
            removeBody(body);
            addBody(body, false);
            island = body.island;
        }
    }

    if (island) wake(*island);
}

void IslandManager::wake(Island& island) {
    if (!island.asleep || &island == &statics_ || &island == &keyframed_) return;

    // The pairs whose body A sleeps are queued for re-validation
    for (ContactRecord* record : island.pairs) {
        if (record->bodyA->sleepState() == kSleepStateAsleep) revalidate_.push_back(record);
    }

    island.activateBodies();

    // The island leaves the sleeping list (the last one moves into the gap) for the end of the active list
    const u32 slot = island.index;
    sleeping_[slot] = sleeping_.back();
    sleeping_.pop_back();
    if (slot < sleeping_.size()) sleeping_[slot]->index = slot;

    island.index = u32(active_.size());
    active_.push_back(&island);

    for (Body* body : island.bodies) {
        woken_.push_back(body);
    }
}

void IslandManager::addContacts(const std::vector<ContactRecord*>& records) {
    revalidate_.clear();

    for (ContactRecord* record : records) {
        if (record->flags & ContactRecord::Flag2) continue;

        Island* islandA = record->bodyA->island;
        Island* islandB = record->bodyB->island;
        wake(*islandA);
        wake(*islandB);
        if (islandA != islandB) mergeBodies(*record->bodyA, *record->bodyB);

        record->bodyA->island->addPair(*record);
    }
}

void IslandManager::addConstraint(Constraint& constraint) {
    Body& bodyA = *constraint.bodyA;
    if (Body* bodyB = constraint.bodyB) {
        Island* islandA = bodyA.island;
        Island* islandB = bodyB->island;
        wake(*islandA);
        wake(*islandB);
        if (islandA != islandB) mergeBodies(bodyA, *bodyB);
    }

    bodyA.island->addConstraint(constraint);
}

void IslandManager::removeConstraint(Constraint& constraint) {
    Island* island = constraint.island;
    island->removeConstraint(constraint);

    // A keyframed body of the joint that is now still and has no other link goes back to the keyframed island
    for (Body* body : {constraint.bodyA, constraint.bodyB}) {
        if (!body || !stillKeyframed(*body)) continue;

        removeBody(*body);
        addBody(*body, false);
        return;
    }

    splitIsland(island);
}

void IslandManager::removeConstraints(const std::vector<Constraint*>& constraints) {
    Island* previous = nullptr;
    Island* current = nullptr;
    auto ordinary = [&](Island* island) { return island && island != &statics_ && island != &keyframed_; };

    for (Constraint* constraint : constraints) {
        current = constraint->island;
        if (current != previous && ordinary(previous)) splitIsland(previous);

        current->removeConstraint(*constraint);
        previous = current;
    }

    if (ordinary(current)) splitIsland(current);
}

void IslandManager::mergeBodies(Body& bodyA, Body& bodyB) {
    if (!bodyA.proxy.movable() || !bodyB.proxy.movable()) return;

    // A body of the keyframed island (it is now touched) joins the other body's island
    if (bodyA.island == &keyframed_) {
        keyframed_.removeBody(bodyA);
        bodyB.island->addBody(bodyA);
        return;
    }

    if (bodyB.island == &keyframed_) {
        keyframed_.removeBody(bodyB);
        bodyA.island->addBody(bodyB);
        return;
    }

    mergeIslands(bodyA.island, bodyB.island);
}

void IslandManager::mergeIslands(Island* islandA, Island* islandB) {
    // The larger absorbs the smaller (A's island when they're equal)
    Island* larger = islandA;
    Island* smaller = islandB;
    if (islandA->bodies.size() < islandB->bodies.size()) {
        larger = islandB;
        smaller = islandA;
    }

    larger->absorb(*smaller);
    removeIsland(smaller);
}

void IslandManager::split(const std::vector<ContactRecord*>& dropped) {
    // Each dropped record leaves body A's island; each island touched (awake ones only, once) is split afterwards
    std::vector<Island*> touched;
    for (ContactRecord* record : dropped) {
        if (record->flags & ContactRecord::Flag2) continue;

        Island* island = record->bodyA->island;
        if (!island->asleep && !island->marked) {
            island->marked = true;
            touched.push_back(island);
        }

        if (record->island != -1) island->removePair(*record);
    }

    for (Island* island : touched) {
        island->marked = false;
        splitIsland(island);
    }
}

void IslandManager::splitIsland(Island* island) {
    wake(*island);

    const size_t bodyCount = island->bodies.size();
    if (bodyCount == 0) {
        removeIsland(island);
        return;
    }

    // A single body: it goes to the keyframed island when it is a still keyframed one, else the island stays as it is
    if (bodyCount == 1) {
        Body& body = *island->bodies[0];
        if (stillKeyframed(body)) {
            island->removeBody(body);
            keyframed_.addBody(body);
            removeIsland(island);
        }

        return;
    }

    // Every body gets an island: its component's (labelled by `components`), the keyframed one when it is still, or
    // else the first leftover body keeps this island and the others get new ones
    std::vector<Island*> labels;
    const u32 componentCount = components(*island, labels);
    bool reuseIsland = componentCount == 0;

    for (size_t i = 0; i < bodyCount; i++) {
        if (labels[i]) continue;

        if (stillKeyframed(*island->bodies[i])) {
            labels[i] = &keyframed_;
        } else if (reuseIsland) {
            labels[i] = island;
            reuseIsland = false;
        } else {
            labels[i] = newActive();
        }
    }

    island->redistribute(labels);
    if (reuseIsland) removeIsland(island);
}

u32 IslandManager::components(Island& island, std::vector<Island*>& labels) {
    // 0x88F4A0: labels spread along the pairs (then the joints) to moving bodies B, sweep after
    // sweep; a sweep places at most one new seed (the first pair whose two bodies are unlabelled:
    // the island itself first, then new active islands)
    labels.assign(island.bodies.size(), nullptr);
    u32 count = 0;

    auto link = [&](Body* bodyA, Body* bodyB, bool& seedNeeded, bool& changed) {
        if (!bodyB || !bodyB->proxy.movable()) return;

        Island*& labelA = labels[bodyA->islandSlot];
        Island*& labelB = labels[bodyB->islandSlot];
        if (!labelA) {
            if (!labelB) {
                if (!seedNeeded) return;

                Island* target = count == 0 ? &island : newActive();
                count++;
                labelA = target;
                labelB = target;
                seedNeeded = false;
                changed = true;
            } else {
                labelA = labelB;
                changed = true;
            }
        } else if (!labelB) {
            labelB = labelA;
            changed = true;
        }
    };

    for (;;) {
        bool seedNeeded = true;
        bool changed;
        do {
            changed = false;
            for (ContactRecord* record : island.pairs) {
                link(record->bodyA, record->bodyB, seedNeeded, changed);
            }

            for (Constraint* constraint : island.constraints) {
                link(constraint->bodyA, constraint->bodyB, seedNeeded, changed);
            }

            if (seedNeeded) {
                if (!changed) return count;

                changed = true;  // sweep again, still looking for a seed
                continue;
            }
        } while (changed);
    }
}

void IslandManager::sortIslands() {
    // 0x8902F0: the islands without rows swapped to the end, the rest qsorted by their rows
    u32 remaining = u32(active_.size());
    if (remaining == 0) return;

    u32 i = 0;
    for (;;) {
        while (active_[i]->rows() != 0) {
            if (++i == remaining) goto sorted;
        }

        --remaining;
        if (i == remaining) break;

        std::swap(active_[i], active_[remaining]);
    }
sorted:
    if (1 < remaining) LyN::CRuntime::qsort(active_.data(), remaining, sizeof(Island*), compareRows);

    for (u32 k = 0; k < active_.size(); k++) {
        active_[k]->index = k;
    }
}

void IslandManager::solve(f32 timeStep) {
    sortIslands();

    // 0x8907D0, island after island
    for (Island* island : active_) {
        if (!desc_.skipSolve && island->rows() != 0) {
            solveIsland(*island, timeStep, desc_);
            continue;
        }

        if (island->bodies.size() != 1 || !island->bodies[0]->keyframed()) {
            island->integrateVelocities(timeStep, desc_.gravity);
        }

        island->finish(timeStep, desc_.deactivation, desc_.sleepDuration, desc_.sleepLinearVelocity,
                       desc_.sleepAngularVelocity);
    }

    collectSleeping();
}

void IslandManager::collectSleeping() {
    if (!desc_.deactivation) return;

    // Last to first: each island fallen asleep leaves the active list (the last one moves into the gap) for the end
    // of the sleeping list, its bodies listed as put to sleep
    for (size_t k = active_.size(); k-- > 0;) {
        Island* island = active_[k];
        if (!island->asleep) continue;

        const u32 slot = island->index;
        active_[slot] = active_.back();
        active_.pop_back();
        if (slot < active_.size()) active_[slot]->index = slot;

        island->index = u32(sleeping_.size());
        sleeping_.push_back(island);

        for (Body* body : island->bodies) {
            slept_.push_back(body);
        }
    }
}

void IslandManager::clearEvents() {
    slept_.clear();
    woken_.clear();
}

}  // namespace LyN::MotionLibrary
