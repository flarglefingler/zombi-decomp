#pragma once

#include <map>

#include "abi/navigation.h"

// Pilot::GlobalNavLinksManager (0x5C bytes, constructor 0x41BD30; the exe's singleton DAT_00DF8314):
// the navlinks the .nav files and the gamecode add, by id, with their state (a u32: bit 0 enabled,
// the high 16 bits the gamecode's, 0xB9AEB0 / 0xB9D600). [I] What a link is to Pilot (its two
// sides located on the navmeshes, 0xB9A5F0 → NavMeshManager vt+0x7C, and the triangles it joins)
// isn't reproduced: the links are kept as their descriptors and the A* doesn't search them yet
// (docs/deviations.md).
namespace pilot {

class GlobalNavLinksManager {
public:
    struct Link {
        navigation::zd_LinkDescriptor desc;
        u32 state = 0;  // +0x20
    };

    // NavMeshManager vt+0x7C: false when the id is held ("Link [0x%016llX] already registered")
    bool add(const navigation::zd_LinkDescriptor& desc);
    // NavMeshManager vt+0x84
    bool remove(u64 id) { return links_.erase(id) != 0; }
    Link* find(u64 id);
    const std::map<u64, Link>& links() const { return links_; }

private:
    std::map<u64, Link> links_;
};

}  // namespace pilot
