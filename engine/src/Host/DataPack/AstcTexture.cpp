#include "DataPack/AstcTexture.h"

#include "DataPack/AstcEncode.h"
#include "DataPack/BlockDecode.h"

namespace Host::DataPack {

AstcTexture astcTexture(const TextureLayout& layout, std::span<const u8> bytes, const TextureDecision& decision,
                        AstcEncoder& encoder) {
    bool normalLayout = false;
    const u32 block = astcBlockFor(decision, layout.format, &normalLayout);
    AstcTexture out;
    out.format = astcFormatCode(block, normalLayout);

    std::vector<u8> levels;
    for (const TextureLevelPiece& level : layout.levels) {
        const std::vector<u8> rgba = decodeTextureLevel(layout.format, level.width, level.height,
                                                        bytes.subspan(level.pixelOffset, level.pixelSize));
        const std::vector<u8> blocks = encoder.encode(rgba, level.width, level.height, block, normalLayout);
        levels.insert(levels.end(), bytes.begin() + level.offset, bytes.begin() + level.pixelOffset);  // the prefix
        levels.insert(levels.end(), blocks.begin(), blocks.end());
    }

    const u32 section1 = u32(kTdtHeaderBytes + levels.size());
    out.file = rewriteTextureHeader(bytes.subspan(0, layout.headerSize), out.format, section1);
    out.file.insert(out.file.end(), levels.begin(), levels.end());
    out.file.insert(out.file.end(), bytes.begin() + layout.tailOffset, bytes.end());
    return out;
}

}  // namespace Host::DataPack
