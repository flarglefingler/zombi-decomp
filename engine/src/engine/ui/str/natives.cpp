#include "str/natives.h"

#include <vector>

#include "str/font_data.h"
#include "str/system.h"
#include "wor/natives.h"
#include "wor/objects.h"

namespace str {

void STR_DisplayViewport_W(const char16_t* text, const core::Vec3* position,
                           i64 option, i64 viewport) {
    if (!text || !position) return;
    system().displayTransient(text, {position->x, position->y, position->z},
                              u32(viewport), u32(option));
}

void STR_MaterialSet(zd_MAT* material) {
    wor::Objects* world = wor::nativesWorld();
    if (!world || !material) return;
    // VIS_MaterialGet returns the PC .mat's loaded submaterial list, as it
    // does for WorldNativeHost::textMaterialSet (0x7DB960 -> 0x517890).
    const auto& submaterials = *reinterpret_cast<const std::vector<u32>*>(material);
    system().selectMaterial(material, materialSources(world->library(), submaterials));
}

}  // namespace str
