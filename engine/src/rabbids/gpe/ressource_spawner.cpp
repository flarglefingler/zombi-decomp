#include "rabbids/gpe/ressource_spawner.h"

#include "rabbids/class_registration.h"
#include "rabbids/gpe/hub_cctv.h"
#include "rabbids/gpe/pickable_object.h"
#include "rabbids/interfaces.h"
#include "rabbids/inventory/inventory.h"
#include "rabbids/managers/ressources_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

RessourceSpawner::RessourceSpawner(const reflx::View& values) {
    hubKey_ = values.keyField("m_HUB").value_or(0);
    weaponAllowed_ = values.boolField("m_WeaponAllowed").value_or(false);
    invisible_ = values.boolField("m_Invisible").value_or(false);
}

void RessourceSpawner::zd_Reset() {
    // 0x10238FB0
    if (object) g_AIFunctionTable->OBJ_ApplyRankSet(object, 0x10);
    flag54_ = 0;
    spawned_ = nullptr;
    count_ = 0;
    types_.clear();
}

void RessourceSpawner::zd_Init() {
    // 0x10238F10
    if (RessourcesManager* m = RessourcesManager::instance()) m->spawnerRegister(this);  // 0x102C4C20
}

bool RessourceSpawner::add(i32 type, i32 count) {
    // 0x10238CE0
    if (full()) return false;  // vt+0x64
    PlayerManager* pm = PlayerManager::instance();
    zd_Player* gp = pm ? pm->player(0) : nullptr;
    PlayableActor* actor = gp ? gp->actor : nullptr;
    Inventory* inv = actor ? actor->inventory() : nullptr;

    if (!inv) return true;
    zd_OBJ* model = inv->itemTemplate(type);  // 0x1024A530
    if (!model) return false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    spawned_ = ai.OBJ_Duplicate(model);  // +0x50
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);   // vt+0x3C
    spawned_->zd_MatrixSetM44(&m);  // vt+0x40
    if (PickableObject* p = instanceOf<PickableObject>(spawned_)) {  // 0x100D9000
        p->offsetApply();          // 0x10169DB0
        p->capacitySet(count);     // +0x434
        p->ressourceMarkSet();     // +0x640
    }

    spawned_->zd_ControlRenderSet(!invisible_);  // vt+0x74
    spawned_->zd_ControlApplySet(true);          // vt+0x6C

    // 5 mm up (0x1032BBBC × (0, 0, 1))
    const core::Vec3 up{0.0f * 0.005f, 0.0f * 0.005f, 1.0f * 0.005f};
    const core::Vec3 at = spawned_->zd_PosGet();
    const core::Vec3 to{at.x + up.x, at.y + up.y, at.z + up.z};

    spawned_->zd_PosSet(&to);
    if (invisible_) ai.OBJ_CustomBitsSet(spawned_, 2, 0);
    count_++;  // +0x4C
    return true;
}

HUB_CCTV* RessourceSpawner::hubInstance() const {
    // 0x10238F60 -> 0x10238B50 on m_HUB's object
    if (!hubKey_) return nullptr;
    zd_OBJ* h = g_ai_EngineInterface->zd_LevelObjectGet(hubKey_);
    return h ? instanceOf<HUB_CCTV>(h) : nullptr;
}

}  // namespace rabbids
