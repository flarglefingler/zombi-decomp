#include "zde/modifier.h"

#include "obj/game_object.h"
#include "zde/world.h"

namespace zde {

std::unique_ptr<Modifier> Modifier::load(const big::Library& library, u32 zdeKey, u32 objectKey) {
    auto bytes = library.read(zdeKey);
    if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", zdeKey));
    return std::make_unique<Modifier>(parse(res::Resource(std::move(*bytes))), zdeKey, objectKey);
}

Modifier::~Modifier() { World::remove(this); }

void Modifier::enterWorld() {
    // [I] 0x75CA50(applies): the object's run-time control flag 0x400 (above)
    if (owner()) controlApply((owner()->control & obj::GameObject::kControlApplied) != 0);
    World::add(this);
}

void Modifier::zd_ApplyChanged(bool applies, bool flag) {
    // 0x75CA50
    if (!owner()) return;
    if (flag && !(owner()->control & obj::GameObject::kControlApplied)) return;
    if (!flag && (owner()->flags & 0x10000)) return;
    controlApply(applies);
}

bool Modifier::overlapPos(core::Vec3 point) const {
    return active() && owner() && zone_.contains(owner()->matrix, point);
}

}  // namespace zde
