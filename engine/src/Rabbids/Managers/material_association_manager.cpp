#include "Rabbids/Managers/material_association_manager.h"

#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"

namespace Rabbids {

MaterialAssociationManager::MaterialAssociationManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_AssocList"); i < n; ++i) {
        const reflx::View row = values.element("m_AssocList", i);
        associations_.push_back({row.structField("m_HumanMtaId").i32Field("m_value").value_or(0),
                                 row.structField("m_ZombieMtaId").i32Field("m_value").value_or(0)});
    }
}

void MaterialAssociationManager::init() {
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->materialAssociationsSet(this);
}

i32 MaterialAssociationManager::zombieMaterial(i32 humanMaterial) const {
    for (const Association& row : associations_)
        if (row.human == humanMaterial) return row.zombie;
    return humanMaterial;
}

}  // namespace Rabbids
