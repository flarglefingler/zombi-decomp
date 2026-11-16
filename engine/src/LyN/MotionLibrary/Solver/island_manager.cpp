#include "MotionLibrary/Solver/island_manager.h"

#include "CRuntime/Qsort.h"
#include "MotionLibrary/body.h"
#include "MotionLibrary/Joints/constraint.h"
#include "MotionLibrary/Collision/contact_record.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Solver/solver.h"
#include "MotionLibrary/world_desc.h"

namespace LyN::MotionLibrary {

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
