#include "rabbids/managers/enum_mta_manager.h"

#include "rabbids/managers/characters_cycling_manager.h"

namespace rabbids {

namespace {
i32 enumValue(const reflx::View& v, const char* name) { return v.structField(name).i32Field("m_value").value_or(0); }
}  // namespace

EnumMtaManager::EnumMtaManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_MtasList"); i < n; i++) {
        const reflx::View e = values.element("m_MtasList", i);
        mtas_.push_back({enumValue(e, "m_Id"), enumValue(e, "m_DependancyId")});
    }
}

void EnumMtaManager::zd_Init() {
    // 0x102C70D0
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->mtaManagerSet(this);
}

i32 EnumMtaManager::dependancy(i32 id) const {
    // 0x102C7020
    for (const MtaId& m : mtas_)
        if (m.id == id) return m.dependancy;
    return 0;
}

}  // namespace rabbids
