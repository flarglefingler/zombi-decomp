#pragma once

#include <memory>

#include "BigFile/Archive.h"
#include "Dynamics/Dyn.h"
#include "Objects/modifier.h"

// The DYN modifier (component class 21, .dyn): the object's character controller. Its apply in
// the object pass is the DYN's apply pass (0x74DA20 -> 0x7BEC80), against the world's collision
// objects; the world's old-transform pass keeps the owner's transform for the next one. The
// gamecode drives it through the DYN_* natives (Dynamics/DynamicsNatives.h). A ground contact on a COB whose
// modifier has flag 0x20000 makes the COB's object the owner's father (a lift carries the
// character, docs/formats/physics.md 2.4).
namespace LyN::Dynamics {

constexpr u32 kComponent = 21;

class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(Dyn dyn, u32 fileKey, u32 objectKey)
        : LyN::Objects::Modifier(kComponent, fileKey, objectKey), dyn(std::move(dyn)) {}

    // Loads the .dyn. Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 dynKey, u32 objectKey);

    void apply(f32 dt) override;
    void frameEnd() override;
    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    Dyn dyn;
};

}  // namespace LyN::Dynamics
