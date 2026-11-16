#include "MotionLibrary/Solver/island.h"

#include "CRuntime/Libm.h"
#include "MotionLibrary/body.h"
#include "MotionLibrary/Joints/constraint.h"
#include "MotionLibrary/Collision/contact_record.h"
#include "MotionLibrary/RigidBody.h"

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

}  // namespace LyN::MotionLibrary
