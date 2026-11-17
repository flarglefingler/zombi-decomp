#pragma once

#include <vector>

#include "Resource/ResourceContainer.h"

// A table's object group (.grp, tag GRP_, version 0; loader 0x7A66B0, through the .tbl's "group"
// reference): the objects a table's shapes pick from, each with the id the shapes name it by.
// Not the prefab groups (.igr, tag GRP: Objects/Object.h). The file has no data section: every
// reference is an object (loaded with zd_OBJ_LoadCallback 0x6E9740 into the group's array, +0x0 /
// +0x4), and the reference's role is its id (the u16 at +8, kept in the ids +0x14, count +0x18).
// Casual_First_H_M_Reg.grp: ids 0 to 5 the arms (ChGen_Cas_H_M_Reg_Arms00..05.obj), 10 to 13 the
// lower bodies (LoBody00..03). docs/formats/visual.md, The first-person body.
namespace LyN::Tables {

struct Group {
    struct Object {
        u32 key = 0;  // .obj
        u16 id = 0;   // the reference's role
    };

    std::vector<Object> objects;

    // The position of the object with this id, or -1 (0x6A1130).
    int find(u32 id) const;
};

Group parseGroup(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::Tables
