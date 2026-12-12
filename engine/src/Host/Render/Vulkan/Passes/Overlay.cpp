#include "Render/Vulkan/Passes/Runtime.h"
#include "Overlay/TextBatch.h"

namespace Host::Render::Vulkan {
namespace {
struct Atlas {
    u64 version = 0;
    id<MTLTexture> texture;
};
struct Text {
    std::map<u64, Atlas> atlases;
    id<MTLRenderPipelineState> pipeline;
    void draw(CommandBufferHandle command, TextureHandle target, const Overlay::TextBatch& batch) {
        auto& r = runtime();
        if (!pipeline) {
            MTLRenderPipelineDescriptor d;
            auto lib = r.device->library("zd/overlay/text");
            d.vertexFunction = lib->newFunctionWithName("vs_Text");
            d.fragmentFunction = lib->newFunctionWithName("ps_Text");
            auto& c = d.colorAttachments[0];
            c.blendingEnabled = true;
            c.sourceRGBBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            c.destinationRGBBlendFactor = c.destinationAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            pipeline = r.device->newRenderPipelineStateWithDescriptor(d, nullptr);
        }
        auto& atlas = atlases[batch.atlasId];
        if (!atlas.texture || atlas.version != batch.atlasVersion) {
            atlas.texture =
                r.device->newTextureWithDescriptor({VK_FORMAT_R8G8B8A8_UNORM, batch.atlasWidth, batch.atlasHeight});
            atlas.texture->replaceRegion({batch.atlasWidth, batch.atlasHeight, 1}, 0, batch.atlasRgba,
                                         batch.atlasWidth * 4);
            atlas.version = batch.atlasVersion;
        }
        MTLRenderPassDescriptor d;
        d.colorAttachments[0].texture = id<MTLTexture>::borrow(target.native);
        d.colorAttachments[0].loadAction = MTLLoadActionLoad;
        auto encoder = static_cast<MTLCommandBuffer*>(command.native)->renderCommandEncoderWithDescriptor(d);
        encoder->setRenderPipelineState(pipeline);
        float size[] = {float(batch.targetWidth), float(batch.targetHeight)};
        encoder->setVertexBytes(batch.vertices, batch.vertexCount * sizeof(Overlay::TextVertex), 0);
        encoder->setVertexBytes(size, sizeof(size), 1);
        encoder->setFragmentTexture(atlas.texture, 0);
        encoder->drawPrimitives(MTLPrimitiveTypeTriangle, 0, batch.vertexCount);
        encoder->endEncoding();
    }
};
}  // namespace
void installText() {
    Overlay::setTextDrawFunction(
        [text = Text{}](auto command, auto target, const auto& batch) mutable { text.draw(command, target, batch); });
}
}  // namespace Host::Render::Vulkan
