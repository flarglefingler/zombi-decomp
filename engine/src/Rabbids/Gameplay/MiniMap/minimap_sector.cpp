#include "Rabbids/Gameplay/MiniMap/minimap_sector.h"

#include "Rabbids/Library/Tuning.h"

namespace Rabbids {

MiniMap_Sector::MiniMap_Sector(const reflx::View& values) {
    // 0x101EFB70 with the reflected fields (0x101EFBB0)
    Tuning t(values, kClassName);
    defaultVisible_ = t.b("m_defaultVisible");
    graphVisual_ = t.key("m_graphVisual");
    heightOffset_ = t.f("m_heightOffset");
}

}  // namespace Rabbids
