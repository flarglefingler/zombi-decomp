#pragma once

#include "abi/handles.h"

// A handle on an entity (8 bytes: the entity's object reference, OBJ_ObjRefGet, and the entity;
// 0x10259B20 makes it, keeping it at the entity's +0x198 / +0x19C; 0x102A6CC0 resolves it): the
// entity while its object exists, null once it's destroyed. Pafs carry their sender this way and
// the hits lists their entities. docs/gameplay/melee.md 5.2.
namespace rabbids {

class Entity;

struct zd_EntityHandle {
    zd_OBJRef* ref = nullptr;
    Entity* entity = nullptr;

    // 0x102A6CC0 (single player, no network replica): the entity when its object reference
    // resolves (SCR_ObjRefResolve), else null
    Entity* get() const;
    bool operator==(const zd_EntityHandle& o) const { return ref == o.ref && entity == o.entity; }
};

}  // namespace rabbids
