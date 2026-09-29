#include "k3d/lightmap.h"

namespace k3d {

// Header: the 18-byte modifier header, u32 entry count. Entries are variable-length:
// {u32 .vii key, u16 texture count (1 lightmap, 3 RNM), u16 width, u16 height,
//  count x {u16 slot, u32 .tex key}}. Every .vii and .tex key is also in the reference table.
LightmapList parseLightmapList(const res::Resource& resource) {
    resource.expectTag("LML");
    res::Reader r(resource.data());
    if (r.readU32() != 0xC0DEC0DE) throw core::LoadError("lightmap list without 0xC0DEC0DE header");
    r.skip(14);
    u32 count = r.readU32();
    LightmapList list;
    for (u32 i = 0; i < count; i++) {
        u32 vii = r.readU32();
        LightmapEntry entry;
        entry.type = r.readU16();
        entry.width = r.readU16();
        entry.height = r.readU16();
        if (entry.type != 1 && entry.type != 3) {
            throw core::LoadError(core::format("lightmap entry %u: %u textures", i, entry.type));
        }
        for (u16 t = 0; t < entry.type; t++) {
            r.readU16();  // slot
            u32 tex = r.readU32();
            if (t == 0) entry.textureKey = tex;
            if (entry.type == 3) entry.rnmKeys[t] = tex;
        }
        list[vii] = entry;
    }
    if (r.remaining() != 0) throw core::LoadError(core::format("%zu bytes after the lightmap entries", r.remaining()));
    return list;
}

}  // namespace k3d
