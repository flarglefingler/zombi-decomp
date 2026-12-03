#include "Rabbids/Gameplay/Loot/LootSpawners.h"

#include "Rabbids/Coop/CoopLink.h"

#include "Rabbids/Library/Library.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// Loot spawners (source): rabbids::HUB_CCTV (hash 0xA121FC52, registration 0x10251710, constructor 0x102512B0) and
// rabbids::RessourceSpawner (hash 0x6E9229B8, registration 0x10239030), in that order.
// Built with -ffp-contract=off (merged, the hub's unflagged part compiled equal).
// Was: hub_cctv.cpp (HUB_CCTV) and ressource_spawner.cpp (RessourceSpawner). Specified in docs/gameplay/loot.md (8).

namespace Rabbids {

namespace {

// The apply ranks the two classes' resets give their objects (OBJ_ApplyRankSet)
constexpr i64 kHubApplyRank = 0x11;      // HUB_CCTV::reset (0x102516B0)
constexpr i64 kSpawnerApplyRank = 0x10;  // RessourceSpawner::reset (0x10238FB0)

// The spawned copy's custom bit when m_Invisible (OBJ_CustomBitsSet(copy, bit, 0), 0x10238CE0)
constexpr i64 kInvisibleCustomBit = 2;

constexpr f32 kSpawnLift = 0.005f;  // 5 mm up (0x1032BBBC), along (0, 0, 1)

}  // namespace

HUB_CCTV::HUB_CCTV(const reflx::View& values) {
    // 0x102512B0 (m_area 6, the rest 0) with the reflected fields (0x10251710)
    m_mapId = values.structField("m_mapId").i32Field("m_value").value_or(0);
    m_area = values.i32Field("m_area").value_or(kDefaultArea);
    m_areaTitle = values.stringField("m_areaTitle").value_or("");
    m_alreadyScanned = values.boolField("m_alreadyScanned").value_or(false);
}

void HUB_CCTV::reset() {
    // 0x102516B0
    if (object) g_AIFunctionTable->OBJ_ApplyRankSet(object, kHubApplyRank);
}

void HUB_CCTV::init() {
    // 0x10251600
    Universe* universe = Universe::instance();
    scanned_ = universe && object && universe->saves().hubScanned(object->saveKeyGet());  // 0x101BE770
}

void HUB_CCTV::start() {
    // 0x102515E0
    if (RessourcesManager* resourcesManager = RessourcesManager::instance())
        resourcesManager->hubRegister(this);  // 0x102C4B70
}

void HUB_CCTV::update(f32) {
    // 0x10251620
    if (scanned_ && !m_alreadyScanned) return;

    const ScannerPickable* pickable = object ? instanceOf<ScannerPickable>(object) : nullptr;  // 0x1001B0F0
    if (!(pickable && pickable->analysed()) && !m_alreadyScanned) return;  // 0x101E0570

    scanned_ = true;
    if (RessourcesManager* resourcesManager = RessourcesManager::instance())
        resourcesManager->areaScanned(m_area);  // 0x102C5DB0
    if (Universe* universe = Universe::instance())
        universe->saves().hubWrite(object->saveKeyGet(), scanned_);  // 0x101C0220
    m_alreadyScanned = false;
}

RessourceSpawner::RessourceSpawner(const reflx::View& values) {
    m_HUB = values.keyField("m_HUB").value_or(0);
    m_WeaponAllowed = values.boolField("m_WeaponAllowed").value_or(false);
    m_Invisible = values.boolField("m_Invisible").value_or(false);
}

void RessourceSpawner::reset() {
    // 0x10238FB0
    if (object) g_AIFunctionTable->OBJ_ApplyRankSet(object, kSpawnerApplyRank);
    flag54_ = 0;
    spawned_ = nullptr;
    count_ = 0;
    types_.clear();
}

void RessourceSpawner::init() {
    // 0x10238F10
    if (RessourcesManager* resourcesManager = RessourcesManager::instance())
        resourcesManager->spawnerRegister(this);  // 0x102C4C20
}

bool RessourceSpawner::add(i32 type, i32 count) {
    // 0x10238CE0
    if (full()) return false;  // vt+0x64

    PlayerManager* playerManager = PlayerManager::instance();
    Player* gamePlayer = playerManager ? playerManager->player(0) : nullptr;
    PlayableActor* actor = gamePlayer ? gamePlayer->actor : nullptr;
    Inventory* inventory = actor ? actor->inventory() : nullptr;

    if (!inventory) return true;

    OBJ* templateObject = inventory->itemTemplate(type);  // 0x1024A530
    if (!templateObject) return false;

    const ai::AIFunctionTable& functionTable = *g_AIFunctionTable;
    spawned_ = functionTable.OBJ_Duplicate(templateObject);  // +0x50
    Gear::Mat4 spawnerMatrix;
    object->matrixGetM44(&spawnerMatrix);    // vt+0x3C
    spawned_->matrixSetM44(&spawnerMatrix);  // vt+0x40
    if (PickableObject* pickable = instanceOf<PickableObject>(spawned_)) {  // 0x100D9000
        pickable->offsetApply();       // 0x10169DB0
        pickable->capacitySet(count);  // +0x434
        pickable->ressourceMarkSet();  // +0x640
    }

    spawned_->controlRenderSet(!m_Invisible);  // vt+0x74
    spawned_->controlApplySet(true);           // vt+0x6C

    // 5 mm up (0x1032BBBC × (0, 0, 1))
    const Gear::Vec3 up{0.0f * kSpawnLift, 0.0f * kSpawnLift, 1.0f * kSpawnLift};
    const Gear::Vec3 at = spawned_->posGet();
    const Gear::Vec3 to{at.x + up.x, at.y + up.y, at.z + up.z};

    spawned_->posSet(&to);
    if (m_Invisible) functionTable.OBJ_CustomBitsSet(spawned_, kInvisibleCustomBit, 0);
    CoopLink::pickupMade(spawned_, type, count, -1, m_Invisible);  // ours (co-op): the host's, made on the guests too
    count_++;  // +0x4C
    return true;
}

HUB_CCTV* RessourceSpawner::hubInstance() const {
    // 0x10238F60 -> 0x10238B50 on m_HUB's object
    if (!m_HUB) return nullptr;

    OBJ* hubObject = g_ai_EngineInterface->levelObjectGet(m_HUB);
    return hubObject ? instanceOf<HUB_CCTV>(hubObject) : nullptr;
}

}  // namespace Rabbids
