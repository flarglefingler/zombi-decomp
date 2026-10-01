#include "mot/world.h"

#include <algorithm>

#include "mot/body.h"
#include "mot/contact_record.h"
#include "mot/entity.h"

namespace mot {

World::World(std::string name) : name_(std::move(name)) {}

World::~World() {
    for (Entity* e : entities_) e->world_ = nullptr;
}

void World::addEntity(Entity& entity) {
    // 0x890DA0
    if (entity.world_ == this) return;
    entity.world_ = this;
    entities_.push_back(&entity);
    for (Body* b : entity.bodies()) {
        if (!b->enabled()) continue;
        if (islands_.addBody(*b, false)) broadphase_.add(*b);
    }
}

void World::removeEntity(Entity& entity) {
    auto it = std::find(entities_.begin(), entities_.end(), &entity);
    if (it == entities_.end()) return;
    islands_.removeBodies(entity.bodies());
    for (Body* b : entity.bodies()) {
        if (!b->enabled()) continue;
        std::vector<std::unique_ptr<ContactRecord>> records = narrowphase_.removeBody(*b);
        release(records);
        broadphase_.remove(*b);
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
    // 0x891B50: [I] no callback constraints, actions nor CCD yet (docs/deviations.md)
    state_ = 3;
    islands_.addContacts(narrowphase_.newRecords());
    for (ContactRecord* r : islands_.revalidate()) broadphase_.append({r->bodyA, r->bodyB, r->serialA, r->serialB});
    islands_.solve(h);
    state_ = 0;
}

void World::step(f32 h) {
    // 0x877990; the module's callback with the bodies put to sleep and woken (0x8831F0) has no
    // registrant traced
    collide();
    solve(h);
    islands_.clearEvents();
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
    // [I] the joints' islands (0x88FCD0 / 0x88F1C0) and the move-to actions (0x90DA30) come with
    // package 3
    if (!on) body.keyframedMassProperties();
    if (body.enabled()) islands_.keyframedChanged(body, on);
}

void World::bodyEnabled(Body& body, bool on) {
    if (body.world() != this) return;
    if (on) {
        // 0x891300 [I] its joints come with package 3
        broadphase_.add(body);
        islands_.addBody(body, false);
        if (body.enabled() && body.island) {
            islands_.updateBody(body);
            body.activate();
        }
        return;
    }
    // 0x891220
    wakeBody(body);
    broadphase_.remove(body);
    if (body.island) islands_.removeBody(body);
    std::vector<std::unique_ptr<ContactRecord>> records = narrowphase_.removeBody(body);
    release(records);
}

}  // namespace mot
