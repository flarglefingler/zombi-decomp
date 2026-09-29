#pragma once

#include <vector>

#include "res/resource.h"

// Worlds (.wor, tag WOR_, version 3). A level is several worlds loaded together
// (_LA level art, _LD level design, _LGT lighting, _SND sound, _VFX effects, ...).
// Loader: zd_WOR_Load (0x6A35F0). Format notes: docs/formats/world.md.
namespace wor {

struct World {
    u32 key = 0;
    std::vector<u32> objectKeys;  // references the generic loader resolves (the object list)
    std::vector<res::Ref> refs;   // everything the world references, including its .mdf
    // Section 1 (views, fog, lighting settings, ...) isn't decoded yet.
};

World parse(u32 key, const res::Resource& resource);  // throws core::LoadError

}  // namespace wor
