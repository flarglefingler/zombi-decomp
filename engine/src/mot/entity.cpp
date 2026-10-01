#include "mot/entity.h"

#include <algorithm>

#include "mot/body.h"

namespace mot {

void Entity::addBody(Body& body) {
    // 0x8E43B0
    body.proxy.entity = this;
    body.indexInEntity = u32(bodies_.size());
    body.proxy.flags = u8(localOnly_ ? body.proxy.flags | Proxy::LocalOnly : body.proxy.flags & ~Proxy::LocalOnly);
    bodies_.push_back(&body);
}

void Entity::removeBody(Body& body) {
    auto it = std::find(bodies_.begin(), bodies_.end(), &body);
    if (it == bodies_.end()) return;
    bodies_.erase(it);
    for (size_t i = 0; i < bodies_.size(); i++) bodies_[i]->indexInEntity = u32(i);
    body.proxy.entity = nullptr;
}

}  // namespace mot
