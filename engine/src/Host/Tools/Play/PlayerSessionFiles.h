#pragma once

#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Logging/Fatal.h"
#include "Objects/GameObject.h"

namespace Host::Tools {

// The small lookups the session's files share.

// One archive entry's bytes, or a load error naming its key
inline std::vector<u8> readFile(const LyN::BigFile::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    return std::move(*bytes);
}

// The key of a named archive entry, or a load error naming it
inline u32 requireKey(const LyN::BigFile::Library& library, const char* name) {
    const u32 key = library.keyByName(name);
    if (!key) throw Gear::LoadError(Gear::format("no %s in the archives", name));
    return key;
}

inline const LyN::Objects::GameObject* gameObject(OBJ* o) { return o ? LyN::Objects::GameObject::from(o) : nullptr; }

}  // namespace Host::Tools
