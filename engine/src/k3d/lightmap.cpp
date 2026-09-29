#include "k3d/lightmap.h"

namespace k3d {

// Header: u32 0xC0DEC0DE, u16 4, u16 5, ..., u32 entry count at +18; entries from +22,
// 16 bytes each: {u32 .vii key, u16 type, u16 width, u16 height, u16 0, u32 .tex key}.
LightmapList parseLightmapList(const res::Resource& resource) {
    resource.expectTag("LML");
    auto data = resource.data();
    if (data.size() < 22 || core::readU32(data.data()) != 0xC0DEC0DE) {
        throw core::LoadError("lightmap list without 0xC0DEC0DE header");
    }
    u32 count = core::readU32(data.data() + 18);
    if (22 + size_t(count) * 16 > data.size()) throw core::LoadError("lightmap list shorter than its entry count");
    LightmapList list;
    for (u32 i = 0; i < count; i++) {
        const u8* e = data.data() + 22 + size_t(i) * 16;
        LightmapEntry entry;
        entry.type = core::readU16(e + 4);
        entry.width = core::readU16(e + 6);
        entry.height = core::readU16(e + 8);
        entry.textureKey = core::readU32(e + 12);
        list[core::readU32(e)] = entry;
    }
    return list;
}

}  // namespace k3d
