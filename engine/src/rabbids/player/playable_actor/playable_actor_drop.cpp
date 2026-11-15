// rabbids::PlayableActor's dropped items: an item put on the ground as its pickup (0x100DEA90,
// 0x100DECD0, 0x100DEFC0). docs/gameplay/inventory.md 7.3.
#include <bit>

#include "abi/physics.h"
#include "rabbids/class_registration.h"
#include "rabbids/gpe/pickable_object.h"
#include "rabbids/interfaces.h"
#include "rabbids/inventory/inventory.h"
#include "rabbids/matrix.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/random.h"

namespace rabbids {

zd_OBJ* PlayableActor::itemDrop(i32 type, i32 count, i32 countMax) {
    // 0x100DEA90
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    core::Vec3 along{0.0f, 0.0f, -1.0f};
    core::Vec3 from = object->zd_PosGet();  // vt+0x18
    Puppet* p = puppet();                    // +0xBC

    if (zd_MDF* dyn = p ? p->dyn() : nullptr) {  // its +0x1F8
        (void)ai.DYN_ZDMSizeGet(dyn, 0);  // (read, unused)
        ai.DYN_ZDMGlobalPosGet(dyn, 0, &from);
        const zd_OBJ* o = p ? p->object : object;
        core::Vec3 v = o->zd_SightGet();                                          // vt+0x2C
        v = turnAbout(v, std::bit_cast<f32>(0x3F490FDBu), object->zd_XAxisGet());  // 0x10301500, π/4
        const f32 r = g_zd_RandomTable.next();
        v = turnAbout(v, r * 6.2831855f, object->zd_BankingGet());  // vt+0x34
        along = {v.x * 2.0f, v.y * 2.0f, v.z * 2.0f};
    }

    return itemThrow(from, along, type, count, countMax);  // 0x100DECD0
}

zd_OBJ* PlayableActor::itemThrow(const core::Vec3& from, const core::Vec3& along, i32 type, i32 count, i32 countMax) {
    // 0x100DECD0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* model = inventory_ ? inventory_->itemTemplate(type) : nullptr;  // +0xDB0, 0x1024A530
    if (!model) return nullptr;
    (void)ai.OBJ_IsDuplicated(model);  // (asked, unused)

    // 0x100D9000: the model's PickableObject. [I] The templates' instances aren't made, their
    // values are read off the models' reflection (Inventory::templatePickable, docs/deviations.md
    // T71 (3))
    if (!inventory_->templatePickable(type, nullptr, nullptr, nullptr, nullptr)) return nullptr;
    core::Vec3 at{along.x + from.x, along.y + from.y, along.z + from.z};

    // A ray from `from` along `along` (the physics' new ray and query parameters, vt+0xF4 / +0xBC),
    // the puppet's bodies ignored (its vt+0x94(0)'s object), the mask's bits 0x2000, 0x4000 and
    // 0x40000 off (+0x10 &= 0xFFFB9FFF, the default 0x52801), world 0, one hit
    physics::Interface& physics = *g_physics_Interface;
    physics::zd_QueryParams* params = physics.zd_QueryParamsNew();
    physics::zd_Ray* ray = physics.zd_RayNew();

    ray->zd_Set(&from, &along);
    if (Puppet* p = puppet())
        if (Puppet* k = p->puppetOfKind(0)) params->zd_IgnoreObject(k->object);
    params->zd_QueryMaskSet(0x52801u & 0xFFFB9FFFu, 0);
    physics::zd_World* world = physics.zd_WorldGet(0);
    ray->zd_Commit();
    params->zd_Commit();
    physics::zd_Result* result = physics.zd_CastRayWorld(0, world, ray, 1, params);
    physics.zd_QueriesRun(0);
    core::Vec3 normal{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8
    if (result && result->zd_CountGet() != 0) {
        const physics::zd_CastHit* hit = result->zd_HitGet(0);

        // The hit's position (+0x1C), 1 cm back along the throw (0.01, 0x103199F4), and its normal
        // (+0x28)
        at = {hit->position.x - along.x * 0.01f, hit->position.y - along.y * 0.01f, hit->position.z - along.z * 0.01f};
        normal = hit->normal;
    }

    zd_OBJ* copy = ai.OBJ_DuplicatePosSet(model, &at);
    itemLay(type, normal, copy);  // 0x100DEFC0
    if (PickableObject* pick = copy ? instanceOf<PickableObject>(copy) : nullptr) {
        pick->capacitySet(count);                       // +0x434
        if (0 <= countMax) pick->capacityMaxSet(countMax);  // +0x438
        pick->dropSound();                              // vt+0xF0
    }

    ai.OBJ_ControlApplySet(copy, 1);
    ai.OBJ_ControlRenderSet(copy, 1);

    // (0x1003C1F0: the result, the ray and the parameters released)
    if (result) physics.zd_ResultRelease(result);
    physics.zd_QueryParamsRelease(params);
    physics.zd_RayRelease(ray);

    return copy;
}

zd_OBJ* PlayableActor::itemLeftover(i32 type, i32 count, i32 countMax, const core::Mat4& matrix) {
    // 0x100DEC20
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* model = inventory_ ? inventory_->itemTemplate(type) : nullptr;  // 0x1024A530
    if (!model) return nullptr;
    (void)ai.OBJ_IsDuplicated(model);

    // 0x100D9000 [I] the template's reflection (as itemThrow)
    if (!inventory_->templatePickable(type, nullptr, nullptr, nullptr, nullptr)) return nullptr;
    zd_OBJ* copy = ai.OBJ_Duplicate(model);
    copy->zd_MatrixSetM44(&matrix);  // vt+0x40
    if (PickableObject* pick = instanceOf<PickableObject>(copy)) {
        pick->capacitySet(count);
        if (0 <= countMax) pick->capacityMaxSet(countMax);
        pick->dropSound();  // vt+0xF0
    }

    ai.OBJ_ControlApplySet(copy, 1);
    ai.OBJ_ControlRenderSet(copy, 1);
    return copy;
}

void PlayableActor::itemLay(i32 type, core::Vec3 normal, zd_OBJ* copy) {
    // 0x100DEFC0: only the weapons (1..0x16)
#pragma clang fp contract(off)
    if (u32(type - 1) > 0x15 || !copy) return;
    Puppet* p = puppet();
    const core::Vec3 sight = (p ? p->object : object)->zd_SightGet();  // vt+0x2C
    if (type == 4) {
        copy->zd_XAxisBankingSet(&sight, &normal);  // vt+0x28
    } else {
        // A side at the random table's draw: −1 below 0.5 (COMISS against 0), else 1
        const f32 r = g_zd_RandomTable.next();
        const f32 s = r - 0.5f < 0.0f ? -1.0f : 1.0f;
        const core::Vec3 x{s * normal.x, s * normal.y, normal.z * s};

        copy->zd_XAxisBankingSet(&x, &sight);
    }

    // 3 cm off along the normal (0x10327018)
    const core::Vec3 lift{normal.x * 0.03f, normal.y * 0.03f, normal.z * 0.03f};
    const core::Vec3 pos = copy->zd_PosGet();
    const core::Vec3 to{lift.x + pos.x, pos.y + lift.y, pos.z + lift.z};

    copy->zd_PosSet(&to);
}

}  // namespace rabbids
