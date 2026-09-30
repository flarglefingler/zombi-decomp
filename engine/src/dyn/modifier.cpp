#include "dyn/modifier.h"

#include "core/log.h"
#include "obj/game_object.h"
#include "wor/objects.h"

namespace dyn {

std::unique_ptr<Modifier> Modifier::load(const big::Library& library, u32 dynKey, u32 objectKey) {
    auto bytes = library.read(dynKey);
    if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", dynKey));
    return std::make_unique<Modifier>(Dyn::load(res::Resource(std::move(*bytes))), dynKey, objectKey);
}

void Modifier::apply(f32 dt) {
    // 0x74DA20 -> DYN::BasicApply (0x7BEC80), on the owner's matrix
    obj::GameObject& o = *owner();
    dyn.apply(dt, o.matrix, o.world().collision());
}

void Modifier::frameEnd() { dyn.frameEnd(owner()->matrix); }

}  // namespace dyn
