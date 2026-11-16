#include "Strings/FontData.h"

#include "K3D/Material.h"

namespace LyN::Strings {

GlyphSource parseFontData(const LyN::Resource::Resource& resource) {
    resource.expectTag("FOD_");
    LyN::Resource::Reader r(resource.data());
    if (r.readU16() != 0xC0DE || r.readU16() != 1) throw Gear::LoadError("FOD: unsupported marker or version");
    GlyphSource result;
    result.scaleX = r.readF32();
    result.scaleY = r.readF32();
    if (r.remaining() % 18) throw Gear::LoadError("FOD: incomplete glyph record");
    while (r.remaining()) {
        const u16 code = r.readU16();
        if (code > 255) throw Gear::LoadError("FOD: glyph outside the PC's 256 slots");
        for (f32& uv : result.uv[code]) uv = r.readF32();
    }

    return result;
}

std::vector<std::optional<GlyphSource>> materialSources(const LyN::BigFile::Library& library,
                                                        std::span<const u32> submaterials) {
    std::vector<std::optional<GlyphSource>> sources(submaterials.size());
    for (size_t i = 0; i < submaterials.size(); ++i) {
        auto mtaBytes = library.read(submaterials[i]);
        if (!mtaBytes) continue;
        const LyN::Resource::Resource mta(std::move(*mtaBytes));
        const LyN::K3D::Material layerList = LyN::K3D::parseMaterial(mta);
        if (layerList.layers.empty() || !layerList.layers[0].isClass("SimpleSprite")) continue;

        // 0x518C40 selects the first layer (K3D_material_SimpleSprite, read by 0x4D7FA0) and calls its
        // texture getter, then reads that texture's +0x64 font pointer and +0x44/+0x46 dimensions.
        const u32 textureKey = layerList.layers[0].textureSlots[0];
        if (!textureKey) continue;
        auto texBytes = library.read(textureKey);
        if (!texBytes) continue;
        const LyN::Resource::Resource tex(std::move(*texBytes));

        // 0x54E730 reads these u16 image dimensions from the TEX header for
        // both versions 16 and 19 shipped by FONTS.mat's four source pages.
        LyN::Resource::Reader textureReader(tex.data());
        textureReader.skip(6);
        const u16 width = textureReader.readU16();
        const u16 height = textureReader.readU16();
        for (const LyN::Resource::Ref& ref : tex.refs()) {
            if (ref.role != 16) continue;  // TEX's FOD callback (0x54E8E0 -> 0x54EFF0)
            auto fodBytes = library.read(ref.key);
            if (!fodBytes) break;
            GlyphSource source = parseFontData(LyN::Resource::Resource(std::move(*fodBytes)));
            source.width = width;
            source.height = height;
            source.textureKey = textureKey;
            layerList.layers[0].diffuseMultiplier(source.colorMul);
            sources[i] = std::move(source);

            break;
        }
    }

    return sources;
}

}  // namespace LyN::Strings
