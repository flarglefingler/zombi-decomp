#pragma once

#include <memory>
#include <algorithm>

#include "BigFile/Archive.h"
#include "Objects/modifier.h"

// CameraModifier (header): Modifier.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   modifier.h                         Modifier
//   natives.h                          (no class of its own)

namespace LyN::Camera {

// Camera component class 0x34 (ZOMBI.exe 0x767AA0, vtable 0xCA55A0).
class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey, u32 cameraFlags, f32 focal, f32 ratio)
        : LyN::Objects::Modifier(0x34, fileKey, objectKey), cameraFlags_(cameraFlags), focal_(focal), ratio_(ratio) {}
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 fileKey, u32 objectKey);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    u32 cameraFlags() const { return cameraFlags_; }
    f32 focal() const { return focal_; }
    f32 ratio() const { return ratio_; }

    // Type-12 EVE camera order (0x845900) writes +0xB0 directly after
    // applying the cue; it uses the same 0.05..2.8 clamp as 0x767B40.
    void focalSet(f32 value) { focal_ = std::clamp(value, 0.05f, 2.8f); }

private:
    u32 cameraFlags_ = 0;  // runtime +0xAC, copied by 0x767B40
    f32 focal_ = 0;        // runtime +0xB0, clamped by 0x767B40 / 0x4B5A30
    f32 ratio_ = 1;        // runtime +0xB4
};

}  // namespace LyN::Camera

namespace LyN::Script {
class Registry;
}

// CAM's script natives, which 0x657520 registers beside the SCR keywords: their stack wrappers
// over the viewports (Camera/View.h)
namespace LyN::Camera {

void scrRegister(LyN::Script::Registry& registry);

}  // namespace LyN::Camera

namespace LyN::Camera {}  // namespace LyN::Camera
