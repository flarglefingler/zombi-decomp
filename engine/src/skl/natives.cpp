#include "skl/natives.h"

#include "obj/game_object.h"
#include "skl/modifier.h"

namespace skl {

void SKL_OwnerGet(zd_MDF* m, i64 joint, core::Mat4* out) {
    const Modifier* s = obj::modifierOf<Modifier>(m, kComponent);
    *out = s ? s->bone(u32(joint)) : core::Mat4::identity();
}

void SKL_GlobalGet(zd_MDF* m, i64 joint, core::Mat4* out) {
    // The bone's owner matrix through the object's world matrix (0x7158E0 -> 0x6379F0)
    const Modifier* s = obj::modifierOf<Modifier>(m, kComponent);
    *out = s ? s->owner()->matrix * s->bone(u32(joint)) : core::Mat4::identity();
}

void SKL_OwnerSet(zd_MDF* m, i64 joint, const core::Mat4* matrix) {
    if (Modifier* s = obj::modifierOf<Modifier>(m, kComponent)) s->boneSet(u32(joint), *matrix);
}

}  // namespace skl
