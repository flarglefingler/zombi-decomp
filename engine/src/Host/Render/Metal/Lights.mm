// Lights (Metal renderer): the lights of the frame and what is done with them.
//   - the scene's light list (setLights) and the run-time objects' light items after it (collectLightItems): each omni
//     or spot light becomes a GpuLight (makeLight) and, for a shadowed spot, a shadow map job, a projected texture and
//     a shaft (addLight); each environment light becomes a GpuLight and an EnvLight (addEnvLight)
//   - the light bounding volumes, the tiled light culling (cullLights) and the forward light pick of a draw
//     (collectForwardLights, pickForwardLights)
//   - the environment lights' capture into a pool of cubes (prepareEnvLights, captureEnvLight)
// Specified by: docs/known-bugs.md (the cone box's slip in `reaches`), T167, T221, T314, OT-0519, OT-0525.
#include "Render/Metal/RendererImpl.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

namespace Host::Render {

namespace {

// The light types as GpuLight::misc[0] holds them (LyN::K3D::LightType, 0x4B1490 box, 0x4B30E0 spheric and
// 0x4B1AB0 infinite for the environment ones).
constexpr u32 kLightTypeOmni = u32(LyN::K3D::LightType::Omni);
constexpr u32 kLightTypeSpot = u32(LyN::K3D::LightType::Spot);
constexpr u32 kLightTypeBoxEnv = u32(LyN::K3D::LightType::BoxEnv);
constexpr u32 kLightTypeSphericEnv = u32(LyN::K3D::LightType::SphericEnv);
constexpr u32 kLightTypeInfiniteEnv = u32(LyN::K3D::LightType::InfiniteEnv);

// Bits of a light's render mask (mu32_EditableRenderMask, +0xC0): the view's deferred list (0x4000, drawn by
// 0x4AEF60), its forward list (0x8000), and either of them.
constexpr u32 kDeferredListMask = 0x4000;
constexpr u32 kForwardListMask = 0x8000;
constexpr u32 kAnyListMask = 0xC000;

// The light flag USE_SHADOW_MASK (0x4B5060): a first texture (+0xD4) is projected through the shadow term.
constexpr u32 kUseShadowMaskFlag = 0x400;

// The shaft gate of a deferred spot (0x4AEF60: flags 0x240): it casts shadows and has a shaft.
constexpr u32 kShadowedShaftFlags = LyN::K3D::LightFlags::kCastShadows | LyN::K3D::LightFlags::kLightShaft;

// What the forward pick (0x4CF280) takes per draw: 3 omni, 6 spot and 2 box environment lights.
constexpr u32 kForwardOmniSlots = 3;
constexpr u32 kForwardSpotSlots = 6;
constexpr u32 kForwardEnvSlots = 2;

// The spheres of the tiled culling: a little larger than the lights' reach so that depth precision never drops a
// pixel the light touches. [ours, not the game's]
constexpr f32 kCullRadiusScale = 1.01f;
constexpr f32 kCullRadiusPad = 0.05f;
constexpr f32 kCullDepthScale = 0.002f;

// setBytes takes at most 4 KiB; the spheres of more lights than that go in a buffer of the frame's own.
constexpr size_t kSetBytesLimit = 4096;
constexpr NSUInteger kMinBufferBytes = 4;

// The Rec. 601 luminance weights (0x506EB0) and the brightness below which a light is not collected (1/255).
constexpr f32 kLuminanceRed = 0.299f;
constexpr f32 kLuminanceGreen = 0.587f;
constexpr f32 kLuminanceBlue = 0.114f;
constexpr f32 kBrightThreshold = 1.0f / 255.0f;

// Distances: an infinite environment light reaches everywhere; the cone bounds' angle that counts as a line; the gaps
// that keep a near radius or angle strictly under its far one; the shader's gap between far and near.
constexpr f32 kEverywhereReach = 1e30f;
constexpr f32 kConeAngleEpsilon = 1e-7f;
constexpr f32 kEnvNearGap = 0.001f;
constexpr f32 kSpotAngleGap = 0.001f;
constexpr f32 kFarNearGap = 0.0001f;

// The shadow camera of a spot (0x49D6C0, 0x4B4290): a square frustum of at most 3 rad (2 x bigAlpha) from far / 100
// to far (the raw +0x1C, not far'), far at least 0.01.
constexpr f32 kShadowMinFar = 0.01f;
constexpr f32 kShadowNearRatio = 0.01f;
constexpr f32 kShadowMaxFieldOfView = 3.0f;
constexpr f32 kShadowBiasTexelDivisor = 64.0f;  // biasTexels = bAD / 64 x tan(bigAlpha)

// The shaft's volume (0x5063D0: x 1.05 on the angle and the length) and colour (f_ShaftIntensity x 0.05, 0x4C8510
// f4_ModParam's scale modulator x 4).
constexpr f32 kShaftVolumeScale = 1.05f;
constexpr f32 kShaftIntensityScale = 0.05f;
constexpr f32 kShaftScaleModulatorFactor = 4.0f;
constexpr f32 kByteMax = 255.0f;
constexpr u32 kAlphaShift = 24;

// The environment captures: the cube's faces and the levels of the capture cubes (0x4B2C90, 0x4B1CC0).
constexpr u32 kCubeFaceCount = 6;
constexpr u32 kEnvCaptureLevels = 5;
constexpr f32 kCaptureFieldOfView = 1.5707964f;  // 90 degrees
constexpr f32 kCaptureCullScale = 1.05f;  // [I] the cull distance (the light's +0x20) is widened by 5 percent
constexpr f32 kEnvFilterOffset = 0.02f;  // f4_Offset.x = 2^level x 0.02 x the light's filter (+0x04)
constexpr u32 kByteMask = 0xFF;
constexpr int kBitsPerByte = 8;

// The corners of a box and the floats of a matrix.
constexpr int kBoxCornerCount = 8;
constexpr int kMatrixFloats = 16;

// The first 400 draws that overflow the forward pick are logged (ZD_LOG_FORWARD_FULL).
constexpr int kForwardFullLogLimit = 400;

// The kinds ZD_LOG_LIGHT_KINDS counts: one per value of the .lig's +0x91 byte (T221).
constexpr int kLightKindCount = 256;

LightBounds sphereBounds(Gear::Vec3 center, f32 radius) {
    LightBounds bounds;
    bounds.min = bounds.max = center;
    bounds.radius = radius;

    return bounds;
}

LightBounds coneBounds(Gear::Vec3 apex, Gear::Vec3 axis, f32 length, f32 angle) {
    LightBounds bounds;
    bounds.box = true;
    axis = Gear::normalize(axis);
    const f32 nearDiscRadius = length * std::sin(angle);
    const f32 nearDiscDistance = length * std::cos(angle);
    const f32 farDiscRadius =
        angle <= kConeAngleEpsilon ? 0.0f : nearDiscRadius - (length - nearDiscDistance) / std::tan(angle);
    const Gear::Vec3 span{std::sqrt(std::max(0.0f, 1.0f - axis.x * axis.x)),
                          std::sqrt(std::max(0.0f, 1.0f - axis.y * axis.y)),
                          std::sqrt(std::max(0.0f, 1.0f - axis.z * axis.z))};

    Gear::Mat4 world;  // the object's matrix as 0xB79080 reads it: the +Y row and the position
    world.m[4] = axis.x;
    world.m[5] = axis.y;
    world.m[6] = axis.z;
    world.m[12] = apex.x;
    world.m[13] = apex.y;
    world.m[14] = apex.z;
    bounds.volume = LyN::K3D::CullVolume::spot(world, LyN::K3D::ConeShape::make(length, angle));

    bounds.min = bounds.max = apex;
    const std::pair<f32, f32> discs[2] = {{nearDiscDistance, nearDiscRadius}, {length, farDiscRadius}};
    for (auto [distance, radius] : discs) {
        const Gear::Vec3 center = apex + axis * distance;
        bounds.min = {std::min(bounds.min.x, center.x - span.x * radius),
                      std::min(bounds.min.y, center.y - span.y * radius),
                      std::min(bounds.min.z, center.z - span.z * radius)};
        bounds.max = {std::max(bounds.max.x, center.x + span.x * radius),
                      std::max(bounds.max.y, center.y + span.y * radius),
                      std::max(bounds.max.z, center.z + span.z * radius)};
    }

    return bounds;
}

// Whether a light's bounds reach a draw's bounding sphere. Sphere against sphere is 0xB66E20
// (strictly closer than the sum of the radii). The cone's box against the sphere is 0xB79420,
// which keeps the original's slip: a sphere beyond the box's +x face restarts the squared
// distance instead of adding to it (known-bugs.md), so that test passes a little more often.
bool reaches(const LightBounds& bounds, Gear::Vec3 center, f32 radius) {
    if (!bounds.box) {
        const Gear::Vec3 offset = center - bounds.min;
        const f32 radiusSum = bounds.radius + radius;
        return Gear::dot(offset, offset) < radiusSum * radiusSum;
    }

    f32 gap = bounds.min.x - center.x;
    f32 distanceSquared = gap > 0 ? gap * gap : 0.0f;

    gap = bounds.min.y - center.y;
    if (gap > 0) distanceSquared += gap * gap;

    gap = bounds.min.z - center.z;
    if (gap > 0) distanceSquared += gap * gap;

    gap = center.x - bounds.max.x;
    if (gap > 0) distanceSquared = gap * gap;  // the slip: = where the other faces add

    gap = center.y - bounds.max.y;
    if (gap > 0) distanceSquared += gap * gap;

    gap = center.z - bounds.max.z;
    if (gap > 0) distanceSquared += gap * gap;

    return distanceSquared < radius * radius;
}

// Whether a light's bounds reach a draw's world box (the light volume's vt+0x4C): a sphere against the box
// is 0xB66C70 (the squared distance from its centre to the box, strictly below the radius squared), the cone's
// box against the box 0xB79390 (the boxes overlap, edges included).
bool reachesBox(const LightBounds& bounds, Gear::Vec3 boxLow, Gear::Vec3 boxHigh) {
    if (!bounds.box) {
        const Gear::Vec3 center = bounds.min;
        f32 distanceSquared = 0;
        if (boxLow.x - center.x > 0) distanceSquared += (boxLow.x - center.x) * (boxLow.x - center.x);
        if (boxLow.y - center.y > 0) distanceSquared += (boxLow.y - center.y) * (boxLow.y - center.y);
        if (boxLow.z - center.z > 0) distanceSquared += (boxLow.z - center.z) * (boxLow.z - center.z);
        if (center.x - boxHigh.x > 0) distanceSquared += (center.x - boxHigh.x) * (center.x - boxHigh.x);
        if (center.y - boxHigh.y > 0) distanceSquared += (center.y - boxHigh.y) * (center.y - boxHigh.y);
        if (center.z - boxHigh.z > 0) distanceSquared += (center.z - boxHigh.z) * (center.z - boxHigh.z);

        return distanceSquared < bounds.radius * bounds.radius;
    }

    return !(bounds.max.x < boxLow.x || boxHigh.x < bounds.min.x || bounds.max.y < boxLow.y ||
             boxHigh.y < bounds.min.y || bounds.max.z < boxLow.z || boxHigh.z < bounds.min.z);
}

// 0x506EB0: the colour's luminance x |multiplier|, which the view's collection (0x4A93C0 -> 0x505630)
// compares with 1/255 for a light in the deferred (render mask 0x4000) or the forward (0x8000) list.
bool bright(const LyN::K3D::Light& light) {
    const Gear::Vec3 rgb = light.rgb();
    const f32 luminance = kLuminanceRed * rgb.x + kLuminanceGreen * rgb.y + kLuminanceBlue * rgb.z;

    return luminance * std::fabs(light.multiplier) >= kBrightThreshold;
}

// Whether the view's collection takes a light: in a list, and bright enough. A light driven to 0 costs
// nothing, not even a shadow map.
bool collected(const LyN::K3D::Light& light) { return bright(light) && (light.editableRenderMask & kAnyListMask) != 0; }

}  // namespace

// An environment light: box (0x4B1490, a cubemap applied inside a box), spheric (0x4B30E0,
// inside a sphere) or infinite (0x4B1AB0, everywhere). The cubemap is picked per frame
// (prepareEnvLights: misc.z).
void Renderer::Impl::addEnvLight(const LyN::K3D::SceneLight& sceneLight, LyN::K3D::Assets& assets) {
    const LyN::K3D::Light& light = *sceneLight.light;
    GpuLight gpuLight{};
    gpuLight.position[0] = sceneLight.position.x;
    gpuLight.position[1] = sceneLight.position.y;
    gpuLight.position[2] = sceneLight.position.z;
    gpuLight.normalAtt[0] = light.env.twist;  // the intensity is the view's (FrameUniforms.lighting.y)

    if (light.type == LyN::K3D::LightType::BoxEnv) {
        const Gear::Vec3 nearCorner = light.boxNear;
        const Gear::Vec3 farCorner = light.boxFar;
        gpuLight.info[0] = std::min(nearCorner.x, farCorner.x - kEnvNearGap);
        gpuLight.info[1] = std::min(nearCorner.y, farCorner.y - kEnvNearGap);
        gpuLight.info[2] = std::min(nearCorner.z, farCorner.z - kEnvNearGap);
        gpuLight.direction[0] = farCorner.x;
        gpuLight.direction[1] = farCorner.y;
        gpuLight.direction[2] = farCorner.z;

        Gear::Mat4 toBox;  // rows: the object's unit axes
        for (int axis = 0; axis < 3; axis++) {
            Gear::Vec3 unitAxis = Gear::normalize(
                {sceneLight.transform.at(0, axis), sceneLight.transform.at(1, axis), sceneLight.transform.at(2, axis)});
            toBox.at(axis, 0) = unitAxis.x;
            toBox.at(axis, 1) = unitAxis.y;
            toBox.at(axis, 2) = unitAxis.z;
        }

        copyMatrix(toBox, gpuLight.shadowViewProj);
    } else if (light.type == LyN::K3D::LightType::SphericEnv) {
        // f4_LightInfo.xy (0x4B30E0): on the squared distance, 1 inside near', 0 at far
        const f32 farRadius = light.farRadius;
        const f32 nearRadius = std::min(light.nearRadius, farRadius - kEnvNearGap);
        gpuLight.info[0] = -1.0f / (farRadius * farRadius - nearRadius * nearRadius);
        gpuLight.info[1] = -(gpuLight.info[0] * farRadius * farRadius);
    }

    gpuLight.misc[0] = u32(light.type);
    gpuLight.misc[1] = light.flags;

    EnvLight envLight;
    envLight.light = u32(lights.size());
    envLight.data = sceneLight.light;
    envLight.name = assets.library().nameOf(sceneLight.objectKey);
    if (light.env.cubemap) {
        if (id<MTLTexture> cube = texture(light.env.cubemap, assets); cube && cube.textureType == MTLTextureTypeCube)
            envLight.baked = cube;
    }

    envLight.capturePosition = sceneLight.position + light.env.offset;

    // (an if chain here compiles to other instructions: the nested ternary stays)
    envLight.reach = light.type == LyN::K3D::LightType::BoxEnv       ? boxReach(gpuLight)
                     : light.type == LyN::K3D::LightType::SphericEnv ? light.farRadius
                                                                     : -1.0f;
    envLights.push_back(envLight);
    lights.push_back(gpuLight);
}

// How far from its position a deferred light can add anything, for culling (< 0: nowhere).
f32 Renderer::Impl::lightReach(const GpuLight& gpuLight) {
    if (isEnvLight(gpuLight)) {  // nothing without a map this frame
        if (gpuLight.misc[2] == 0) return -1.0f;
        if (gpuLight.misc[0] == kLightTypeBoxEnv) return boxReach(gpuLight);
        if (gpuLight.misc[0] == kLightTypeSphericEnv) return std::sqrt(gpuLight.info[1] / -gpuLight.info[0]);  // far
        return kEverywhereReach;  // infinite
    }

    return -gpuLight.info[1] / gpuLight.info[0];  // omni, spot: the far radius (distance attenuation is 0 beyond)
}

// A box environment light's reach: the farthest corner of its outer box.
f32 Renderer::Impl::boxReach(const GpuLight& gpuLight) {
    {
        Gear::Mat4 toBox;
        std::copy(gpuLight.shadowViewProj, gpuLight.shadowViewProj + kMatrixFloats, toBox.m);
        const Gear::Mat4 fromBox = toBox.inverse();
        const Gear::Vec3 origin = fromBox.transformPoint({0, 0, 0});
        f32 reach = 0;

        for (int corner = 0; corner < kBoxCornerCount; corner++) {
            const Gear::Vec3 cornerPoint{(corner & 1) ? gpuLight.direction[0] : -gpuLight.direction[0],
                                         (corner & 2) ? gpuLight.direction[1] : -gpuLight.direction[1],
                                         (corner & 4) ? gpuLight.direction[2] : -gpuLight.direction[2]};

            reach = std::max(reach, Gear::length(fromBox.transformPoint(cornerPoint) - origin));
        }

        return reach;
    }
}

// Per 16x16 tile, the lights that reach it (zd/lighting/lightCulling.hlsl), for ps_Main_Lighting2D.
void Renderer::Impl::cullLights(id<MTLCommandBuffer> commandBuffer, const std::vector<GpuLight>& frameLights,
                                const Camera& camera, const Gear::Mat4& proj, u32 width, u32 height) {
    const u32 count = u32(std::min<size_t>(frameLights.size(), kMaxCulledLights));
    const u32 words = (count + 31) / 32;
    const u32 tilesX = (width + kLightTileSize - 1) / kLightTileSize;
    const u32 tilesY = (height + kLightTileSize - 1) / kLightTileSize;
    const NSUInteger bytes = std::max<NSUInteger>(NSUInteger(tilesX) * tilesY * words * sizeof(u32), kMinBufferBytes);

    if (tileMasks.length < bytes) tileMasks = [device newBufferWithLength:bytes options:MTLResourceStorageModePrivate];
    if (count == 0) return;

    // Bounding spheres in view space, a little larger than the lights' reach so that depth
    // precision never drops a pixel the light touches.
    const Gear::Mat4 view = camera.view();
    std::vector<std::array<f32, 4>> viewSpheres(count);
    for (u32 i = 0; i < count; i++) {
        const GpuLight& gpuLight = frameLights[i];
        const Gear::Vec3 center =
            view.transformPoint({gpuLight.position[0], gpuLight.position[1], gpuLight.position[2]});
        f32 reach = lightReach(gpuLight);

        if (i < lightRenderMask.size() && !(lightRenderMask[i] & kDeferredListMask)) reach = -1;  // forward list only
        if (i < lightHidden.size() && lightHidden[i]) reach = -1;  // in no sector the view reaches

        const f32 sphereRadius =
            reach < 0 ? -1.0f : reach * kCullRadiusScale + kCullRadiusPad + std::fabs(center.z) * kCullDepthScale;
        viewSpheres[i] = {center.x, center.y, center.z, sphereRadius};
    }

    LightCullUniforms cullUniforms{};
    cullUniforms.proj[0] = proj.at(0, 0);
    cullUniforms.proj[1] = proj.at(1, 1);
    cullUniforms.proj[2] = proj.at(2, 2);  // depth = (A z + B) / -z, so view depth -z = B / (depth + A)
    cullUniforms.proj[3] = proj.at(2, 3);
    cullUniforms.viewport[0] = f32(width);
    cullUniforms.viewport[1] = f32(height);
    cullUniforms.viewport[2] = 1.0f / f32(width);
    cullUniforms.viewport[3] = 1.0f / f32(height);
    cullUniforms.counts[0] = count;
    cullUniforms.counts[1] = words;
    cullUniforms.counts[2] = tilesX;
    cullUniforms.counts[3] = debug.lightCulling ? 1 : 0;

    id<MTLComputeCommandEncoder> encoder = beginCompute(commandBuffer, "light culling");
    [encoder setComputePipelineState:lightCullPass];
    [encoder setBytes:&cullUniforms length:sizeof(cullUniforms) atIndex:0];
    if (viewSpheres.size() * sizeof(viewSpheres[0]) <= kSetBytesLimit) {
        [encoder setBytes:viewSpheres.data() length:viewSpheres.size() * sizeof(viewSpheres[0]) atIndex:1];
    } else {
        // (a buffer of the frame's own: the spheres of more than 4 KiB's worth of lights are too many for setBytes)
        [encoder setBuffer:frameBuffers.take(device, shFrameStamp, viewSpheres.data(),
                                             viewSpheres.size() * sizeof(viewSpheres[0]))
                    offset:0
                   atIndex:1];
    }

    [encoder setBuffer:tileMasks offset:0 atIndex:2];
    [encoder setTexture:zReadRT atIndex:0];  // GBufferZRead
    [encoder dispatchThreadgroups:MTLSizeMake(tilesX, tilesY, 1)
            threadsPerThreadgroup:MTLSizeMake(kLightTileSize, kLightTileSize, 1)];
    [encoder endEncoding];
}

// An omni or spot light's constants (0x4AF640 / 0x4AFD20), without its shadow map.
GpuLight Renderer::Impl::makeLight(const LyN::K3D::Light& light, Gear::Vec3 position, Gear::Vec3 direction) {
    GpuLight gpuLight{};
    f32 intensity = std::fabs(light.multiplier);  // flag 8 lights also take the view's light factor (shader)
    Gear::Vec3 rgb = light.rgb();

    gpuLight.position[0] = position.x;
    gpuLight.position[1] = position.y;
    gpuLight.position[2] = position.z;
    gpuLight.position[3] = light.shadowParams[0];
    gpuLight.color[0] = rgb.x * intensity;
    gpuLight.color[1] = rgb.y * intensity;
    gpuLight.color[2] = rgb.z * intensity;
    gpuLight.color[3] = 1.0f;  // shadow distance fade: computed per frame by the engine, not decoded

    // Distance attenuation: full up to near, zero at far.
    f32 farRadius = std::max(light.nearRadius + kFarNearGap, light.farRadius);
    gpuLight.info[0] = -1.0f / (farRadius - light.nearRadius);
    gpuLight.info[1] = farRadius / (farRadius - light.nearRadius);
    if (light.type == LyN::K3D::LightType::Spot) {
        f32 littleAngle = std::min(light.littleAlpha, light.bigAlpha - kSpotAngleGap);
        f32 cosLittle = std::cos(littleAngle);
        f32 cosBig = std::cos(light.bigAlpha);

        gpuLight.info[2] = 1.0f / (cosLittle - cosBig);
        gpuLight.info[3] = -cosBig / (cosLittle - cosBig);
    }

    gpuLight.direction[0] = direction.x;
    gpuLight.direction[1] = direction.y;
    gpuLight.direction[2] = direction.z;
    gpuLight.direction[3] = light.shadowParams[1];
    gpuLight.normalAtt[0] = light.normalAttFactor;
    gpuLight.misc[0] = u32(light.type);
    gpuLight.misc[1] = light.flags;
    gpuLight.misc[3] = light.multiplier < 0 ? 1 : 0;

    return gpuLight;
}

// The view's forward list for this frame (collectForwardLights): the lights with render mask
// 0x8000 (the scene's, then the run-time objects' items) whose bounding volume (0x506800: a spot's
// is the box around its cone, not a sphere of its far radius) reaches the view frustum, in list
// order. That the collection culls lights by that volume and in that order is inferred; the game
// adds them sector by sector in traversal order (0x4A2230), sector 0 last (the run-time objects'
// so far), which isn't mirrored.
void Renderer::Impl::collectForwardLights(const std::vector<GpuLight>& frameList, const Frustum& frustum) {
    viewForward.clear();
    viewForwardLights = &frameList;
    for (u32 i = 0; i < lights.size() && i < lightRenderMask.size(); i++) {
        if (!(lightRenderMask[i] & kForwardListMask)) continue;
        if (i < lightHidden.size() && lightHidden[i]) continue;  // not collected: its sectors aren't reached

        const GpuLight& gpuLight = lights[i];
        const LightBounds& bounds = lightBounds[i];
        if (gpuLight.misc[0] == kLightTypeSphericEnv || gpuLight.misc[0] == kLightTypeInfiniteEnv)
            continue;  // not forward lights (see pickForwardLights)

        if (gpuLight.misc[0] == kLightTypeBoxEnv) {
            const Gear::Vec3 lightPosition{gpuLight.position[0], gpuLight.position[1], gpuLight.position[2]};
            if (!frustum.overlaps(lightPosition, boxReach(gpuLight))) continue;
        } else if (bounds.box ? !frustum.overlapsBox(bounds.min, bounds.max)
                              : !frustum.overlaps(bounds.min, bounds.radius)) {
            continue;
        }

        viewForward.push_back({i, bounds, lightMaskOf[i], lightCollectionRank(i)});
    }

    // The list is filled sector pair by pair in the order the traversal recorded them (0x47DDD0 -> 0x47D820), a
    // light joining at the first pair that holds it, and within one pair in its sector's array order (the items
    // sorted by view distance, the later registered of equal ones first, 0x4A1CC0; every light's is 10000): the
    // same order as the deferred list's (lightCollectionRank). A draw reached by more lights than the 3 omni / 6 spot
    // slots is the only place the order shows.
    std::stable_sort(
        viewForward.begin(), viewForward.end(),
        [](const ForwardCandidate& left, const ForwardCandidate& right) { return left.rank < right.rank; });
}

// A scene draw's forward lights: its volume's world box when it has a box volume, else its bounding sphere.
ForwardLights Renderer::Impl::pickForwardLightsFor(const DrawItem& draw) const {
    const Gear::Vec3 worldBox[2] = {draw.boundsMin, draw.boundsMax};
    const f32 radius = draw.bvRadius > 0 ? draw.bvRadius : draw.radius;

    return pickForwardLights(draw.center, radius, draw.lightMask, draw.boxVolume ? worldBox : nullptr);
}

// The forward lights of a draw (0x4CF280): the view's forward list in order, keeping the
// lights that share a bit of the draw's light mask (the .vii's) and whose volume reaches the
// draw's: its world box (`box`, the volume's vt+0x38 against the lights' vt+0x4C: a visual's
// stored box has the volume flag +4 bit 0 clear in every shipped mesh) or, without one (a sphere
// volume, a run-time visual, a particle system), its bounding sphere (vt+0x40 against the lights'
// vt+0x48; the geometry's sphere, 0xB669F0; see LightBounds): the first
// 3 omni, 6 spot and 2 box environment lights. Of the two environment lights, those without a
// cubemap this frame are then dropped (0x4CEA10). The picker also takes infinite environment
// lights (type 8) for those slots, and one of them replaces the others (0x4CEA10, BOX_ENV1
// alone: BOX_ENV_INFINITE); no shipped infinite light is in the forward list and the PC cache
// has no such variant, so the engine leaves them out (collectForwardLights).
ForwardLights Renderer::Impl::pickForwardLights(Gear::Vec3 center, f32 radius, u8 mask, const Gear::Vec3* box) const {
    ForwardLights picked;
    u32 omniLights[kForwardOmniSlots];
    u32 spotLights[kForwardSpotSlots];
    u32 envCount = 0;
    u32 envKept = 0;
    u32 omniCount = 0;
    u32 spotCount = 0;
    u32 overflowOmnis = 0;
    u32 overflowSpots = 0;

    for (const ForwardCandidate& candidate : viewForward) {
        if (!(candidate.mask & mask)) continue;

        const u32 lightIndex = candidate.index;
        const GpuLight& gpuLight = (*viewForwardLights)[lightIndex];
        const Gear::Vec3 lightPosition{gpuLight.position[0], gpuLight.position[1], gpuLight.position[2]};

        if (gpuLight.misc[0] == kLightTypeBoxEnv) {  // box environment light: the sphere against its outer box
            if (envCount == kForwardEnvSlots) continue;

            Gear::Mat4 toBox;
            std::copy(gpuLight.shadowViewProj, gpuLight.shadowViewProj + kMatrixFloats, toBox.m);
            if (box) {
                // A box volume against a box volume (0xB720E0): the outer box's world box (0xB70350: its centre,
                // its half-size through the absolute values of the axes) against the draw's, edges included
                Gear::Vec3 halfSize{};
                for (int k = 0; k < 3; k++) {
                    halfSize.x += std::fabs(toBox.at(k, 0)) * gpuLight.direction[k];
                    halfSize.y += std::fabs(toBox.at(k, 1)) * gpuLight.direction[k];
                    halfSize.z += std::fabs(toBox.at(k, 2)) * gpuLight.direction[k];
                }

                if (box[0].x > lightPosition.x + halfSize.x || lightPosition.x - halfSize.x > box[1].x ||
                    box[0].y > lightPosition.y + halfSize.y || lightPosition.y - halfSize.y > box[1].y ||
                    box[0].z > lightPosition.z + halfSize.z || lightPosition.z - halfSize.z > box[1].z)
                    continue;
            } else {
                const Gear::Vec3 offset = toBox.transformPoint(center) - toBox.transformPoint(lightPosition);
                const f32 absOffset[3] = {std::fabs(offset.x), std::fabs(offset.y), std::fabs(offset.z)};
                f32 outside = 0;

                for (int k = 0; k < 3; k++)
                    outside += std::pow(std::max(absOffset[k] - gpuLight.direction[k], 0.0f), 2.0f);

                if (outside > radius * radius) continue;
            }

            envCount++;
            if (lightIndex < envCubeOf.size() && envCubeOf[lightIndex]) picked.env[envKept++] = lightIndex + 1;
            continue;
        }

        if (box ? !reachesBox(candidate.bounds, box[0], box[1]) : !reaches(candidate.bounds, center, radius)) continue;

        if (gpuLight.misc[0] == kLightTypeSpot) {
            if (spotCount < kForwardSpotSlots) {
                spotLights[spotCount++] = lightIndex;
            } else {
                overflowSpots++;
            }
        } else if (omniCount < kForwardOmniSlots) {
            omniLights[omniCount++] = lightIndex;
        } else {
            overflowOmnis++;
        }
    }

    if (Gear::switchGet("ZD_LOG_FORWARD_FULL") && (overflowSpots || overflowOmnis)) {
        static int loggedCount = 0;
        if (loggedCount++ < kForwardFullLogLimit)
            Gear::traceWrite(Gear::Channel::ForwardFull,
                             "forward pick full, draw centre %.1f %.1f %.1f: omni %u (+%u), spot %u (+%u)\n", center.x,
                             center.y, center.z, omniCount, overflowOmnis, spotCount, overflowSpots);
    }

    for (u32 k = 0; k < omniCount; k++) picked.index[picked.omni++] = omniLights[k];
    for (u32 k = 0; k < spotCount; k++) picked.index[picked.omni + picked.spot++] = spotLights[k];

    return picked;
}

// A scene light's multiplier changed by its level object's light modifier (MDF_Setf 1, 0x7E8750 ->
// 0x505220: the render side's +0xB0): its colour (makeLight's |multiplier|), its subtractive bit
// and its shaft's colour follow, an environment light's capture is taken again with it. The view's
// collection tests it again (setObjectPlacements).
void Renderer::Impl::staticLightMultiplierSet(size_t index, f32 multiplier) {
    LightSource& source = lightSources[index];
    if (source.multiplier == multiplier) return;

    source.multiplier = multiplier;
    GpuLight& gpuLight = lights[index];
    if (isEnvLight(gpuLight)) {
        // An environment light's capture is multiplied by its colour x multiplier (f4_EnvColor, 0x4B1CC0): the
        // next listing captures it again with the new one
        for (EnvLight& envLight : envLights) {
            if (envLight.light == index && envLight.pool >= 0) envPool[envLight.pool].serial++;
        }

        return;
    }

    if (gpuLight.misc[0] != kLightTypeOmni && gpuLight.misc[0] != kLightTypeSpot) return;

    const f32 intensity = std::fabs(multiplier);
    gpuLight.color[0] = source.rgb.x * intensity;
    gpuLight.color[1] = source.rgb.y * intensity;
    gpuLight.color[2] = source.rgb.z * intensity;
    gpuLight.misc[3] = multiplier < 0 ? 1 : 0;
    if (gpuLight.misc[2] > 0 && gpuLight.misc[2] <= shadowJobs.size()) {
        ShadowJob& shadowJob = shadowJobs[gpuLight.misc[2] - 1];
        if (shadowJob.shaft >= 0) {
            for (int i = 0; i < 4; i++) shadowJob.shaftColor[i] = shadowJob.shaftPerMultiplier[i] * intensity;
        }
    }
}

// A light's masks, sectors and bounding volume, next to its GpuLight (the last in `lights`).
void Renderer::Impl::recordLight(const LyN::K3D::SceneLight& sceneLight, const LyN::K3D::Light& light) {
    lightRenderMask.resize(lights.size(), 0);
    lightMaskOf.resize(lights.size(), 0);
    lightSectors.resize(lights.size());
    lightViewports.resize(lights.size(), kItemViewports);
    lightViewports.back() = light.viewportVisibility;  // 0x505910: +0x1C = +0x88
    lightRenderMask.back() = light.editableRenderMask;
    lightMaskOf.back() = light.lightMask;
    lightSectors.back() = sceneLight.sectors;
    lightObjects.resize(lights.size(), 0);
    lightObjects.back() = sceneLight.objectKey;
    lightSources.resize(lights.size());
    lightSources.back() = {sceneLight.ligKey, light.rgb(), light.multiplier};
    lightBounds.resize(lights.size());
    if (light.type == LyN::K3D::LightType::Spot) {
        lightBounds.back() = coneBounds(sceneLight.position, sceneLight.direction, light.farRadius, light.bigAlpha);
    } else if (light.type == LyN::K3D::LightType::Omni) {
        lightBounds.back() = sphereBounds(sceneLight.position, light.farRadius);
    }
}

// An omni or spot light placed at `sceneLight` with the light's values `light` (the scene's .lig, or a run-time
// item's with its multiplier and flags): its GpuLight, and for a shadowed spot its shadow map, its
// projected texture and its shaft.
//
// Kept whole (about 140 lines): its three steps (the shadow job, the projected texture, the shaft) share the
// GpuLight, the shadow camera's matrices and the far radius, and cutting them into functions would need new
// members in RendererImpl.h or free functions taking the whole renderer.
void Renderer::Impl::addLight(const LyN::K3D::SceneLight& sceneLight, const LyN::K3D::Light& light,
                              LyN::K3D::Assets& assets) {
    GpuLight gpuLight = makeLight(light, sceneLight.position, sceneLight.direction);
    const f32 farRadius = std::max(light.nearRadius + kFarNearGap, light.farRadius);
    if (light.type == LyN::K3D::LightType::Spot && (light.flags & LyN::K3D::LightFlags::kCastShadows) &&
        !Gear::switchGet("ZD_NO_SHADOWS")) {
        auto axisOfRow = [&](int row) {
            return Gear::normalize(Gear::Vec3{sceneLight.transform.m[row * 4], sceneLight.transform.m[row * 4 + 1],
                                              sceneLight.transform.m[row * 4 + 2]});
        };

        // The shadow camera (0x49D6C0, 0x4B4290): the light's X, Z and Y axes (0x506E10), so it
        // looks down the light's Y axis with its Z axis up; a square frustum of 2 x bigAlpha
        // (0xB63BA0) from far / 100 to far (the raw +0x1C, not far').
        const f32 farDistance = std::max(light.farRadius, kShadowMinFar);
        Gear::Mat4 view =
            Gear::Mat4::lookAt(sceneLight.position, sceneLight.position + sceneLight.direction, axisOfRow(2));
        Gear::Mat4 proj = Gear::Mat4::perspective(std::min(2.0f * light.bigAlpha, kShadowMaxFieldOfView), 1.0f,
                                                  farDistance * kShadowNearRatio, farDistance);
        Gear::Mat4 viewProj = proj * view;

        copyMatrix(viewProj, gpuLight.shadowViewProj);

        ShadowJob newShadowJob;
        newShadowJob.viewProj = viewProj;
        newShadowJob.proj = proj;
        newShadowJob.position = sceneLight.position;
        newShadowJob.light = u32(lights.size());
        newShadowJob.lodDist = light.shadowLodDist;
        newShadowJob.maxLevel = light.b92;
        newShadowJob.biasTexels = f32(light.bAD) / kShadowBiasTexelDivisor * std::tan(light.bigAlpha);
        newShadowJob.zNear = farDistance * kShadowNearRatio;
        newShadowJob.zFar = farDistance;
        shadowJobs.push_back(newShadowJob);
        gpuLight.misc[2] = u32(shadowJobs.size());
        gpuLight.normalAtt[1] = 0.0f;  // the resolution, per frame

        // USE_SHADOW_MASK (0x4B5060): flag 0x400 and a first texture (+0xD4) project it
        // through the shadow term
        if ((light.flags & kUseShadowMaskFlag) && light.textures[0] && spotMasks.size() < kMaxSpotMasks) {
            if (id<MTLTexture> projectedMask = texture(light.textures[0], assets)) {
                spotMasks.push_back(projectedMask);
                gpuLight.normalAtt[2] = f32(spotMasks.size());
            }
        }

        // A deferred spot with shadows and a shaft (0x4AEF60 gate: flags 0x240)
        if ((light.flags & kShadowedShaftFlags) == kShadowedShaftFlags &&
            (light.editableRenderMask & kDeferredListMask)) {
            ShaftJob shaftJob{};

            // 0x5063D0: the light's X and Z axes x tan(1.05 bigAlpha) x 1.05 far, Y x 1.05 far
            const f32 length = light.farRadius * kShaftVolumeScale;
            const f32 width = std::tan(light.bigAlpha * kShaftVolumeScale) * length;
            const Gear::Vec3 axes[3] = {axisOfRow(0) * width, axisOfRow(1) * length, axisOfRow(2) * width};
            Gear::Mat4 world = Gear::Mat4::identity();

            for (int row = 0; row < 3; row++) {
                world.m[row * 4] = axes[row].x;
                world.m[row * 4 + 1] = axes[row].y;
                world.m[row * 4 + 2] = axes[row].z;
            }

            world.m[12] = sceneLight.position.x;
            world.m[13] = sceneLight.position.y;
            world.m[14] = sceneLight.position.z;
            copyMatrix(world, shaftJob.world);
            copyMatrix(viewProj, shaftJob.lightProj);
            shaftJob.lightPos[0] = sceneLight.position.x;
            shaftJob.lightPos[1] = sceneLight.position.y;
            shaftJob.lightPos[2] = sceneLight.position.z;
            shaftJob.distFade[0] = -1.0f / (farRadius - light.nearRadius);
            shaftJob.distFade[1] = farRadius / (farRadius - light.nearRadius);

            // f4_Color: colour x luminance x |multiplier| x the shadow distance fade (+0x98, set
            // per frame) x f_ShaftIntensity x 0.05; no world light factor
            const Gear::Vec3 lightColor = light.rgb();

            // (per |multiplier|, so a light that loads at 0 can be raised: T167)
            const f32 luminance =
                kLuminanceRed * lightColor.x + kLuminanceGreen * lightColor.y + kLuminanceBlue * lightColor.z;
            const f32 perMultiplier = luminance * light.shaft[2] * kShaftIntensityScale;
            const f32 shaftIntensity = perMultiplier * std::fabs(light.multiplier);
            ShadowJob& latestShadowJob = shadowJobs.back();

            latestShadowJob.shaftColor[0] = lightColor.x * shaftIntensity;
            latestShadowJob.shaftColor[1] = lightColor.y * shaftIntensity;
            latestShadowJob.shaftColor[2] = lightColor.z * shaftIntensity;
            latestShadowJob.shaftColor[3] = f32(light.color >> kAlphaShift) / kByteMax * shaftIntensity;
            latestShadowJob.shaftPerMultiplier[0] = lightColor.x * perMultiplier;
            latestShadowJob.shaftPerMultiplier[1] = lightColor.y * perMultiplier;
            latestShadowJob.shaftPerMultiplier[2] = lightColor.z * perMultiplier;
            latestShadowJob.shaftPerMultiplier[3] = f32(light.color >> kAlphaShift) / kByteMax * perMultiplier;
            latestShadowJob.shaft = i32(shaftJobs.size());
            shaftJob.misc[0] = u32(shadowJobs.size() - 1);

            // The shape texture (+0xD4, samp_Attenuation) picks the variant without NO_SHAPE,
            // the modulation texture (+0xD8, samp_ShaftMod) the one without NO_MODUL
            id<MTLTexture> shape = light.textures[0] ? texture(light.textures[0], assets) : nil;
            id<MTLTexture> modulation = light.textures[1] ? texture(light.textures[1], assets) : nil;
            shaftJob.misc[1] = shape ? 1 : 0;
            shaftJob.misc[2] = modulation ? 1 : 0;

            // f4_ModParam (0x4C8510): (clock x f_ShaftSpeedModulator (+0x2C), f_ShaftScaleModulator (+0x28) x 4)
            shaftJob.modParam[0] = light.shaft[1];
            shaftJob.modParam[1] = light.shaft[0] * kShaftScaleModulatorFactor;
            shaftShapes.push_back(shape);
            shaftMods.push_back(modulation);

            // Their sampler states are their textures' own (0x4ACCB0: the GPU texture's +0x54, built by 0x54D430)
            shaftShapeSamplers.push_back(textureSampler(light.textures[0], assets));
            shaftModSamplers.push_back(textureSampler(light.textures[1], assets));
            shaftJobs.push_back(shaftJob);
        }
    }

    if (sceneLight.spin && light.type == LyN::K3D::LightType::Spot) {
        SpinningLight spinningLight;
        spinningLight.light = u32(lights.size());
        spinningLight.shadow = gpuLight.misc[2] ? i32(gpuLight.misc[2]) - 1 : -1;
        for (int row = 0; row < 3; row++) {
            spinningLight.axes[row] =
                Gear::normalize({sceneLight.transform.m[row * 4], sceneLight.transform.m[row * 4 + 1],
                                 sceneLight.transform.m[row * 4 + 2]});
        }

        spinningLight.spin = *sceneLight.spin;
        spinningLight.bigAlpha = light.bigAlpha;
        spinningLight.farRadius = light.farRadius;
        spinningLights.push_back(spinningLight);
        LOG_INFO("renderer: light %08X spins by %.4f %.4f %.4f rad every %.4f s (event track)", sceneLight.ligKey,
                 spinningLight.spin.step.x, spinningLight.spin.step.y, spinningLight.spin.step.z,
                 spinningLight.spin.period);
    }

    lights.push_back(gpuLight);
    lightRadius.resize(lights.size(), 0.0f);
    lightRadius.back() = farRadius;
    recordLight(sceneLight, light);
}

void Renderer::Impl::setLights(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) {
    lights.clear();
    placedOmniLights.clear();
    placedStaticLights.clear();
    sceneLightMasks.clear();
    shadowJobs.clear();
    envLights.clear();
    for (EnvCube& cube : envPool) {
        cube.lastUsed = 0;
        cube.serial++;  // every capture is stale
    }

    lightRadius.clear();
    lightRenderMask.clear();
    lightMaskOf.clear();
    lightBounds.clear();
    lightSectors.clear();

    lightViewports.clear();
    lightObjects.clear();
    lightSources.clear();
    shaftJobs.clear();
    shaftShapes.clear();
    shaftMods.clear();
    shaftShapeSamplers.clear();
    shaftModSamplers.clear();
    spotMasks.clear();
    spinningLights.clear();
    sceneSuns.clear();

    size_t skipped = 0;
    size_t dark = 0;
    std::vector<size_t> darkKept;  // lights in the list that the collection leaves out until they are raised

    for (const LyN::K3D::SceneLight& sceneLight : scene.lights) {
        const LyN::K3D::Light& light = *sceneLight.light;

        // A sun is collected every frame (sun.mm pickSun), whatever its multiplier at load: the
        // view takes the one it draws as it collects them (0x505A40)
        if (light.type == LyN::K3D::LightType::Sun) {
            sceneSuns.push_back({sceneLight, light.multiplier, light.flags, true});
            continue;
        }

        // The exe's list holds every light with a render mask and tests 0x506EB0 each frame, so a
        // light too dark at load stays in the list (collected only while its multiplier is
        // raised, T167): it is kept with its mask off until the object's placement lights it
        const bool inList = (light.editableRenderMask & kAnyListMask) != 0;
        const bool isListedType =
            light.type == LyN::K3D::LightType::Omni || light.type == LyN::K3D::LightType::Spot ||
            (light.type >= LyN::K3D::LightType::BoxEnv && light.type <= LyN::K3D::LightType::InfiniteEnv);

        if (!inList || !isListedType) {
            if (!collected(light)) {
                dark++;
                continue;
            }
        } else if (!bright(light)) {
            darkKept.push_back(lights.size());
            dark++;
        }

        if (light.type >= LyN::K3D::LightType::BoxEnv && light.type <= LyN::K3D::LightType::InfiniteEnv) {
            addEnvLight(sceneLight, assets);
            recordLight(sceneLight, light);
            continue;
        }

        if (light.type != LyN::K3D::LightType::Omni && light.type != LyN::K3D::LightType::Spot) {
            skipped++;  // box lights aren't drawn yet (OT-0519, OT-0525)
            continue;
        }

        addLight(sceneLight, light, assets);
        if (light.type == LyN::K3D::LightType::Omni)
            placedOmniLights[sceneLight.objectKey].push_back(lights.size() - 1);
    }

    sceneLightMasks = lightRenderMask;
    for (size_t index : darkKept) lightRenderMask[index] = 0;
    for (size_t i = 0; i < lightObjects.size(); ++i) placedStaticLights[lightObjects[i]].push_back(i);
    lightRadius.resize(lights.size(), 0.0f);
    lightBounds.resize(lights.size());
    lightSectors.resize(lights.size());
    lightViewports.resize(lights.size(), kItemViewports);
    shadowMaps = makeShadowMaps(u32(shadowJobs.size()));
    shadowSlices = std::max<u32>(u32(shadowJobs.size()), 1);
    shadowsDirty = false;  // the first frame's updateShadowLevels picks the resolutions
    sceneLights = {lights.size(), shadowJobs.size(), spotMasks.size(), shaftJobs.size()};

    size_t deferred = 0;
    size_t forward = 0;
    size_t captured = 0;

    for (u32 renderMask : lightRenderMask) {
        deferred += (renderMask & kDeferredListMask) != 0;
        forward += (renderMask & kForwardListMask) != 0;
    }

    // The forward list's lights by the kinds 0x4CF280 takes (omni 3, spot 6, box environment 2 per draw): the
    // forward pick's order matters only for a draw that more of one kind reach (ZD_LOG_FORWARD_FULL)
    size_t forwardOmni = 0;
    size_t forwardSpot = 0;
    for (size_t i = 0; i < lights.size() && i < lightRenderMask.size(); i++) {
        if (!(lightRenderMask[i] & kForwardListMask)) continue;

        forwardOmni += lights[i].misc[0] == kLightTypeOmni;
        forwardSpot += lights[i].misc[0] == kLightTypeSpot;
    }

    LOG_INFO("renderer: forward list: %zu omni, %zu spot lights", forwardOmni, forwardSpot);
    for (const EnvLight& envLight : envLights) captured += envLight.baked == nil;
    LOG_INFO("renderer: %zu lights (%zu deferred, %zu forward; %zu with shadow maps, %zu environment lights, %zu of "
             "them captured at run time), %zu too dark or in neither list (%zu of them kept for a script to raise), "
             "%zu not drawn yet",
             lights.size(), deferred, forward, shadowJobs.size(), envLights.size(), captured, dark, darkKept.size(),
             skipped);

    // T221: the .lig's +0x91 of the level's lights, and of the shadowed ones
    if (Gear::switchGet("ZD_LOG_LIGHT_KINDS")) {
        size_t kinds[kLightKindCount] = {};
        size_t shadowed[kLightKindCount] = {};
        for (const LyN::K3D::SceneLight& sceneLight : scene.lights) {
            kinds[sceneLight.light->b91]++;
            shadowed[sceneLight.light->b91] += (sceneLight.light->flags & LyN::K3D::LightFlags::kCastShadows) != 0;
        }

        for (int kind = 0; kind < kLightKindCount; kind++) {
            if (kinds[kind])
                Gear::traceWrite(Gear::Channel::LightKinds,
                                 "renderer: lights with +0x91 = %d: %zu (%zu cast shadows)\n", kind, kinds[kind],
                                 shadowed[kind]);
        }

        for (size_t index : darkKept)
            Gear::traceWrite(
                Gear::Channel::LightKinds,
                "renderer: dark light %zu: %s, colour %.2f %.2f %.2f x %.3f, mask %04X, shadow map %s\n", index,
                index < lightObjects.size() ? assets.library().nameOf(lightObjects[index]).c_str() : "?",
                lightSources[index].rgb.x, lightSources[index].rgb.y, lightSources[index].rgb.z,
                lightSources[index].multiplier, sceneLightMasks[index], lights[index].misc[2] ? "yes" : "no");
    }
}

// This frame's lights of the run-time objects (setLightItems), after the scene's: the view's
// collection takes a registered item like any light when it passes the same test now, with the
// multiplier and flags the gamecode left it (the torch's other beam, at 0, isn't collected). A
// shadowed spot among them moves with its object, so its map is drawn every frame, as the game
// draws every map. [I] Only omni and spot items are drawn here (no run-time object has another
// kind); a sun item (a level sun a script renders: SUN_Thunder) is a candidate for the view's sun
// (sun.mm pickSun).
void Renderer::Impl::collectLightItems() {
    lights.resize(sceneLights.lights);
    lightRadius.resize(sceneLights.lights);
    lightRenderMask.resize(sceneLights.lights);
    lightMaskOf.resize(sceneLights.lights);
    lightBounds.resize(sceneLights.lights);
    lightSectors.resize(sceneLights.lights);
    lightViewports.resize(sceneLights.lights);
    lightObjects.resize(sceneLights.lights);

    lightSources.resize(sceneLights.lights);
    shadowJobs.resize(sceneLights.shadowJobs);
    spotMasks.resize(sceneLights.spotMasks);
    shaftJobs.resize(sceneLights.shaftJobs);
    shaftShapes.resize(sceneLights.shaftJobs);
    shaftMods.resize(sceneLights.shaftJobs);
    shaftShapeSamplers.resize(sceneLights.shaftJobs);
    shaftModSamplers.resize(sceneLights.shaftJobs);
    if (assets) {
        for (const LyN::K3D::LightItem& item : lightItems) {
            LyN::K3D::Light light = *item.placed.light;
            light.multiplier = item.multiplier;
            light.flags = item.flags;
            if (!collected(light)) continue;
            if (light.type != LyN::K3D::LightType::Omni && light.type != LyN::K3D::LightType::Spot) continue;

            addLight(item.placed, light, *assets);
        }
    }

    if (shadowJobs.size() > shadowSlices) {  // more maps than slices: every map again
        shadowSlices = u32(shadowJobs.size());
        shadowMaps = makeShadowMaps(shadowSlices);
        for (ShadowJob& shadowJob : shadowJobs) shadowJob.redraw = shadowJob.resolution > 0;
        shadowsDirty = true;
    }
}

void Renderer::Impl::swapSceneTargets(SceneTargets& targets) {
    std::swap(albedoRT, targets.albedo);
    std::swap(normalRT, targets.normal);
    std::swap(precompRT, targets.precomp);
    std::swap(lightParamsRT, targets.lightParams);
    std::swap(depthRT, targets.depth);
    std::swap(hdrRT, targets.hdr);
    std::swap(copyRT, targets.copy);
    std::swap(smogRT, targets.smog);
    std::swap(shaftRT, targets.shaft);
    std::swap(shaftTempRT, targets.shaftTemp);
    std::swap(sceneDepthRT, targets.sceneDepth);
    std::swap(stencilRT, targets.stencil);
}

// The frame's environment lights (0x4B13C0, 0x4B1980): the view's deferred lights of types 6
// to 8, in list order, at most ten. A listed light without a cubemap whose capture is gone
// (never drawn, or its pool cube handed to another light since) is captured now. Lights in the
// forward list use their cubemap or a capture that's still valid (0x4CEA10).
void Renderer::Impl::prepareEnvLights(id<MTLCommandBuffer> commandBuffer, const Camera& camera, u32 width, u32 height,
                                      const ViewSettings& viewSettings, FrameStats& stats) {
    envFrame++;
    frameEnvMaps.clear();
    envSlot.assign(lights.size(), 0);
    envCubeOf.assign(lights.size(), nil);
    auto captureOf = [&](const EnvLight& envLight) -> id<MTLTexture> {  // 0x505850
        if (envLight.baked) return envLight.baked;
        if (envLight.pool >= 0 && envPool[envLight.pool].serial == envLight.serial)
            return envPool[envLight.pool].texture;
        return nil;
    };

    // The view's deferred list (0x4A93C0): the lights that reach the view: in a reached sector
    // (lightHidden, updateSectors), then the light's volume against the frustum, in the order the view
    // collects them (lightCollectionRank), the first ten kept.
    const Frustum frustum(camera.projection(f32(width) / f32(std::max(height, 1u)), clipNear, clipFar) * camera.view());
    std::vector<EnvLight*> listed;
    std::vector<EnvLight*> toCapture;

    for (EnvLight& envLight : envLights) {
        if (!(lightRenderMask[envLight.light] & kDeferredListMask)) continue;
        if (envLight.light < lightHidden.size() && lightHidden[envLight.light])
            continue;  // its sectors aren't reached (0x47D820)

        const GpuLight& gpuLight = lights[envLight.light];
        if (envLight.reach >= 0 &&
            !frustum.overlaps({gpuLight.position[0], gpuLight.position[1], gpuLight.position[2]}, envLight.reach))
            continue;

        listed.push_back(&envLight);
    }

    std::stable_sort(listed.begin(), listed.end(), [&](const EnvLight* left, const EnvLight* right) {
        return lightCollectionRank(left->light) < lightCollectionRank(right->light);
    });
    if (listed.size() > kMaxEnvMaps) listed.resize(kMaxEnvMaps);

    if (debug.logSectors) {  // ZD_LOG_SECTORS: the view's environment lights after the sector test
        std::string names;
        for (const EnvLight* envLight : listed) names += " " + envLight->name;
        Gear::traceWrite(Gear::Channel::Sectors, "environment lights:%s\n", names.c_str());
    }

    // 0x4B1980: the listed lights' captures that are still there are kept (0x4C41B0), the
    // others are drawn (0x4B13C0)
    for (EnvLight* envLight : listed) {
        if (envLight->baked) continue;

        if (captureOf(*envLight)) {
            envPool[envLight->pool].lastUsed = envFrame;
        } else if (envCapture) {
            toCapture.push_back(envLight);
        }
    }

    for (const EnvLight& envLight : envLights)
        envCubeOf[envLight.light] = captureOf(envLight);  // for the captures' forward draws
    for (EnvLight* envLight : toCapture) {
        // 0x4C4310: the pool's least recently used cube (the first of equals)
        u32 slot = 0;
        for (u32 k = 1; k < kEnvPoolSize; k++) {
            if (envPool[k].lastUsed < envPool[slot].lastUsed) slot = k;
        }

        EnvCube& cube = envPool[slot];
        cube.serial++;
        cube.lastUsed = envFrame;
        if (!cube.texture) {
            MTLTextureDescriptor* descriptor =
                [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                      size:kEnvCaptureSize
                                                                 mipmapped:YES];

            descriptor.mipmapLevelCount = kEnvCaptureLevels;
            descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            descriptor.storageMode = MTLStorageModePrivate;
            cube.texture = [device newTextureWithDescriptor:descriptor];
        }

        envLight->pool = i32(slot);
        envLight->serial = cube.serial;
        captureEnvLight(commandBuffer, *envLight, cube.texture, viewSettings, stats);
    }

    for (const EnvLight& envLight : envLights) envCubeOf[envLight.light] = captureOf(envLight);
    for (EnvLight* envLight : listed) {
        if (!envCubeOf[envLight->light]) continue;

        frameEnvMaps.push_back(envCubeOf[envLight->light]);
        envSlot[envLight->light] = u32(frameEnvMaps.size());
    }
}

// A face of the capture cube (0x4B1170): D3D's cube face axes, right, up and forward.
void Renderer::Impl::envFaceAxes(u32 face, Gear::Vec3& right, Gear::Vec3& up, Gear::Vec3& forward) {
    // per face: {right}, {up}, {forward}
    static const f32 kAxes[kCubeFaceCount][3][3] = {
        {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},  // +X
        {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}},  // -X
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},  // +Y
        {{1, 0, 0}, {0, 0, 1}, {0, -1, 0}},  // -Y
        {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},  // +Z
        {{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}},  // -Z
    };
    right = {kAxes[face][0][0], kAxes[face][0][1], kAxes[face][0][2]};
    up = {kAxes[face][1][0], kAxes[face][1][1], kAxes[face][1][2]};
    forward = {kAxes[face][2][0], kAxes[face][2][1], kAxes[face][2][2]};
}

// Draws an environment light's cube (0x4B13C0): 0x4B2C90 sets the capture view up, 0x4B2ED0
// draws the scene into each face, 0x4B1CC0 blurs the smaller levels and copies them into the
// light's pool cube (lighting/environmentLight.hlsl).
void Renderer::Impl::captureEnvLight(id<MTLCommandBuffer> commandBuffer, const EnvLight& envLight,
                                     id<MTLTexture> target, const ViewSettings& viewSettings, FrameStats& stats) {
    const LyN::K3D::Light& light = *envLight.data;
    if (!envCaptureLevels[0]) {
        for (u32 level = 0; level < kEnvCaptureLevels;
             level++) {  // RenderTargetID_EnvLight: A2R10G10B10 (K3D format 0xF, 0x5BAA60)
            MTLTextureDescriptor* descriptor =
                [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGB10A2Unorm
                                                                      size:kEnvCaptureSize >> level
                                                                 mipmapped:NO];

            descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            descriptor.storageMode = MTLStorageModePrivate;
            envCaptureLevels[level] = [device newTextureWithDescriptor:descriptor];
        }

        const u32 captureSize = kEnvCaptureSize;
        captureTargets = {makeTarget(kAlbedoFormat, captureSize, captureSize),
                          makeTarget(kNormalFormat, captureSize, captureSize),
                          makeTarget(kPrecompFormat, captureSize, captureSize),
                          makeTarget(kLightParamsFormat, captureSize, captureSize),
                          makeTarget(metalPixelFormat(kDepthFormat), captureSize, captureSize),
                          makeTarget(kHdrFormat, captureSize, captureSize),
                          makeTarget(kHdrFormat, captureSize, captureSize),
                          makeTarget(MTLPixelFormatRGBA16Float, captureSize, captureSize),
                          makeTarget(MTLPixelFormatRGB10A2Unorm, captureSize / 4, captureSize / 4),
                          makeTarget(MTLPixelFormatRGBA8Unorm, captureSize / 4, captureSize / 4),
                          makeTarget(metalPixelFormat(kDepthFormat), captureSize, captureSize),
                          makeTarget(kStencilFormat, captureSize, captureSize)};
    }

    // 0x4B2C90: the view's background colour is the light's (+0x24, view +0x290), its object
    // distance the light's (+0x20, view +0x358), and no environment lights draw in it
    // (renderer +0x3034 = 0). The projection is 90 degrees, square, between the camera's clip
    // planes (DAT_00d94460 +0x118 / +0x11C).
    ViewSettings captureSettings = viewSettings;
    for (int i = 0; i < 3; i++)
        captureSettings.fillColor[i] = f32((light.env.background >> (kBitsPerByte * i)) & kByteMask) / kByteMax;

    std::vector<GpuLight> captureLights = lights;
    for (const EnvLight& other : envLights) captureLights[other.light].misc[2] = 0;
    swapSceneTargets(captureTargets);

    for (u32 face = 0; face < kCubeFaceCount; face++) {
        Gear::Vec3 right, up, forward;
        envFaceAxes(face, right, up, forward);

        Camera faceCamera;
        faceCamera.position = envLight.capturePosition;
        faceCamera.look = forward;
        faceCamera.up = up;
        faceCamera.fovY = kCaptureFieldOfView;
        depthCull.distance = std::min(light.env.cullDistance, clipFar - clipNear) * kCaptureCullScale;
        depthCull.origin = faceCamera.position;
        depthCull.axis = forward;

        Gear::Mat4 viewProj;
        encodeScene(commandBuffer, faceCamera, kEnvCaptureSize, kEnvCaptureSize, captureSettings, captureLights, true,
                    stats, viewProj);
        depthCull.distance = 0;

        MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        passDescriptor.colorAttachments[0].texture = envCaptureLevels[0];
        passDescriptor.colorAttachments[0].slice = face;
        passDescriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, passDescriptor, "environment capture: face");
        [encoder setRenderPipelineState:envPackPass];
        [encoder setFragmentTexture:hdrRT atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }

    swapSceneTargets(captureTargets);

    // 0x4B1CC0: levels 1-4 blurred from the level above, tech_EnvFilter with f4_Offset.x =
    // 2^level x 0.02 x the light's filter (+0x04); then each level into the pool cube with
    // tech_EnvCopy (and EnvBlend2/3 along the edges): f4_EnvColor = colour x multiplier (x 4
    // with the packed light buffer), f4_ContSat = (1 + contrast, -pivot x contrast, 1 + saturation)
    auto facePass = [&](id<MTLTexture> destination, u32 level, u32 face, id<MTLRenderPipelineState> pipeline,
                        id<MTLTexture> source, EnvFaceUniforms& uniforms, const char* label) {
        Gear::Vec3 right, up, forward;
        envFaceAxes(face, right, up, forward);

        const Gear::Vec3 axes[3] = {right, up, forward};
        f32* destinationAxes[3] = {uniforms.axisX, uniforms.axisY, uniforms.axisZ};
        for (int axisIndex = 0; axisIndex < 3; axisIndex++) {
            destinationAxes[axisIndex][0] = axes[axisIndex].x;
            destinationAxes[axisIndex][1] = axes[axisIndex].y;
            destinationAxes[axisIndex][2] = axes[axisIndex].z;
        }

        uniforms.size[0] = kEnvCaptureSize >> level;

        MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        passDescriptor.colorAttachments[0].texture = destination;
        passDescriptor.colorAttachments[0].level = destination == target ? level : 0;
        passDescriptor.colorAttachments[0].slice = face;
        passDescriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, passDescriptor, label);
        [encoder setRenderPipelineState:pipeline];
        [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:0];
        [encoder setFragmentTexture:source atIndex:0];
        [encoder setFragmentSamplerState:clampSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    };

    for (u32 level = 1; level < kEnvCaptureLevels; level++) {
        EnvFaceUniforms filterUniforms{};
        filterUniforms.filter[0] = f32(1u << level) * kEnvFilterOffset * light.env.filter;
        for (u32 face = 0; face < kCubeFaceCount; face++) {
            facePass(envCaptureLevels[level], level, face, envFilterPass, envCaptureLevels[level - 1], filterUniforms,
                     "environment capture: filter");
        }
    }

    EnvFaceUniforms copyUniforms{};
    const Gear::Vec3 rgb = light.rgb();
    const f32 multiplier =
        envLight.light < lightSources.size() ? lightSources[envLight.light].multiplier : light.multiplier;
    const f32 scale = multiplier * kMaxRgb10a2Range;  // 0x4B1CC0: x 4 when the view packs (+0x268, not +0x3E0)

    copyUniforms.envColor[0] = rgb.x * scale;
    copyUniforms.envColor[1] = rgb.y * scale;
    copyUniforms.envColor[2] = rgb.z * scale;
    copyUniforms.envColor[3] = 1;
    copyUniforms.contSat[0] = light.env.contrast + 1.0f;
    copyUniforms.contSat[1] = -(light.env.contrastPivot * light.env.contrast);
    copyUniforms.contSat[2] = light.env.saturation + 1.0f;
    for (u32 level = 0; level < kEnvCaptureLevels; level++) {
        for (u32 face = 0; face < kCubeFaceCount; face++) {
            facePass(target, level, face, envCopyPass, envCaptureLevels[level], copyUniforms,
                     "environment capture: copy");
        }
    }

    LOG_INFO("renderer: captured the environment of %s (type %u) at %.2f %.2f %.2f", envLight.name.c_str(),
             unsigned(light.type), envLight.capturePosition.x, envLight.capturePosition.y, envLight.capturePosition.z);
}

}  // namespace Host::Render
