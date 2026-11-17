#include "MotionLibrary/MotWorld.h"

#include <algorithm>

#include "Gear/Logging/NanTrace.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Queries/CcdPass.h"
#include "MotionLibrary/Joints/constraint.h"
#include "MotionLibrary/Collision/contact_record.h"
#include "MotionLibrary/RigidBody.h"

namespace LyN::MotionLibrary {

World::World(std::string name) : name_(std::move(name)) {}

bool World::SerialLess::operator()(const Body* a, const Body* b) const { return a->proxy.serial < b->proxy.serial; }

void World::ccdChanged(Body& body, bool flagged) {
    // 0x890EB0 cases 4 / 5: an enabled body only (proxy +0x4A bit 0 clear)
    if (!body.enabled()) return;
    if (flagged)
        ccdBodies_.insert(&body);
    else
        ccdBodies_.erase(&body);
}

void World::removeConstraint(Constraint& c) {
    // 0x891800: 0x892DB0, then (in an island) 0x88FCD0
    unlinkConstraint(c);
    if (c.island) islands_.removeConstraint(c);
    for (size_t i = 0; i < constraints_.size(); i++) {
        if (constraints_[i].get() != &c) continue;
        constraints_[i] = std::move(constraints_.back());
        constraints_.pop_back();
        return;
    }
}

World::~World() {
    for (Entity* e : entities_) e->world_ = nullptr;
}

Constraint& World::addConstraint(std::unique_ptr<Constraint> c) {
    Constraint& joint = *c;
    constraints_.push_back(std::move(c));
    linkConstraint(joint);
    if (joinsIslands(joint)) islands_.addConstraint(joint);

    return joint;
}

void World::constraintAdded(Constraint& c) { islands_.addConstraint(c); }

void World::constraintRemoved(Constraint& c) {
    if (c.island) islands_.removeConstraint(c);
}

void World::addEntity(Entity& entity) {
    // 0x890DA0
    if (entity.world_ == this) return;
    entity.world_ = this;
    entities_.push_back(&entity);
    for (Body* b : entity.bodies()) {
        if (!b->enabled()) continue;
        if (islands_.addBody(*b, false)) {
            broadphase_.add(*b);
            if (b->ccd()) ccdBodies_.insert(b);  // 0x892AE0
        }
    }

    // Its joints into the islands
    for (const auto& c : entity.constraints())
        if (joinsIslands(*c)) islands_.addConstraint(*c);
}

void World::removeEntity(Entity& entity) {
    auto it = std::find(entities_.begin(), entities_.end(), &entity);
    if (it == entities_.end()) return;

    // 0x893050 then 0x88F220: the joints of its enabled bodies (those to other entities taken out
    // of the world's list, 0x892CC0; those with a disabled body freed) and its own, the ones in an
    // island first (0x891970), those out of their islands; the ones to other entities freed
    std::vector<Constraint*> joints;
    std::vector<std::unique_ptr<Constraint>> foreign;
    for (Body* b : entity.bodies()) {
        for (size_t k = 0; k < b->constraints.size(); k++) {
            Constraint* c = b->constraints[k];
            if (!c->bodyB || !c->bodyB->entity() || c->bodyA->entity() == c->bodyB->entity()) continue;
            for (size_t i = 0; i < constraints_.size(); i++) {
                if (constraints_[i].get() != c) continue;
                foreign.push_back(std::move(constraints_[i]));
                constraints_.erase(constraints_.begin() + i);
                break;
            }

            unlinkConstraint(*c);
            k = size_t(-1);
            if (c->bodyA->enabled() && c->bodyB->enabled()) joints.push_back(c);
        }
    }

    for (const auto& c : entity.constraints())
        if (c->bodyA->enabled() && (!c->bodyB || c->bodyB->enabled())) joints.push_back(c.get());

    // 0x891970: the joints in an island first, in place. p walks up over the ones in an island, q
    // down over the ones in none; where both stop, p < q, the two swap and the walk goes on; the
    // result is p, the count in an island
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
    for (Body* b : entity.bodies()) {
        if (!b->enabled()) continue;
        std::vector<std::unique_ptr<ContactRecord>> records = narrowphase_.removeBody(*b);
        release(records);
        broadphase_.remove(*b);
        ccdBodies_.erase(b);  // 0x8934B0
    }

    entities_.erase(std::find(entities_.begin(), entities_.end(), &entity));
    entity.world_ = nullptr;
}

void World::release(std::vector<std::unique_ptr<ContactRecord>>& records) {
    for (std::unique_ptr<ContactRecord>& r : records) {
        for (Body* b : {r->bodyA, r->bodyB}) {
            auto it = std::find(b->records.begin(), b->records.end(), r.get());
            if (it != b->records.end()) b->records.erase(it);
        }
    }

    records.clear();
}

void World::collide() {
    // 0x891610
    state_ = 1;
    broadphase_.update();
    std::vector<std::unique_ptr<ContactRecord>> dropped = narrowphase_.drop(broadphase_.removed());
    std::vector<ContactRecord*> list;
    for (auto& r : dropped) list.push_back(r.get());
    islands_.split(list);
    release(dropped);
    narrowphase_.run(broadphase_.pairs());
    stepCounter_++;
    broadphase_.step = stepCounter_;
    narrowphase_.step = stepCounter_;
    state_ = 2;
}

void World::solve(f32 h) {
    // 0x891B50: [I] no callback constraints nor actions (docs/deviations.md T54); the CCD pass
    // (0x90E300, 0x90F150) casts the flagged bodies and adds its constraints before the islands
    // take the new contacts, and takes them out (0x90E700) after the solve
    state_ = 3;
    CcdPass ccd(*this, h);
    ccd.run();
    islands_.addContacts(narrowphase_.newRecords());
    for (ContactRecord* r : islands_.revalidate()) broadphase_.append({r->bodyA, r->bodyB, r->serialA, r->serialB});
    islands_.solve(h);
    ccd.removeConstraints();
    state_ = 0;
}

void World::step(f32 h) {
    // 0x877990; the module's callback with the bodies put to sleep and woken (0x8831F0) has no
    // registrant traced
    collide();
    solve(h);
    islands_.clearEvents();
    if (Gear::nanTraceOn())
        for (Entity* e : entities_)
            for (Body* b : e->bodies()) {
                const Transform& t = b->transform();
                const f32 v[12] = {t.x.x, t.x.y, t.x.z, t.y.x, t.y.y, t.y.z, t.z.x, t.z.y, t.z.z, t.t.x, t.t.y, t.t.z};
                if (!Gear::allFinite(v, 12)) Gear::nanTraceReport(e->name().c_str(), v, 12);
            }
}

void World::dropContacts(Body& body) {
    // 0x8910B0: the body's records as lost pairs: dropped (the awake ones), their islands split
    std::vector<PairEntry> entries;
    for (ContactRecord* r : body.records) entries.push_back({r->bodyA, r->bodyB, r->serialA, r->serialB});
    if (entries.empty()) return;
    std::vector<std::unique_ptr<ContactRecord>> dropped = narrowphase_.drop(entries);
    std::vector<ContactRecord*> list;
    for (auto& r : dropped) list.push_back(r.get());
    islands_.split(list);
    release(dropped);
}

void World::bodyChanged(Body& body) {
    if (body.world() != this) return;
    if (body.proxy.movable()) {
        if (body.sleepState() != 2) return;
        wakeBody(body);
    } else {
        if (body.proxy.movedStep == stepCounter_) return;
        body.proxy.movedStep = stepCounter_;
    }

    dropContacts(body);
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
        for (Constraint* c : joints) {
            if (!c->bodyA->enabled() || !c->bodyB->enabled() || !c->bodyA->keyframed()) continue;
            if (c->bodyB->proxy.movable() && !c->bodyB->keyframed()) continue;
            if (c->index != -1) islands_.removeConstraint(*c);
        }
    } else {
        // 0x891AA0: its mass properties, then its joints back into the islands
        body.keyframedMassProperties();
        for (Constraint* c : joints)
            if (c->bodyA->enabled() && c->bodyB->enabled() && c->index == -1) islands_.addConstraint(*c);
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

        for (Constraint* c : joints) {
            Body* other = c->bodyA == &body ? c->bodyB : c->bodyA;
            if (!other || !other->enabled()) continue;
            if (c->bodyA->keyframed() && !(c->bodyB && c->bodyB->proxy.movable() && !c->bodyB->keyframed())) continue;
            islands_.addConstraint(*c);
        }

        return;
    }

    // 0x891220: its joints to another entity's enabled bodies out of their islands
    wakeBody(body);
    for (Constraint* c : joints) {
        Body* other = c->bodyA == &body ? c->bodyB : c->bodyA;
        if (!other || !other->enabled() || c->bodyA->entity() == c->bodyB->entity()) continue;
        if (c->island) islands_.removeConstraint(*c);
    }

    broadphase_.remove(body);
    ccdBodies_.erase(&body);  // 0x8934B0
    if (body.island) islands_.removeBody(body);
    std::vector<std::unique_ptr<ContactRecord>> records = narrowphase_.removeBody(body);
    release(records);
}

}  // namespace LyN::MotionLibrary
