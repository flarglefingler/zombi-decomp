#pragma once

#include <memory>

#include "AiNative/AiNativeModifier.h"
#include "BigFile/Archive.h"

namespace LyN::World {
class Objects;
}

// The AI universe: the one AI modifier of the whole session, on no object (the exe's ai::Manager
// +0x24, 0x61E020 at the boot's config processing, 0x6005A0): the class "<AI_LibrariesList>::
// Universe" ("rabbids::Universe") with default.cfg's AI_UniverseData (rabbids_Universe.ai,
// 0x5AD000C9) as its values ("Universe script model is invalid." without one, 0x45B830). Its load
// (0x61E650) makes the instance through the class registrator, then the modifier's vt+0x1C (the
// instance's vt+0x10) and vt+0xCC ([I] its vt+0x14, the gamecode's init); the world's frame applies
// it first in the object pass (0x601010 -> 0x61DDA0, wor::Objects::setUniverse).
// docs/gameplay/flow/campaign.md 1.
namespace LyN::AiNative {

class Universe {
public:
    // default.cfg read by name (it isn't referenced by key: Sound/SLib/System/SLibSystem.cpp does the same). Throws
    // core::LoadError without default.cfg's AI keys, the .ai, or the gamecode's class.
    Universe(const LyN::BigFile::Library& library, const LyN::World::Objects& world);

    Modifier& modifier() { return *modifier_; }

    // vt+0x1C then vt+0xCC (0x61E650)
    void init();

private:
    std::unique_ptr<Modifier> modifier_;
};

}  // namespace LyN::AiNative
