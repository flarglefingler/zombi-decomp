#include "k3d/visual/natives.h"

#include "k3d/visual/visual_modifier.h"
#include "obj/game_object.h"

namespace k3d {

void VIS_DrawMaskSet(zd_MDF* m, i64 set, i64 clear) {
    if (VisualModifier* v = obj::modifierOf<VisualModifier>(m, kComponentVisual)) v->drawMaskSet(u32(set), u32(clear));
}

void VIS_InstanceColorSet(zd_MDF* m, u32 rgba) {
    if (VisualModifier* v = obj::modifierOf<VisualModifier>(m, kComponentVisual)) v->instanceColorSet(rgba);
}

void VIS_InstanceExtraSet(zd_MDF* m, f32 x, f32 y, f32 z) {
    if (VisualModifier* v = obj::modifierOf<VisualModifier>(m, kComponentVisual)) v->instanceExtraSet(x, y, z);
}

zd_MAT* VIS_MaterialGet(zd_MDF* m) {
    const VisualModifier* v = obj::modifierOf<VisualModifier>(m, kComponentVisual);
    const std::vector<u32>* mat = v ? v->materialList() : nullptr;
    return reinterpret_cast<zd_MAT*>(const_cast<std::vector<u32>*>(mat));
}

i64 MAT_SubCountGet(zd_MAT* mat) {
    // (the exe reads +0xA of whatever it's given; the DLL never passes null)
    return mat ? i64(u16(reinterpret_cast<const std::vector<u32>*>(mat)->size())) : 0;
}

}  // namespace k3d
