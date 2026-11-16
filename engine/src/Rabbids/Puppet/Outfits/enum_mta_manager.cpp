#include "Rabbids/Puppet/Outfits/enum_mta_manager.h"

#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"

namespace Rabbids {

namespace {
i32 enumValue(const reflx::View& v, const char* name) { return v.structField(name).i32Field("m_value").value_or(0); }
}  // namespace

EnumMtaManager::EnumMtaManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_MtasList"); i < n; i++) {
        const reflx::View e = values.element("m_MtasList", i);

        // View::structField unwraps m_Mta's sole ai::MaterialRef child. A second
        // structField("ai::MaterialRef") looks for a nested child that is absent,
        // leaving every material key zero and the head on its .vii default.
        const u32 key = e.structField("m_Mta").keyField("m_key").value_or(0);
        mtas_.push_back({enumValue(e, "m_Id"), {key, 0}, enumValue(e, "m_DependancyId")});
    }
}

MaterialRef EnumMtaManager::material(i32 id) const {
    // 0x102C7070 copies both words of m_Mta; shipped references have a key and zero companion.
    for (const MtaId& m : mtas_)
        if (m.id == id) return m.material;
    return {};
}

void EnumMtaManager::init() {
    // 0x102C70D0
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->mtaManagerSet(this);
}

i32 EnumMtaManager::dependancy(i32 id) const {
    // 0x102C7020
    for (const MtaId& m : mtas_)
        if (m.id == id) return m.dependancy;
    return 0;
}

}  // namespace Rabbids
