#include "zde/modifier.h"

#include "obj/game_object.h"

namespace zde {

std::unique_ptr<Modifier> Modifier::load(const big::Library& library, u32 zdeKey, u32 objectKey) {
    auto bytes = library.read(zdeKey);
    if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", zdeKey));
    return std::make_unique<Modifier>(parse(res::Resource(std::move(*bytes))), zdeKey, objectKey);
}

void Modifier::enterWorld() {
    // [I] 0x75CA50(applied): the object's run-time control flag 8 (its file's 4, 0x632250)
    if (owner()) controlApply((owner()->control & 8) != 0);
}

bool Modifier::overlapPos(core::Vec3 point) const {
    return active() && owner() && zone_.contains(owner()->matrix, point);
}

}  // namespace zde
