#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "Rabbids/Entity/entity_handle.h"
#include "Rabbids/Weapons/DamageInfo.h"

// What a weapon's hit tests find (docs/gameplay/melee.md 4.4): the hits list the behaviours and
// the weapon controller hand to a shot (the behaviours' +0xC, 0x28-byte entries), and the weapon's
// paf records made from it (+0x580, 0x50-byte entries, 0x100508F0). Their classes aren't
// reflected: the names are ours.
namespace rabbids {

class Entity;

// An environment hit (0x20 bytes, 0x10050700 -> 0x1005A450, a hit's +0x1C list): the surface's
// material (0xFF for a bullet's miss), where, the normal, and its order: how many objects a
// bullet's ray met before it (0x100576E0; 1 for a miss and for the melee hits)
struct HitEnvironment {
    u8 material = 0;      // +0
    Gear::Vec3 position;  // +4
    Gear::Vec3 normal;    // +0x10
    i32 order = 0;        // +0x1C
};

// A hit (0x28 bytes, 0x1004EF00): the entity hit (its handle, 0x1025C750; the null handle for the
// environment), its body parts (0x10050600) and the environment's records
struct WeaponHit {
    EntityHandle entity;                      // +0
    std::vector<DamageInfoBodyPart> parts;           // +8: +0xC the array, +0x10 the count
    std::vector<HitEnvironment> environment;  // +0x18: +0x1C the array, +0x20 the count
};

using WeaponHits = std::vector<WeaponHit>;

// 0x1001AF10, else 0x10140E70's +0xBC: the entity a hit's object is, or whose puppet it is
// (weapon_entity_press_hits.cpp)
Entity* hitEntity(OBJ* object);

// A paf record (0x50 bytes, 0x1004ED10): the entity (resolved; none for the environment), the
// material (an environment's, its byte sign-extended: −1 for a bullet's miss; a body part's), the
// body part, where (the body part's position plus its offset, 0x1025C0A0, or the environment's),
// how far from the weapon's object, the normal, the order (+0x48: the environment's +0x1C, the
// body part's +0x20: how many objects a bullet's ray met before it) and, for a body part, its
// entity's object's reference (+0x4C, the object's vt+0x14), which a bullet's impact needs
struct WeaponPafRecord {
    Entity* entity = nullptr;  // +0
    DamageInfoBodyPart part;       // +8
    Gear::Vec3 position;       // +0x2C
    f32 distance = 0;          // +0x38
    Gear::Vec3 normal;         // +0x3C
    u32 material = 0;          // +4
    i32 order = 0;             // +0x48
    OBJRef* objectRef = nullptr;  // +0x4C
};

}  // namespace rabbids
