#include "Objects/modifier_header.h"

namespace LyN::Objects {

ModifierHeader readModifierHeader(const LyN::Resource::Resource& resource) {
    // 0x6ECC80
    LyN::Resource::Reader r(resource.data());
    ModifierHeader h;
    const u32 first = r.readU32();

    if (first == 0xC0DEC0DEu) {
        h.version = r.readU16();
        if (h.version == 3) r.skip(2);
        h.flags = r.readU32();
        h.type = r.readU16();
        h.id = r.readU16();
    } else {
        // The old header: flags, version, type; a type of 0xFFFF is followed by the type, the ID
        // and the modifier version, otherwise the ID is 0
        h.flags = first;
        r.readU16();
        h.type = r.readU16();
        if (h.type == 0xFFFF) {
            h.type = r.readU16();
            h.id = r.readU16();
            h.version = r.readU16();
        }
    }

    return h;
}

}  // namespace LyN::Objects
