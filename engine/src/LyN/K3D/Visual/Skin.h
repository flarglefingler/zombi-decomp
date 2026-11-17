#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "Resource/ResourceContainer.h"

// The skin of a skinned mesh: the Skin mesh modifier (id 2 in a .geo's modifier list, the class
// the exe names 'Skin': constructor 0x519720, vtable 0xC6EF48, load 0x519EF0 / 0x51A110), and the
// matrix palette its draws take (0x5199A0). The vertices hold up to four bone indices into the
// skin's bone list with their weights (the vertex format's bit 0x40, K3D/Visual/Visual.cpp); a skeleton
// binds the skin by matching the list's hashes with its bones (0x52C8A0, K3D/Visual/VisualModifier.h).
// Format notes: docs/formats/visual.md, Skinned meshes.
//
// What is here: Skin (the loaded modifier: version, flags, influence count, the bone hashes), boneMap
// (skin bone -> skeleton bone) and paletteBuild (the matrices a skinned draw hands the vertex shader).
// Was: skin.h / skin.cpp (only renamed). Not merged with Visual.h / Visual.cpp: this unit is built
// with -ffp-contract=off (the palette's arithmetic must not fuse) and Visual.cpp's is not.
namespace LyN::K3D {

constexpr u32 kMeshModifierSkin = 2;  // the mesh modifier registry's 'Skin' (0x54A8E0, DAT_00D9720C)

struct Skin {
    u32 version = 0;        // 9 in every shipped skin
    u32 flags = 0;  // +4: | 2 at load, | 0x10000000 below version 9 (then a skeleton doesn't bind it, 0x7DDE40)
    u8 maxInfluences = 4;  // +0x10: 1 to 4 (0 or more than 4 read as 4)
    std::vector<u32> bones;  // +0x30: the bones' name hashes (bone.m_channel), as the blend indices count them

    // Reads it at the reader's position (the u32 after its id). Throws core::LoadError.
    static Skin read(LyN::Resource::Reader& reader);
};

// 0x52C8A0: for each of the skin's bones, its index among a skeleton's bones (by name hash), as
// the exe keeps it: a byte holding the index minus one (the palette reads the skeleton's matrices
// from the second one on, 0x5199A0), so bone 0 and a bone the skeleton lacks both give 0xFF.
std::vector<u8> boneMap(const Skin& skin, const std::vector<u32>& skeletonHashes);

// 0x5199A0: the palette, three float4 per skin bone, the rows of (inverse bind x owner)
// transposed, which the vertex shader dots the position with (OpGeom.fxh, fetchMatrix): for skin
// bone i with k = map[i] + 1, row r is (M[0][r], M[1][r], M[2][r], M[3][r]) of
// M = invBind[k] x owners[k] (row vectors; each row (A.y·B1 + A.x·B0) + A.z·B2, + B3 for the
// translation). [I] A k past the skeleton's bones (bone 0, or one it lacks: the exe reads past its
// buffers) gives the identity.
void paletteBuild(const std::vector<u8>& map, const std::vector<Gear::Mat4>& invBind,
                  const std::vector<Gear::Mat4>& owners, std::vector<f32>& out);

}  // namespace LyN::K3D
