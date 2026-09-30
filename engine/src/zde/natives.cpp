#include "zde/natives.h"

#include "zde/modifier.h"

namespace zde {

i64 ZDE_OverlapBvPos(zd_MDF* zde, const core::Vec3* position) {
    const Modifier* m = obj::modifierOf<Modifier>(zde, kComponent);
    return m && position && m->overlapPos(*position) ? 1 : 0;
}

}  // namespace zde
