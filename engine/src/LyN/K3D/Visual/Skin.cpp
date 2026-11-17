#include "K3D/Visual/Skin.h"

#include "Gear/Logging/Log.h"

namespace LyN::K3D {

Skin Skin::read(LyN::Resource::Reader& r) {
    // 0x519EF0 (the PC data is little-endian here: the swaps are for the Wii U's)
    Skin s;
    s.version = r.readU32();
    s.flags = r.readU32() | 2;
    if (s.version < 9) {
        r.skip(1);
        s.flags |= 0x10000000;
    }

    s.maxInfluences = r.readU8();
    if (s.maxInfluences == 0 || s.maxInfluences > 4) s.maxInfluences = 4;
    s.bones.resize(r.readU16());  // the list (+0x30): count, then the hashes (16-byte aligned)

    // 0x51A110: the bones, the file's first is the list's last (the index counts down). Each: the
    // hash (a u16 below version 9), then a u16 count of {f32, u16} pairs the PC skips (with the
    // per-version matrices before them: the bind pose comes from the skeleton, Skeleton/Skeleton.h)
    for (size_t i = s.bones.size(); i-- > 0;) {
        s.bones[i] = s.version < 9 ? r.readU16() : r.readU32();
        const u16 n = r.readU16();
        if (s.version == 0) {
            r.skip(0x40 + 0x40 + 12 + 4);
        } else if (s.version < 8) {
            r.skip(0x40);
        }

        if (n) {
            r.skip(size_t(n) * 4);
            if (s.version != 1) r.skip(size_t(n) * 2);
        }
    }

    if (s.version == 5) r.skip(4);
    if (s.version >= 3 && s.version <= 6) {  // nbFlashedMatrices (0x100 for version 3), 64 bytes each
        const u32 n = s.version == 3 ? 0x100 : r.readU32();
        r.skip(size_t(n) * 0x40);
    }

    return s;
}

std::vector<u8> boneMap(const Skin& skin, const std::vector<u32>& skeletonHashes) {
    // 0x52C8A0: the first skeleton bone with the hash, minus one; none: -1. Stored as bytes.
    std::vector<u8> map(skin.bones.size());
    for (size_t i = 0; i < skin.bones.size(); i++) {
        i32 index = -1;
        for (size_t k = 0; k < skeletonHashes.size(); k++) {
            if (skeletonHashes[k] == skin.bones[i]) {
                index = i32(k) - 1;
                break;
            }
        }

        map[i] = u8(index);
    }

    return map;
}

void paletteBuild(const std::vector<u8>& map, const std::vector<Gear::Mat4>& invBind,
                  const std::vector<Gear::Mat4>& owners, std::vector<f32>& out) {
    // 0x5199A0 (two bones per loop in the exe, the same arithmetic): the matrices from the
    // buffers' second entry on (+0x40), at the map's byte. Built with -ffp-contract=off.
    out.assign(map.size() * 12, 0.0f);
    for (size_t i = 0; i < map.size(); i++) {
        const size_t k = size_t(map[i]) + 1;
        f32* o = out.data() + 12 * i;
        if (k >= invBind.size() || k >= owners.size()) {
            o[0] = o[5] = o[10] = 1.0f;
            continue;
        }

        const f32* a = invBind[k].m;  // rows X, Y, Z, T
        const f32* b = owners[k].m;
        f32 m[4][3];

        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 3; c++) {
                f32 v = (a[4 * r + 1] * b[4 + c] + a[4 * r] * b[c]) + a[4 * r + 2] * b[8 + c];
                if (r == 3) v = v + b[12 + c];
                m[r][c] = v;
            }
        for (int c = 0; c < 3; c++)  // the transpose (unpcklps / unpckhps)
            for (int r = 0; r < 4; r++) o[4 * c + r] = m[r][c];
    }
}

}  // namespace LyN::K3D
