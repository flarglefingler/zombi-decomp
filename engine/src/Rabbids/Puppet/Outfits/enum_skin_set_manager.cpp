#include "Rabbids/Puppet/Outfits/enum_skin_set_manager.h"

#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"

namespace Rabbids {

namespace {
i32 enumValue(const reflx::View& v, const char* name) { return v.structField(name).i32Field("m_value").value_or(0); }
}  // namespace

EnumSkinSetManager::EnumSkinSetManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_SkinSetList"); i < n; i++) {
        const reflx::View e = values.element("m_SkinSetList", i);
        sets_.push_back({enumValue(e, "m_SetId"), enumValue(e, "m_HeadId"), enumValue(e, "m_UpBodyId"),
                         enumValue(e, "m_LowBodyId")});
    }
}

void EnumSkinSetManager::init() {
    // 0x102C8040
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->skinSetManagerSet(this);
}

const EnumSkinSetManager::SkinSet* EnumSkinSetManager::find(i32 id) const {
    // 0x102C84E0
    for (const SkinSet& s : sets_)
        if (s.id == id) return &s;
    return nullptr;
}

}  // namespace Rabbids
