#include "MotionLibrary/Solver/Islands.h"

#include "CRuntime/Libm.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Joints/Constraint.h"
#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/RigidBody.h"
#include "CRuntime/Qsort.h"
#include "MotionLibrary/Solver/Solver.h"
#include "MotionLibrary/MotWorld.h"

// Islands (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   island.cpp                        (no class of its own)
//   island_manager.cpp                (no class of its own)

namespace LyN::MotionLibrary {

bool Island::addBody(Body& body) {
    if (0xFFFF <= bodies.size()) return false;
    body.island = this;
    body.islandSlot = u16(bodies.size());
    bodies.push_back(&body);

    return true;
}

void Island::removeBody(Body& body) {
    removePairsOf(body);
    const u16 slot = body.islandSlot;
    bodies[slot] = bodies.back();
    bodies.pop_back();
    if (slot < bodies.size()) {
        bodies[slot]->island = this;
        bodies[slot]->islandSlot = slot;
    }

    body.island = nullptr;
    body.islandSlot = 0xFFFF;
}

void Island::removePairsOf(Body& body) {
    for (size_t k = pairs.size(); k-- > 0;) {
        ContactRecord* r = pairs[k];
        if (r->bodyA != &body && r->bodyB != &body) continue;
        r->clear();  // 0x8FC7E0
        const i32 at = r->island;
        pairs[size_t(at)] = pairs.back();
        pairs.pop_back();
        r->island = -1;
        if (size_t(at) < pairs.size()) pairs[size_t(at)]->island = at;
    }

    for (size_t k = constraints.size(); k-- > 0;) {
        Constraint* c = constraints[k];
        if (c->bodyA != &body && c->bodyB != &body) continue;
        constraints[k] = constraints.back();
        constraints.pop_back();
        c->island = nullptr;
        c->index = -1;
        if (k < constraints.size()) {
            constraints[k]->island = this;
            constraints[k]->index = i32(k);
        }
    }
}

void Island::addPair(ContactRecord& r) {
    r.island = i32(pairs.size());
    pairs.push_back(&r);
}

bool Island::addConstraint(Constraint& c) {
    if (0xFFFF <= constraints.size()) return false;
    c.island = this;
    c.index = i32(constraints.size());
    constraints.push_back(&c);

    return true;
}

void Island::removeConstraint(Constraint& c) {
    const size_t at = size_t(c.index);
    constraints[at] = constraints.back();
    constraints.pop_back();
    c.island = nullptr;
    c.index = -1;
    if (at < constraints.size()) {
        constraints[at]->island = this;
        constraints[at]->index = i32(at);
    }
}

void Island::removePair(ContactRecord& r) {
    const i32 at = r.island;
    pairs[size_t(at)] = pairs.back();
    pairs.pop_back();
    r.island = -1;
    if (size_t(at) < pairs.size()) pairs[size_t(at)]->island = at;
}

void Island::absorb(Island& other) {
    for (Body* b : other.bodies) {
        b->islandSlot = u16(bodies.size());
        b->island = this;
        bodies.push_back(b);
    }

    for (ContactRecord* r : other.pairs) {
        r->island = i32(pairs.size());
        pairs.push_back(r);
    }

    for (Constraint* c : other.constraints) {
        c->index = i32(constraints.size());
        c->island = this;
        constraints.push_back(c);
    }

    other.bodies.clear();
    other.pairs.clear();
    other.constraints.clear();
    other.asleep = false;
}

void Island::activateBodies() {
    for (Body* b : bodies) b->activate();
    asleep = false;
}

void Island::deactivateBodies() {
    for (Body* b : bodies) b->deactivate();
    asleep = true;
}

void Island::redistribute(std::vector<Island*>& labels) {
    size_t count = labels.size();
    for (size_t i = 0; i < count; i++) {
        Island* target = labels[i];
        if (target == this) continue;
        Body* b = bodies[i];
        bodies[i] = bodies.back();
        bodies.pop_back();
        if (i < count - 1) {
            bodies[i]->island = this;
            bodies[i]->islandSlot = u16(i);
            labels[i] = labels[count - 1];
        }

        count--;
        b->island = target;
        b->islandSlot = u16(target->bodies.size());
        target->bodies.push_back(b);
        i--;
    }

    labels.resize(count);
    for (size_t k = 0; k < pairs.size(); k++) {
        ContactRecord* r = pairs[k];
        if (r->bodyA->island == this) continue;
        removePair(*r);
        r->bodyA->island->addPair(*r);
        k--;
    }

    for (size_t k = 0; k < constraints.size(); k++) {
        Constraint* c = constraints[k];
        if (c->bodyA->island == this) continue;
        constraints[k] = constraints.back();
        constraints.pop_back();
        if (k < constraints.size()) {
            constraints[k]->island = this;
            constraints[k]->index = i32(k);
        }

        c->island = nullptr;
        c->index = -1;
        Island* to = c->bodyA->island;
        if (to->constraints.size() < 0xFFFF) {
            c->island = to;
            c->index = i32(to->constraints.size());
            to->constraints.push_back(c);
        }

        k--;
    }
}

void Island::trySleep(f32 h, f32 duration, f32 linear, f32 angular) {
    bool ready = true;
    for (Body* b : bodies) {
        b->updateSleepTimer(h, duration, linear, angular);
        ready = ready && b->sleepState() == 1;
    }

    if (!bodies.empty() && !ready) return;
    for (Body* b : bodies) b->deactivate();
    asleep = true;
}

void Island::finish(f32 h, bool deactivation, f32 duration, f32 linear, f32 angular) {
    if (deactivation) trySleep(h, duration, linear, angular);
    if (asleep) return;
    for (Body* b : bodies) b->integrate(h);
    for (Body* b : bodies) b->updateAabb();
}

void Island::integrateVelocities(f32 h, Vec3 gravity) {
    const Vec3 gh{gravity.x * h, gravity.y * h, gravity.z * h};
    for (Body* body : bodies) {
        if (body->keyframed()) continue;
        auto& b = static_cast<RigidBody&>(*body);
        f32 f[4] = {1, 1, 1, 1};
        if (h != 0.0f || h != h) {
            const f32 d[4] = {b.linearDamping[0], b.linearDamping[1], b.linearDamping[2], b.angularDamping};
            for (int i = 0; i < 4; i++) f[i] = LyN::CRuntime::libm_sse2_powf(1.0f - d[i], h);
        }

        const Vec3 g = b.gravityDisabled() ? Vec3{0, 0, 0} : gh;
        const Vec3 v = b.linearVelocity, w = b.angularVelocity;
        b.linearVelocity = {f[0] * (v.x + g.x), f[1] * (v.y + g.y), f[2] * (v.z + g.z)};
        b.angularVelocity = {w.x * f[3], w.y * f[3], w.z * f[3]};
    }
}

namespace {

// 0x88F390: the rows' difference, (b.c − a.c − a.p) + b.p (the most rows first)
int compareRows(const void* x, const void* y) {
    const Island* a = *static_cast<Island* const*>(x);
    const Island* b = *static_cast<Island* const*>(y);
    return int(((u32(b->constraints.size()) - u32(a->constraints.size())) - u32(a->pairs.size())) +
               u32(b->pairs.size()));
}

}  // namespace

IslandManager::IslandManager(const WorldDesc& desc) : desc_(desc) {}

IslandManager::~IslandManager() {
    for (Island* i : active_) delete i;
    for (Island* i : sleeping_) delete i;
}

bool IslandManager::still(const Body& body) const {
    const auto& r = static_cast<const RigidBody&>(body);
    const Vec3 v = r.linearVelocity, w = r.angularVelocity;
    const f32 lin = desc_.keyframedStillLinearVelocity, ang = desc_.keyframedStillAngularVelocity;

    return !(lin * lin <= (v.x * v.x + v.y * v.y) + v.z * v.z) && !(ang * ang <= (w.x * w.x + w.y * w.y) + w.z * w.z);
}

bool IslandManager::stillKeyframed(const Body& body) const {
    if (!body.keyframed() || !still(body)) return false;

    // 0x8E5190: no joint, and no contact record in an island (0x8E5090)
    if (!body.constraints.empty()) return false;
    for (const ContactRecord* rec : body.records)
        if (rec->island != -1 || (rec->flags & ContactRecord::Flag2)) return false;

    return true;
}

Island* IslandManager::newActive() {
    Island* i = new Island(u32(active_.size()));
    active_.push_back(i);
    return i;
}

Island* IslandManager::newSleeping() {
    Island* i = new Island(u32(sleeping_.size()));
    i->deactivateBodies();
    sleeping_.push_back(i);
    return i;
}

void IslandManager::removeIsland(Island* island) {
    std::vector<Island*>& list = island->asleep ? sleeping_ : active_;
    const u32 at = island->index;
    list[at] = list.back();
    list.pop_back();
    if (at < list.size()) list[at]->index = at;
    delete island;
}

bool IslandManager::addBody(Body& body, bool asleep) {
    if (!body.proxy.movable()) return statics_.addBody(body);
    if (stillKeyframed(body)) return keyframed_.addBody(body);
    Island* island;
    if (!asleep) {
        island = newActive();
        if (body.sleepState() == 2) body.activate();
    } else {
        island = newSleeping();
        if (body.sleepState() != 2) body.deactivate();
    }

    return island->addBody(body);
}

void IslandManager::removeBody(Body& body) {
    Island* island = body.island;
    if (!island) return;
    island->removeBody(body);
    if (island == &statics_) {
        for (Island* i : active_) i->removePairsOf(body);
        for (Island* i : sleeping_) i->removePairsOf(body);
    } else if (island != &keyframed_) {
        splitIsland(island);
    }
}

void IslandManager::removeBodies(const std::vector<Body*>& bodies) {
    Island* previous = nullptr;
    Island* current = nullptr;
    auto ordinary = [&](Island* i) { return i && i != &statics_ && i != &keyframed_; };

    for (Body* b : bodies) {
        if (!b->enabled()) continue;
        current = b->island;
        if (!current) continue;
        if (current != previous && ordinary(previous)) splitIsland(previous);
        current->removeBody(*b);
        previous = current;
        if (current == &statics_) {
            for (Island* i : active_) i->removePairsOf(*b);
            for (Island* i : sleeping_) i->removePairsOf(*b);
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
        const bool want = stillKeyframed(body);
        if (want != (island == &keyframed_)) {
            removeBody(body);
            addBody(body, false);
            island = body.island;
        }
    }

    if (island) wake(*island);
}

void IslandManager::wake(Island& island) {
    if (!island.asleep || &island == &statics_ || &island == &keyframed_) return;
    for (ContactRecord* r : island.pairs)
        if (r->bodyA->sleepState() == 2) revalidate_.push_back(r);
    island.activateBodies();
    const u32 at = island.index;
    sleeping_[at] = sleeping_.back();
    sleeping_.pop_back();
    if (at < sleeping_.size()) sleeping_[at]->index = at;
    island.index = u32(active_.size());
    active_.push_back(&island);
    for (Body* b : island.bodies) woken_.push_back(b);
}

void IslandManager::addContacts(const std::vector<ContactRecord*>& records) {
    revalidate_.clear();
    for (ContactRecord* r : records) {
        if (r->flags & ContactRecord::Flag2) continue;
        Island* ia = r->bodyA->island;
        Island* ib = r->bodyB->island;
        wake(*ia);
        wake(*ib);
        if (ia != ib) mergeBodies(*r->bodyA, *r->bodyB);
        r->bodyA->island->addPair(*r);
    }
}

void IslandManager::addConstraint(Constraint& c) {
    Body& a = *c.bodyA;
    if (Body* b = c.bodyB) {
        Island* ia = a.island;
        Island* ib = b->island;
        wake(*ia);
        wake(*ib);
        if (ia != ib) mergeBodies(a, *b);
    }

    a.island->addConstraint(c);
}

void IslandManager::removeConstraint(Constraint& c) {
    Island* island = c.island;
    island->removeConstraint(c);
    for (Body* b : {c.bodyA, c.bodyB}) {
        if (!b || !stillKeyframed(*b)) continue;
        removeBody(*b);
        addBody(*b, false);
        return;
    }

    splitIsland(island);
}

void IslandManager::removeConstraints(const std::vector<Constraint*>& list) {
    Island* previous = nullptr;
    Island* current = nullptr;
    auto ordinary = [&](Island* i) { return i && i != &statics_ && i != &keyframed_; };

    for (Constraint* c : list) {
        current = c->island;
        if (current != previous && ordinary(previous)) splitIsland(previous);
        current->removeConstraint(*c);
        previous = current;
    }

    if (ordinary(current)) splitIsland(current);
}

void IslandManager::mergeBodies(Body& a, Body& b) {
    if (!a.proxy.movable() || !b.proxy.movable()) return;
    if (a.island == &keyframed_) {
        keyframed_.removeBody(a);
        b.island->addBody(a);
        return;
    }

    if (b.island == &keyframed_) {
        keyframed_.removeBody(b);
        a.island->addBody(b);
        return;
    }

    mergeIslands(a.island, b.island);
}

void IslandManager::mergeIslands(Island* a, Island* b) {
    // The larger absorbs the smaller (A's island when they're equal)
    Island* big = a;
    Island* small = b;
    if (a->bodies.size() < b->bodies.size()) {
        big = b;
        small = a;
    }

    big->absorb(*small);
    removeIsland(small);
}

void IslandManager::split(const std::vector<ContactRecord*>& dropped) {
    std::vector<Island*> marked;
    for (ContactRecord* r : dropped) {
        if (r->flags & ContactRecord::Flag2) continue;
        Island* island = r->bodyA->island;
        if (!island->asleep && !island->marked) {
            island->marked = true;
            marked.push_back(island);
        }

        if (r->island != -1) island->removePair(*r);
    }

    for (Island* island : marked) {
        island->marked = false;
        splitIsland(island);
    }
}

void IslandManager::splitIsland(Island* island) {
    wake(*island);
    const size_t n = island->bodies.size();
    if (n == 0) {
        removeIsland(island);
        return;
    }

    if (n == 1) {
        Body& b = *island->bodies[0];
        if (stillKeyframed(b)) {
            island->removeBody(b);
            keyframed_.addBody(b);
            removeIsland(island);
        }

        return;
    }

    std::vector<Island*> labels;
    const u32 comps = components(*island, labels);
    bool reuse = comps == 0;

    for (size_t i = 0; i < n; i++) {
        if (labels[i]) continue;
        if (stillKeyframed(*island->bodies[i])) {
            labels[i] = &keyframed_;
        } else if (reuse) {
            labels[i] = island;
            reuse = false;
        } else {
            labels[i] = newActive();
        }
    }

    island->redistribute(labels);
    if (reuse) removeIsland(island);
}

u32 IslandManager::components(Island& island, std::vector<Island*>& labels) {
    // 0x88F4A0: labels spread along the pairs (then the joints) to moving bodies B, sweep after
    // sweep; a sweep places at most one new seed (the first pair whose two bodies are unlabelled:
    // the island itself first, then new active islands)
    labels.assign(island.bodies.size(), nullptr);
    u32 count = 0;

    auto link = [&](Body* a, Body* b, bool& seedNeeded, bool& changed) {
        if (!b || !b->proxy.movable()) return;
        Island*& la = labels[a->islandSlot];
        Island*& lb = labels[b->islandSlot];
        if (!la) {
            if (!lb) {
                if (!seedNeeded) return;
                Island* target = count == 0 ? &island : newActive();
                count++;
                la = target;
                lb = target;
                seedNeeded = false;
                changed = true;
            } else {
                la = lb;
                changed = true;
            }
        } else if (!lb) {
            lb = la;
            changed = true;
        }
    };

    for (;;) {
        bool seedNeeded = true;
        bool changed;
        do {
            changed = false;
            for (ContactRecord* r : island.pairs) link(r->bodyA, r->bodyB, seedNeeded, changed);
            for (Constraint* c : island.constraints) link(c->bodyA, c->bodyB, seedNeeded, changed);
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
    u32 n = u32(active_.size());
    if (n == 0) return;
    u32 i = 0;
    for (;;) {
        while (active_[i]->rows() != 0) {
            if (++i == n) goto sorted;
        }

        --n;
        if (i == n) break;
        std::swap(active_[i], active_[n]);
    }
sorted:
    if (1 < n) LyN::CRuntime::qsort(active_.data(), n, sizeof(Island*), compareRows);
    for (u32 k = 0; k < active_.size(); k++) active_[k]->index = k;
}

void IslandManager::solve(f32 h) {
    sortIslands();

    // 0x8907D0, island after island
    for (Island* island : active_) {
        if (!desc_.skipSolve && island->rows() != 0) {
            solveIsland(*island, h, desc_);
            continue;
        }

        if (island->bodies.size() != 1 || !island->bodies[0]->keyframed())
            island->integrateVelocities(h, desc_.gravity);
        island->finish(h, desc_.deactivation, desc_.sleepDuration, desc_.sleepLinearVelocity,
                       desc_.sleepAngularVelocity);
    }

    collectSleeping();
}

void IslandManager::collectSleeping() {
    if (!desc_.deactivation) return;
    for (size_t k = active_.size(); k-- > 0;) {
        Island* island = active_[k];
        if (!island->asleep) continue;
        const u32 at = island->index;
        active_[at] = active_.back();
        active_.pop_back();
        if (at < active_.size()) active_[at]->index = at;
        island->index = u32(sleeping_.size());
        sleeping_.push_back(island);
        for (Body* b : island->bodies) slept_.push_back(b);
    }
}

void IslandManager::clearEvents() {
    slept_.clear();
    woken_.clear();
}

}  // namespace LyN::MotionLibrary
