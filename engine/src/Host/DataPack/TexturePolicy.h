#pragma once

#include <string>
#include <vector>

#include "DataPack/PackIndex.h"
#include "DataPack/SourceScan.h"

// Which textures may have their top levels held back, and how the mobile target encodes them
// (data-optimiser.md 6 and 7). Two parts:
//   the classifier: a texture's class from what references it (reference tables and parsed materials, never the file
//     name): ui (.feu), screen (.rdp, .lns, .tre, or a material with a screen-space layer class), unreferenced,
//     gamecode (.reflx), material-other, particle (materials reached only through .pam), lightcookie (.lig), world
//     (materials on .geo, .vii, .mtn, .lod) and lightmap (.lml); a texture used several ways takes the strictest class.
//     Its role (colour, normal map, encoded parameters) comes from the material slot that names it.
//   the policy table (kTexturePolicy): per class, whether its textures are tiered and from what size, and the ASTC
//     block size; per role, the block size that overrides the class's.
// A texture is tiered only where the exe would have deferred its level (FUN_0054EC00): the level is at least 128 in
// width or height and smaller levels follow it.
// Ours.

namespace Host::DataPack {

enum class TextureRole : u8 {
    Colour = 0,
    NormalMap = 1,  // a material's normal-map slot
    Encoded = 2,    // the _ENC slot (specular intensity, power, cube blur in separate channels)
};

enum class HoldBack : u8 {
    Never = 0,      // always whole
    Always = 1,     // tiered (above the exe's size floor)
    AboveSize = 2,  // tiered when the top level's larger side is above the row's threshold
};

struct TexturePolicyRow {
    TextureClass textureClass;
    HoldBack holdBack;
    u32 sizeThreshold;  // for AboveSize
    u32 astcBlock;      // the mobile target's block size for colour textures of the class
};

// A role's override of the class's block size. The first row whose role and source format match wins.
constexpr u8 kAnySourceFormat = 0xFF;

struct TextureRoleRow {
    TextureRole role;
    u8 sourceFormat;    // the retail format the row is for, or kAnySourceFormat
    u32 astcBlock;      // 0: the class's
    bool normalLayout;  // stored in ASTC's normal layout (X in RGB, Y in alpha: a two-channel source)
};

extern const std::vector<TexturePolicyRow> kTexturePolicy;
extern const std::vector<TextureRoleRow> kTextureRoles;

constexpr u32 kHoldBackFloor = 128;  // FUN_0054EC00: a deferred level is at least this wide or high

struct TextureDecision {
    TextureClass textureClass = TextureClass::None;
    TextureRole role = TextureRole::Colour;
    u8 heldBack = 0;  // how many top levels are held back (0 to the package's setting)
};

// One decision per content of the scan (TextureClass::None for what is not a texture).
std::vector<TextureDecision> classifyTextures(const SourceScan& scan, u8 heldBackLevels);

const TexturePolicyRow& policyRow(TextureClass textureClass);
std::string policyText();  // the table, one row per line, as the index records it

// The ASTC block size and layout the mobile target uses for a texture of this decision and retail format.
u32 astcBlockFor(const TextureDecision& decision, u8 format, bool* normalLayout);

}  // namespace Host::DataPack
