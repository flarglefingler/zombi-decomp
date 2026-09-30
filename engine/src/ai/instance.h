#pragma once

#include <memory>
#include <optional>
#include <string>

#include "ai/reflection.h"
#include "big/archive.h"

// An object's gamecode instance: its .ai component (class 69) names the reflected class and
// references the instance's values (.reflx, reference role 0). The game creates the class and
// fills it from the .reflx over the class defaults (docs/formats/reflection.md).
namespace ai {

struct Component {
    std::string className;  // e.g. "rabbids::PlayableActor"
    u32 reflxKey = 0;
};

// The .ai file: the modifier header, a u32, then the class name (u32 length + bytes).
// Throws core::LoadError.
Component readComponent(const big::Library& library, u32 aiKey);

// The first .ai component of an object whose class is `className` (any class if empty), with
// its values; nullopt if the object has none. Throws core::LoadError on unreadable files.
std::optional<Component> findComponent(const big::Library& library, u32 objectKey, std::string_view className = {});

// findComponent, loaded: the instance over its class defaults. Throws core::LoadError if the
// object has no such component.
std::unique_ptr<Reflected> loadInstance(const big::Library& library, u32 objectKey, std::string_view className = {});

}  // namespace ai
