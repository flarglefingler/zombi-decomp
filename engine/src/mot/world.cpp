#include "mot/world.h"

#include <algorithm>

#include "mot/body.h"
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
}

void World::removeEntity(Entity& entity) {
    auto it = std::find(entities_.begin(), entities_.end(), &entity);
    if (it == entities_.end()) return;
    entities_.erase(it);
    entity.world_ = nullptr;
}

void World::step(f32 h) {
    // 0x877990: collide (0x891610), solve (0x891B50)
    (void)h;
    stepCounter_++;
}

void World::bodyChanged(Body& body) { (void)body; }

void World::wakeBody(Body& body) { (void)body; }

void World::bodyEnabled(Body& body, bool on) {
    (void)body;
    (void)on;
}

}  // namespace mot
