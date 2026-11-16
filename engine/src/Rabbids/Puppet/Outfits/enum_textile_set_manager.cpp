#include "Rabbids/Puppet/Outfits/enum_textile_set_manager.h"

#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"

namespace Rabbids {

namespace {
i32 enumValue(const reflx::View& v, const char* name) { return v.structField(name).i32Field("m_value").value_or(0); }
}  // namespace

EnumTextileSetManager::EnumTextileSetManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_TextileSetList"); i < n; i++) {
        const reflx::View e = values.element("m_TextileSetList", i);
        sets_.push_back({enumValue(e, "m_SetId"), enumValue(e, "m_UpBodyId"), enumValue(e, "m_LowBodyId"),
                         enumValue(e, "m_OtherId")});
    }
}

void EnumTextileSetManager::init() {
    // 0x102C8520
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->textileSetManagerSet(this);
}

const EnumTextileSetManager::TextileSet* EnumTextileSetManager::find(i32 id) const {
    // 0x102C84E0
    for (const TextileSet& s : sets_)
        if (s.id == id) return &s;
    return nullptr;
}

}  // namespace Rabbids
