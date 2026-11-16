// rabbids::BunnyActor's push of its neighbours (0x100953D0): a zombie in a push reaction's window
// (its puppet's list-5005 signal, BunnyPuppet::signals) pushes the zombies its body runs into, so a
// shove knocks the zombie behind into a stagger too. docs/gameplay/melee.md 5.4.

#include <cmath>

#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Weapons/DamageInfo.h"

#pragma clang fp contract(off)

namespace rabbids {

namespace {
constexpr i64 kZde = 0x13, kSoftColZone = 11;
constexpr i64 kMaxZones = 0x10;
}  // namespace

void BunnyActor::pushNeighbours(i32 id) {
    // 0x100953D0: the puppet's soft collision zone (vt+0xA4 -> vt+0xE0 -> +4)
    BaseEnemy_Puppet* p = body();
    MDF* zone = p ? p->softColGet()->zone() : nullptr;
    if (!zone) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const core::Vec3 v = velocity();  // vt+0x70: the puppet's velocity (vt+0xB0)
    const core::Vec3 at = p->object->posGet();

    // The zones of class 0x13 and ID 11 (the other bodies' soft collision zones) the zone overlaps
    ai.SCR_AddFilter(0x10001, kZde, 0, 0, 0);
    ai.SCR_AddFilter(0x90001, kSoftColZone, 0, 0, 0);
    MDF* zones[kMaxZones];
    const i64 n = ai.ZDE_OverlapSnPBvBvGetAllMdf(zone, zones, kMaxZones);
    for (i64 i = 0; i < n; i++) {
        // A zombie's (custom bit 4) living body's (not bit 8, the death's) zone, its object not
        // pushed yet in this window
        const u32 bits = u32(ai.ZDE_CustomBitsGet(zones[i]));
        OBJ* other = ai.MDF_OwnerGet(zones[i]);
        if ((bits & 8) != 0 || (bits & 4) == 0 || !other) continue;
        bool done = false;
        for (OBJRef* r : pushed_)
            if (ai.SCR_ObjRefResolve(r) == other) {
                done = true;
                break;
            }
        if (done) continue;

        // The direction to it; front when the velocity along it is above 0.9 (m/s)
        const core::Vec3 o = other->posGet();
        const f32 dx = o.x - at.x, dy = o.y - at.y, dz = o.z - at.z;
        const f32 inv = 1.0f / std::sqrt((dy * dy + dx * dx) + dz * dz);
        const core::Vec3 dir{inv * dx, inv * dy, inv * dz};
        const bool front = 0.9f < (v.y * dir.y + v.x * dir.x) + v.z * dir.z;

        pushed_.push_back(ai.OBJ_ObjRefGet(other));  // (0x10006150)

        // 0x10010780: to its rank-0 modifier, 0x8002 in the id-1 part going at it, else 0x8004;
        // damage 1, no impulse, from this zombie, at its body's position, weapon type 9, one empty
        // record (0x1001D380(0))
        const u32 type = (id == 1 && front) ? 0x8002 : 0x8004;
        pafMessageSend(ai.OBJ_MdfByRankGet(other, 0), type, dir, 1.0f, 0.0f, this, at, 9, 0, 0, DamageInfoBodyPart{},
                       nullptr);
    }
}

}  // namespace rabbids
