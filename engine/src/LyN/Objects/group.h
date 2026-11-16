#pragma once

#include <string>
#include <vector>

#include "Resource/ResourceContainer.h"

// Prefab groups (.igr, tag GRP): an object carries one as component class 4. The group lists
// member objects that no world lists; the game loads them with the object loader, in world
// space (GRP loader 0x7E0D40, members through zd_OBJ_LoadCallback 0x6E9740). Members can be
// groups themselves. Format notes: docs/formats/world.md.
namespace LyN::Objects {

struct Group {
    u32 flags = 0;
    struct Member {
        u32 key = 0;   // .obj
        u32 flag = 0;
    };

    std::vector<Member> members;
    std::string name;            // char[0x40]
    u32 prefabRevision = 0;      // po_New->mu32_Prefab_Revision (version 2)
};

Group parseGroup(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::Objects
