#include "str/font_data.h"

#include "k3d/material.h"

namespace str {

GlyphSource parseFontData(const res::Resource& resource) {
    resource.expectTag("FOD_");
    res::Reader r(resource.data());
    if (r.readU16() != 0xC0DE || r.readU16() != 1)
        throw core::LoadError("FOD: unsupported marker or version");
    GlyphSource result;
    result.scaleX = r.readF32();
    result.scaleY = r.readF32();
    if (r.remaining() % 18) throw core::LoadError("FOD: incomplete glyph record");
    while (r.remaining()) {
        const u16 code = r.readU16();
        if (code > 255) throw core::LoadError("FOD: glyph outside the PC's 256 slots");
        for (f32& uv : result.uv[code]) uv = r.readF32();
    }
    return result;
}

std::vector<std::optional<GlyphSource>> materialSources(const big::Library& library,
                                                        std::span<const u32> submaterials) {
    std::vector<std::optional<GlyphSource>> sources(submaterials.size());
    for (size_t i = 0; i < submaterials.size(); ++i) {
        auto mtaBytes = library.read(submaterials[i]);
        if (!mtaBytes) continue;
        const res::Resource mta(std::move(*mtaBytes));
        const k3d::Material layerList = k3d::parseMaterial(mta);
        if (layerList.layers.empty() || layerList.layers[0].className != "SimpleSprite") continue;
        // Every shipped SimpleSprite .mta has its first layer's TEX key at 0x70.
        // 0x518C40 selects this layer and calls its texture getter, then reads
        // that texture's +0x64 font pointer and +0x44/+0x46 dimensions.
        if (mta.data().size() < 0x74) continue;
        res::Reader keyReader(mta.data());
        keyReader.skip(0x70);
        const u32 textureKey = mta.keyAt(0x70, keyReader.readU32());
        if (!textureKey) continue;
        auto texBytes = library.read(textureKey);
        if (!texBytes) continue;
        const res::Resource tex(std::move(*texBytes));
        // 0x54E730 reads these u16 image dimensions from the TEX header for
        // both versions 16 and 19 shipped by FONTS.mat's four source pages.
        res::Reader textureReader(tex.data());
        textureReader.skip(6);
        const u16 width = textureReader.readU16();
        const u16 height = textureReader.readU16();
        for (const res::Ref& ref : tex.refs()) {
            if (ref.role != 16) continue;  // TEX's FOD callback (0x54E8E0 -> 0x54EFF0)
            auto fodBytes = library.read(ref.key);
            if (!fodBytes) break;
            GlyphSource source = parseFontData(res::Resource(std::move(*fodBytes)));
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

}  // namespace str
