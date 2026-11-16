// The GPU sprite packs' draws: K3D_SpritePack's visual (0x548A90 -> 0x548960) with its GPUSprite
// material (the per-frame update 0x4FC9B0 and the draw setup 0x4FB890), material/GPUSprite.fx.
#include "Render/Metal/renderer_impl.h"

#include <bit>

#include "K3D/Material.h"
#include "K3D/Visibility.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Render {

namespace {

// The feature bits of shaders/material/GPUSprite.metal
constexpr u32 kGsDepthTransparency = 1u << 0;
constexpr u32 kGsTexAnim = 1u << 1;
constexpr u32 kGsTexAnimClamp = 1u << 2;
constexpr u32 kGsSubSprite = 1u << 3;
constexpr u32 kGsRotation = 1u << 4;
constexpr u32 kGsRotationMod = 1u << 5;
constexpr u32 kGsFog = 1u << 6;
constexpr u32 kGsFogToBlack = 1u << 7;
constexpr u32 kGsSmog = 1u << 8;

void set4(f32 out[4], f32 x, f32 y, f32 z, f32 w) { out[0] = x, out[1] = y, out[2] = z, out[3] = w; }

// The constants 0x4FB890 sets for a GPUSprite layer (VS_MatConst c17 from +0xD0, PS_MatConst c5)
// and its defines, with 0x4FC9B0's extrusion axes from the device's inverse view (+0x120: its first
// row the camera's right, its second its up: the view 0x4772B0 pushes is the render camera's with
// its second row, the camera's down, negated). False when the layer's sprites aren't drawn here.
bool gpuSpriteConstants(const LyN::K3D::MaterialLayer::GpuSprite& g, Gear::Vec3 right, Gear::Vec3 up, bool viewFog,
                        GpuSpriteUniforms& u) {
    namespace F = LyN::K3D::GpuSpriteFlags;
    u = {};  // memset(+0xD0, 0, 0xC0)

    // +0xD0: the clock +0xD4 only the no-extrusion path reads
    set4(u.fades, 1.0f / g.nearFade, 0.0f, g.animSpeed, 0.0f);

    // 0x4FBAF5: the extrusion mode (+0x88) -> USE_EXTRUSION_BIT0/1 and f4_ExtCoefOp
    set4(u.extCoefOp, 1.0f, 1.0f, 0.0f, 0.0f);  // +0x120
    u32 bits = 1;
    switch (g.extrusion) {
        case 1:
            bits = 2;
            break;                                       // PLANAR_Z
        case 2:
            bits = 3;
            break;                                       // PLANAR
        case 3:
        case 5:
            set4(u.extCoefOp, 1.0f, 1.0f, 0.0f, 1.0f);
            break;   // standing
        case 4:
        case 6:
            set4(u.extCoefOp, 1.0f, 1.0f, 0.0f, -1.0f);
            break;  // hanging
        case 7:
            bits = 0;
            break;                                       // none: the mesh path
        default:
            break;                                                // 0 and above 7: CONST_AXIS
    }

    if (bits == 0) return false;  // [the no-extrusion path isn't ported: no shipped pack layer uses it]
    u.features[1] = bits;

    // 0x4FC9B0: the axes by the mode (others keep the zeros)
    Gear::Vec3 axis1{}, axis2{};
    switch (g.extrusion) {
        case 0:
            axis1 = right, axis2 = up;
            break;
        case 3:
        case 4:
            axis1 = right, axis2 = {0, 0, 1};
            break;
        case 5:
        case 6: {
            axis1 = right;
            const Gear::Vec3 v{up.x, up.y, up.z + 1.0f};
            const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);  // 0x498C00: zero stays zero
            axis2 = l != 0.0f ? v * (1.0f / l) : Gear::Vec3{};

            break;
        }
        default:
            break;
    }

    set4(u.extrusionDir1Anim, axis1.x, axis1.y, axis1.z, 0.0f);
    set4(u.extrusionDir2, axis2.x, axis2.y, axis2.z, 0.0f);
    set4(u.subSprScale, 0.0f, 0.0f, g.spriteScale[0], g.spriteScale[1]);  // +0x110
    set4(u.scaleSpeed, g.scaleSpeed[0], g.scaleSpeed[1], 0.0f, 0.0f);     // +0x170

    // The cosine and sine series of 2 pi a, a in [-0.5, 0.5] (+0x140, +0x150)
    set4(u.cosSeries, std::bit_cast<f32>(0x3F800000u), std::bit_cast<f32>(0xC19AB6AFu), std::bit_cast<f32>(0x4283E0F9u),
         std::bit_cast<f32>(0xC2A4A9E2u));
    set4(u.sinSeries, std::bit_cast<f32>(0x40CBF12Cu), std::bit_cast<f32>(0xC2255DE7u), std::bit_cast<f32>(0x42A52625u),
         std::bit_cast<f32>(0xC299696Cu));
    set4(u.accelPosRot, g.acceleration[0], g.acceleration[1], g.acceleration[2], g.rotationSpeed);  // +0x100

    // f4_FadeInOut (+0x180): in over fadeIn, out over fadeOut, of the normalised time; none when 0
    if (g.fadeIn == 0.0f)
        u.fadeInOut[0] = 0.0f, u.fadeInOut[2] = 1.0f;
    else
        u.fadeInOut[0] = 1.0f / g.fadeIn, u.fadeInOut[2] = 0.0f;
    if (g.fadeOut == 0.0f)
        u.fadeInOut[1] = 0.0f, u.fadeInOut[3] = 1.0f;
    else
        u.fadeInOut[1] = -1.0f / g.fadeOut, u.fadeInOut[3] = -u.fadeInOut[1];
    u32 f = 0;

    if (g.flags & F::kTexAnim) {
        const u32 cols = g.animTiles[0], rows = g.animTiles[1];
        u.extrusionDir1Anim[3] = 1.0f / f32(i32(cols * rows));          // +0xEC
        u.animConst[0] = f32(i32(cols)) * std::bit_cast<f32>(0x3F7FF972u);  // 0.9999 (DAT_00D250B8)
        u.animConst[1] = f32(i32(rows)) * std::bit_cast<f32>(0x3F7FF972u);
        f |= kGsTexAnim;
        if (g.flags & F::kSubSprite) {
            u.animConst[2] = 1.0f / f32(i32(cols * g.subSprites[0]));
            u.animConst[3] = 1.0f / f32(i32(rows * g.subSprites[1]));
            u.subSprScale[0] = f32(i32(g.subSprites[0]));
            u.subSprScale[1] = f32(i32(g.subSprites[1]));
            f |= kGsSubSprite;
        } else {
            u.animConst[2] = 1.0f / f32(i32(cols));
            u.animConst[3] = 1.0f / f32(i32(rows));
        }

        if (g.flags & F::kTexAnimClamp) f |= kGsTexAnimClamp;
    } else if (g.flags & F::kSubSprite) {
        u.subSprScale[0] = 1.0f / f32(i32(g.subSprites[0]));
        u.subSprScale[1] = 1.0f / f32(i32(g.subSprites[1]));
        f |= kGsSubSprite;
    }

    if (g.flags & F::kDepthTransparency) f |= kGsDepthTransparency;
    if (g.flags & F::kRotation) f |= kGsRotation;
    if (g.flags & F::kRotationMod) f |= kGsRotationMod;

    // USE_FOG kept in the pixel shader's mask with flag 2 (0x4FB94D), on while the view has fog
    // (0x4C96C0); the additive blend states fog to black (0x5AFA10)
    if ((g.flags & F::kFog) && viewFog) f |= kGsFog;

    // USE_SMOG kept with flag 1 (0x4FB923), while the smog buffer exists (0x4C96C0: the shader reads
    // FrameUniforms.smog.z)
    if (g.flags & F::kSmog) f |= kGsSmog;

    // the fog (and smog) colour of the additive blend states is black (the same register, 0x5AFA10)
    if ((f & (kGsFog | kGsSmog)) && (g.blend == 2 || g.blend == 3)) f |= kGsFogToBlack;

    // [DO_DIFFUSE_LIGHTING (flag 4) isn't ported: no shipped GPUSprite layer sets it; its sprites
    // are drawn unlit (times the self-illumination)]
    u.features[0] = f;

    // PS: f4_Params[0] zero, [1] (1, 1, +0x7C, +0x80), f4_Color (+0x68)
    set4(u.params[1], 1.0f, 1.0f, g.selfIllum, g.depthTransparency);
    for (int i = 0; i < 4; i++) u.color[i] = g.color[i];
    return true;
}

}  // namespace

void Renderer::setSpritePacks(LyN::K3D::SpritePackManager* packs) { impl_->spritePacks = packs; }

id<MTLBuffer> Renderer::Impl::buildGpuSprites(const Camera& cam, std::vector<LyN::K3D::SpriteRecord>& sprites,
                                              std::vector<GpuSpriteDraw>& draws, bool viewFog) {
    if (!spritePacks || !assets || debug.noParticles || Gear::switchGet("ZD_NO_GPU_SPRITES")) return nil;
    const Gear::Vec3 forward = cam.forward(), right = cam.right();
    const Gear::Vec3 up = Gear::cross(right, forward);
    const f64 clock = spritePacks->clock();

    for (const auto& group : spritePacks->groups()) {
        auto mta = assets->material(group->materialKey);
        if (!mta || mta->layers.empty() || !mta->layers[0].isClass("GPUSprite")) continue;
        const LyN::K3D::MaterialLayer& layer = mta->layers[0];
        GpuSpriteUniforms base;
        if (!gpuSpriteConstants(layer.gpuSprite, right, up, viewFog, base)) continue;
        worldViewProj(Gear::Mat4::identity().m, base.viewProj);  // the pack's world (0x4791A0's identity)

        // 0x4FB8FE: the texture when its key and enable are set, else the device's default (white)
        const u32 tex = layer.slotKey(0);
        id<MTLTexture> diffuse = tex ? texture(tex, *assets) : white;

        // 0x4FBA36: +0x5C 0..3 the blend states 0x25..0x28, else 0
        const u32 blend = layer.gpuSprite.blend <= 3 ? layer.gpuSprite.blend + 1 : 0;
        for (const auto& packPtr : group->packs) {
            LyN::K3D::SpritePack& pack = *packPtr;
            if (pack.count() == 0) continue;
            if (!viewSees(pack.viewportMask())) continue;  // the pack item's viewport bits (0x47D820)

            // The item's volume is the pack's box, its sectors those the box overlaps (0x4EBE80)
            const Gear::Vec3 lo = pack.boxMin(), hi = pack.boxMax();
            const Gear::Vec3 center = (lo + hi) * 0.5f;
            if (debug.sectors) {
                LyN::K3D::SectorList sectors;
                if (sectorSystem) {
                    LyN::K3D::WorldBox wb;
                    wb.center = center;
                    wb.half = (hi - lo) * 0.5f;
                    sectors = sectorSystem->objectSectors(0xFF, {}, &wb, false, center);
                }

                if (!sectorView.acceptsBox(sectors, lo, hi)) continue;
            }

            // 0x548A90: the expired sprites dropped (0x4EBE20 at the pack's time), then its ring
            // drawn from the oldest, in up to two ranges (0x548960), at the pack's time (f3_ExtraParam)
            pack.drawRetire(clock);
            if (pack.count() == 0) continue;
            GpuSpriteDraw d;
            d.first = u32(sprites.size());
            for (u32 i = 0, slot = pack.head(); i < pack.count();
                 i++, slot = (slot + 1) % LyN::K3D::SpritePack::kCapacity)
                sprites.push_back(pack.at(slot));
            d.count = pack.count();
            d.center = center;
            d.blend = blend;
            d.diffuse = diffuse;
            d.uniforms = base;
            d.uniforms.extraParam[0] = pack.age(clock);
            draws.push_back(d);
        }
    }

    if (Gear::switchGet("ZD_LOG_GPU_SPRITES"))
        LOG_INFO("gpu sprites: %zu draws, %zu sprites, clock %.3f", draws.size(), sprites.size(), clock);
    if (sprites.empty()) return nil;
    return frameBuffers.take(device, shFrameStamp, sprites.data(), sprites.size() * sizeof(LyN::K3D::SpriteRecord));
}

}  // namespace Host::Render
