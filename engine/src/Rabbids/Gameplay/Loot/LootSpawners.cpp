#include "Rabbids/Gameplay/Loot/LootSpawners.h"

#include "Rabbids/Library/Library.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// LootSpawners (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   hub_cctv.cpp                           (no class of its own)
//   ressource_spawner.cpp         (no class of its own)

namespace Rabbids {

HUB_CCTV::HUB_CCTV(const reflx::View& values) {
    // 0x102512B0 (m_area 6, the rest 0) with the reflected fields (0x10251710)
    m_mapId = values.structField("m_mapId").i32Field("m_value").value_or(0);
    m_area = values.i32Field("m_area").value_or(6);
    m_areaTitle = values.stringField("m_areaTitle").value_or("");
    m_alreadyScanned = values.boolField("m_alreadyScanned").value_or(false);
}

void HUB_CCTV::reset() {
    // 0x102516B0
    if (object) g_AIFunctionTable->OBJ_ApplyRankSet(object, 0x11);
}

void HUB_CCTV::init() {
    // 0x10251600
    Universe* u = Universe::instance();
    scanned_ = u && object && u->saves().hubScanned(object->saveKeyGet());  // 0x101BE770
}

void HUB_CCTV::start() {
    // 0x102515E0
    if (RessourcesManager* m = RessourcesManager::instance()) m->hubRegister(this);  // 0x102C4B70
}

void HUB_CCTV::update(f32) {
    // 0x10251620
    if (scanned_ && !m_alreadyScanned) return;
    const ScannerPickable* sp = object ? instanceOf<ScannerPickable>(object) : nullptr;  // 0x1001B0F0
    if (!(sp && sp->analysed()) && !m_alreadyScanned) return;  // 0x101E0570
    scanned_ = true;
    if (RessourcesManager* m = RessourcesManager::instance()) m->areaScanned(m_area);  // 0x102C5DB0
    if (Universe* u = Universe::instance()) u->saves().hubWrite(object->saveKeyGet(), scanned_);  // 0x101C0220
    m_alreadyScanned = false;
}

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
    Gear::Mat4 m;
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
    const Gear::Vec3 up{0.0f * 0.005f, 0.0f * 0.005f, 1.0f * 0.005f};
    const Gear::Vec3 at = spawned_->posGet();
    const Gear::Vec3 to{at.x + up.x, at.y + up.y, at.z + up.z};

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

}  // namespace Rabbids
