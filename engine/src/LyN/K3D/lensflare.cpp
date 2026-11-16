#include "K3D/lensflare.h"

#include <algorithm>

#include "K3D/light.h"  // readModifierHeader

namespace LyN::K3D {

// 0x8342A0. Every .lns in the game is version 6 and reads to its end.
LensFlare parseLensFlare(const LyN::Resource::Resource& resource) {
    resource.expectTag("LNS");
    const u32 version = resource.version();
    LyN::Resource::Reader r(resource.data());
    LensFlare f;

    // zd_FileHeader: its mu32_Flags bit 2 is the modifier's render flag at the object's init
    // (0x76D3E0 -> 0x63EBC0)
    f.modifierFlags = readModifierHeader(r).flags;
    if (version > 5) f.viewports = r.readU32();
    f.flags = r.readU32();
    if (version > 1) {
        f.fadeIn[0] = r.readF32();
        f.fadeIn[1] = r.readF32();
        f.fadeOut[0] = r.readF32();
        f.fadeOut[1] = r.readF32();
    }

    if (version > 2) f.smoothing = r.readF32();
    if (version > 3) {
        f.intensity = std::clamp(r.readF32(), 0.0f, 1.0f);
        f.curve = r.readU32();
    }

    if (version > 4) {
        for (f32& v : f.boxMin) v = r.readF32();
        for (f32& v : f.boxMax) v = r.readF32();
    }

    u32 count = r.readU32();
    f.elements.resize(count);
    for (LensFlare::Element& e : f.elements) {
        e.texture = r.readU32();
        if (version > 3) e.dirt = r.readU32();
        e.flags = r.readU32();
        e.blend = r.readU32();
        e.size[0] = r.readF32();
        e.size[1] = version != 0 ? r.readF32() : e.size[0];
        e.position = r.readF32();
        e.intensity = r.readF32();
        if (version != 0) e.color = r.readU32();
        e.alpha[0] = r.readF32();
        e.alpha[1] = version != 0 ? r.readF32() : e.alpha[0];
        e.edgeFade = r.readF32();
        if (version != 0) {
            e.aspect[0] = r.readF32();
            e.aspect[1] = r.readF32();
            e.extra[0] = r.readF32();
            e.extra[1] = r.readF32();
        }

        if (version > 1) e.rotation = r.readF32();
    }

    return f;
}

}  // namespace LyN::K3D
