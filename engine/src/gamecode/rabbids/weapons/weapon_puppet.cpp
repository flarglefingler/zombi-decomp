#include "rabbids/weapons/weapon_puppet.h"

#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

namespace {
constexpr i64 kVisual = 3, kSkeleton = 6, kTable = 7, kDyn = 0x15;
}

Weapon_Puppet::Weapon_Puppet(const reflx::View& values) {
    // 0x1005C650 (the other effects' and the parts' fields aren't read); the shells' flags +0x374
    // and +0x380 set, their links −1
    Tuning t(values, kClassName);
    attachType_ = t.i("m_Weapon_AttachType");
    haveLastShootAnimation_ = t.b("m_HaveLastShootAnimation");
    ejectRight_ = t.key("VFX_Ejection_Right_Shotgun");
    ejectLeft_ = t.key("VFX_Ejection_Left_Shotgun");
}

void Weapon_Puppet::zd_Init() {
    // 0x1005F1C0 -> 0x10275DC0, the Puppet's init: the recorded sounds' state (+0x1E0..+0x1EC −1),
    // the action kit, the table (+0x200), the generic-action map (vt+0x144: none), the tree
    // (vt+0x114), the node current, the action stopped (vt+0x12C); (vt+0x188 with a weapon: none);
    // the sound helper (0x10039B30) and its untracked lists; the DYN (+0x1F8: none)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    recordedItem_ = recordedInstance_ = -1;
    table_ = ai.OBJ_MDFGet(object, kTable, 0);
    // (0x1005F1C0's own: action 0 on the node, ACT_NodeActionSet with the flags +0x104, 0 here)
    actions_.init(object, nullptr, 0);
    sounds_.init(object);
    dyn_ = ai.OBJ_MDFGet(object, kDyn, 0);
    visual_ = ai.OBJ_MDFGet(object, kVisual, 0);    // +0x354
    skeleton_ = ai.OBJ_MDFGet(object, kSkeleton, 0);  // +0x1FC
    // (The slave puppet and the alternate visual: [I] not mirrored.) Its actor a weapon of type
    // 0xF, and a copy: the shells made
    const auto* w = dynamic_cast<const Weapon_Entity*>(entity());
    if (w && w->weaponType() == 0xF && ai.OBJ_IsDuplicated(object) != 0) cartridges(2);
}

void Weapon_Puppet::zd_Update(f32 dt) {
    // 0x10271390 (+0x2A8, the kit merge's request: never set on a weapon's puppet)
    groundTimerUpdate(dt);         // vt+0x160
    actions_.request(dt, object);  // vt+0x78 -> vt+0x134 (0x10273880)
}

}  // namespace rabbids
