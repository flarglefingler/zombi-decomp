#include "tbl/natives.h"

#include "obj/game_object.h"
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
