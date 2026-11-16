#pragma once

#include "Pilot/nav_index.h"

// A navlink's Pilot id, the low word of it: the CRC-32 of a 78-byte key (0x406370 fills it,
// 0x406530 sorts its points and 0x406440 writes it through the byte writer, vtable 0xD23F18;
// the caller 0x44C880 / 0x40EB20). The high word is the two meshes' indices.
namespace LyN::Pilot {

class NavMesh;

struct NavLinkKey {
    const NavMesh* mesh[2];  // the sides' meshes: vt+0x18 (the actor id) and vt+0x24 (+0x118)
    Vec4 point[4];           // side 0's first point, side 1's first, side 0's second, side 1's second
    u32 typeLo = 0, typeHi = 0;
    u32 kind = 0;            // a point link (0) uses the first two points, a segment link (1) all four
    bool oneWay = false;
    u8 layer = 0;
};

u32 navLinkHash(const NavLinkKey& key);

}  // namespace LyN::Pilot
