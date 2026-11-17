#include "Camera/CameraModifier.h"

#include "Camera/View.h"
#include "Objects/GameObject.h"
#include "Objects/modifier_header.h"
#include "Resource/ResourceContainer.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"

// The camera component (a .cam resource, class 0x34) and the CAM script natives: see CameraModifier.h.
//   Modifier::load  reads the .cam resource: its flags, field of view and ratio
//   scrRegister     registers the CAM natives (0x657520) over the viewports of Camera/View.h
// Was: modifier.h / modifier.cpp (the camera component), natives.h / natives.cpp (the CAM_* natives).
// Folded together in wave 5 (docs/after-finishing/target-structure.csv); each part keeps its own comments,
// addresses and markers.

namespace LyN::Camera {

namespace {

// The .cam resource (0x6ECC80: the modifier header, then the camera's own fields)
constexpr size_t kCameraResourceSize = 34;    // the whole data block after the tag, in bytes
constexpr size_t kModifierHeaderSize = 14;    // the modifier header 0x6ECC80 reads
constexpr size_t kCameraTailPaddingSize = 4;  // the padding after the ratio

// The camera flags' bit 0, which CAM_ViewSet copies into the view (0x4B5A30)
constexpr u32 kCameraFlagBit0 = 1u;

// The CAM natives' script words (0x657520 registers them beside the SCR keywords)
constexpr u32 kNativeViewFocalSet = 0x1C850000;    // 0x64A190: CAM_ViewFocalSet
constexpr u32 kNativeViewSet = 0x1C9A0000;         // 0x64A940 -> 0x64A9A0: CAM_ViewSet
constexpr u32 kNativeViewHorizonGet = 0x1C8D0000;  // 0x64A280: CAM_ViewHorizonGet
constexpr u32 kNativeViewSightGet = 0x1C8E0000;    // 0x64AA40: CAM_ViewSightGet
constexpr u32 kNativeViewPosGet = 0x1C920000;      // 0x64A5A0: CAM_ViewPosGet
constexpr u32 kNativeView3Dto2D = 0x1C910000;      // 0x649DF0 -> 0x48C7A0: CAM_View3Dto2D

using LyN::Script::Evaluator;
using LyN::Script::NativeResult;

// 0x615560 gives a view by index without a check; the host stops the script on a bad one
bool viewExists(i32 index) { return index >= 0 && view(size_t(index)); }

}  // namespace

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 fileKey, u32 objectKey) {
    auto bytes = library.read(fileKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: camera not in the archives", fileKey));

    const LyN::Resource::Resource file(std::move(*bytes));
    file.expectTag("CAM");
    const LyN::Objects::ModifierHeader header = LyN::Objects::readModifierHeader(file);
    if (file.version() != 0 || header.type != kType || file.data().size() != kCameraResourceSize)
        throw Gear::LoadError("unsupported camera component");

    LyN::Resource::Reader reader(file.data());
    reader.skip(kModifierHeaderSize);  // 0x6ECC80: modifier header
    reader.readU32();                  // +0xA8: 0 in all 36 shipped .cam resources
    const u32 flags = reader.readU32();
    const f32 focal = reader.readF32();
    const f32 ratio = reader.readF32();

    reader.skip(kCameraTailPaddingSize);  // tail padding
    return std::make_unique<Modifier>(fileKey, objectKey, flags, focal, ratio);
}

void scrRegister(LyN::Script::Registry& registry) {
    registry.add(kNativeViewFocalSet, [](Evaluator& evaluator) {  // 0x64A190: CAM_ViewFocalSet, 0.05..2.8 rad
        if (!evaluator.environment()) return NativeResult::stop("SCR camera has no world host");
        const f32 focal = evaluator.popFloat();
        const i32 index = i32(evaluator.popWord());
        if (!viewExists(index)) return NativeResult::stop("SCR camera view is unresolved");
        CAM_ViewFocalSet(index, focal);

        return NativeResult{};
    });

    registry.add(kNativeViewSet, [](Evaluator& evaluator) {  // 0x64A940 -> 0x64A9A0: CAM_ViewSet
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR camera has no world host");
        const u32 reference = evaluator.popWord();  // 0x66E140 pops the camera MDF first
        const i32 index = i32(evaluator.popWord());
        const auto selected = environment->modifierRef(reference, evaluator.selectedObject());

        // The camera MDF's vt+0x3C (0x767AE0) first refreshes its view block from its owner
        // (0x4B5B40); 0x4B5A30 then copies that block, the clamped focal, the ratio and flag
        // bit 0 into the target view.
        View* target = index >= 0 ? viewMutable(size_t(index)) : nullptr;
        auto* camera = selected ? dynamic_cast<Modifier*>(environment->modifier(*selected)) : nullptr;
        if (!target || !camera || !camera->owner()) return NativeResult::stop("SCR camera modifier is unresolved");
        CAM_ViewMatrixSet(index, camera->owner());
        CAM_ViewFocalSet(index, camera->focal());
        target->cameraRatio = camera->ratio();
        target->cameraFlags = (target->cameraFlags & ~kCameraFlagBit0) | (camera->cameraFlags() & kCameraFlagBit0);

        return NativeResult{};
    });

    // CAM_ViewHorizonGet (0x64A280), CAM_ViewSightGet (0x64AA40), CAM_ViewPosGet (0x64A5A0)
    for (const auto [word, get] :
         {std::pair{kNativeViewHorizonGet, &CAM_ViewHorizonGet}, std::pair{kNativeViewSightGet, &CAM_ViewSightGet},
          std::pair{kNativeViewPosGet, &CAM_ViewPosGet}}) {
        registry.add(word, [get](Evaluator& evaluator) {
            if (!evaluator.environment()) return NativeResult::stop("SCR camera has no world host");
            const i32 index = i32(evaluator.popWord());
            if (!viewExists(index)) return NativeResult::stop("SCR camera view is unresolved");
            Gear::Vec3 value{};
            get(index, &value);
            evaluator.pushVector({value.x, value.y, value.z});

            return NativeResult{};
        });
    }

    registry.add(kNativeView3Dto2D, [](Evaluator& evaluator) {  // 0x649DF0 -> 0x48C7A0: CAM_View3Dto2D
        if (!evaluator.environment()) return NativeResult::stop("SCR camera projection has no host");
        const auto position = evaluator.popVector();
        const i32 index = i32(evaluator.popWord());
        if (!viewExists(index)) return NativeResult::stop("SCR camera view is unresolved");
        const Gear::Vec3 world{position[0], position[1], position[2]};
        Gear::Vec3 projected{};
        CAM_View3Dto2D(index, &world, &projected);
        evaluator.pushVector({projected.x, projected.y, projected.z});

        return NativeResult{};
    });
}

}  // namespace LyN::Camera
