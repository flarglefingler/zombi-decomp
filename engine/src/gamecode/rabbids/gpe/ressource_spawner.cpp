#include "rabbids/gpe/ressource_spawner.h"

#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
constexpr u32 kHubCctv = 0xA121FC52;  // rabbids::HUB_CCTV
}  // namespace

RessourceSpawner::RessourceSpawner(const reflx::View& values) {
    hubKey_ = values.keyField("m_HUB").value_or(0);
    weaponAllowed_ = values.boolField("m_WeaponAllowed").value_or(false);
    invisible_ = values.boolField("m_Invisible").value_or(false);
}

void RessourceSpawner::zd_Reset() {
    // 0x10238FB0
    if (object) g_AIFunctionTable->OBJ_ApplyRankSet(object, 0x10);
    flag54_ = 0;
}

bool RessourceSpawner::hub() const {
    // 0x10238F60 -> 0x10238B50 on m_HUB's object
    if (!hubKey_) return false;
    zd_OBJ* h = g_ai_EngineInterface->zd_LevelObjectGet(hubKey_);
    if (!h) return false;
    for (i64 i = 0;; i++) {
        zd_MDF* m = g_AIFunctionTable->OBJ_MDFGet(h, 0x45, i);
        if (!m) return false;
        const char* name = g_ai_EngineInterface->zd_ModelClassNameGet(m);
        if (name && reflx::hashName(name) == kHubCctv) return true;
    }
}

}  // namespace rabbids
