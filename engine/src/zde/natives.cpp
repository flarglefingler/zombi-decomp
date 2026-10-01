#include "zde/natives.h"

#include "wor/query_filters.h"
#include "zde/modifier.h"
#include "zde/world.h"

namespace zde {

i64 ZDE_OverlapBvPos(zd_MDF* zde, const core::Vec3* position) {
    const Modifier* m = obj::modifierOf<Modifier>(zde, kComponent);
    return m && position && m->overlapPos(*position) ? 1 : 0;
}

i64 ZDE_OverlapSnPBvBvGetAllObj(zd_MDF* zde, zd_OBJ** out, i64 max) {
    // 0x80A9F0: 0x7752E0(out, max, no point test, objects), then the filters cleared (0x63C8C0)
    const Modifier* m = obj::modifierOf<Modifier>(zde, kComponent);
    const size_t n = m && max > 0 ? World::overlapObjects(*m, out, size_t(max)) : 0;
    wor::queryFilters().clear();
    return i64(n);
}

}  // namespace zde
