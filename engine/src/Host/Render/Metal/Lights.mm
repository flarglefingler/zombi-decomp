// Lights, the Metal half: the passes and objects the lights need on the device.
//   - the environment lights: addEnvLight (the baked cubemap is taken only when it is a cube), prepareEnvLights and
//     captureEnvLight, the capture of an environment light into a pool of cubes
//   - the tiled light culling pass (cullLights)
// The light list, the bounding volumes and the forward pick are Render/Lights/Lights.cpp (plain C++).
// Specified by: docs/known-bugs.md, T167, T221, T314, OT-0519, OT-0525.
#include "Render/Metal/RendererImpl.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

namespace Host::Render {

namespace {

// Bit of a light's render mask (mu32_EditableRenderMask, +0xC0): the view's deferred list (0x4000, drawn by 0x4AEF60).
constexpr u32 kDeferredListMask = 0x4000;

// The spheres of the tiled culling: a little larger than the lights' reach so that depth precision never drops a
// pixel the light touches. [ours, not the game's]
constexpr f32 kCullRadiusScale = 1.01f;
constexpr f32 kCullRadiusPad = 0.05f;
constexpr f32 kCullDepthScale = 0.002f;

// setBytes takes at most 4 KiB; the spheres of more lights than that go in a buffer of the frame's own.
constexpr size_t kSetBytesLimit = 4096;
constexpr NSUInteger kMinBufferBytes = 4;

// The gap that keeps an environment light's near radius strictly under its far one.
constexpr f32 kEnvNearGap = 0.001f;

constexpr f32 kByteMax = 255.0f;

// The environment captures: the cube's faces and the levels of the capture cubes (0x4B2C90, 0x4B1CC0).
constexpr u32 kCubeFaceCount = 6;
constexpr u32 kEnvCaptureLevels = 5;
constexpr f32 kCaptureFieldOfView = 1.5707964f;  // 90 degrees
constexpr f32 kCaptureCullScale = 1.05f;  // [I] the cull distance (the light's +0x20) is widened by 5 percent
constexpr f32 kEnvFilterOffset = 0.02f;  // f4_Offset.x = 2^level x 0.02 x the light's filter (+0x04)
constexpr u32 kByteMask = 0xFF;
constexpr int kBitsPerByte = 8;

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
