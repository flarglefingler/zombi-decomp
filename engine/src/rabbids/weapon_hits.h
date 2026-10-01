#pragma once

#include <vector>

#include "core/math.h"
#include "rabbids/entity_handle.h"
#include "rabbids/paf.h"

// What a weapon's hit tests find (docs/gameplay/melee.md 4.4): the hits list the behaviours and
// the weapon controller hand to a shot (the behaviours' +0xC, 0x28-byte entries), and the weapon's
// paf records made from it (+0x580, 0x50-byte entries, 0x100508F0). Their classes aren't
// reflected: zd_ names.
namespace rabbids {

class Entity;

// An environment hit (0x20 bytes, 0x10050700 -> 0x1005A450, a hit's +0x1C list): the surface's
// material, where, the normal, 1
struct zd_HitEnvironment {
    u8 material = 0;      // +0
    core::Vec3 position;  // +4
    core::Vec3 normal;    // +0x10
    i32 f1C = 0;          // +0x1C
};

// A hit (0x28 bytes, 0x1004EF00): the entity hit (its handle, 0x1025C750; the null handle for the
// environment), its body parts (0x10050600) and the environment's records
struct zd_WeaponHit {
    zd_EntityHandle entity;                      // +0
    std::vector<zd_PafBodyPart> parts;           // +8: +0xC the array, +0x10 the count
    std::vector<zd_HitEnvironment> environment;  // +0x18: +0x1C the array, +0x20 the count
};
using zd_WeaponHits = std::vector<zd_WeaponHit>;

// A paf record (0x50 bytes, 0x1004ED10): the entity (resolved; none for the environment), the
// body part, where (the body part's position, 0x1025C0A0, or the environment's), how far from the
// weapon's object, and the environment's normal and material
struct zd_WeaponPafRecord {
    Entity* entity = nullptr;  // +0
    zd_PafBodyPart part;       // +8
    core::Vec3 position;       // +0x2C
    f32 distance = 0;          // +0x38
    core::Vec3 normal;         // +0x3C
    u32 material = 0;          // +4 (an environment's)
};

}  // namespace rabbids
