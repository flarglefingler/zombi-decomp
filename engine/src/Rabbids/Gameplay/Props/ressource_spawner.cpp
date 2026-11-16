#include "Rabbids/Gameplay/Props/ressource_spawner.h"

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Gameplay/Props/hub_cctv.h"
#include "Rabbids/Gameplay/Props/pickable_object.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Managers/ressources_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

RessourceSpawner::RessourceSpawner(const reflx::View& values) {
    m_HUB = values.keyField("m_HUB").value_or(0);
    m_WeaponAllowed = values.boolField("m_WeaponAllowed").value_or(false);
    m_Invisible = values.boolField("m_Invisible").value_or(false);
}

void RessourceSpawner::reset() {
    // 0x10238FB0
    if (object) g_AIFunctionTable->OBJ_ApplyRankSet(object, 0x10);
    flag54_ = 0;
    spawned_ = nullptr;
    count_ = 0;
    types_.clear();
}

void RessourceSpawner::init() {
    // 0x10238F10
    if (RessourcesManager* m = RessourcesManager::instance()) m->spawnerRegister(this);  // 0x102C4C20
}

bool RessourceSpawner::add(i32 type, i32 count) {
    // 0x10238CE0
    if (full()) return false;  // vt+0x64
    PlayerManager* pm = PlayerManager::instance();
    Player* gp = pm ? pm->player(0) : nullptr;
    PlayableActor* actor = gp ? gp->actor : nullptr;
    Inventory* inv = actor ? actor->inventory() : nullptr;

    if (!inv) return true;
    OBJ* model = inv->itemTemplate(type);  // 0x1024A530
    if (!model) return false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    spawned_ = ai.OBJ_Duplicate(model);  // +0x50
    core::Mat4 m;
    object->matrixGetM44(&m);   // vt+0x3C
    spawned_->matrixSetM44(&m);  // vt+0x40
    if (PickableObject* p = instanceOf<PickableObject>(spawned_)) {  // 0x100D9000
        p->offsetApply();          // 0x10169DB0
        p->capacitySet(count);     // +0x434
        p->ressourceMarkSet();     // +0x640
    }

    spawned_->controlRenderSet(!m_Invisible);  // vt+0x74
    spawned_->controlApplySet(true);          // vt+0x6C

    // 5 mm up (0x1032BBBC × (0, 0, 1))
    const core::Vec3 up{0.0f * 0.005f, 0.0f * 0.005f, 1.0f * 0.005f};
    const core::Vec3 at = spawned_->posGet();
    const core::Vec3 to{at.x + up.x, at.y + up.y, at.z + up.z};

    spawned_->posSet(&to);
    if (m_Invisible) ai.OBJ_CustomBitsSet(spawned_, 2, 0);
    count_++;  // +0x4C
    return true;
}

HUB_CCTV* RessourceSpawner::hubInstance() const {
    // 0x10238F60 -> 0x10238B50 on m_HUB's object
    if (!m_HUB) return nullptr;
    OBJ* h = g_ai_EngineInterface->levelObjectGet(m_HUB);
    return h ? instanceOf<HUB_CCTV>(h) : nullptr;
}

}  // namespace rabbids
