#pragma once

#include <exception>
#include <utility>

#include "BigFile/Archive.h"
#include "Objects/ObjectModifier.h"
#include "Resource/ResourceContainer.h"

// The modifier-ID reader that two parts of the world's object store share: the object reader (Objects.cpp, which
// gives each component its ID as it reads it) and the world modifiers' loader (ObjectsModifiers.cpp). The ID is the
// number a component's own header carries (the ID that worldModifierById looks a world's own modifier up by,
// 0x6CC350).
// Was: an anonymous-namespace helper of the old Objects source; wave 5.6 split that source into five parts and
// made the helper `inline` here, so each part still compiles it in place (the compiled code is the same).
// Docs: docs/formats/world.md (the objects' modifiers).
namespace LyN::World {

// The ID in a component file's modifier header; -1 when it has none that can be read.
inline i32 modifierId(const LyN::BigFile::Library& library, u32 key) {
    try {
        auto bytes = library.read(key);
        return bytes ? LyN::Objects::readModifierHeader(LyN::Resource::Resource(std::move(*bytes))).id : -1;
    } catch (const std::exception&) {
        return -1;
    }
}

}  // namespace LyN::World
