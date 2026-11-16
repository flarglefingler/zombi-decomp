#include "Camera/natives.h"

#include "Camera/modifier.h"
#include "Camera/View.h"
#include "Objects/GameObject.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"

namespace LyN::Camera {
namespace {

using LyN::Script::Evaluator;
using LyN::Script::NativeResult;

// 0x615560 gives a view by index without a check; the host stops the script on a bad one
bool viewExists(i32 index) { return index >= 0 && view(size_t(index)); }

}  // namespace

void scrRegister(LyN::Script::Registry& r) {
    r.add(0x1C850000, [](Evaluator& e) {  // 0x64A190: CAM_ViewFocalSet, 0.05..2.8 rad
        if (!e.environment()) return NativeResult::stop("SCR camera has no world host");
        const f32 focal = e.popFloat();
        const i32 index = i32(e.popWord());
        if (!viewExists(index)) return NativeResult::stop("SCR camera view is unresolved");
        CAM_ViewFocalSet(index, focal);

        return NativeResult{};
    });

    r.add(0x1C9A0000, [](Evaluator& e) {  // 0x64A940 -> 0x64A9A0: CAM_ViewSet
        LyN::Script::Environment* env = e.environment();
        if (!env) return NativeResult::stop("SCR camera has no world host");
        const u32 reference = e.popWord();  // 0x66E140 pops the camera MDF first
        const i32 index = i32(e.popWord());
        const auto selected = env->modifierRef(reference, e.selectedObject());

        // The camera MDF's vt+0x3C (0x767AE0) first refreshes its view block from its owner
        // (0x4B5B40); 0x4B5A30 then copies that block, the clamped focal, the ratio and flag
        // bit 0 into the target view.
        View* target = index >= 0 ? viewMutable(size_t(index)) : nullptr;
        auto* camera = selected ? dynamic_cast<Modifier*>(env->modifier(*selected)) : nullptr;
        if (!target || !camera || !camera->owner()) return NativeResult::stop("SCR camera modifier is unresolved");
        CAM_ViewMatrixSet(index, camera->owner());
        CAM_ViewFocalSet(index, camera->focal());
        target->cameraRatio = camera->ratio();
        target->cameraFlags = (target->cameraFlags & ~1u) | (camera->cameraFlags() & 1u);

        return NativeResult{};
    });

    // CAM_ViewHorizonGet (0x64A280), CAM_ViewSightGet (0x64AA40), CAM_ViewPosGet (0x64A5A0)
    for (const auto [word, get] :
         {std::pair{0x1C8D0000u, &CAM_ViewHorizonGet}, std::pair{0x1C8E0000u, &CAM_ViewSightGet},
          std::pair{0x1C920000u, &CAM_ViewPosGet}}) {
        r.add(word, [get](Evaluator& e) {
            if (!e.environment()) return NativeResult::stop("SCR camera has no world host");
            const i32 index = i32(e.popWord());
            if (!viewExists(index)) return NativeResult::stop("SCR camera view is unresolved");
            Gear::Vec3 value{};
            get(index, &value);
            e.pushVector({value.x, value.y, value.z});

            return NativeResult{};
        });
    }

    r.add(0x1C910000, [](Evaluator& e) {  // 0x649DF0 -> 0x48C7A0: CAM_View3Dto2D
        if (!e.environment()) return NativeResult::stop("SCR camera projection has no host");
        const auto position = e.popVector();
        const i32 index = i32(e.popWord());
        if (!viewExists(index)) return NativeResult::stop("SCR camera view is unresolved");
        const Gear::Vec3 world{position[0], position[1], position[2]};
        Gear::Vec3 projected{};
        CAM_View3Dto2D(index, &world, &projected);
        e.pushVector({projected.x, projected.y, projected.z});

        return NativeResult{};
    });
}

}  // namespace LyN::Camera
