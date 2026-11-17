// The Skin mesh modifier's loader, the skin-to-skeleton bone map and the matrix palette of a skinned draw
// (the exe's 'Skin' class: load 0x519EF0 / 0x51A110, bind 0x52C8A0, palette 0x5199A0).
// Built with -ffp-contract=off: paletteBuild's multiply-adds stay separate multiplies and adds.
// Was: skin.h / skin.cpp (only renamed; not merged with Visual.cpp, whose float flags differ).
// Specified in docs/formats/visual.md (Skinned meshes) and docs/formats/lighting.md.
#include "K3D/Visual/Skin.h"

#include "Gear/Logging/Log.h"

namespace LyN::K3D {
namespace {

// Skin flags (+4)
constexpr u32 kSkinFlagLoaded = 2;                  // | 2 at load
constexpr u32 kSkinFlagOldVersion = 0x10000000;    // below version 9: a skeleton doesn't bind it (0x7DDE40)

// Skin file versions (the loader's gates, 0x519EF0 / 0x51A110)
constexpr u32 kSkinHashU32Version = 9;  // from here the bone hash is a u32 (a u16 below), the current version
constexpr u32 kSkinBoneMatrixBeforeVersion = 8;  // below it each bone carries a 0x40-byte matrix
constexpr u32 kSkinFlashedMatricesFirstVersion = 3;  // versions 3 to 6 end with nbFlashedMatrices matrices
constexpr u32 kSkinFlashedMatricesLastVersion = 6;
constexpr u32 kSkinFlashedMatricesImplicitVersion = 3;  // version 3 has no count, 0x100 matrices
constexpr u32 kSkinExtraWordVersion = 5;  // version 5 has one more u32 before the flashed matrices
constexpr u32 kSkinNoPairWeightVersion = 1;  // version 1: the {f32, u16} pairs have no u16

constexpr u8 kMaxBoneInfluences = 4;  // a vertex blends up to four bones (0 or more than 4 read as 4)

// Sizes of what the PC skips in a skin
constexpr size_t kMatrixBytes = 0x40;  // a 4x4 float matrix
constexpr size_t kVersion0BoneExtraBytes = 12 + 4;  // version 0, after its two matrices (meaning unknown)
constexpr size_t kPairFloatBytes = 4;  // the f32 of a bone's {f32, u16} pair
constexpr size_t kPairIndexBytes = 2;  // the u16 of a bone's {f32, u16} pair
constexpr size_t kWordBytes = 4;  // the extra word of version 5
constexpr u32 kImplicitFlashedMatrixCount = 0x100;  // nbFlashedMatrices of version 3

// The palette (0x5199A0): per skin bone three float4, the transposed rows of (inverse bind x owner)
constexpr int kPaletteFloatsPerBone = 12;  // three float4
constexpr int kMatrixRows = 4;  // X, Y, Z, T
constexpr int kMatrixColumns = 3;  // only the first three columns are kept
constexpr int kRowStride = 4;  // floats per row of a Gear::Mat4
constexpr int kTranslationRow = 3;  // the T row also adds the owner's translation
constexpr int kIdentityY = 5;  // the identity's diagonal in the three float4: 0, 5, 10
constexpr int kIdentityZ = 10;

}  // namespace

Skin Skin::read(LyN::Resource::Reader& reader) {
    // 0x519EF0 (the PC data is little-endian here: the swaps are for the Wii U's)
    Skin skin;
    skin.version = reader.readU32();
    skin.flags = reader.readU32() | kSkinFlagLoaded;
    if (skin.version < kSkinHashU32Version) {
        reader.skip(1);
        skin.flags |= kSkinFlagOldVersion;
    }

    skin.maxInfluences = reader.readU8();
    if (skin.maxInfluences == 0 || skin.maxInfluences > kMaxBoneInfluences) skin.maxInfluences = kMaxBoneInfluences;
    skin.bones.resize(reader.readU16());  // the list (+0x30): count, then the hashes (16-byte aligned)

    // 0x51A110: the bones, the file's first is the list's last (the index counts down). Each: the
    // hash (a u16 below version 9), then a u16 count of {f32, u16} pairs the PC skips (with the
    // per-version matrices before them: the bind pose comes from the skeleton, Skeleton/Skeleton.h)
    for (size_t i = skin.bones.size(); i-- > 0;) {
        skin.bones[i] = skin.version < kSkinHashU32Version ? reader.readU16() : reader.readU32();
        const u16 pairCount = reader.readU16();
        if (skin.version == 0) {
            reader.skip(kMatrixBytes + kMatrixBytes + kVersion0BoneExtraBytes);
        } else if (skin.version < kSkinBoneMatrixBeforeVersion) {
            reader.skip(kMatrixBytes);
        }

        if (pairCount) {
            reader.skip(size_t(pairCount) * kPairFloatBytes);
            if (skin.version != kSkinNoPairWeightVersion) reader.skip(size_t(pairCount) * kPairIndexBytes);
        }
    }

    if (skin.version == kSkinExtraWordVersion) reader.skip(kWordBytes);
    if (skin.version >= kSkinFlashedMatricesFirstVersion && skin.version <= kSkinFlashedMatricesLastVersion) {
        // nbFlashedMatrices (0x100 for version 3), 64 bytes each
        const u32 flashedMatrixCount =
            skin.version == kSkinFlashedMatricesImplicitVersion ? kImplicitFlashedMatrixCount : reader.readU32();
        reader.skip(size_t(flashedMatrixCount) * kMatrixBytes);
    }

    return skin;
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
    out.assign(map.size() * kPaletteFloatsPerBone, 0.0f);
    for (size_t i = 0; i < map.size(); i++) {
        const size_t boneIndex = size_t(map[i]) + 1;
        f32* palette = out.data() + kPaletteFloatsPerBone * i;
        if (boneIndex >= invBind.size() || boneIndex >= owners.size()) {
            palette[0] = palette[kIdentityY] = palette[kIdentityZ] = 1.0f;
            continue;
        }

        const f32* invBindRows = invBind[boneIndex].m;  // rows X, Y, Z, T
        const f32* ownerRows = owners[boneIndex].m;
        f32 product[kMatrixRows][kMatrixColumns];

        for (int row = 0; row < kMatrixRows; row++) {
            for (int column = 0; column < kMatrixColumns; column++) {
                f32 value = (invBindRows[kRowStride * row + 1] * ownerRows[kRowStride + column] +
                             invBindRows[kRowStride * row] * ownerRows[column]) +
                            invBindRows[kRowStride * row + 2] * ownerRows[2 * kRowStride + column];

                if (row == kTranslationRow) value = value + ownerRows[3 * kRowStride + column];

                product[row][column] = value;
            }
        }

        // the transpose (unpcklps / unpckhps)
        for (int column = 0; column < kMatrixColumns; column++) {
            for (int row = 0; row < kMatrixRows; row++) palette[kRowStride * column + row] = product[row][column];
        }
    }
}

}  // namespace LyN::K3D
