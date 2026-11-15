#include "rabbids/managers/enum_color_manager.h"

#include "rabbids/managers/characters_cycling_manager.h"

namespace rabbids {

EnumColorManager::EnumColorManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_ColorsList"); i < n; ++i) {
        const reflx::View e = values.element("m_ColorsList", i);
        colors_.push_back({e.structField("m_Id").i32Field("m_value").value_or(0),
                           e.u32Field("m_Color").value_or(0x7F000000)});
    }
}

void EnumColorManager::zd_Init() {
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->colorManagerSet(this);
}

u32 EnumColorManager::color(i32 id) const {
    // 0x102C60A0
    for (const Entry& entry : colors_)
        if (entry.id == id) return entry.rgba;
    return 0x7F000000;
}

}  // namespace rabbids
