#pragma once

#include <exception>
#include <utility>

#include "BigFile/Archive.h"
#include "Objects/ObjectModifier.h"
#include "Resource/ResourceContainer.h"

// The modifier-ID reader that two parts of the world's object source share (the object reader, in
// Objects.cpp, and the world modifiers' loader, in ObjectsModifiers.cpp). Split out of the old Objects source
// in wave 5.6; it was an anonymous-namespace helper there, and is `inline` here so each part still compiles it
// in place.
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
