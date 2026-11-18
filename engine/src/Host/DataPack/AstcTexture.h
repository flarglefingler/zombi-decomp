#pragma once

#include <span>
#include <vector>

#include "DataPack/TextureLayout.h"
#include "DataPack/TexturePolicy.h"

// The mobile target's .tdt (data-optimiser.md 7): each level of a BC texture decoded and re-encoded as ASTC with the
// block size and layout the policy gives the texture, the header's format bytes and section size rewritten, the size
// prefixes and the reference table kept. The data pack stores it in pieces (Packer.h) and the .bfz writer whole
// (BfzPacker.h). The BC master stays in the retail folder.
// Ours.

namespace Host::DataPack {

class AstcEncoder;

struct AstcTexture {
    std::vector<u8> file;
    u8 format = 0;  // the ASTC format code (TextureLayout.h)
};

// `layout` is `bytes`'s, of a block-compressed format. Throws Gear::LoadError.
AstcTexture astcTexture(const TextureLayout& layout, std::span<const u8> bytes, const TextureDecision& decision,
                        AstcEncoder& encoder);

}  // namespace Host::DataPack
