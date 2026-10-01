#pragma once

#include <memory>

#include "big/archive.h"
#include "motion/file.h"
#include "obj/modifier.h"

// The MOTION modifier (component class 0x44, .mtn; vtable 0xCA3CD8, loader 0x7C8320 through
// 0x7C8270): an object's rigid bodies, zones and ragdoll in "Physics Main World"
// (docs/formats/motion.md 3). [I] MOTION isn't simulated (docs/formats/motion.md 7): the modifier
// keeps its file, whose bone-linked bodies the queries' stand-in places at their bones (the
// zombies' body parts the cricket bat hits, physics/queries.h; docs/deviations.md T37).
namespace motion {

class Modifier final : public obj::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const File> file)
        : obj::Modifier(kComponent, fileKey, objectKey), file_(std::move(file)) {}
    // Reads the .mtn (motion/file.h). Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const big::Library& library, u32 mtnKey, u32 objectKey);
    std::unique_ptr<obj::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    const File& file() const { return *file_; }

private:
    std::shared_ptr<const File> file_;
};

}  // namespace motion
