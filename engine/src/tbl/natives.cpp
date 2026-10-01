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

}  // namespace tbl
