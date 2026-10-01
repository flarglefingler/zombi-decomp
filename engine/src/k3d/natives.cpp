#include "k3d/natives.h"

#include "k3d/visual_modifier.h"
#include "obj/game_object.h"

namespace k3d {

void VIS_DrawMaskSet(zd_MDF* m, i64 set, i64 clear) {
    if (VisualModifier* v = obj::modifierOf<VisualModifier>(m, kComponentVisual)) v->drawMaskSet(u32(set), u32(clear));
}

}  // namespace k3d
