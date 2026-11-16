#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "BigFile/Archive.h"

// An object's gamecode instance: its .ai component (class 69) names the reflected class and
// references the instance's values (.reflx, reference role 0). The game creates the class and
// fills it from the .reflx over the class defaults (docs/formats/reflection.md).
namespace LyN::AiNative {

struct Component {
    std::string className;  // e.g. "rabbids::PlayableActor"
    u32 reflxKey = 0;
    u32 headerFlags = 0;    // the modifier header's flags (bit 0: applied from the load, 0x63EBC0)
};

// The .ai file: the modifier header, a u32, then the class name (u32 length + bytes).
// Throws core::LoadError.
Component readComponent(const LyN::BigFile::Library& library, u32 aiKey);

// The first .ai component of an object whose class is `className` (any class if empty); nullopt
// if the object has none. Throws core::LoadError on unreadable files.
std::optional<Component> findComponent(const LyN::BigFile::Library& library, u32 objectKey,
                                       std::string_view className = {});

}  // namespace LyN::AiNative
