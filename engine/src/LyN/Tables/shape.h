#pragma once

#include <string>
#include <vector>

#include "Gear/Math/Math.h"
#include "Resource/ResourceContainer.h"

// A table's shapes (.shp, tag SHP_; loader 0x73BCA0 -> 0x73BB40, through the .tbl's "shape"
// reference): the outfits a character can wear. Each shape is a list of entries, each an object of
// the table's group (Tables/group.h) linked to a bone of its skeleton with an offset; setting a shape
// (TBL_SetShape) makes a copy of each entry's object, linked to its bone (Tables/TableModifier.h). The
// first-person survivor's Casual_First_H_M_Reg_Test.shp has 24 shapes of two entries each (the
// arms on Spine2, the lower body on Hips). docs/formats/visual.md, The first-person body.
namespace LyN::Tables {

struct Shape {
    struct Entry {
        u32 channel = 0xFF;    // m_channel: the bone's name hash
        u32 id = 0;            // m_id: the link's id, which TBL_ObjGetById finds it by
        u32 object = ~0u;      // the group object's id (-1: none)
        Gear::Mat4 offset;     // m_offset: the object's matrix in the bone's (rows X, Y, Z, T)
    };

    std::string name;          // char[0x40], skipped by the loader
    std::vector<Entry> entries;
};

struct ShapeTable {
    u32 version = 0;           // the file's (9 in every shipped one)
    u16 flags = 0;             // m_flags, bit 0 cleared
    std::vector<Shape> shapes;
};

ShapeTable parseShapeTable(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::Tables
