#include "k3d/visual/natives.h"

#include "k3d/visual/visual_modifier.h"
#include "obj/game_object.h"
#include "scr/environment.h"
#include "scr/evaluator.h"
#include "scr/registry.h"

namespace k3d {

u32 VIS_DrawMaskGet(zd_MDF* m) {
    // 0x7DA590 reads the instance's +0x18 unchecked
    const VisualModifier* v = obj::modifierOf<VisualModifier>(m, kComponentVisual);
    return v ? v->drawMask() : 0;
}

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

void zd_VisScrRegister(scr::Registry& r) {
    r.add(0x000D0003, [](scr::Evaluator& e) {  // 0x7DB960: VIS_MaterialGet
        scr::Environment* env = e.environment();
        if (!env) return scr::NativeResult::stop("SCR visual has no world host");
        const u32 handle = e.takeModifier();
        obj::Modifier* selected = env->modifier(handle);
        if (handle && !selected) return scr::NativeResult::stop("SCR visual material is unresolved");

        // the .mat's pointer on PC: a token here, for STR_MaterialSet (T108)
        e.pushWord(selected && VIS_MaterialGet(selected->handle()) ? env->materialToken(handle) : 0);
        return scr::NativeResult{};
    });

    r.add(0x00290003, [](scr::Evaluator& e) {  // 0x7DB0A0 -> 0x7DB1E0: VIS_InstanceColorSet
        scr::Environment* env = e.environment();
        if (!env) return scr::NativeResult::stop("SCR visual has no world host");
        const u32 rgba = e.popWord();
        const u32 handle = e.takeModifier();
        obj::Modifier* selected = env->modifier(handle);

        if (handle && !selected) return scr::NativeResult::stop("SCR visual modifier is unresolved");

        // a null modifier passes; 0x7DB1E0 forwards to the instance colour's setter
        VIS_InstanceColorSet(selected ? selected->handle() : nullptr, rgba);
        return scr::NativeResult{};
    });
}

}  // namespace k3d
