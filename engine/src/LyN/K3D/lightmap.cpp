#include "K3D/lightmap.h"

namespace LyN::K3D {

// Header: the 18-byte modifier header, u32 entry count. Entries are variable-length:
// {u32 .vii key, u16 texture count (1 lightmap, 3 RNM), u16 width, u16 height,
//  count x {u16 slot, u32 .tex key}}. Every .vii and .tex key is also in the reference table.
LightmapList parseLightmapList(const LyN::Resource::Resource& resource) {
    resource.expectTag("LML");
    LyN::Resource::Reader r(resource.data());
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError("lightmap list without 0xC0DEC0DE header");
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
            throw Gear::LoadError(Gear::format("lightmap entry %u: %u textures", i, entry.type));
        }

        // The slot is the visual instance's lightmap table index (0x4D2360): 0 for a plain lightmap, 1 to 3
        // for the RNM set, listed in the file in either order of the first two
        u32 seen = 0;
        for (u16 t = 0; t < entry.type; t++) {
            const u16 slot = r.readU16();
            const u32 tex = r.readU32();
            if (entry.type == 1) {
                entry.textureKey = tex;
                continue;
            }

            if (slot < 1 || slot > 3 || (seen & (1u << slot)))
                throw Gear::LoadError(Gear::format("lightmap entry %u: RNM slot %u", i, slot));
            seen |= 1u << slot;
            entry.rnmKeys[slot - 1] = tex;
        }

        if (entry.type == 3) entry.textureKey = entry.rnmKeys[0];
        list[vii] = entry;
    }

    if (r.remaining() != 0) throw Gear::LoadError(Gear::format("%zu bytes after the lightmap entries", r.remaining()));
    return list;
}

}  // namespace LyN::K3D
