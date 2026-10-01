// The texture projectors' pass (0x4BD490, the renderer's +0x2F1C): each projector the view keeps
// painted into the G-buffer's albedo and light parameters with core/textureProjection.fx's
// tech_TextureProjection_Deferred, after the opaque draws and the CrackDirt decals and before the
// lights (the G-buffer step 0x47FAF0). docs/gameplay/gore.md 6.3; the [I]s: docs/deviations.md T43.

#include "render/metal/renderer_impl.h"

namespace render {

namespace {

// core/textureProjection.metal's TextureProjectionUniforms
struct TextureProjectionUniforms {
    f32 worldToTexture[16];
    f32 rect[4];
    f32 alphaParams[4];
    f32 projDirection[4];
    f32 lightParam[4];
    f32 volumeCentre[4];
    f32 volumeAxes[3][4];
};

// 0x522D80: the box's screen rectangle, left, top, right, bottom in 0..1 (the top left the
// origin): its eight corners through the view's projection, the whole screen when one is behind
// the camera (clip z < 0). The clamps are the exe's, the bottom's included.
void screenRect(const k3d::TextureProjector& p, const core::Mat4& vp, f32 rect[4]) {
    const core::Vec3 x{p.matrix.m[0], p.matrix.m[1], p.matrix.m[2]}, y{p.matrix.m[4], p.matrix.m[5], p.matrix.m[6]},
        z{p.matrix.m[8], p.matrix.m[9], p.matrix.m[10]}, t{p.matrix.m[12], p.matrix.m[13], p.matrix.m[14]};
    f32 minX = 1, maxX = -1, minY = 1, maxY = -1;
    for (u32 i = 0; i < 8; i++) {
        const f32 lx = (i & 4) ? p.halfWidth : -p.halfWidth, ly = (i & 2) ? p.halfHeight : -p.halfHeight,
                  lz = (i & 1) ? p.farPlane : p.nearPlane;
        const core::Vec3 w{x.x * lx + y.x * ly + z.x * lz + t.x, x.y * lx + y.y * ly + z.y * lz + t.y,
                           x.z * lx + y.z * ly + z.z * lz + t.z};
        const auto clip = [&](int r) { return vp.at(r, 0) * w.x + vp.at(r, 1) * w.y + vp.at(r, 2) * w.z + vp.at(r, 3); };
        if (clip(2) < 0.0f) {
            rect[0] = 0, rect[1] = 0, rect[2] = 1, rect[3] = 1;
            return;
        }
        const f32 inv = 1.0f / clip(3);
        const f32 sx = inv * clip(0), sy = inv * clip(1);
        if (maxX < sx) {
            maxX = sx;
            if (1.0f - sx < 0.0f) maxX = 1.0f;
        }
        if (sx < minX) {
            minX = sx;
            if (sx - -1.0f < 0.0f) minX = -1.0f;
        }
        if (maxY < sy) {
            maxY = sy;
            if (1.0f - sy < 0.0f) maxY = 1.0f;
        }
        if (sy < minY) {
            minY = -1.0f;
            if (0.0f <= sy - -1.0f) minY = sy;
        }
    }
    rect[0] = (minX + 1.0f) * 0.5f;
    if (0.0f <= -rect[0]) rect[0] = 0.0f;
    rect[1] = 0.5f - maxY * 0.5f;
    if (0.0f <= -rect[1]) rect[1] = 0.0f;
    rect[2] = (maxX + 1.0f) * 0.5f;
    if (0.0f <= rect[2] - 1.0f) rect[2] = 1.0f;
    const f32 bottom = 0.5f - minY * 0.5f;
    rect[3] = bottom - 1.0f < 0.0f ? bottom : 1.0f;
}

}  // namespace

void Renderer::Impl::setupTextureProjection() {
    // The shader (0x4BDB50) and the blend (0x4BDAC0): SrcAlpha / InvSrcAlpha, write mask 0x777 (RGB
    // only), into RT0 = the albedo and RT1 = the light parameters (0x4BD580)
    MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = fn("core/textureProjection", "VS_TextureProjection");
    pd.fragmentFunction = fn("core/textureProjection", "PS_TextureProjection_Deferred");
    const MTLPixelFormat formats[2] = {kAlbedoFormat, kLightParamsFormat};
    for (int i = 0; i < 2; i++) {
        auto* c = pd.colorAttachments[i];
        c.pixelFormat = formats[i];
        c.blendingEnabled = YES;
        c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        c.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
    }
    NSError* error = nil;
    textureProjectionPass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
    if (!textureProjectionPass)
        throw core::LoadError(std::string("texture projection pipeline: ") + error.localizedDescription.UTF8String);
    // Sampler state 8: bilinear, address 4 (D3DTADDRESS_BORDER). [I] Its border colour (taken as the
    // default 0, transparent black) and its mip filter (none: the base level)
    MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
    sd.minFilter = MTLSamplerMinMagFilterLinear;
    sd.magFilter = MTLSamplerMinMagFilterLinear;
    sd.mipFilter = MTLSamplerMipFilterNotMipmapped;
    sd.sAddressMode = MTLSamplerAddressModeClampToBorderColor;
    sd.tAddressMode = MTLSamplerAddressModeClampToBorderColor;
    sd.borderColor = MTLSamplerBorderColorTransparentBlack;
    textureProjectionSampler = [device newSamplerStateWithDescriptor:sd];
}

void Renderer::Impl::setTextureProjectors(const std::vector<k3d::TextureProjector>& projectors) {
    textureProjectors = projectors;
}

void Renderer::Impl::encodeTextureProjection(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const core::Mat4& vp,
                                             FrameStats& stats) {
    // The view's projectors: those of the sectors it reaches whose box is inside the volumes it
    // reaches them through (0x47D820), collected into its list (0x4A93C0). [I] The box tested as its
    // world bounds, the list in the projectors' id order
    std::vector<const k3d::TextureProjector*> kept;
    for (const k3d::TextureProjector& p : textureProjectors) {
        const k3d::WorldBox box = p.worldBox();
        if (!sectorView.acceptsBox(p.sectors, box.center - box.half, box.center + box.half)) continue;
        if (!assets || !texture(p.texture, *assets)) continue;
        kept.push_back(&p);
    }
    if (kept.empty()) return;
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    id<MTLTexture> targets[2] = {albedoRT, lightParamsRT};
    for (int i = 0; i < 2; i++) {
        pass.colorAttachments[i].texture = targets[i];
        pass.colorAttachments[i].loadAction = MTLLoadActionLoad;
        pass.colorAttachments[i].storeAction = MTLStoreActionStore;
    }
    id<MTLRenderCommandEncoder> enc = beginPass(cb, pass, "texture projectors");
    [enc setRenderPipelineState:textureProjectionPass];
    [enc setCullMode:MTLCullModeNone];
    [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
    [enc setFragmentTexture:zReadRT atIndex:0];   // GBufferZRead
    [enc setFragmentTexture:normalRT atIndex:1];  // the G-buffer's normals
    [enc setFragmentSamplerState:textureProjectionSampler atIndex:0];
    for (const k3d::TextureProjector* p : kept) {
        // 0x4BD680, per projector: (its spot light, +0x10C: none of the game's has one; the SH sample
        // at its origin, which the pixel shader doesn't read) the screen rectangle, the stencil
        // volume, the constants (0x522550), the quad
        TextureProjectionUniforms u{};
        std::copy(p->worldToTexture.m, p->worldToTexture.m + 16, u.worldToTexture);
        screenRect(*p, vp, u.rect);
        const f32 k = 1.0f / std::clamp(p->fadeFraction, 0.01f, 1.0f);
        u.alphaParams[0] = p->alpha;
        u.alphaParams[1] = -k;
        u.alphaParams[2] = k;
        u.projDirection[0] = -p->matrix.m[8];
        u.projDirection[1] = -p->matrix.m[9];
        u.projDirection[2] = -p->matrix.m[10];
        u.lightParam[0] = p->lightParams[0];
        u.lightParam[1] = p->lightParams[1] * 0.01f;
        u.lightParam[2] = p->lightParams[2];
        // 0x5230C0: the box × 1.05 about its centre (the origin + Z × (near + far) / 2)
        const f32 mid = (p->nearPlane + p->farPlane) * 0.5f;
        for (int i = 0; i < 3; i++) u.volumeCentre[i] = p->matrix.m[8 + i] * mid + p->matrix.m[12 + i];
        const f32 half[3] = {p->halfWidth * 1.05f, p->halfHeight * 1.05f, (p->farPlane - p->nearPlane) * 0.5f * 1.05f};
        for (int a = 0; a < 3; a++) {
            for (int i = 0; i < 3; i++) u.volumeAxes[a][i] = p->matrix.m[4 * a + i];
            u.volumeAxes[a][3] = half[a];
        }
        [enc setVertexBytes:&u length:sizeof(u) atIndex:2];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:2];
        [enc setFragmentTexture:texture(p->texture, *assets) atIndex:2];
        [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
        stats.drawCalls++;
    }
    [enc endEncoding];
}

}  // namespace render
