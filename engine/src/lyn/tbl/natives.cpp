#include "tbl/natives.h"

#include "mth/matrix.h"
#include "obj/game_object.h"
#include "skl/modifier.h"
#include "tbl/modifier.h"

namespace tbl {

void TBL_SetShape(zd_MDF* table, i64 shape) {
    // 0x69EC70(shape + 1): 0 is none
    if (Modifier* t = obj::modifierOf<Modifier>(table, kComponent)) t->shapeSet(shape + 1 == 0 ? -1 : i32(shape));
}

i64 TBL_NumShapesGet(zd_MDF* table) {
    const Modifier* t = obj::modifierOf<Modifier>(table, kComponent);
    return t ? i64(u16(t->shapeCount())) : 0;  // the .shp's u16
}

zd_OBJ* TBL_ObjGetById(zd_MDF* table, i64 channel, i64 id) {
    const Modifier* t = obj::modifierOf<Modifier>(table, kComponent);
    return t ? t->linkObject(u32(channel), u32(id)) : nullptr;
}

zd_OBJ* TBL_DuplicateShapeObj(zd_MDF* table, i64 channel, i64 id, core::Mat4* bind) {
    // 0x739D00
    const Modifier* t = obj::modifierOf<Modifier>(table, kComponent);
    obj::GameObject* shape = t ? t->linkObject(u32(channel), u32(id)) : nullptr;  // 0x6A0D50
    if (!shape) return nullptr;
    obj::GameObject* copy = shape->duplicate();  // 0x633320(1, 0, 1), 0x632560
    if (!copy) return nullptr;
    if (skl::Modifier* s = t->zd_TableSkeleton()) {
        const int bone = s->skeleton().find(u32(channel));  // 0x635660
        if (bone >= 0) {
            const core::Mat4& b = s->skeleton().bind()[size_t(bone)];
            if (bind) *bind = b;  // 0x476350

            // 0x4B0A90 (the inverse, the .skn's own +0x38 made the same way), 0xB64820, 0x4E41F0
            const core::Mat4 m = mth::mul(s->skeleton().invBind()[size_t(bone)], copy->matrix);
            copy->zd_MatrixSetM44(&m);  // 0x62F880(.., 1, 1)
        }
    }

    return copy;
}

i64 TBL_NumShapeObjsGet(zd_MDF* table) {
    const Modifier* t = obj::modifierOf<Modifier>(table, kComponent);
    return t ? i64(t->shapeObjects().size()) : 0;
}

i64 TBL_ShapeObjsGet(zd_MDF* table, zd_OBJ** out, i64 count) {
    // the array zeroed, then filled up to `count`; how many were written
    for (i64 i = 0; i < count; i++) out[i] = nullptr;
    const Modifier* t = obj::modifierOf<Modifier>(table, kComponent);
    if (!t) return 0;
    i64 n = 0;
    for (obj::GameObject* o : t->shapeObjects()) {
        if (n >= count) break;
        out[n++] = o;
    }

    return n;
}

i64 TBL_LinkCreate(zd_MDF* table, i64 channel, zd_OBJ* object) {
    Modifier* t = obj::modifierOf<Modifier>(table, kComponent);
    return t && object ? i64(t->linkCreate(u32(channel), *obj::GameObject::from(object))) : -1;
}

void TBL_LinkDestroy(zd_MDF* table, i64 link) {
    if (Modifier* t = obj::modifierOf<Modifier>(table, kComponent)) t->linkDestroy(u32(link));
}

i64 TBL_LinkExists(zd_MDF* table, i64 link) {
    const Modifier* t = obj::modifierOf<Modifier>(table, kComponent);
    return t && t->linkExists(u32(link)) ? 1 : 0;
}

void TBL_LinkOffsetSet(zd_MDF* table, i64 link, const core::Mat4* offset) {
    if (Modifier* t = obj::modifierOf<Modifier>(table, kComponent); t && offset) t->linkOffsetSet(u32(link), *offset);
}

}  // namespace tbl
