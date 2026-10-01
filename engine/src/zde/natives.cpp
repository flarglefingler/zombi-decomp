#include "zde/natives.h"

#include "wor/query_filters.h"
#include "zde/modifier.h"
#include "zde/world.h"

namespace zde {

namespace {
Modifier* zoneOf(zd_MDF* zde) { return obj::modifierOf<Modifier>(zde, kComponent); }
}  // namespace

i64 ZDE_OverlapBvPos(zd_MDF* zde, const core::Vec3* position) {
    const Modifier* m = zoneOf(zde);
    return m && position && m->overlapPos(*position) ? 1 : 0;
}

i64 ZDE_OverlapSnPBvBvGetAllObj(zd_MDF* zde, zd_OBJ** out, i64 max) {
    // 0x80A9F0: 0x7752E0(out, max, no point test, objects), then the filters cleared (0x63C8C0)
    const Modifier* m = zoneOf(zde);
    const size_t n = m && max > 0 ? World::overlapObjects(*m, out, size_t(max)) : 0;
    wor::queryFilters().clear();
    return i64(n);
}

i64 ZDE_OverlapSnPBvBvGetAllMdf(zd_MDF* zde, zd_MDF** out, i64 max) {
    // 0x80A7F0: 0x7752E0(out, max, no point test, modifiers), then the filters cleared (0x63C8C0)
    const Modifier* m = zoneOf(zde);
    const size_t n = m && max > 0 ? World::overlapModifiers(*m, out, size_t(max)) : 0;
    wor::queryFilters().clear();
    return i64(n);
}

void ZDE_GlobalPosGet(zd_MDF* zde, core::Vec3* out) {
    // [I] The exe reads through a null zone; nothing is written without one here
    if (const Modifier* m = zoneOf(zde); m && out) *out = m->globalPos();
}

f32 ZDE_SizeGet(zd_MDF* zde) {
    const Modifier* m = zoneOf(zde);
    return m ? m->zone().size() : 0.0f;
}

i64 ZDE_CustomBitsGet(zd_MDF* zde) {
    // (EAX only: the DLL's users read the low dword)
    const Modifier* m = zoneOf(zde);
    return m ? i64(m->customBits()) : 0;
}

void ZDE_CustomBitsSet(zd_MDF* zde, i64 set, i64 clear) {
    if (Modifier* m = zoneOf(zde)) m->customBitsSet(u32(set), u32(clear));
}

void ZDE_LayerSet(zd_MDF* zde, i64 layer) {
    if (Modifier* m = zoneOf(zde)) m->layerSet(u8(layer));
}

}  // namespace zde
