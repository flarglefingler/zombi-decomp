#pragma once

#include <algorithm>
#include <memory>

#include "BigFile/Archive.h"
#include "Camera/View.h"
#include "Objects/ObjectModifier.h"

// The camera component of the world's objects and the CAM script natives.
//   Modifier   the camera component (class 0x34, .cam resource): the camera flags, the field of view and the ratio a
//              CAM_ViewSet copies into a viewport
//   scrRegister  the CAM natives (CAM_ViewFocalSet, CAM_ViewSet, CAM_ViewHorizonGet, CAM_ViewSightGet,
//              CAM_ViewPosGet, CAM_View3Dto2D): their stack wrappers over the viewports (Camera/View.h)
// Was: modifier.h / modifier.cpp (the camera component), natives.h / natives.cpp (the CAM_* natives).
// Specified by docs/engine.md (the Camera module) and docs/recon.md (the CAM natives).
// Folded together in wave 5 (docs/after-finishing/target-structure.csv); each part keeps its own comments,
// addresses and markers.

namespace LyN::Camera {

class Modifier;

}  // namespace LyN::Camera

namespace LyN::Script {

class Registry;

}  // namespace LyN::Script

namespace LyN::Camera {

// Camera component class 0x34 (ZOMBI.exe 0x767AA0, vtable 0xCA55A0).
class Modifier final : public LyN::Objects::Modifier {
public:
    static constexpr u32 kType = 0x34;  // the component class

    Modifier(u32 fileKey, u32 objectKey, u32 cameraFlags, f32 focal, f32 ratio)
        : LyN::Objects::Modifier(kType, fileKey, objectKey), cameraFlags_(cameraFlags), focal_(focal), ratio_(ratio) {}
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 fileKey, u32 objectKey);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    u32 cameraFlags() const { return cameraFlags_; }
    f32 focal() const { return focal_; }
    f32 ratio() const { return ratio_; }

    // Type-12 EVE camera order (0x845900) writes +0xB0 directly after
    // applying the cue; it uses the same 0.05..2.8 clamp as 0x767B40.
    void focalSet(f32 value) { focal_ = std::clamp(value, kFocalMin, kFocalMax); }

private:
    u32 cameraFlags_ = 0;  // runtime +0xAC, copied by 0x767B40
    f32 focal_ = 0;        // runtime +0xB0, clamped by 0x767B40 / 0x4B5A30
    f32 ratio_ = 1;        // runtime +0xB4
};

// CAM's script natives, which 0x657520 registers beside the SCR keywords: their stack wrappers
// over the viewports (Camera/View.h)
void scrRegister(LyN::Script::Registry& registry);

}  // namespace LyN::Camera
