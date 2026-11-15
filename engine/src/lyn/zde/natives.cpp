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

namespace {
// 0x75D090 / 0x75D240 / 0x75D150 read the shape (0x603E10): a sphere (shape 0) gives its centre and
// (its radius, 0, 0) for the min and max, a box (1..3) its centre, min and max (from the centre),
// no shape (0xFF) zeros
void shapeRead(zd_MDF* zde, int what, core::Vec3* out) {
    const Modifier* m = obj::modifierOf<Modifier>(zde, kComponent);
    if (!m || !out) return;
    const Zone& z = m->zone();
    if (z.shape == 0xFF) {
        *out = {};
    } else if (z.shape == 0) {
        *out = what == 0 ? z.center : core::Vec3{z.radius, 0.0f, 0.0f};
    } else if (z.shape < 4) {
        *out = what == 0 ? z.center : what == 1 ? z.min : z.max;
    }
}
}  // namespace

void ZDE_LocalPosGet(zd_MDF* zde, core::Vec3* out) {
    // 1839, 0x80A300: the centre (0x75D090). [I] Its call of the modifier's vt+0x64 after isn't traced
    shapeRead(zde, 0, out);
}

void ZDE_GetMin(zd_MDF* zde, core::Vec3* out) { shapeRead(zde, 1, out); }  // 1834, 0x809DC0 -> 0x75D240
void ZDE_GetMax(zd_MDF* zde, core::Vec3* out) { shapeRead(zde, 2, out); }  // 1833, 0x809C80 -> 0x75D150

i64 ZDE_OverlapSnPBvBvGetAllObj(zd_MDF* zde, zd_OBJ** out, i64 max) {
    // 0x80A9F0: 0x7752E0(out, max, no point test, objects), then the filters cleared (0x63C8C0)
    const Modifier* m = zoneOf(zde);
    const size_t n = m && max > 0 ? World::overlapObjects(*m, out, size_t(max)) : 0;
    wor::queryFilters().clear();

    return i64(n);
}

i64 ZDE_OverlapSnPBvPosGetAllObj(zd_MDF* zde, zd_OBJ** out, i64 max) {
    // 0x80ABF0: 0x7752E0(out, max, the point test, objects), then the filters cleared (0x63C8C0)
    const Modifier* m = zoneOf(zde);
    const size_t n = m && max > 0 ? World::overlapObjectsAt(*m, out, size_t(max)) : 0;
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

i64 ZDE_TypeGet(zd_MDF* zde) {
    const Modifier* m = zoneOf(zde);
    return m ? i64(m->zone().shape) : 0;
}

void ZDE_SizeSet(zd_MDF* zde, const core::Vec3* size) {
    if (Modifier* m = zoneOf(zde); m && size) m->sizeSet(*size);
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
