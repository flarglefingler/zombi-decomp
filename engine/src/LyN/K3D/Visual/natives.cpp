#include "K3D/Visual/natives.h"

#include "K3D/Visual/visual_modifier.h"
#include "Objects/GameObject.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"

namespace LyN::K3D {

u32 VIS_DrawMaskGet(MDF* m) {
    // 0x7DA590 reads the instance's +0x18 unchecked
    const VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual);
    return v ? v->drawMask() : 0;
}

void VIS_DrawMaskSet(MDF* m, i64 set, i64 clear) {
    if (VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual))
        v->drawMaskSet(u32(set), u32(clear));
}

void VIS_InstanceColorSet(MDF* m, u32 rgba) {
    if (VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual)) v->instanceColorSet(rgba);
}

void VIS_InstanceExtraSet(MDF* m, f32 x, f32 y, f32 z) {
    if (VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual)) v->instanceExtraSet(x, y, z);
}

MAT* VIS_MaterialGet(MDF* m) {
    const VisualModifier* v = LyN::Objects::modifierOf<VisualModifier>(m, kComponentVisual);
    const std::vector<u32>* mat = v ? v->materialList() : nullptr;
    return reinterpret_cast<MAT*>(const_cast<std::vector<u32>*>(mat));
}

i64 MAT_SubCountGet(MAT* mat) {
    // (the exe reads +0xA of whatever it's given; the DLL never passes null)
    return mat ? i64(u16(reinterpret_cast<const std::vector<u32>*>(mat)->size())) : 0;
}

void visScrRegister(LyN::Script::Registry& r) {
    r.add(0x000D0003, [](LyN::Script::Evaluator& e) {  // 0x7DB960: VIS_MaterialGet
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR visual has no world host");
        const u32 handle = e.takeModifier();
        LyN::Objects::Modifier* selected = env->modifier(handle);
        if (handle && !selected) return LyN::Script::NativeResult::stop("SCR visual material is unresolved");

        // the .mat's pointer on PC: a token here, for STR_MaterialSet (T108)
        e.pushWord(selected && VIS_MaterialGet(selected->handle()) ? env->materialToken(handle) : 0);
        return LyN::Script::NativeResult{};
    });

    r.add(0x00290003, [](LyN::Script::Evaluator& e) {  // 0x7DB0A0 -> 0x7DB1E0: VIS_InstanceColorSet
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR visual has no world host");
        const u32 rgba = e.popWord();
        const u32 handle = e.takeModifier();
        LyN::Objects::Modifier* selected = env->modifier(handle);

        if (handle && !selected) return LyN::Script::NativeResult::stop("SCR visual modifier is unresolved");

        // a null modifier passes; 0x7DB1E0 forwards to the instance colour's setter
        VIS_InstanceColorSet(selected ? selected->handle() : nullptr, rgba);
        return LyN::Script::NativeResult{};
    });
}

}  // namespace LyN::K3D
