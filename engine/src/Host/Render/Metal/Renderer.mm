// The Metal renderer's front: the public Renderer functions, the scene and particles set-up, the engine clocks
// (advance), the frame and the offscreen renders.
//   Renderer::Impl::encode       the frame: the view, the display entries, FIRe, STR, the gamma ramp, the overlays
//   Renderer::Impl::encodeScene  one view into hdrRT: G-buffer, deferred lights, shafts, fog, sky, smog, forward
//   renderToPng, renderSequenceToPngs, captureOutput, writePng: the offscreen renders and the PNG writer
// Renderer::Impl is declared in RendererImpl.h, and its other parts are in the files next to this one, by subsystem.
// Specified by docs/formats/postprocess.md (the game's viewport in the window), docs/formats/render_order.md (the
// passes' order) and docs/deviations.md T222, T250, T282 and T313 (the display entries and the viewport).
// Was: renderer.mm.
#include "Render/Metal/RendererImpl.h"

#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <sstream>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "Camera/View.h"
#include "FIRe/Draw.h"
#include "FIRe/FIRePlayer.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Perf.h"
#include "K3D/WorldVisuals.h"
#include "Platform/Platform.h"
#include "Strings/StringSystem.h"

// Frame structure, after the game's deferred renderer:
//   1. shadow maps for shadow-casting spot lights (static scene: rendered once) and the view's sun's cascades
//   2. G-buffer: albedo, normal, precomputed lighting (lightmap, or SH + ambient)
//   3. lighting: precomputed lighting * albedo + every live omni/spot light and the view's sun (0x4AEF60)
//   4. forward: alpha-blended materials over the lit scene
//   5. tone mapping (hdr_Rendering.fx) into the output
namespace Host::Render {

namespace {

// A LOD set (setScene, updateLods 0x537810): its levels, and the draw-mask bit of an instance that casts shadows
constexpr int kLodLevelCount = 6;  // DrawInstance::lodLevels, LodGroup::levels and LodGroup::distances
constexpr u32 kDrawMaskCastsShadow = 0x400000;  // (the same bit as VisualItems.mm's)

// The log of the instances' view distances (+0x64, k3d::cullDistance): the bands' limits in metres
constexpr int kDistanceBandCount = 5;  // under 25 m, under 100, under 400, under 1500, more
constexpr f32 kDistanceBandNear = 25;
constexpr f32 kDistanceBandMid = 100;
constexpr f32 kDistanceBandFar = 400;
constexpr f32 kDistanceBandFarthest = 1500;

// The prewarm's time slice (prepareSceneResources), in milliseconds
constexpr double kPrewarmSliceMilliseconds = 5.0;

// encode: the gamma ramp is skipped when the display gamma is within this of 1
constexpr f32 kDisplayGammaIdentityEpsilon = 1e-5f;

// encodeView: the near plane is kept within [far x 5e-6, far x 0.999] (0x4B5FB0 -> 0x4A0910), and the object
// distance (settings +0xE4 -> view +0x358, 0x480C60) reaches the far plane x 1.05
constexpr f32 kNearPlaneFloorOfFar = 5e-6f;
constexpr f32 kNearPlaneCeilingOfFar = 0.999f;
constexpr f32 kObjectDistanceMargin = 1.05f;
constexpr f32 kObjectDistanceScaleUnit = 0.01f;  // the settings' distance scale (+0xE0) is per cent

// The post-process effect bits of ViewSettings::effects (PostProcessSettings::effects), with the test that reads each
constexpr u32 kEffectBloom = 0x1;  // the bloom test (0x4BC8A0)
constexpr u32 kEffectAntiAliasing = 0x2;  // AA (slot 1), constants 0x51C940 / 0x51CAD0
constexpr u32 kEffectDepthOfField = 0x4;  // the DOF test (0x521BE0) always passes
constexpr u32 kEffectZoomBlur = 0x100;  // 0x51EBA0
constexpr u32 kEffectVignette = 0x4000;  // 0x521F10
constexpr u32 kEffectFullscreenColor = 0x8000;  // test 0x522070, constant 0x521FF0
constexpr u32 kEffectChromaticAberration = 0x10000;  // 0x5221D0, 0x522150

// encodeScene: the frame's constants
constexpr f32 kViewDistanceProjectionScale = 0.6553853f;  // view +0x2F0, 0x47C7B0: the smaller of _11 and _22 x this
constexpr f32 kByteScale = 255.0f;  // a colour byte over this is a channel; also the bloom weights' least (1 / 255)
constexpr u32 kByteMask = 0xFF;
constexpr int kRemapLutEntries = 16;  // fu.remap, the colour remap's table
constexpr f32 kSmogDensityScale = 0.1f;  // PS_GlobalSmog3D.f4_SmogCurve
constexpr f32 kSmogNearPlaneOffset = 0.01f;  // VS_Smog3D.f4_NearPlane (0x4FD470): 1 cm past the near plane
constexpr f32 kWorldFogDensityScale = 1e-4f;  // 0x4BE4B0
constexpr f32 kWorldFogLeastTransmission = 1e-6f;  // 0x4BE4B0
constexpr f32 kZoomBlurLeast = 0.01f;  // 0x51EBA0: strength and opacity must both exceed this
constexpr f32 kNoiseScaleGain = 0.25f;  // post[1] and post[2]: the settings' noise x 0.25, x -0.125
constexpr f32 kNoiseOffsetGain = -0.125f;
constexpr f32 kFogUnboundedCoefficient = 1e6f;  // [I] the depth fog's ramp when the bloom range is 0: a huge slope
constexpr f32 kChromaticRedStep = 0.01f;  // 0x5221D0: the aberration per cent, the two channels' scales
constexpr f32 kChromaticBlueStep = 0.02f;

// The noise's per-frame transform (0x51FFE0): about one tile per 32 pixels, rescaled between 1.1 and 1.2 times
constexpr f32 kNoiseTilePixels = 32.0f;
constexpr f32 kNoiseScaleLow = 1.1f;
constexpr f32 kNoiseScaleHigh = 1.2f;
constexpr u32 kNoiseHashMultiplier = 2654435761u;  // [I] Knuth's multiplicative hash: this engine's random table
constexpr u32 kNoiseHashShift = 15;
constexpr u32 kNoiseHashMask = 0xFFFF;
constexpr f32 kNoiseHashRange = 65535.0f;

// The G-buffer list's entries (GEntry): the group key's kind in its top bits, and a mesh item's draw record
constexpr int kPartLayerStride = 64;  // sub: the part's index x this + the layer (0x3F)
constexpr int kLayerMask = 63;

// The sky's material constants (Material::skyConst, the SkyUniforms' rows): 16 float4 rows, the layers' colours
// from row 9 in steps of two
constexpr int kSkyConstantCount = 64;
constexpr int kSkyLayerCount = 4;
constexpr int kSkyLayerColorFirstRow = 9;
constexpr int kSkyLayerColorRowStride = 2;

// The deferred light pass's first texture slots for the environment cubes and the spot masks
constexpr u32 kLightingEnvMapFirstSlot = 8;
constexpr u32 kLightingSpotMaskFirstSlot = 18;

// The volumetric shafts (0x4C8510, blur 0x4C80D0)
constexpr f32 kShaftClockStep = 0.1f;  // the clock runs by the frame's time x this, with the frame's first shaft
constexpr f32 kShaftClockWrap = 100.0f;
constexpr f32 kShaftBlurStep = 1.5f;  // 0x4C80D0 steps both passes by 1.5 / width (known-bugs.md #17)

// The smog volumes (0x4BE2E0)
constexpr f32 kMaterialClockWrap = 1000.0f;  // the material clock (+0x84), wrapped at 1000 s
constexpr f32 kInverseTwoPi = 0.15915494f;  // 1 / (2 pi): the noise's scale per radian

// The offscreen renders and the PNG writer
constexpr u32 kBytesPerPixel = 4;  // the colour format's (BGRA8) and the PNG's (8-bit RGBA)
constexpr size_t kBitsPerComponent = 8;
constexpr f32 kMinDisplayGamma = 0.01f;  // setDisplayGamma's floor

using Field = FrameSubmission::Field;

bool hasAxes(const Camera& camera) { return camera.up.x != 0 || camera.up.y != 0 || camera.up.z != 0; }

// The band of the instances' view distances (setScene's log) a distance falls in
int distanceBandOf(f32 distance) {
    if (distance < kDistanceBandNear) return 0;
    if (distance < kDistanceBandMid) return 1;
    if (distance < kDistanceBandFar) return 2;
    if (distance < kDistanceBandFarthest) return 3;

    return 4;
}

}  // namespace

Gear::Vec3 Camera::forward() const {
    if (hasAxes(*this)) return Gear::normalize(look);
    return {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
}

Gear::Vec3 Camera::right() const {
    return Gear::normalize(Gear::cross(forward(), hasAxes(*this) ? up : Gear::Vec3{0, 0, 1}));
}

Gear::Mat4 Camera::view() const {
    return Gear::Mat4::lookAt(position, position + forward(), hasAxes(*this) ? up : Gear::Vec3{0, 0, 1});
}

Gear::Mat4 Camera::projection(f32 aspect, f32 zNear, f32 zFar) const {
    Gear::Mat4 result = Gear::Mat4::perspective(fovY, aspect, zNear, zFar);
    if (ndcScale[0] == 1.0f && ndcScale[1] == 1.0f && ndcOffset[0] == 0.0f && ndcOffset[1] == 0.0f) return result;

    // 0x48C9F0: `_11` and `_22` scaled; the centre's offset is the terms the depth multiplies (the clip w is -z)
    result.at(0, 0) *= ndcScale[0];
    result.at(1, 1) *= ndcScale[1];
    result.at(0, 2) = -ndcOffset[0];
    result.at(1, 2) = -ndcOffset[1];

    return result;
}

// A scene's draws, lights, settings and flares into the renderer. Kept whole (about 180 lines): cutting its
// view-distance log into a function changed the compiled code (cleanup_asm_compare.py: 131 differing lines).
void Renderer::Impl::setScene(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) {
    const bool profileLoad = Gear::switchGet("ZD_LOAD_PROFILE") != nullptr;
    const auto sceneStart = profileLoad ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    auto loadMs = [&] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - sceneStart).count();
    };

    library = &assets.library();
    this->assets = &assets;
    sweepBegin(scene, assets);  // (a no-op when the prewarm began it)
    opaque.clear();
    mask.clear();
    decals.clear();
    blend.clear();
    sfxOpaque.clear();
    refractionItems.clear();
    ldrBloomItems.clear();
    postProcessMaskItems.clear();
    shadowSolid.clear();
    shadowMasked.clear();
    shadowSfx.clear();
    skies.clear();
    smogItems.clear();
    sectorSystem = &scene.sectors;
    sectorLists.assign(1, LyN::K3D::SectorList{});
    objectSectors.clear();
    for (const LyN::K3D::SceneParticles& sceneParticles : scene.particles)
        objectSectors[sceneParticles.objectKey] = sceneParticles.sectors;
    lodGroups.clear();
    placedObjects.clear();  // (their draws are the new scene's)

    // The scene's draws, then those of the objects not rendered from load, hidden (DrawItem::hidden)
    // until an object the engine's world runs shows them (setObjectPlacements)
    std::vector<const LyN::K3D::DrawInstance*> allInstances;
    allInstances.reserve(scene.instances.size() + scene.hiddenInstances.size());
    for (const LyN::K3D::DrawInstance& instance : scene.instances) allInstances.push_back(&instance);
    for (const LyN::K3D::DrawInstance& instance : scene.hiddenInstances) allInstances.push_back(&instance);
    viiLightmaps.clear();
    for (const LyN::K3D::DrawInstance* instancePointer : allInstances)
        if (instancePointer->lightmapKey) {
            viiLightmaps[instancePointer->viiKey] = {
                instancePointer->lightmapKey,
                {instancePointer->lightmapRnmKeys[0], instancePointer->lightmapRnmKeys[1]}};
        }

    for (const LyN::K3D::DrawInstance* instancePointer : allInstances) {
        const LyN::K3D::DrawInstance& instance = *instancePointer;
        if (instance.lodLevels.empty()) {
            addInstance(instance, instance.meshKey, instance.partMaterials, instance.partNoMaterial, -1, 0, assets);
            continue;
        }

        // A LOD set: every level's draws, one level shown per frame (updateLods)
        // The set's bounding volume is its first level's (0x4DBA70), the box around the mesh
        LodGroup lodGroup;
        auto firstLevelMesh = assets.mesh(instance.lodLevels[0].meshKey);
        if (!firstLevelMesh) continue;
        const Gear::Vec3 boundsMin = firstLevelMesh->render.boundsMin;
        const Gear::Vec3 boundsMax = firstLevelMesh->render.boundsMax;
        lodGroup.center = instance.transform.transformPoint((boundsMin + boundsMax) * 0.5f);
        lodGroup.halfDiagonal = Gear::length(instance.transform.transformPoint(boundsMax - boundsMin) -
                                             instance.transform.transformPoint({0, 0, 0})) *
                                0.5f;
        std::copy(instance.lod->distances, instance.lod->distances + kLodLevelCount, lodGroup.distances);
        for (int i = 0; i < kLodLevelCount; i++) lodGroup.levels[i] = instance.lodLevels[i].meshKey != 0;

        lodGroup.castsShadow = (instance.drawMask & kDrawMaskCastsShadow) != 0;
        const i32 id = i32(lodGroups.size());
        lodGroups.push_back(lodGroup);
        if (Gear::switchGet("ZD_LIST_LODS")) {  // debug: every LOD set's instance
            std::string levels;
            for (int i = 0; i < kLodLevelCount; i++)
                if (lodGroup.levels[i])
                    levels += Gear::format(" %d from %.1f (%s)", i, i ? lodGroup.distances[i] : 0.0f,
                                           assets.library().nameOf(instance.lodLevels[i].meshKey).c_str());
            Gear::traceWrite(Gear::Channel::Lods, "LOD %s (%s) at %.2f %.2f %.2f, half diagonal %.2f:%s\n",
                             assets.library().nameOf(instance.objectKey).c_str(),
                             assets.library().nameOf(instance.meshKey).c_str(), lodGroup.center.x, lodGroup.center.y,
                             lodGroup.center.z, lodGroup.halfDiagonal, levels.c_str());
        }

        for (u8 i = 0; i < kLodLevelCount; i++) {
            const LyN::K3D::DrawInstance::LodLevel& level = instance.lodLevels[i];
            if (level.meshKey)
                addInstance(instance, level.meshKey, level.partMaterials, level.partNoMaterial, id, i, assets);
        }
    }

    const double drawMs = profileLoad ? loadMs() : 0;
    {  // the instances' view distances (+0x64, k3d::cullDistance): how many a view with scale ~0.7 and far ~1575 caps
        size_t bands[kDistanceBandCount] = {};  // the item's own distance, before the view's scale
        size_t noVolume = 0;
        for (const LyN::K3D::DrawInstance* instancePointer : allInstances) {
            auto mesh = assets.mesh(instancePointer->meshKey);
            if (!mesh) {
                noVolume++;
                continue;
            }

            const f32 distance = LyN::K3D::cullDistance(&mesh->render.volume, instancePointer->transform,
                                                        instancePointer->farCullFactor);
            bands[distanceBandOf(distance)]++;
        }

        LOG_INFO(
            "renderer: instance view distances: %zu under 25 m, %zu under 100, %zu under 400, %zu under 1500, %zu more "
            "(%zu without a mesh)",
            bands[0], bands[1], bands[2], bands[3], bands[4], noVolume);
    }

    sceneSectorLists = sectorLists.size();  // the visual items' lists go after (collectVisualItems)
    probeClouds = scene.probeClouds;
    for (const DrawItem& smogItem : smogItems)
        LOG_INFO("renderer: smog volume %s at %.1f %.1f %.1f, radius %.1f, mode %u, noise scale %.2f speed %.2f "
                 "intensity %.2f",
                 assets.library().nameOf(smogItem.objectKey).c_str(), smogItem.center.x, smogItem.center.y,
                 smogItem.center.z, smogItem.radius, smogItem.material->smogMode, smogItem.material->smogNoise[0],
                 smogItem.material->smogNoise[1], smogItem.material->smogNoise[2]);
    setLights(scene, assets);
    const double lightMs = profileLoad ? loadMs() : 0;
    size_t sfxForwardDraws = 0;
    size_t litBasic = 0;

    for (const DrawItem& item : blend) {
        if (item.material->sfx)
            sfxForwardDraws++;
        else if (litForward(item))
            litBasic++;
    }

    setViewSettings(scene, assets);
    const double settingsMs = profileLoad ? loadMs() : 0;
    setLensFlares(scene, assets);
    if (profileLoad)
        Gear::traceWrite(Gear::Channel::LoadProfile,
                         "ZD_LOAD_PROFILE renderer setScene: draws %.1f ms, lights %.1f, settings %.1f, flares %.1f\n",
                         drawMs, lightMs - drawMs, settingsMs - lightMs, loadMs() - settingsMs);
    if (Gear::switchGet(
            "ZD_LIST_SHADOW_CASTERS")) {  // debug: the forward and SplashRabbids casters in each spot's frustum
        auto inFrustum = [](const Gear::Mat4& viewProjection, Gear::Vec3 center) {
            const Gear::Vec3 clip = viewProjection.transformPoint(center);
            const f32 w = viewProjection.at(3, 0) * center.x + viewProjection.at(3, 1) * center.y +
                          viewProjection.at(3, 2) * center.z + viewProjection.at(3, 3);

            return w > 0 && std::fabs(clip.x / w) < 1 && std::fabs(clip.y / w) < 1 && clip.z / w > 0 && clip.z / w < 1;
        };

        for (const ShadowJob& shadowJob : shadowJobs) {
            auto report = [&](const DrawItem& item, const char* how) {
                if (inFrustum(shadowJob.viewProj, item.center))
                    Gear::traceWrite(Gear::Channel::ShadowCasters,
                                     "shadow caster (%s) %s %s in the map of the light at %.2f %.2f %.2f\n", how,
                                     assets.library().nameOf(item.objectKey).c_str(),
                                     assets.library().nameOf(item.mtaKey).c_str(), shadowJob.position.x,
                                     shadowJob.position.y, shadowJob.position.z);
            };

            for (const SfxCaster& caster : shadowSfx)
                report(caster.item, caster.mode == 0 ? "SplashRabbids, own shader" : "SplashRabbids, mask");
            for (const DrawItem& item : shadowSolid)
                if (item.spotShadow == 2 && (item.material->sfx || item.material->alpha == LyN::K3D::AlphaMode::Blend))
                    report(item, "forward, solid");
            for (const DrawItem& item : shadowMasked)
                if (item.material->alpha == LyN::K3D::AlphaMode::Blend) report(item, "forward, mask");
        }
    }

    if (warmedScene != &scene) {
        // Nothing prepared this scene's kit visuals (the boot's scene, a load without the worker): now
        warmKitMaterials.clear();
        for (u32 viiKey : scene.kitVisuals) warmKitVisual(viiKey, assets);
        for (size_t at = 0; at < warmKitMaterials.size(); at++) warmMaterial(warmKitMaterials[at], assets, true);
        if (Gear::traceOn(Gear::Channel::LoadProfile))
            Gear::traceWrite(Gear::Channel::LoadProfile,
                             "ZD_LOAD_PROFILE renderer kit visuals: %zu visuals, %zu materials\n",
                             scene.kitVisuals.size(), warmKitMaterials.size());
        warmKitMaterials.clear();
    }
    while (!prepareFirePipelines()) {}  // (the boot scene, a load without the worker: the pipelines now)
    warmedScene = nullptr;
    sweepScene = nullptr;
    sweepArmed = true;  // the earlier states' resources go some frames from now (sweepStep)

    sweepFrames = 0;
    LOG_INFO("renderer: %zu meshes, %zu textures, %zu materials; draws: %zu opaque, %zu mask, %zu decal, %zu blend "
             "(%zu SplashRabbids, %zu lit BasicRabbids), %zu SplashRabbids G-buffer, %zu sky, %zu refraction, %zu LDR "
             "bloom; spot shadow "
             "casters: %zu solid (%zu depth batch), %zu alpha-tested, %zu SplashRabbids with their own shader or a "
             "mask; %zu instances of LOD sets with several levels",
             meshes.size(), textures.size(), materials.size(), opaque.size(), mask.size(), decals.size(), blend.size(),
             sfxForwardDraws, litBasic, sfxOpaque.size(), skies.size(), refractionItems.size(), ldrBloomItems.size(),
             shadowSolid.size(),
             size_t(std::count_if(shadowSolid.begin(), shadowSolid.end(),
                                  [](const DrawItem& item) { return item.spotShadow == 1; })),
             shadowMasked.size(), shadowSfx.size(), lodGroups.size());
}

// The loader has the next scene ready before it commits its objects. Build only cache entries
// here: no draw list, sector, light or view state may change until setScene at the commit.
bool Renderer::Impl::prepareSceneResources(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets, u64 generation) {
    if (warmScene != &scene || warmGeneration != generation) {
        sweepBegin(scene, assets);
        warmScene = &scene;
        warmGeneration = generation;
        warmMeshes.clear();
        warmLightmaps.clear();
        warmMaterials.clear();
        warmVisuals = scene.kitVisuals;
        warmKitMaterials.clear();
        warmMeshAt = warmLightmapAt = warmMaterialAt = warmVisualAt = warmKitMaterialAt = 0;
        warmSteps = 0;
        warmMaxStepMs = 0;
        std::unordered_set<u32> seenMeshes, seenLightmaps, seenMaterials;
        auto gather = [&](u32 meshKey, const std::vector<u32>& materialKeys, const std::vector<u8>& noMaterial) {
            if (meshKey && seenMeshes.insert(meshKey).second) warmMeshes.push_back(meshKey);
            for (size_t i = 0; i < materialKeys.size(); ++i)
                if ((i >= noMaterial.size() || !noMaterial[i]) && materialKeys[i] &&
                    seenMaterials.insert(materialKeys[i]).second)
                    warmMaterials.push_back(materialKeys[i]);
        };

        auto gatherInstance = [&](const LyN::K3D::DrawInstance& instance) {
            if (instance.lightmapKey && seenLightmaps.insert(instance.lightmapKey).second)
                warmLightmaps.push_back(instance.lightmapKey);
            for (u32 key : instance.lightmapRnmKeys)
                if (key && seenLightmaps.insert(key).second) warmLightmaps.push_back(key);
            if (instance.lodLevels.empty())
                gather(instance.meshKey, instance.partMaterials, instance.partNoMaterial);
            else
                for (const auto& level : instance.lodLevels)
                    gather(level.meshKey, level.partMaterials, level.partNoMaterial);
        };

        for (const auto& instance : scene.instances) gatherInstance(instance);
        for (const auto& instance : scene.hiddenInstances) gatherInstance(instance);
    }

    const auto started = std::chrono::steady_clock::now();
    auto withinBudget = [&] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() <
               kPrewarmSliceMilliseconds;
    };

    do {
        if (warmMeshAt < warmMeshes.size()) {
            const u32 key = warmMeshes[warmMeshAt++];
            if (auto mesh = assets.mesh(key); mesh && !mesh->render.vertices.empty()) uploadMesh(key, *mesh);
            sweepKeepMesh(key);
        } else if (warmLightmapAt < warmLightmaps.size()) {
            const u32 key = warmLightmaps[warmLightmapAt++];
            texture(key, assets);
            sweepKeepTexture(key);
        } else if (warmMaterialAt < warmMaterials.size()) {
            const u32 key = warmMaterials[warmMaterialAt++];
            warmMaterial(key, assets);
        } else if (warmKitMaterialAt < warmKitMaterials.size()) {
            warmMaterial(warmKitMaterials[warmKitMaterialAt++], assets, true);
        } else if (warmVisualAt < warmVisuals.size()) {
            warmKitVisual(warmVisuals[warmVisualAt++], assets);
        } else if (!prepareFirePipelines()) {
            // (a FIRe pipeline made here, not at the first draw that needs it: the HUD's, the first state's)
        } else {
            if (Gear::traceOn(Gear::Channel::LoadProfile))
                Gear::traceWrite(
                    Gear::Channel::LoadProfile,
                    "ZD_LOAD_PROFILE renderer prewarm: %zu meshes, %zu lightmaps, %zu materials, "
                    "%zu slices, max %.1f ms\n",
                    warmMeshes.size(), warmLightmaps.size(), warmMaterials.size(), warmSteps + 1,
                    std::max(
                        warmMaxStepMs,
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count()));
            warmedScene = &scene;
            warmScene = nullptr;

            return true;
        }
    } while (withinBudget());
    ++warmSteps;
    warmMaxStepMs = std::max(
        warmMaxStepMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());

    return false;
}

// One frame of the engine clocks: TIME's dt is clamped to 1/6 s (0x469930, DAT_00D30204),
// then the global time and the UV clock (0x5A58B0) advance, and each SplashRabbids material
// runs its per-frame update (0x503580).
void Renderer::Impl::advance(f32 dt) {
    dt = std::clamp(dt, 0.0f, kMaxFrameTime);
    frameDt = dt;
    globalTime += dt;
    uvClock += dt;
    for (const auto& sfxMaterial : sfxMaterials) updateSfx(*sfxMaterial, dt);
    sweepStep();
    for (auto& [key, video] : videoTextures) {
        if (!video.eventFrame && video.player && video.player->update(dt)) {
            uploadVideoPlanes(video, video.player->frame());
            video.dirty = true;
        }
    }
}

Renderer::Impl::EmitterGpu Renderer::Impl::emitterGpuMake(const LyN::Particles::Emitter& emitter,
                                                          const LyN::K3D::SectorList& sectors, u32 drawMask,
                                                          LyN::K3D::Assets& assets) {
    EmitterGpu gpu;
    gpu.sectors = sectors;
    gpu.stencil = gbufferStencilOf(drawMask);
    DrawUniforms& uniforms = gpu.uniforms;
    copyMatrix(Gear::Mat4::identity(), uniforms.model);
    std::fill(uniforms.instanceColor, uniforms.instanceColor + 4, 1.0f);
    uniforms.features2[0] = 1;  // vertex colours
    const Gear::Vec3 center{emitter.matrix.m[12], emitter.matrix.m[13], emitter.matrix.m[14]};
    const LyN::Particles::EmitterDef& definition = *emitter.def;
    const Gear::Vec3 half{0.5f * (definition.boundsMax[0] - definition.boundsMin[0]),
                          0.5f * (definition.boundsMax[1] - definition.boundsMin[1]),
                          0.5f * (definition.boundsMax[2] - definition.boundsMin[2])};

    // SH at the emitter (the probe cloud), like any object without a lightmap
    if (LyN::K3D::sampleProbeClouds(probeClouds, center, uniforms.sh)) uniforms.params[0] = 1;
    gpu.radius = std::max(Gear::length(half), 1.0f);
    if (definition.renderType == 2) setupMeshParticles(gpu, emitter, assets);
    for (int layer : drawnLayers(emitter.materialKey, assets)) {
        const GpuMaterial* material = gpuMaterial(emitter.materialKey, layer, assets);
        if (material->sfx)
            gpu.layers.push_back(material);  // other sprite classes (8 BasicRabbids emitters) aren't drawn
    }

    gpu.refractionLayers = refractionLayers(emitter.materialKey, assets);
    return gpu;
}

const Renderer::Impl::EmitterGpu* Renderer::Impl::emitterGpuFind(const LyN::Particles::Emitter* emitter) const {
    if (auto it = emitterGpu.find(emitter); it != emitterGpu.end()) return &it->second;
    if (auto it = runtimeEmitterGpu.find(emitter); it != runtimeEmitterGpu.end()) return &it->second;
    return nullptr;
}

void Renderer::Impl::setRuntimeParticles(const std::vector<LyN::Particles::ParticleItem>& items) {
    runtimeParticles = items;
    runtimeEmitterGpu.clear();
    if (!assets) return;
    for (const LyN::Particles::ParticleItem& item : runtimeParticles)
        for (const LyN::Particles::Emitter& emitter : item.system->emitters)
            runtimeEmitterGpu.emplace(&emitter, emitterGpuMake(emitter, item.sectors, item.system->drawMask, *assets));
}

// The event videos' frames (Renderer::setEventVideoFrames, applied with the frame's submission)
void Renderer::Impl::applyEventVideoFrames(const std::vector<LyN::Events::EventVideoFrame>& frames) {
    eventVideoFrames = frames;
    if (Gear::traceOn(Gear::Channel::Eve))
        Gear::trace(Gear::Channel::Eve, "EVE render: %zu video frame(s), %zu video texture(s)\n", frames.size(),
                    videoTextures.size());
    for (auto& [key, video] : videoTextures) video.eventFrame = nullptr;
    if (!assets) return;
    for (const auto& event : frames) {
        if (Gear::traceOn(Gear::Channel::Eve))
            Gear::trace(Gear::Channel::Eve, "EVE render: target %08X frame %p full %d\n", event.textureKey, event.frame,
                        event.fullScreen);
        if (!event.frame || !event.textureKey) continue;

        // 0x796900 replaces the GPU texture the scene material already samples.
        texture(event.textureKey, *assets);
        if (auto it = videoTextures.find(event.textureKey); it != videoTextures.end()) {
            it->second.eventFrame = event.frame;

            // 0x4DA1A0 supplies the active video to the texture draw (0x4B8060).
            // Upload when assigned, including a capture with no later clock tick.
            uploadVideoPlanes(it->second, event.frame);
            it->second.dirty = true;
        } else if (Gear::traceOn(Gear::Channel::Eve))
            LOG_WARN("EVE render: texture %08X is not an animated TEX", event.textureKey);
    }
}

void Renderer::Impl::setParticles(const LyN::Particles::ParticleWorld* world, LyN::K3D::Assets& assets) {
    particleWorld = world;
    emitterGpu.clear();
    if (!world) return;
    size_t layers = 0, refractionEmitters = 0;
    for (const LyN::Particles::ParticleSystem& system : world->systems()) {
        for (const LyN::Particles::Emitter& emitter : system.emitters) {
            LyN::K3D::SectorList sectors;
            if (auto it = objectSectors.find(system.objectKey); it != objectSectors.end()) sectors = it->second;
            EmitterGpu gpu = emitterGpuMake(emitter, sectors, system.drawMask, assets);
            layers += gpu.layers.size();
            refractionEmitters += !gpu.refractionLayers.empty();
            emitterGpu.emplace(&emitter, std::move(gpu));
        }
    }

    LOG_INFO("renderer: %zu emitters, %zu particle material layers, %zu emitters with refraction layers",
             emitterGpu.size(), layers, refractionEmitters);
}

// What the host set since the last frame, applied in the order it was set (FrameSubmission.h): each case is what the
// setter did when it was called directly.
void Renderer::Impl::apply(FrameSubmission& submission) {
    for (const FrameSubmission::Step& step : submission.steps) {
        switch (step.field) {
            case Field::Fire:
                break;  // (the players' draws come with the submission, below)
            case Field::Displays:
                displays = std::move(*submission.displays);
                break;
            case Field::ViewMasks:
                viewRequired = submission.viewMasks->first;
                viewExcluded = submission.viewMasks->second;
                break;
            case Field::Gamma:
                displayGamma = std::max(kMinDisplayGamma, *submission.gamma);
                break;
            case Field::LightItems:
                lightItems = std::move(*submission.lightItems);
                break;
            case Field::VisualItems:
                visualItems = std::move(*submission.visualItems);
                break;
            case Field::RuntimeParticles:
                runtimeParticleOwners = std::move(submission.ownedSystems);
                setRuntimeParticles(*submission.runtimeParticles);
                break;
            case Field::TrailItems:
                runtimeTrails = std::move(*submission.trailItems);
                break;
            case Field::EffectItems:
                runtimeEffects = std::move(*submission.effectItems);
                break;
            case Field::SpritePacks:
                spritePacks = *submission.spritePacks;
                break;
            case Field::EventVideoFrames:
                eventFrameOwners = std::move(submission.ownedFrames);
                applyEventVideoFrames(*submission.eventVideoFrames);
                break;
            case Field::BootImage:
                bootImageKey = submission.bootImage->first;
                bootImageAlpha = std::clamp(submission.bootImage->second, 0.0f, 1.0f);
                break;
            case Field::TextureProjectors:
                setTextureProjectors(*submission.textureProjectors);
                break;
            case Field::RenderParams:
                applyRenderParams(*submission.renderParams, submission.renderBlocks);
                break;
            case Field::ObjectPlacements:
                setObjectPlacements(*submission.objectPlacements);
                break;
            case Field::Advance:
                advance(step.dt);
                break;
        }
    }

    // FIRe's draws of the frame, the view's and each display's
    if (submission.liveTaken) {
        fireRecorded = std::move(submission.fireRecorded);
        for (size_t i = 0; i < displays.size() && i < submission.displayFireRecorded.size(); ++i)
            displays[i].fireRecorded = std::move(submission.displayFireRecorded[i]);
        stringEntries = std::move(submission.stringEntries);
        submission.liveTaken = false;
    }

    submission.steps.clear();
}

void Renderer::Impl::applyPending() { apply(pending); }

// The frame's target size: the game's viewport (the 16:9 the gamecode set) in a window of another shape is drawn at its own
// size (encode's `boxed`)
void Renderer::Impl::frameTargetSize(u32 width, u32 height, u32& targetWidth, u32& targetHeight) {
    const ScreenLayout layout = screenLayout(LyN::K3D::renderGlobals().ratio, width, height);
    const bool boxed = !layout.safe.covers(width, height) && layout.safe.width > 0 && layout.safe.height > 0;
    targetWidth = boxed && !layout.fill ? layout.safe.width : width;
    targetHeight = boxed && !layout.fill ? layout.safe.height : height;
}

// What the draw reads of the game's live state, for a frame of this size: FIRe's players walked into recordings, the STR
// strings that show, and the render globals. On the main thread, in the frame's hand-over (render-thread.md 2.2, 7.1 step 3)
void Renderer::Impl::snapshotLive(FrameSubmission& submission, u32 width, u32 height) {
    u32 targetWidth = 0, targetHeight = 0;
    frameTargetSize(width, height, targetWidth, targetHeight);
    const u32 ratio = LyN::K3D::renderGlobals().ratio;
    u32 displayWidth = 0, displayHeight = 0;
    FirePass::displayFor(ratio, targetWidth, targetHeight, displayWidth, displayHeight);

    submission.fireRecorded.clear();
    for (LyN::FIRe::Player* player : mainFire)
        submission.fireRecorded.push_back(FireRecording::record(*player, displayWidth, displayHeight));
    submission.displayFireRecorded.clear();
    for (const Display& display : mainDisplays) {
        std::vector<FireRecording>& recorded = submission.displayFireRecorded.emplace_back();
        for (LyN::FIRe::Player* player : display.fire)
            recorded.push_back(FireRecording::record(*player, displayWidth, displayHeight));
    }

    submission.stringEntries.clear();
    for (const LyN::Strings::Entry& entry : LyN::Strings::system().entries())
        if ((entry.displayed || entry.expiring) && !entry.threeD) submission.stringEntries.push_back(entry);
    submission.globals = LyN::K3D::renderGlobals();
    if (overlayPrepare) overlayPrepare();
    if (debugOverlayPrepare) debugOverlayPrepare();
    if (consoleOverlayPrepare) consoleOverlayPrepare();
    submission.liveTaken = true;
}

void Renderer::Impl::applyPending(u32 width, u32 height) {
    snapshotLive(pending, width, height);
    apply(pending);
}

// The frame (about 200 lines, kept whole): the view (encodeView), the full-screen video, the border and the boot
// image, the TV view's copy, the debug views, FIRe and STR, the later display entries, the gamma ramp, the viewport
// into the window and the overlays, in the order of the exe's frame; each step is its own call or its own encoder,
// and the steps share the frame's output, size and stats.
FrameStats Renderer::Impl::encode(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output,
                                  const Camera& gameCamera, u32 width, u32 height) {
    // The game draws everything (the 3D view, the post chain, the cinematic bars, FIRe, STR) into a
    // viewport of the window at the screen ratio the gamecode set, 16:9 (0x48D2D0), and clears the
    // rest of the back buffer each frame (0x482BB0 -> 0x4828E0, K3D_ClearUncoveredScreenSet). In a
    // window of that aspect the viewport is the window; otherwise the frame is drawn at the
    // viewport's size into viewportTarget and set into the window after the ramp (docs/formats/
    // postprocess.md, The game's viewport in the window).
    // The setting "Aspect: Fill" (docs/after-finishing/widescreen.md) is not the exe's: the 3D scene and its post
    // chain are drawn into the whole window, with the field of view widened for a taller one, and only the 2D layers
    // keep the 16:9 safe area (the HUD's edge elements move out to the window's edges)
    const LyN::K3D::RenderGlobals& globals = LyN::K3D::renderGlobals();
    const ScreenLayout layout = screenLayout(globals.ratio, width, height);
    const Camera camera = layout.cameraFor(gameCamera);
    const LyN::K3D::Viewport viewport =
        layout.fill ? LyN::K3D::Viewport{0, 0, width, height} : LyN::K3D::displayViewport(globals.ratio, width, height);
    MTLRenderPassDescriptor* const windowOutput = output;
    const u32 windowWidth = width, windowHeight = height;
    const bool boxed = !viewport.covers(width, height) && viewport.width > 0 && viewport.height > 0;

    // With the ramp on, the ramp's pass writes the viewport's rectangle into the window itself (one pass and no
    // viewport-sized target in place of the ramp into the target and a copy of that into the window: the copy
    // is exact, both are 8-bit unsigned normalised)
    const bool gammaRamp = std::fabs(displayGamma - 1.0f) > kDisplayGammaIdentityEpsilon;
    const bool foldViewport = boxed && gammaRamp;

    if (boxed) {
        if (!foldViewport &&
            (!viewportTarget || viewportTarget.width != viewport.width || viewportTarget.height != viewport.height)) {
            MTLTextureDescriptor* descriptor =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:metalPixelFormat(kColorFormat)
                                                                   width:viewport.width
                                                                  height:viewport.height
                                                               mipmapped:NO];

            descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            descriptor.storageMode = MTLStorageModePrivate;
            viewportTarget = [device newTextureWithDescriptor:descriptor];
        }

        if (!foldViewport) {
            output = [MTLRenderPassDescriptor renderPassDescriptor];
            output.colorAttachments[0].texture = viewportTarget;
            output.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            output.colorAttachments[0].storeAction = MTLStoreActionStore;
        }

        width = viewport.width;
        height = viewport.height;
    }

    // 0x5A02B0 builds a 256-entry gamma ramp and sets it on the D3D device
    // after the frame. [I] Metal has no per-window hardware ramp: render the
    // entire retail frame (including FIRe) into a temporary target, then map
    // its final eight-bit colour into the drawable. The developer overlay is
    // host-only and is drawn after this conversion.
    MTLRenderPassDescriptor* frameOutput = output;
    if (gammaRamp) {
        if (!gammaTarget || gammaTarget.width != width || gammaTarget.height != height) {
            MTLTextureDescriptor* descriptor =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:metalPixelFormat(kColorFormat)
                                                                   width:width
                                                                  height:height
                                                               mipmapped:NO];

            descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            descriptor.storageMode = MTLStorageModePrivate;
            gammaTarget = [device newTextureWithDescriptor:descriptor];
        }

        frameOutput = [MTLRenderPassDescriptor renderPassDescriptor];
        frameOutput.colorAttachments[0].texture = gammaTarget;
        frameOutput.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        frameOutput.colorAttachments[0].storeAction = MTLStoreActionStore;
    }

    encodeVideo(commandBuffer);
    const auto cpuStart = std::chrono::steady_clock::now();
    if (debug.profile && !profilerStore) {  // switched on while running
        profilerStore = GpuProfiler::create(device);
        debug.profile = profilerStore != nullptr;
    }

    profiler = debug.profile ? profilerStore.get() : nullptr;
    if (profiler) profiler->beginFrame();
    FrameStats stats;
    ++shFrameStamp;
    {
        Gear::perf::Scope scope(Gear::perf::kRenderTargets);
        ensureTargets(width, height);
    }

    collectLightItems();  // the run-time objects' lights, after the scene's
    encodeView(commandBuffer, frameOutput, camera, width, height, false, stats);
    encodeFullScreenVideo(commandBuffer, frameOutput, width, height);
    encodeBorder(commandBuffer, frameOutput, width, height, layout.fill ? layout.safe.y : 0,
                 layout.fill ? layout.safe.height
                             : 0);  // 0x4B8F70: after the scene's post chain or the video, before FIRe
    encodeBootImage(commandBuffer, frameOutput, width, height);

    // With a later display entry's view, the TV view's image as its scene and post chain left it: the
    // exe's later view draws over the shared targets the TV view filled, before the TV's FIRe players
    // reach the back buffer's rectangle (0x47FD00's 0x4C1050 is the TV view's), so its rectangle shows
    // that image where it draws nothing ([I] docs/deviations.md T250)
    if (std::any_of(displays.begin(), displays.end(), [](const Renderer::Display& display) { return display.scene; })) {
        id<MTLTexture> frame = frameOutput.colorAttachments[0].texture;
        if (!tvViewCopy || tvViewCopy.width != frame.width || tvViewCopy.height != frame.height ||
            tvViewCopy.pixelFormat != frame.pixelFormat) {
            MTLTextureDescriptor* descriptor =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:frame.pixelFormat
                                                                   width:frame.width
                                                                  height:frame.height
                                                               mipmapped:NO];

            descriptor.usage = MTLTextureUsageShaderRead;
            descriptor.storageMode = MTLStorageModePrivate;
            tvViewCopy = [device newTextureWithDescriptor:descriptor];
        }

        if (frame
                .framebufferOnly) {  // (Renderer::outputRead asks for a readable drawable whenever a display has a view)
            LOG_ERROR("display: the TV view's image can't be read from a framebuffer-only drawable");
        } else {
            id<MTLBlitCommandEncoder> blit = beginBlit(commandBuffer, "display: the TV view's image");
            [blit copyFromTexture:frame toTexture:tvViewCopy];
            [blit endEncoding];
        }
    }

    // ZD_SHOW_COLLISION (debug.mm)
    if (debug.collision && ensureCollision()) encodeCollision(commandBuffer, frameOutput, camera, width, height);

    // ZD_SHOW_NAVMESH (debug.mm)
    if (debug.navMesh && ensureNavMesh()) encodeNavMesh(commandBuffer, frameOutput, camera, width, height);
    // Under Fill the 2D layers are laid by the safe area (the 16:9 rectangle retail draws everything into) in the
    // window-sized target; the HUD's edge elements move out by the margins (4.5, 4.6 of the doc)
    f32 safeRect[4] = {0, 0, 1, 1};
    const u32 safeSize[2] = {layout.safe.width, layout.safe.height};
    const EdgeMargins safeMargins = layout.margins();
    if (layout.fill) layout.safeFractions(safeRect);
    {
        Gear::perf::Scope scope(Gear::perf::kFireEncode);
        if (!fireRecorded.empty())
            encodeFire(commandBuffer, frameOutput, width, height, fireRecorded, layout.fill ? safeRect : kFullRect,
                       nullptr, layout.extended() ? &safeMargins : nullptr);
    }  // the HUD (fire.mm)

    // 0x4802C0 -> 0x47F5E0 -> 0x48E550(1,...,0): 2D STR is queued before
    // the scene, but its batch flag 1 excludes it from 0x47FD00's early flush.
    // Draw after that function's post/FIRe passes, before the display gamma ramp.
    if (layout.fill)
        encodeStr(commandBuffer, frameOutput, width, height, 0, safeRect, safeSize, kFullRect);
    else
        encodeStr(commandBuffer, frameOutput, width, height);

    // The later display entries the TV shows, each in its rectangle: its view of the level with one,
    // its FIRe players, then its STR viewport's 2D text (the same order as view 0's: 0x47FD00's scene and
    // FIRe, then 0x47F5E0's 2D batch)
    for (const Renderer::Display& entry : displays) {
        // Under Fill the entry's rectangle (fractions of the safe area) is mapped onto the real viewport, a corner's
        // rectangle (the minimap's picture-in-picture) moved by that corner's margins
        Renderer::Display display = entry;
        if (layout.fill) layout.mapRect(entry.rect, display.rect);
        Renderer::Display content = display;
        const bool fitMap = display.scene && display.strViewport == 1 && !display.fireRecorded.empty();
        if (fitMap) {
            // [I, T282] Map geometry and STR share the authored FIRe stage's bounds.
            // 0x4772B0 scissors to the display rectangle, and 0xADF8F0 fits its stage.
            // Apply the same fit when the native drawable is taller or wider than the stage.
            const LyN::FIRe::Rect& stage = display.fireRecorded.front().stage();

            // The fit is on FIRe's display (800 x 450 for the game's ratio, 0x4C1620), which the entry's
            // rectangle is stretched over, so its places are fractions of the display
            u32 fireDisplayWidth = 0, fireDisplayHeight = 0;
            LyN::FIRe::fireDisplaySize(globals.ratio, width, height, width, height, fireDisplayWidth,
                                       fireDisplayHeight);
            const LyN::FIRe::Affine fit = LyN::FIRe::stageFit(stage, fireDisplayWidth, fireDisplayHeight);
            const f32 fitX = stage.xMin * fit.a + fit.tx;
            const f32 fitY = stage.yMin * fit.d + fit.ty;
            const f32 fitWidth = (stage.xMax - stage.xMin) * fit.a;
            const f32 fitHeight = (stage.yMax - stage.yMin) * fit.d;

            content.rect[0] += display.rect[2] * fitX / fireDisplayWidth;
            content.rect[1] += display.rect[3] * fitY / fireDisplayHeight;
            content.rect[2] *= fitWidth / fireDisplayWidth;
            content.rect[3] *= fitHeight / fireDisplayHeight;
            content.camera.aspect = (fitWidth / fireDisplayWidth * display.rect[2] * width) /
                                    (fitHeight / fireDisplayHeight * display.rect[3] * height);
        }

        if (content.scene) encodeDisplayView(commandBuffer, frameOutput, content, width, height, stats);
        if (!display.fireRecorded.empty())
            encodeFire(commandBuffer, frameOutput, width, height, display.fireRecorded, display.rect,
                       fitMap ? content.rect : nullptr);
        encodeStr(commandBuffer, frameOutput, width, height, display.strViewport, content.rect);
    }

    if (frameOutput != output) {
        const f32 inverse = 1.0f / displayGamma;
        if (foldViewport) {
            // The uncovered part cleared as the copy below clears it (black), the ramp over the viewport's rectangle
            MTLRenderPassDescriptor* const compose = [windowOutput copy];
            compose.colorAttachments[0].loadAction = MTLLoadActionClear;
            compose.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 1.0);
            id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, compose, "display: gamma ramp");
            [encoder setRenderPipelineState:gammaViewportPass];
            [encoder setViewport:MTLViewport{f64(viewport.x), f64(viewport.y), f64(viewport.width),
                                             f64(viewport.height), 0, 1}];
            const struct {
                u32 origin[2];
                f32 inverse;
                u32 padding;
            } bytes = {{viewport.x, viewport.y}, inverse, 0};
            [encoder setFragmentBytes:&bytes length:sizeof(bytes) atIndex:0];
            [encoder setFragmentTexture:gammaTarget atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [encoder endEncoding];
        } else {
            id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, output, "display: gamma ramp");
            [encoder setRenderPipelineState:gammaPass];
            [encoder setFragmentBytes:&inverse length:sizeof(inverse) atIndex:0];
            [encoder setFragmentTexture:gammaTarget atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [encoder endEncoding];
        }
    }

    if (boxed && !foldViewport) {
        // The uncovered part: the whole back buffer cleared, then the viewport over it. The exe's clear
        // (0x482BB0 -> 0x4828E0, a D3DCOLOR) is set by the gamecode to 0x121212 (K3D_ClearUncoveredScreenSet),
        // which our ramp pass would brighten to a clear gray; the retail game's bars are BLACK (the user's
        // retail observation, 2026-11-14), so they are cleared to black and the traced colour is not
        // used here (docs/deviations.md T313 (2)). Black stays black through the ramp.
        MTLRenderPassDescriptor* const compose = [windowOutput copy];
        compose.colorAttachments[0].loadAction = MTLLoadActionClear;
        compose.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 1.0);
        id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, compose, "display: viewport");
        {
            [encoder setRenderPipelineState:viewportPass];
            [encoder setViewport:MTLViewport{f64(viewport.x), f64(viewport.y), f64(viewport.width),
                                             f64(viewport.height), 0, 1}];
            const u32 origin[2] = {viewport.x, viewport.y};
            [encoder setFragmentBytes:origin length:sizeof(origin) atIndex:0];
            [encoder setFragmentTexture:viewportTarget atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        }

        [encoder endEncoding];
    }

    if (overlay)  // the host's
        overlay({(__bridge void*)commandBuffer}, {(__bridge void*)windowOutput.colorAttachments[0].texture},
                windowWidth, windowHeight);
    if (debugOverlay)  // the developer features' text, over the console's
        debugOverlay({(__bridge void*)commandBuffer}, {(__bridge void*)windowOutput.colorAttachments[0].texture},
                     windowWidth, windowHeight);
    if (consoleOverlay)  // the developer console (ZD_CONSOLE), over the others
        consoleOverlay({(__bridge void*)commandBuffer}, {(__bridge void*)windowOutput.colorAttachments[0].texture},
                       windowWidth, windowHeight);
    if (profiler)
        profiler->endFrame(commandBuffer,
                           std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - cpuStart).count());

    return stats;
}

void Renderer::Impl::encodeView(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output,
                                const Camera& camera, u32 width, u32 height, bool display, FrameStats& stats) {
    const ViewSettings viewSettings = settingsAt(camera.position);
    if (!display) tvBorder = viewSettings.border;  // 0x480D30's settings, which 0x4B8F70 draws the border from
    std::copy(viewSettings.precompGroups, viewSettings.precompGroups + 4, precompFactors);  // 0x529FF0's, this view's
    if (!display) {
        // The run-time objects' visuals (the first-person body), with the camera's +0x120 (the
        // settings' camera block +0xDC) for their depth range
        {
            Gear::perf::Scope scope(Gear::perf::kVisualCollect);
            collectVisualItems(viewSettings.camera.dc);
        }

        updateSpinningLights(globalTime);
        updateShadowLevels(camera.position);

        // The LOD sets' levels from this camera (0x537810); the spot shadow maps draw the casters' levels as
        // the view picks them, so a map whose kept casters' levels changed redraws (updateShadowCasters)
        viewFovY =
            camera.gameFovY > 0 ? camera.gameFovY : camera.fovY;  // Fill: the game's field, the LOD levels are retail's
        updateLods(camera.position, viewFovY);
    }

    // The camera's clip planes, every frame from the settings (0x4B5FB0 -> 0x4A0910): the far
    // plane when it's positive, the near plane kept within [far x 5e-6, far x 0.999]
    objectDistanceScale =
        viewSettings.camera.distanceScale > 0 ? viewSettings.camera.distanceScale * kObjectDistanceScaleUnit : 1.0f;
    if (viewSettings.camera.far > 0) clipFar = viewSettings.camera.far;
    clipNear =
        std::min(std::max(viewSettings.camera.near, clipFar * kNearPlaneFloorOfFar), clipFar * kNearPlaneCeilingOfFar);

    // The view's sectors first: its light lists hold only the lights of the sectors it reaches
    // (the environment lights' too)
    depthCull = {std::min(viewSettings.camera.objectDistance, clipFar - clipNear) * kObjectDistanceMargin,
                 camera.position, camera.forward()};
    const f32 aspect = camera.aspect > 0 ? camera.aspect : f32(width) / f32(std::max(height, 1u));
    updateSectors(camera, camera.projection(aspect, clipNear, clipFar) * camera.view(), aspect, display);
    depthCull.distance = 0;

    // The spot shadow maps (0x4B3F30 at the start of the scene's render 0x47FD00, after the view's collection): the
    // pool gives each shadowed spot of the view's list a map in the order the view collected them, then each map's
    // casters from its shadow camera (0x4B3A90 -> 0x47D990): a map whose kept casters changed, or that keeps a level
    // object's caster that moved (setObjectPlacements: a door), redraws
    if (!display) {
        assignShadowMaps(Frustum(camera.projection(aspect, clipNear, clipFar) * camera.view()));
        updateShadowCasters();

        // Moving casters (SplashRabbids with their clocks, the run-time objects' visuals) redraw every map every
        // frame in the original; here the maps they would draw something different into (updateShadowRedraws)
        updateShadowRedraws();
        {
            Gear::perf::Scope scope(Gear::perf::kShadows);
            if (shadowsDirty) renderShadowMaps(commandBuffer, stats);
        }

        if (const char* path = Gear::switchGet("ZD_SHADOW_HASH")) hashShadowMaps(commandBuffer, path);
    }

    // The view's sun, and its shadow buffer's cascades drawn with the other shadow buffers before
    // the scene (0x4B3F30; sun.mm). The captures below are views of their own without it.
    pickSun(camera);
    if (sun.shadowed) {
        setupSunShadow(camera, f32(width) / f32(std::max(height, 1u)));
        renderSunShadowMap(commandBuffer, camera, stats);
    }

    // The environment lights this frame, capturing the cubes they lack (0x4B13C0, at the start of
    // the scene's render 0x47FD00)
    {
        Gear::perf::Scope scope(Gear::perf::kEnvCaptures);
        prepareEnvLights(commandBuffer, camera, width, height, viewSettings, stats);
    }

    // This frame's lights (the scene's and the run-time objects'), with this frame's environment maps
    std::vector<GpuLight> frameList = lights;
    for (const EnvLight& envLight : envLights) frameList[envLight.light].misc[2] = envSlotOf(envLight.light);
    Gear::Mat4 viewProjection;

    // The view's object distance (settings +0xE4 -> view +0x358, 0x480C60), 100000 in every
    // block the engine reaches: in practice the far plane x 1.05
    depthCull = {std::min(viewSettings.camera.objectDistance, clipFar - clipNear) * kObjectDistanceMargin,
                 camera.position, camera.forward()};
    SceneRefraction refraction;
    FrameUniforms frameUniforms;
    {
        Gear::perf::Scope scope(Gear::perf::kSceneEncode);
        frameUniforms = encodeScene(commandBuffer, camera, width, height, viewSettings, frameList, false, stats,
                                    viewProjection, &refraction);
    }

    depthCull.distance = 0;
    {
        Gear::perf::Scope scope(Gear::perf::kPostEncode);
        encodePost(commandBuffer, output, camera, width, height, viewSettings, frameUniforms, viewProjection,
                   refraction, stats);
    }
}

void Renderer::Impl::encodeDisplayView(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output,
                                       const Renderer::Display& display, u32 width, u32 height, FrameStats& stats) {
    // The exe draws a later view over the display's whole viewport, through a projection that puts it in its
    // rectangle: the standalone projection over the rectangle's own aspect, scaled by the rectangle's share of
    // the display and moved to its centre (0x48CDA0, 0x48C9F0, LyN::Camera::viewRect / viewProjection). So its
    // pixels in the rectangle are the display's own, at the display's scale, and the item scale of its objects'
    // view distances (0x47C7B0: the projection's smaller scale) is the rectangle's share smaller. The view is
    // drawn into a target of its own the display's size, and its rectangle's pixels are copied into the frame
    // (below). Its masks and render parameters are its own; the frame's noise (frameIndex) and the LOD levels
    // are left as the main view had them [I]
    const LyN::Camera::ViewRect viewRect = LyN::Camera::viewRect(display.rect, width, height);
    const LyN::Camera::ViewProjection viewProjection = LyN::Camera::viewProjection(viewRect, width, height);
    Camera viewCamera = display.camera;
    viewCamera.aspect = viewProjection.aspect;
    viewCamera.ndcScale[0] = viewProjection.scale[0];
    viewCamera.ndcScale[1] = viewProjection.scale[1];
    viewCamera.ndcOffset[0] = viewProjection.offset[0];
    viewCamera.ndcOffset[1] = viewProjection.offset[1];
    if (!displayTarget || displayTarget.width != width || displayTarget.height != height) {
        MTLTextureDescriptor* descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:metalPixelFormat(kColorFormat)
                                                               width:width
                                                              height:height
                                                           mipmapped:NO];

        descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        descriptor.storageMode = MTLStorageModePrivate;
        displayTarget = [device newTextureWithDescriptor:descriptor];
    }

    if (!displayViewPass) {
        MTLRenderPipelineDescriptor* pipelineDescriptor = [MTLRenderPipelineDescriptor new];
        pipelineDescriptor.vertexFunction = [shaderLibrary("core/utils") newFunctionWithName:@"vs_Copy"];
        pipelineDescriptor.fragmentFunction =
            [shaderLibrary("zd/core/display_view") newFunctionWithName:@"ps_DisplayView"];
        pipelineDescriptor.colorAttachments[0].pixelFormat = metalPixelFormat(kColorFormat);
        NSError* error = nil;
        displayViewPass = [device newRenderPipelineStateWithDescriptor:pipelineDescriptor error:&error];
        if (!displayViewPass) {
            LOG_ERROR("display view pipeline: %s", error.localizedDescription.UTF8String);
            return;
        }
    }

    const u32 savedRequired = viewRequired, savedExcluded = viewExcluded;
    const LyN::K3D::RenderParamsManager::View savedParams = renderParams;
    const u32 savedFrame = frameIndex;
    std::vector<u8> savedLods(lodGroups.size());

    for (size_t i = 0; i < lodGroups.size(); i++) savedLods[i] = lodGroups[i].current;
    const f32 savedNear = clipNear, savedFar = clipFar;
    const u32 savedView = viewIndex;
    viewRequired = display.required;
    viewExcluded = display.excluded;
    renderParams = display.params;
    viewIndex = display.strViewport;  // its CAM view (the settings' composite shows by it, 0x6A6940)
    MTLRenderPassDescriptor* target = [MTLRenderPassDescriptor renderPassDescriptor];
    target.colorAttachments[0].texture = displayTarget;
    target.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    target.colorAttachments[0].storeAction = MTLStoreActionStore;
    encodeView(commandBuffer, target, viewCamera, width, height, true, stats);
    viewRequired = savedRequired;
    viewExcluded = savedExcluded;
    renderParams = savedParams;
    viewIndex = savedView;
    frameIndex = savedFrame;
    for (size_t i = 0; i < lodGroups.size(); i++) lodGroups[i].current = savedLods[i];
    clipNear = savedNear;
    clipFar = savedFar;

    // Into its rectangle of the frame, the TV view's image where the view drew nothing: the exe renders
    // a later entry into the shared targets, whose G-buffer pass clears only the depth and the stencil
    // (0x4CA3C0: 0x5A0460(0x70)) and whose uncovered-screen clear runs once a frame before the entries
    // (0x482BB0, the device's vt+0x2C from 0x480830), so the minimap's picture in picture shows the game
    // around its floor plans. [I] Which of the TV view's targets shows there and how the later view's
    // post chain treats it isn't traced: the TV view's image as its post chain left it (tvViewCopy,
    // encode) is taken (docs/deviations.md T250). The coverage is the view's depth (written where it
    // drew); each pixel of the rectangle is the view's own at the same place
    MTLRenderPassDescriptor* into = [MTLRenderPassDescriptor renderPassDescriptor];
    into.colorAttachments[0].texture = output.colorAttachments[0].texture;
    into.colorAttachments[0].loadAction = MTLLoadActionLoad;
    into.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, into, "display: view");
    [encoder setViewport:(MTLViewport){f64(viewRect.x), f64(viewRect.y), f64(viewRect.width), f64(viewRect.height), 0.0,
                                       1.0}];
    [encoder setRenderPipelineState:displayViewPass];
    [encoder setFragmentTexture:displayTarget atIndex:0];
    [encoder setFragmentTexture:depthRT atIndex:1];
    [encoder setFragmentTexture:tvViewCopy atIndex:2];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
}

// Renders the scene for one view into hdrRT, the lit scene before the post chain: the
// G-buffer, the deferred lights, fog and smog, the skies and the transparency list (0x47FD00).
// `capture`: an environment light's capture face (no debug views, the frame's noise left alone).
// Returns the frame's constants, which the post chain reads too, and the refraction draws for it
// in `refraction` when given.
//
// Kept whole on purpose (wave 6a): the function encodes the view's passes in the order of 0x47FD00, one encoder per
// pass: the frame's constants, the particle and sprite lists, the G-buffer, the lens flare queries, the texture
// projectors, the AO, the sun's mask, the deferred lights, the shafts, the fog, the skies, the smog and the forward
// pass. Each of the five passes after the G-buffer was tried as a file-local function (the call sequence on the
// encoders stayed the same), but every cut changed the compiled function (cleanup_asm_compare.py: thousands of
// differing lines, a smaller stack frame and other ARC retains), so the passes stay inline, in their order.
FrameUniforms Renderer::Impl::encodeScene(id<MTLCommandBuffer> commandBuffer, const Camera& camera, u32 width,
                                          u32 height, const ViewSettings& viewSettings,
                                          const std::vector<GpuLight>& frameLightList, bool capture, FrameStats& stats,
                                          Gear::Mat4& viewProjection, SceneRefraction* refraction) {
    FrameUniforms frameUniforms{};
    zReadRT = depthRT;  // until a draw with a depth range is drawn (encodeGBufferDepth)

    // Each view picks its own LOD levels (the collection calls the visuals' update), measured
    // with the camera's field of view (camera +0x84), which a capture doesn't change
    updateLods(camera.position, viewFovY);
    const f32 aspect = camera.aspect > 0 ? camera.aspect : f32(width) / f32(std::max(height, 1u));
    Gear::Mat4 projection = camera.projection(aspect, clipNear, clipFar);
    viewProjection = projection * camera.view();

    // The view's object distance scale (view +0x2F0, 0x47C7B0): a perspective projection (its _34 is not 0)
    // takes the smaller of _11 and _22 x 0.6553853, times the settings' +0xE0 / 100
    // Under Fill the game's own picture (its field and the safe area's aspect) gives the number, so the distances
    // objects are shown at stay retail's whatever the window's shape
    Gear::Mat4 gameProjection = projection;
    if (camera.gameAspect > 0) {
        Camera gameCamera = camera;
        gameCamera.fovY = camera.gameFovY;
        gameProjection = gameCamera.projection(camera.gameAspect, clipNear, clipFar);
    }

    itemViewScale = debug.viewDistances
                        ? std::min(gameProjection.at(0, 0), gameProjection.at(1, 1)) * kViewDistanceProjectionScale *
                              (viewSettings.camera.distanceScale * kObjectDistanceScaleUnit)
                        : 0.0f;
    setPassViewProj(projection, camera.view());
    copyMatrix(viewProjection, frameUniforms.viewProj);
    passInverseViewProj(frameUniforms.invViewProj);
    frameUniforms.zBufferParam[0] = projection.at(2, 3);  // GBufferZRead's linear z (fGetLinearZ), from the projection
    frameUniforms.zBufferParam[1] = -projection.at(2, 2);  // the draws were transformed with
    frameUniforms.cameraPos[0] = camera.position.x;
    frameUniforms.cameraPos[1] = camera.position.y;
    frameUniforms.cameraPos[2] = camera.position.z;
    std::copy(viewSettings.ambient, viewSettings.ambient + 3, frameUniforms.ambient);
    std::copy(viewSettings.fillColor, viewSettings.fillColor + 3, frameUniforms.fillColor);
    frameUniforms.viewport[0] = f32(width);
    frameUniforms.viewport[1] = f32(height);
    frameUniforms.viewport[2] = 1.0f / f32(width);
    frameUniforms.viewport[3] = 1.0f / f32(height);
    frameUniforms.exposure[0] = viewSettings.exposure;
    frameUniforms.exposure[1] = kLumWhite;
    frameUniforms.exposure[2] = debug.toneMap ? 0.0f : 1.0f;
    frameUniforms.counts[1] = capture ? 0 : debug.debugView;

    // This view's sectors (0x47D990 from its camera; a capture face is a view of its own,
    // 0x4B2ED0 with sectors on): the lights of sectors it doesn't reach aren't collected, so
    // nothing of theirs is drawn (also kept out of the tiles and the forward list below)
    updateSectors(camera, viewProjection, aspect, capture);
    std::vector<GpuLight> sectorLights;
    const bool lightsHidden = std::find(lightHidden.begin(), lightHidden.end(), 1) != lightHidden.end();
    if (lightsHidden) {
        sectorLights = frameLightList;
        for (size_t i = 0; i < lightHidden.size() && i < sectorLights.size(); i++) {
            if (!lightHidden[i]) continue;
            std::fill(std::begin(sectorLights[i].color), std::end(sectorLights[i].color), 0.0f);
            if (sectorLights[i].misc[0] == 6) sectorLights[i].misc[2] = 0;  // box environment: no map
        }
    }

    const std::vector<GpuLight>& drawnLights = lightsHidden ? sectorLights : frameLightList;
    id<MTLBuffer> frameLights = drawnLights.empty() ? lightBuffer
                                                    : frameBuffers.take(device, shFrameStamp, drawnLights.data(),
                                                                        drawnLights.size() * sizeof(GpuLight));

    if (frameLightList.size() > kMaxCulledLights) {
        LOG_ERROR("renderer: %zu lights, only the first %u are drawn", frameLightList.size(), kMaxCulledLights);
    }

    frameUniforms.counts[0] = u32(std::min<size_t>(frameLightList.size(), kMaxCulledLights));
    frameUniforms.debug[0] = debug.sectionCut;
    frameUniforms.time[0] = globalTime;
    std::copy(viewSettings.rimColor, viewSettings.rimColor + 3, frameUniforms.rimColor);
    frameUniforms.lighting[0] = viewSettings.lightFactor;
    frameUniforms.lighting[1] = viewSettings.envIntensity;

    // The AO (group 0x8, view +0x2E68 / +0x2E6C, 0x480C60): applied in the lighting pass
    frameUniforms.lighting[2] = viewSettings.ao ? 1.0f : 0.0f;
    frameUniforms.lighting[3] = viewSettings.aoContrast;
    frameUniforms.post[0] = viewSettings.saturation;
    frameUniforms.post[1] = viewSettings.noise * kNoiseScaleGain;
    frameUniforms.post[2] = viewSettings.noise * kNoiseOffsetGain;
    frameUniforms.post[3] = viewSettings.remap ? 1.0f : 0.0f;

    // The vignette runs when the effect's bit is set and a texture is (0x521F10: the new one, +0x2CC, or the old
    // one, +0x2D0). 0x521DF0: with both, the old is samp_VignettingPrevious and ENABLE_VIGNETTING_BLEND blends the
    // two by +0x2D4; with the old alone it is read as the vignette (the new one gone: the group's target has none);
    // the constants are the same
    if ((viewSettings.vignette || viewSettings.vignetteOld) && (viewSettings.effects & kEffectVignette)) {
        f32 rampLow = viewSettings.vignetteCenter - viewSettings.vignetteWidth;
        f32 rampRange = (viewSettings.vignetteWidth + viewSettings.vignetteCenter) - rampLow;
        frameUniforms.vignette[0] = viewSettings.vignetteBlend;
        frameUniforms.vignette[1] = rampRange == 0 ? 0 : 1.0f / rampRange;
        frameUniforms.vignette[2] = rampRange == 0 ? 0 : -(frameUniforms.vignette[1] * rampLow);
        frameUniforms.vignette[3] = viewSettings.vignetteStrength;
        frameUniforms.postExtra[0] =
            viewSettings.vignetteOld && viewSettings.vignette && !debug.noVignetteBlend ? 1.0f : 0.0f;
    }

    for (int i = 0; i < kRemapLutEntries; i++)
        for (int c = 0; c < 3; c++) frameUniforms.remap[i][c] = viewSettings.remapLut[i][c];

    // +0x4 is always on; the mask decides, and the bloom test (0x4BC8A0) needs a blur weight.
    const bool bloomWeights =
        viewSettings.bloomWeight >= 1.0f / kByteScale || viewSettings.bloomAlphaWeight >= 1.0f / kByteScale;
    frameUniforms.bloom[0] = !debug.noBloom && (viewSettings.effects & kEffectBloom) && bloomWeights ? 1.0f : 0.0f;
    const Gear::Vec3 forward = camera.forward();
    frameUniforms.cameraForward[0] = forward.x;
    frameUniforms.cameraForward[1] = forward.y;
    frameUniforms.cameraForward[2] = forward.z;
    if (frameUniforms.bloom[0] > 0 && viewSettings.bloomExtra.depthFog) {
        // bloomDepthFogParams (0x4BC6D0): colours per byte / 255; the ramp over the bloom
        // value per channel, the other over view depth.
        const ViewSettings::BloomExtra& bloomExtra = viewSettings.bloomExtra;
        for (int k = 0; k < 3; k++) {
            auto byteOf = [k](u32 colour) { return f32((colour >> (8 * k)) & kByteMask) / kByteScale; };
            const f32 low = byteOf(bloomExtra.fogColorLow);
            const f32 high = byteOf(bloomExtra.fogColorHigh);
            const f32 range = byteOf(bloomExtra.fogBloomRange);

            frameUniforms.fogCoef[k] = range > 0 ? (high - low) / range : kFogUnboundedCoefficient;
            frameUniforms.fogOffset[k] = low;
        }

        const f32 depthRange = bloomExtra.fogDepth[1] - bloomExtra.fogDepth[0];
        frameUniforms.fogCoef[3] = 1.0f / depthRange;
        frameUniforms.fogOffset[3] = -bloomExtra.fogDepth[0] / depthRange;
        frameUniforms.fogParams[0] = bloomExtra.fogSaturation;
        frameUniforms.fogParams[1] = bloomExtra.mergeScale;
        frameUniforms.fogParams[2] = bloomExtra.fogDensity;
        frameUniforms.fogParams[3] = bloomExtra.fogStrength;  // x +0xD8, the cross-fade weight (1 when settled)
        frameUniforms.bloom[2] = 1.0f;
    }

    // 0x51EBA0: strength and opacity must both exceed 0.01.
    frameUniforms.zoomBlur[0] = (viewSettings.effects & kEffectZoomBlur) && viewSettings.zoomBlur[2] > kZoomBlurLeast &&
                                        viewSettings.zoomBlur[3] > kZoomBlurLeast
                                    ? 1.0f
                                    : 0.0f;
    frameUniforms.dof[0] =
        (viewSettings.effects & kEffectDepthOfField) ? 1.0f : 0.0f;  // the DOF test (0x521BE0) always passes
    std::copy(viewSettings.fog.color, viewSettings.fog.color + 3, frameUniforms.worldFog);  // also the smog colour

    // Smog (0x4BE2E0 / 0x4BE060): when the settings allow it and a smog volume is in view
    bool smogThisFrame = false;
    if (viewSettings.fog.smog && smogObjectsPass) {
        const Frustum view(viewProjection);
        for (const DrawItem& smogItem : smogItems) smogThisFrame |= visible(view, smogItem);
    }

    if (smogThisFrame) {
        frameUniforms.smog[0] = viewSettings.fog.smogDensity * kSmogDensityScale;  // PS_GlobalSmog3D.f4_SmogCurve
        frameUniforms.smog[1] = viewSettings.fog.smogPower;
        frameUniforms.smog[2] = 1;
        frameUniforms.smog[3] = debug.smogScale;

        // VS_Smog3D.f4_NearPlane (0x4FD470): the forward axis through a point 1 cm past the near plane
        const Gear::Vec3 axis = camera.forward(), point = camera.position + axis * (clipNear + kSmogNearPlaneOffset);
        frameUniforms.smogNearPlane[0] = axis.x;
        frameUniforms.smogNearPlane[1] = axis.y;
        frameUniforms.smogNearPlane[2] = axis.z;
        frameUniforms.smogNearPlane[3] = -Gear::dot(axis, point);
    }

    if (viewSettings.fog.on) {  // 0x4BE4B0
        frameUniforms.worldFog[3] =
            std::log2(std::max(1.0f - viewSettings.fog.density * kWorldFogDensityScale, kWorldFogLeastTransmission));
        frameUniforms.worldFogRange[0] = 1.0f - viewSettings.fog.maxFog;
        frameUniforms.worldFogRange[1] = 1.0f;
    }

    if ((viewSettings.effects & kEffectFullscreenColor) &&
        viewSettings.fullscreenColor != 0) {  // test 0x522070, constant 0x521FF0
        for (int k = 0; k < 4; k++)
            frameUniforms.fullscreen[k] = f32((viewSettings.fullscreenColor >> (8 * k)) & kByteMask) / kByteScale;
    }

    if (viewSettings.effects & kEffectAntiAliasing) {  // AA (slot 1), constants 0x51C940 / 0x51CAD0
        const f32 sum = viewSettings.aa.weights[0] + viewSettings.aa.weights[1] + viewSettings.aa.weights[2];
        for (int k = 0; k < 3; k++) frameUniforms.aaWeights[k] = sum != 0 ? viewSettings.aa.weights[k] / sum : 0.0f;
        frameUniforms.aaWeights[3] = viewSettings.aa.threshold;
        frameUniforms.aaParams[0] = viewSettings.aa.step;
        frameUniforms.aaParams[1] = viewSettings.aa.zWeight;
        frameUniforms.aaParams[2] = (viewSettings.aa.flags & 1) ? 1.0f : 0.0f;
    }

    if ((viewSettings.effects & kEffectChromaticAberration) &&
        viewSettings.chromaticAberration > 0.0f) {  // 0x5221D0, 0x522150
        frameUniforms.chromatic[0] = 1.0f - viewSettings.chromaticAberration * kChromaticRedStep;
        frameUniforms.chromatic[1] = 1.0f - viewSettings.chromaticAberration * kChromaticBlueStep;
        frameUniforms.chromatic[3] = 1.0f;
    }

    if (!capture) {
        // 0x51FFE0: the noise tiles about once per 32 pixels, rescaled and moved each
        // frame from a random table (+0x178 / +0x17C taken as 1). The Y scale mixes width
        // and height exactly as the original does.
        auto noiseRandom = [this](u32 k) {
            u32 hash = (frameIndex * 4 + k) * kNoiseHashMultiplier;
            hash ^= hash >> kNoiseHashShift;
            return f32(hash & kNoiseHashMask) / kNoiseHashRange;
        };

        f32 tileColumns = f32(width) / kNoiseTilePixels, tileRows = f32(height) / kNoiseTilePixels;
        frameUniforms.noiseTransform[0] =
            (tileColumns * kNoiseScaleHigh - tileColumns * kNoiseScaleLow) * noiseRandom(0) +
            tileColumns * kNoiseScaleLow;
        frameUniforms.noiseTransform[1] =
            (tileColumns * kNoiseScaleHigh - tileRows * kNoiseScaleLow) * noiseRandom(1) + tileRows * kNoiseScaleLow;
        frameUniforms.noiseTransform[2] = (tileColumns + tileColumns) * noiseRandom(2) - tileColumns;
        frameUniforms.noiseTransform[3] = (tileRows + tileRows) * noiseRandom(3) - tileRows;
        frameIndex++;
    }

    // Particles: this frame's quads (the G-buffer takes blend mode 0, the forward pass the rest)
    std::vector<LyN::Particles::ParticleVertex> particleQuads;
    std::vector<LyN::Particles::ParticleBatch> particleBatches;
    std::vector<ParticleDraw> particleDraws, particleOpaque, particleForward, particleRefraction;
    id<MTLBuffer> particleVertices =
        buildParticles(camera, particleQuads, particleBatches, particleDraws, particleRefraction);

    for (const ParticleDraw& particle : particleDraws)
        (particle.material->sfx->p.blendMode == 0 ? particleOpaque : particleForward).push_back(particle);
    std::vector<TrailVertex> trailVerts;
    std::vector<TrailDraw> trailDraws;
    id<MTLBuffer> trailVertices = buildTrails(camera, trailVerts, trailDraws);
    std::vector<LyN::Particles::ParticleVertex> effectVerts;
    std::vector<EffectDraw> effectDraws;
    id<MTLBuffer> effectVertices = buildEffects(camera, effectVerts, effectDraws);
    std::vector<LyN::K3D::SpriteRecord> spriteRecords;
    std::vector<GpuSpriteDraw> spriteDraws;
    id<MTLBuffer> spriteVertices =
        buildGpuSprites(camera, spriteRecords, spriteDraws, frameUniforms.worldFogRange[1] > 0);

    // Mesh particles, drawn like scene objects
    std::vector<DrawItem> meshOpaque, meshMask, meshBlend, meshSfxOpaque, meshRefraction;
    buildMeshParticles(meshOpaque, meshMask, meshBlend, meshSfxOpaque, &meshRefraction);

    // G-buffer
    MTLRenderPassDescriptor* gbufferDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    id<MTLTexture> gbufferTargets[4] = {albedoRT, normalRT, precompRT, lightParamsRT};
    for (int i = 0; i < 4; i++) {
        gbufferDescriptor.colorAttachments[i].texture = gbufferTargets[i];
        gbufferDescriptor.colorAttachments[i].loadAction = MTLLoadActionClear;
        gbufferDescriptor.colorAttachments[i].storeAction = MTLStoreActionStore;
        gbufferDescriptor.colorAttachments[i].clearColor = MTLClearColorMake(0, 0, 0, 0);
    }

    gbufferDescriptor.depthAttachment.texture = depthRT;
    gbufferDescriptor.depthAttachment.loadAction = MTLLoadActionClear;
    gbufferDescriptor.depthAttachment.storeAction = MTLStoreActionStore;
    gbufferDescriptor.depthAttachment.clearDepth = 1.0;
    gbufferDescriptor.stencilAttachment.texture = stencilRT;
    gbufferDescriptor.stencilAttachment.loadAction = MTLLoadActionClear;
    gbufferDescriptor.stencilAttachment.storeAction = MTLStoreActionStore;
    gbufferDescriptor.stencilAttachment.clearStencil = 0;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, gbufferDescriptor, "G-buffer");

    // Every set of the pass's pipeline, depth-stencil state, stencil reference, cull mode, textures, sampler
    // and vertex slots 0, 3, 5 and 6 goes through the encoder's state cache (encoder_state.h), the pass's draw
    // functions' too: a set of what the encoder already has reaches Metal no more
    EncoderState& state = EncoderState::of(encoder);
    state.cullMode(MTLCullModeNone);

    // Each draw marks the stencil with its reference (DrawItem::stencil): 0x81 where the texture
    // projectors may paint, 0x01 elsewhere (Projectors.mm)
    state.depthStencil(gbufferStencil);
    const Frustum frustum(viewProjection);
    [encoder setVertexBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    state.fragmentSampler(sampler, 0);
    collectForwardLights(frameLightList, frustum);

    // The G-buffer list (view +0x10, flag 0x20): every render item with a G-buffer draw, sorted front to
    // back by 0x4A9F40 (the key of 0x4D10D0: the item's ZList, then the view depth of its volume's centre,
    // near first; sorted by 0x4A6BA0), each item's draw records drawn together (0x480EF0). The engine
    // collects them by kind (the scene's draws, the run-time objects' visuals, SplashRabbids,
    // particles); the entries take that order as the collection order, deviations.md T312.
    struct GEntry {
        enum Kind { kBasic, kVisual, kVisualMask, kSfx, kVisualSfx, kParticles, kFinalShading } kind;
        const DrawItem* item = nullptr;
        const ParticleDraw* particle = nullptr;
        u64 group = 0;
        u32 sub = 0;
        u8 zList = 3;
        Gear::Vec3 centre;
    };

    constexpr u64 kInstance = 1ull << 62, kSystem = 2ull << 62, kMeshItem = 3ull << 62;
    std::vector<GEntry> gEntries;
    std::vector<const DrawItem*> finalShadingOrder;  // the list +0x74C: the items drawn after the lights
    auto addDraw = [&](GEntry::Kind kind, const DrawItem& item) {
        GEntry entry{kind, &item};
        entry.zList = item.zList;
        entry.centre = item.center;

        // a mesh particle: its emitter's mesh item (0x490470), a child of its system's item (0x4DCAA0)
        if (item.system) {
            const LyN::Particles::Emitter& emitter = item.system->emitters[item.emitterIndex];
            entry.group = kMeshItem | (u64(reinterpret_cast<uintptr_t>(&emitter)) << 8) | item.meshItem;
            entry.zList = item.system->zList;  // copied from the system's item (0x490850)
            entry.centre =
                LyN::Particles::meshItemCentre(*item.system, emitter);  // its volume through its matrix (0x4D10D0)
        } else if (item.item) {
            entry.group = kInstance | item.item;
            entry.sub = item.mesh && item.part
                            ? u32(item.part - item.mesh->parts.data()) * kPartLayerStride + u32(item.layer & kLayerMask)
                            : 0;
        }

        gEntries.push_back(entry);
    };

    for (const std::vector<DrawItem>* list : {&opaque, &meshOpaque, &mask, &meshMask})
        for (const DrawItem& item : *list)
            if (visible(frustum, item)) addDraw(GEntry::kBasic, item);

    // the run-time objects' visuals (visual_items.mm): the first-person body's parts, skinned
    for (int k = 0; k < 2; k++) {
        for (const DrawItem& item : k == 0 ? itemOpaque : itemMask) {
            if (!capture) logItemDraw(item, k == 0 ? "opaque" : "alpha-tested", frustum);
            if (visible(frustum, item)) addDraw(k == 0 ? GEntry::kVisual : GEntry::kVisualMask, item);
        }
    }

    // The SelfIllum layers of pass mask 0x120 (K3D SelfIllum::passMask, 0x4F5FA0) are items of this list too (flag 0x20):
    // the view's sort (0x4A9C40) splits those with flag 0x100 into the list the pass "End final shading" draws after
    // the lights (0x4A9BC0, list +0x74C), in this sorted order (encodeFinalShading). The "Z Color buffer" pass
    // (0x4CA3C0) draws them (depth only) with the rest of the list: an entry's pass mask is its layer's (0x4ED900),
    // 0x120 here, and the pass's is 0x20
    for (const std::vector<DrawItem>* list : {&blend, &itemBlend})
        for (const DrawItem& item : *list)
            if (item.material->selfIllumFinalShading && visible(frustum, item)) addDraw(GEntry::kFinalShading, item);

    for (const std::vector<DrawItem>* list : {&sfxOpaque, &meshSfxOpaque})  // SplashRabbids blend mode 0 (tech_GBuffer)
        for (const DrawItem& item : *list)
            if (lodShown(item) && viewShown(item) && sectorVisible(item)) addDraw(GEntry::kSfx, item);
    for (const DrawItem& item : itemSfxOpaque) {  // the run-time objects' SplashRabbids layers of blend mode 0
        if (!capture) logItemDraw(item, "G-buffer SplashRabbids", frustum);
        if (visible(frustum, item)) addDraw(GEntry::kVisualSfx, item);
    }

    if (!debug.noParticles) {  // particles with blend mode 0 (tech_GBuffer)
        for (const ParticleDraw& particle : particleOpaque) {
            GEntry entry{GEntry::kParticles, nullptr, &particle};
            entry.group = kSystem | reinterpret_cast<uintptr_t>(particle.batch->system);
            entry.sub = u32(particle.batch->emitter - particle.batch->system->emitters.data());
            entry.zList = particle.batch->system->zList;
            entry.centre = LyN::Particles::itemCentre(
                *particle.batch->system);  // its volume's centre through its matrix (0x4D10D0)
            gEntries.push_back(entry);
        }
    }

    {
        const Gear::Vec3 forward = camera.forward();
        const f32 translation = -Gear::dot(camera.position, forward);
        std::vector<std::vector<size_t>> items;
        std::unordered_map<u64, size_t> itemOf;

        for (size_t i = 0; i < gEntries.size(); i++) {
            if (!gEntries[i].group) {
                items.push_back({i});
                continue;
            }

            auto [at, fresh] = itemOf.try_emplace(gEntries[i].group, items.size());
            if (fresh) items.emplace_back();
            items[at->second].push_back(i);
        }

        // The items in the view's collection order (see the transparency list, Forward.mm): on, as in the exe
        static const bool sectorOrder = !(Gear::switchGet("ZD_LIST_COLLECTION_ORDER") &&
                                          std::strchr(Gear::switchGet("ZD_LIST_COLLECTION_ORDER"), 'e'));
        if (sectorOrder) {
            std::vector<u64> ranks(items.size(), LyN::K3D::kNoCollectionRank);
            for (size_t group = 0; group < items.size(); group++) {
                const GEntry& firstEntry = gEntries[items[group].front()];
                if (firstEntry.item) {
                    ranks[group] = collectionRank(*firstEntry.item);
                } else if (firstEntry.particle && firstEntry.particle->gpu) {
                    ranks[group] =
                        collectionRank(*firstEntry.particle->batch->system, firstEntry.particle->gpu->sectors);
                }
            }

            std::vector<std::vector<size_t>> collected;
            collected.reserve(items.size());
            for (u32 group : LyN::K3D::collectionOrder(ranks)) collected.push_back(std::move(items[group]));
            items = std::move(collected);
        }

        std::vector<u32> keys(items.size());
        for (size_t group = 0; group < items.size(); group++) {
            std::stable_sort(items[group].begin(), items[group].end(),
                             [&](size_t left, size_t right) { return gEntries[left].sub < gEntries[right].sub; });
            const GEntry& firstEntry = gEntries[items[group].front()];
            keys[group] = LyN::K3D::renderListKey(
                LyN::K3D::renderListDepth(firstEntry.centre, forward, translation, false, 0), firstEntry.zList);
        }

        std::vector<GEntry> sorted;
        sorted.reserve(gEntries.size());
        static const bool collectionOrder = Gear::switchGet("ZD_LIST_COLLECTION_ORDER") &&
                                            std::strchr(Gear::switchGet("ZD_LIST_COLLECTION_ORDER"), 'g');
        if (!collectionOrder) {  // (the diagnostic keeps the draws as collected, this engine's old order)
            for (u32 group : LyN::K3D::renderListSort(keys))
                for (size_t i : items[group]) sorted.push_back(gEntries[i]);
            gEntries = std::move(sorted);
        }
    }

    // The draws in that order, twice (0x47F960): the "Z Color buffer" pass first (0x4CA3C0, its begin 0x4CA4B0: the
    // list drawn with no colour written, the depth states of mode 4 / 5 of variant 0, `depthLessEqualWrite` for a draw
    // record whose mask has 0x4000 and `depthAlwaysWrite` for one without), then the G-buffer pass proper (0x4BCD00:
    // LESSEQUAL and no depth writes for a draw with 0x4000, ALWAYS and none without, the stencil marked where the
    // depth test passes), so of draws at the same depth the last drawn keeps the pixel (docs/formats/render_order.md,
    // The Z Color buffer pass). The draw record's mask bit 0x4000 picks the depth-tested state (the pass's state 1)
    // over state 0 (0x5A6200)
    bool depthRangeDrawn = false;
    const u32 gbufferWidth = u32(albedoRT.width), gbufferHeight = u32(albedoRT.height);
    auto drawGBufferList = [&](bool depthPass) {
        FrameStats depthPassStats;  // (the Z pass's draws are not counted)
        FrameStats& drawStats = depthPass ? depthPassStats : stats;
        auto pipelineFor = [&](id<MTLRenderPipelineState> pipeline) {
            return depthPass ? depthPassOf(pipeline) : pipeline;
        };
        for (const GEntry& entry : gEntries) {
            if (entry.kind == GEntry::kFinalShading) {
                if (!depthPass) {
                    finalShadingOrder.push_back(entry.item);
                    continue;
                }

                // A SelfIllum layer's pass mask 0x120 has the G-buffer list's bit 0x20: this pass draws it (its
                // entry's mask & 0x20, 0x4ED900 / 0x5A6EA0), depth only: the G-buffer pass proper (mask 0x40) does
                // not, and its colour is the pass of mask 0x100's. Its screen's depth is then in the depth buffer
                // under the lights, the fog, the sky and the transparency list, with no G-buffer on it
                const DrawItem& item = *entry.item;
                state.depthStencil(item.depthTest ? depthLessEqualWrite : depthAlwaysWrite);
                state.pipeline(depthPassOf(selfIllumGBuffer));
                state.vertexBuffer(frameLights, 0, kLightsSlot);
                state.fragmentSampler(clampSampler, 1);
                drawVisualItem(encoder, item, drawStats, true, gbufferWidth, gbufferHeight);
                continue;
            }

            const bool tested = entry.item ? entry.item->depthTest : true;
            state.depthStencil(depthPass ? (tested ? depthLessEqualWrite : depthAlwaysWrite)
                                         : (tested ? gbufferStencil : gbufferStencilNoDepth));
            switch (entry.kind) {
                case GEntry::kBasic: {
                    const DrawItem& item = *entry.item;

                    // (the pipeline is picked by nested ternaries: an if chain into a local compiles to other code)
                    state.pipeline(pipelineFor(item.material->basicOpaque
                                                   ? basicOpaquePass
                                                   : (item.material->alpha == LyN::K3D::AlphaMode::Mask
                                                          ? (item.material->diffuseDxt1 ? gbufferMaskDxt1 : gbufferMask)
                                                          : gbufferOpaque)));
                    state.stencilReference(item.stencil);
                    drawItem(encoder, item, drawStats, true);

                    break;
                }
                case GEntry::kVisual:
                case GEntry::kVisualMask: {
                    const DrawItem& item = *entry.item;
                    const bool masked = entry.kind == GEntry::kVisualMask;
                    const bool dxt1 = masked && item.material->diffuseDxt1;
                    state.pipeline(pipelineFor(!masked ? (item.palette ? gbufferOpaqueSkinned : gbufferOpaque)
                                               : dxt1  ? (item.palette ? gbufferMaskDxt1Skinned : gbufferMaskDxt1)
                                                       : (item.palette ? gbufferMaskSkinned : gbufferMask)));
                    state.stencilReference(item.stencil);
                    drawVisualItem(encoder, item, drawStats, true, gbufferWidth, gbufferHeight);
                    depthRangeDrawn |= item.maxZ < 1.0f;

                    break;
                }
                case GEntry::kSfx: {
                    const DrawItem& item = *entry.item;
                    state.pipeline(pipelineFor(sfxGBuffer));
                    state.vertexBuffer(frameLights, 0, kLightsSlot);
                    const SfxMaterial& sfxMaterial = *item.material->sfx;
                    bindSfx(encoder, sfxMaterial,
                            sfxUniforms(sfxMaterial, item.uniforms, ForwardLights{}, false, precompFactor(item)),
                            item.lightmap, nil);
                    state.stencilReference(item.stencil);
                    drawIndexedCached(encoder, item, drawStats);

                    break;
                }
                case GEntry::kVisualSfx: {
                    // The run-time objects' SplashRabbids layers of blend mode 0 (visual_items.mm), culled by their
                    // instance's volume as the items' other draws, with their skinning and depth range. [I] Their
                    // draws don't keep the depth range in the normal's w as rabbids/basic.hlsl's do (no run-time
                    // object with a depth range has such a layer)
                    const DrawItem& item = *entry.item;
                    state.vertexBuffer(frameLights, 0, kLightsSlot);
                    state.pipeline(pipelineFor(item.palette ? sfxGBufferSkinned : sfxGBuffer));
                    const SfxMaterial& sfxMaterial = *item.material->sfx;
                    SfxUniforms uniforms =
                        sfxUniforms(sfxMaterial, item.uniforms, ForwardLights{}, false, precompFactor(item));

                    if (item.matAnim) {  // an instance's values (K3D/MaterialAnimation/MaterialAnimation.h)
                        std::copy(item.matAnim->curves, item.matAnim->curves + 4, uniforms.curves);
                        uniforms.color[3] = item.matAnim->colorAlpha;
                    }

                    bindSfx(encoder, sfxMaterial, uniforms, item.lightmap, nil);
                    state.stencilReference(item.stencil);
                    if (item.maxZ < 1.0f)
                        [encoder setViewport:(MTLViewport){0, 0, double(gbufferWidth), double(gbufferHeight), 0,
                                                           double(item.maxZ)}];
                    if (item.palette) {
                        state.vertexBuffer(item.mesh->blend, 0,
                                           kSkinBlendSlot);  // include/OpGeom.hlsli kSkinBlendBuffer
                        state.vertexBuffer(item.palette, 0, kSkinPaletteSlot);  // kSkinPaletteBuffer
                    }

                    drawIndexedCached(encoder, item, drawStats);
                    if (item.maxZ < 1.0f)
                        [encoder setViewport:(MTLViewport){0, 0, double(gbufferWidth), double(gbufferHeight), 0, 1}];
                    depthRangeDrawn |= item.maxZ < 1.0f;

                    break;
                }
                case GEntry::kParticles: {
                    const ParticleDraw& particle = *entry.particle;
                    state.pipeline(pipelineFor(psfxGBuffer));
                    state.vertexBuffer(frameLights, 0, kLightsSlot);
                    const SfxMaterial& sfxMaterial = *particle.material->sfx;
                    bindSfx(encoder, sfxMaterial,
                            sfxUniforms(sfxMaterial, particle.gpu->uniforms, ForwardLights{}, false), nil, nil);
                    state.stencilReference(particle.gpu->stencil);
                    drawParticles(encoder, particle, particleVertices, drawStats);

                    break;
                }
            }
        }
    };
    drawGBufferList(true);
    drawGBufferList(false);

    // CrackDirt decals, in scene order, without a depth bias: the PC build sets none for them
    // (crackDirt.fx's USE_DEPTHBIAS is never defined, and the exe's only depth-bias writes are
    // the shadow maps', 0x5A8A00). They sit a few millimetres off their surfaces, which the
    // per-draw worldViewProj keeps resolvable.
    state.depthStencil(depthDecal);
    for (const DrawItem& item : decals) {
        if (!visible(frustum, item)) continue;
        state.pipeline(decalPipelines[item.material->decalBlend][item.material->decalTargets]);
        drawItem(encoder, item, stats, true);
    }

    // The run-time objects' CrackDirt layers (visual_items.mm: the zombies' hair bands and beards),
    // skinned, culled by their instance's volume as the items' other draws. [I] After the scene's:
    // the game's decal list takes the items in its collection's order (sector by sector), which
    // isn't mirrored
    {
        const u32 gbufferWidth = u32(albedoRT.width), gbufferHeight = u32(albedoRT.height);
        for (const DrawItem& item : itemDecals) {
            if (!capture) logItemDraw(item, "decal", frustum);
            if (!visible(frustum, item)) continue;
            const u32 blendMode = item.material->decalBlend, targets = item.material->decalTargets;
            state.pipeline(item.palette ? decalPipelinesSkinned[blendMode][targets]
                                        : decalPipelines[blendMode][targets]);
            drawVisualItem(encoder, item, stats, true, gbufferWidth, gbufferHeight);
        }
    }

    [encoder endEncoding];

    // The lens flares' occlusion queries, at the end of the G-buffer pass (0x4CA3C0 -> 0xC13AC0)
    if (!capture) encodeLensFlareQueries(commandBuffer, frameUniforms);

    // The depth the G-buffer's readers take, with the drawn depth ranges undone
    if (depthRangeDrawn) encodeGBufferDepth(commandBuffer);

    // The texture projectors, after the CrackDirt decals (Projectors.mm)
    encodeTextureProjection(commandBuffer, frameUniforms, viewProjection, stats);

    // The AO's compute (0x4AEF60 -> 0x51A6B0) runs only when the switch is on and the project
    // isn't "Rabbids" (0x4AF1E9: *DAT_00D935F8 != 1). ZOMBI is Rabbids (0x45B8EF; default.cfg's
    // ProjectID = RABBIDS keeps it, 0x606760), so it never computes; the apply (0x51A570) still
    // runs with the switch on and samples the AOResult it never made: the device's fallback
    // texture, Internal/White (0x4ACD10 -> device +0x5C, 0x4818C0). ZD_AO_LYNGAME=1 computes it
    // as the engine's "LyNGame" project would (diagnostic).
    static const bool lynGameProject = Gear::switchGet("ZD_AO_LYNGAME") != nullptr;
    const bool aoComputed = viewSettings.ao && lynGameProject && !capture;
    if (aoComputed) encodeAmbientOcclusion(commandBuffer, camera, frameUniforms, width, height);

    // The view's sun's shadow mask, before the light pass reads it (sun.mm)
    const bool sunDrawn = !capture && sun.drawn;
    if (sunDrawn && sun.shadowed) encodeSunShadowMask(commandBuffer, frameUniforms, width, height);

    // Lighting
    cullLights(commandBuffer, frameLightList, camera, projection, width, height);
    MTLRenderPassDescriptor* lightPassDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    lightPassDescriptor.colorAttachments[0].texture = hdrRT;
    lightPassDescriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    lightPassDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    encoder = beginPass(commandBuffer, lightPassDescriptor, "deferred lights");
    [encoder setRenderPipelineState:lighting];
    [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentBuffer:frameLights offset:0 atIndex:3];
    [encoder setFragmentBuffer:tileMasks offset:0 atIndex:4];
    [encoder setFragmentTexture:albedoRT atIndex:0];
    [encoder setFragmentTexture:normalRT atIndex:1];
    [encoder setFragmentTexture:precompRT atIndex:2];
    [encoder setFragmentTexture:zReadRT atIndex:3];  // GBufferZRead
    [encoder setFragmentTexture:shadowMaps atIndex:4];
    [encoder setFragmentTexture:lightParamsRT atIndex:5];
    [encoder setFragmentTexture:aoComputed ? aoResultRT : white atIndex:6];
    const SunLightConsts sunConsts = sunDrawn ? sun.consts : SunLightConsts{};
    [encoder setFragmentBytes:&sunConsts length:sizeof(sunConsts) atIndex:5];
    [encoder setFragmentTexture:sunDrawn && sun.shadowed ? sun.mask : white atIndex:7];
    for (u32 i = 0; i < kMaxEnvMaps; i++) {
        [encoder setFragmentTexture:!capture && i < frameEnvMaps.size() ? frameEnvMaps[i] : blackCube
                            atIndex:kLightingEnvMapFirstSlot + i];
    }

    for (u32 i = 0; i < kMaxSpotMasks; i++) {
        [encoder setFragmentTexture:i < spotMasks.size() ? spotMasks[i] : white atIndex:kLightingSpotMaskFirstSlot + i];
    }

    [encoder setFragmentSamplerState:clampSampler atIndex:2];
    [encoder setFragmentSamplerState:sampler atIndex:0];
    [encoder setFragmentSamplerState:shadowSampler atIndex:1];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];

    // Volumetric shafts (0x4AEF60 -> 0x4C8510, blur 0x4C80D0): into the quarter-size shaft
    // target, composited after the transparent draws
    shaftsThisFrame = !shaftJobs.empty() && shadowMaps && Gear::switchGet("ZD_NO_SHAFTS") == nullptr;
    if (shaftsThisFrame) {
        MTLRenderPassDescriptor* shaftDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        shaftDescriptor.colorAttachments[0].texture = shaftRT;
        shaftDescriptor.colorAttachments[0].loadAction = MTLLoadActionClear;
        shaftDescriptor.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        shaftDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        encoder = beginPass(commandBuffer, shaftDescriptor, "shafts");
        [encoder setRenderPipelineState:shaftPass];
        [encoder setCullMode:MTLCullModeNone];
        [encoder setVertexBuffer:shaftVertices offset:0 atIndex:0];
        [encoder setVertexBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
        [encoder setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
        [encoder setFragmentTexture:shadowMaps atIndex:1];
        [encoder setFragmentSamplerState:shadowSampler atIndex:0];
        // samp_Attenuation (the shape) and samp_ShaftMod (its coordinates scroll without bound): each texture's own
        // sampler state, set per job below
        bool clockRan = false;
        for (size_t k = 0; k < shaftJobs.size(); k++) {
            ShaftJob shaftJob = shaftJobs[k];
            if (shaftJob.lightPos[3] <= 0) continue;  // no shadow map this frame: no shaft (0x4B4950 fails)
            if (const u32 lightIndex = shadowJobs[shaftJob.misc[0]].light;
                lightIndex < lightHidden.size() && lightHidden[lightIndex])
                continue;
            if (!clockRan) {  // 0x4C8510, with the frame's first shaft
                shaftClock += frameDt * kShaftClockStep;
                if (shaftClock > kShaftClockWrap) shaftClock -= kShaftClockWrap;
                clockRan = true;
            }

            shaftJob.modParam[0] *= shaftClock;
            [encoder setVertexBytes:&shaftJob length:sizeof(shaftJob) atIndex:2];
            [encoder setFragmentBytes:&shaftJob length:sizeof(shaftJob) atIndex:2];
            [encoder setFragmentSamplerState:shaftShapeSamplers[k] ? shaftShapeSamplers[k] : sampler atIndex:1];
            [encoder setFragmentSamplerState:shaftModSamplers[k] ? shaftModSamplers[k] : sampler atIndex:2];
            [encoder setFragmentTexture:shaftShapes[k] ? shaftShapes[k] : white atIndex:2];
            [encoder setFragmentTexture:shaftMods[k] ? shaftMods[k] : white atIndex:3];
            [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:shaftIndexCount
                                 indexType:MTLIndexTypeUInt32
                               indexBuffer:shaftIndices
                         indexBufferOffset:0];
            stats.drawCalls++;
        }

        [encoder endEncoding];
        for (int pass = 0; pass < 2; pass++) {  // horizontally into the temp, vertically back
            MTLRenderPassDescriptor* blurDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
            blurDescriptor.colorAttachments[0].texture = pass == 0 ? shaftTempRT : shaftRT;
            blurDescriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            blurDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
            encoder = beginPass(commandBuffer, blurDescriptor, pass == 0 ? "shafts: blur H" : "shafts: blur V");
            [encoder setRenderPipelineState:pass == 0 ? shaftBlurH : shaftBlurV];

            // 0x4C80D0 steps both passes by 1.5 / width (known-bugs.md #17)
            const f32 blurStep[2] = {pass == 0 ? kShaftBlurStep / f32(shaftRT.width) : 0.0f,
                                     pass == 0 ? 0.0f : kShaftBlurStep / f32(shaftRT.width)};
            [encoder setFragmentBytes:blurStep length:sizeof(blurStep) atIndex:0];
            [encoder setFragmentTexture:pass == 0 ? shaftRT : shaftTempRT atIndex:0];
            [encoder setFragmentSamplerState:clampSampler atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [encoder endEncoding];
        }
    }

    // The pass "End final shading" (0x4C90C0, view +0x2EF8, mask 0x100; step 7 of render_order.md), after the lights and
    // before the fog (0x47FD00): the SelfIllum layers of the list +0x74C
    encodeFinalShading(commandBuffer, frameUniforms, frameLights, finalShadingOrder, stats);

    // Fog (0x4C3550, core/fog.fx tech_Fog_Smog): over the lit scene where a G-buffer draw marked the stencil (state 10 of
    // variant 0: not the sky, which holes' stencil is clear, and not a screen only the Z pass drew), before the
    // sky and the transparent draws.
    if (frameUniforms.worldFogRange[1] > 0) {
        MTLRenderPassDescriptor* fogDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        fogDescriptor.colorAttachments[0].texture = hdrRT;
        fogDescriptor.colorAttachments[0].loadAction = MTLLoadActionLoad;
        fogDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        fogDescriptor.stencilAttachment.texture = stencilRT;
        fogDescriptor.stencilAttachment.loadAction = MTLLoadActionLoad;
        fogDescriptor.stencilAttachment.storeAction = MTLStoreActionStore;
        encoder = beginPass(commandBuffer, fogDescriptor, "fog");
        [encoder setRenderPipelineState:fogPass];
        [encoder setDepthStencilState:fogStencil];
        [encoder setStencilReferenceValue:kStencilGBufferBit];
        [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
        [encoder setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }

    // Skies (the sky renderer, view+0x2F18, mask 0x20000; formats/render_order.md): after the lights
    // and the fog, before the smog (0x47FD00: 0x4862E0 draws the fog, then the sky pass, then the smog
    // objects and "Smog Final", 0x4BE060), unlit, depth-tested against the scene without writing depth.
    if (!skies.empty()) {
        MTLRenderPassDescriptor* skyDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        skyDescriptor.colorAttachments[0].texture = hdrRT;
        skyDescriptor.colorAttachments[0].loadAction = MTLLoadActionLoad;
        skyDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        skyDescriptor.depthAttachment.texture = depthRT;
        skyDescriptor.depthAttachment.loadAction = MTLLoadActionLoad;
        skyDescriptor.depthAttachment.storeAction = MTLStoreActionStore;
        encoder = beginPass(commandBuffer, skyDescriptor, "sky");
        [encoder setRenderPipelineState:skyPass];
        [encoder setDepthStencilState:depthDecal];  // less-equal, no depth writes
        [encoder setCullMode:MTLCullModeNone];
        [encoder setVertexBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
        [encoder setFragmentSamplerState:sampler atIndex:0];
        for (const DrawItem& item : skies) {
            if (!lodShown(item)) continue;
            if (!viewShown(item) || !sectorVisible(item)) continue;  // skies are items of their sectors like the rest
            const GpuMaterial& material = *item.material;
            SkyUniforms skyUniforms{};
            std::copy(&material.skyConst[0][0], &material.skyConst[0][0] + kSkyConstantCount, &skyUniforms.c[0][0]);
            if (item.matAnim && item.matAnim->sky) {
                // The render instance's SkyMat copy (0x4EB000), after SCR's
                // MATANIM_SetFloat4 command 6 (0x4EAEC0). The source .mta
                // remains immutable and supplies the other sky constants.
                const auto& sky = *item.matAnim->sky;
                for (int c = 0; c < 3; ++c) {
                    skyUniforms.c[0][c] = sky.colorUp[c];
                    skyUniforms.c[1][c] = sky.colorDown[c];
                    skyUniforms.c[4][c] = sky.sunColor[c];
                    skyUniforms.c[5][c] = sky.haloColor[c];
                    skyUniforms.c[7][c] = sky.colorBack[c];
                }

                for (int layer = 0; layer < kSkyLayerCount; ++layer)
                    std::copy_n(sky.layers[layer].color, 4,
                                skyUniforms.c[kSkyLayerColorFirstRow + kSkyLayerColorRowStride * layer]);
            }

            skyUniforms.flags[0] = material.skyFlags;
            [encoder setVertexBuffer:item.mesh->vertices offset:0 atIndex:0];
            DrawUniforms drawUniforms = item.uniforms;
            worldViewProj(drawUniforms.model, drawUniforms.modelViewProj);
            [encoder setVertexBytes:&drawUniforms length:sizeof(DrawUniforms) atIndex:2];
            [encoder setFragmentBytes:&skyUniforms length:sizeof(skyUniforms) atIndex:3];
            for (int i = 0; i < kSkyLayerCount; i++)
                [encoder setFragmentTexture:material.skyLayers[i] ? material.skyLayers[i] : white atIndex:i];
            [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:item.part->indexCount
                                 indexType:MTLIndexTypeUInt32
                               indexBuffer:item.mesh->indices
                         indexBufferOffset:item.part->firstIndex * sizeof(u32)];
            stats.drawCalls++;
        }

        [encoder endEncoding];
    }

    // Smog: the volumes' depths into the smog buffer, then the scene fogged by the thickness
    // in front of each pixel (after the sky, so the sky is fogged too: 0x47FD00); forward draws read
    // the buffer too
    if (frameUniforms.smog[2] > 0) {
        MTLRenderPassDescriptor* smogDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        smogDescriptor.colorAttachments[0].texture = smogRT;
        smogDescriptor.colorAttachments[0].loadAction = MTLLoadActionClear;
        smogDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;

        // (0, -settings +0xD4, 0, 0), 0x4BE2E0
        smogDescriptor.colorAttachments[0].clearColor = MTLClearColorMake(0, -viewSettings.camera.far, 0, 0);
        encoder = beginPass(commandBuffer, smogDescriptor, "smog objects");
        [encoder setRenderPipelineState:smogObjectsPass];
        [encoder setCullMode:MTLCullModeNone];
        [encoder setVertexBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
        [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
        [encoder setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
        const Frustum view(viewProjection);

        for (const DrawItem& item : smogItems) {
            if (!visible(view, item)) continue;
            struct {
                f32 model[16];
                f32 noise[4];
                u32 mode[4];
            } smogUniforms{};
            std::copy(item.uniforms.model, item.uniforms.model + 16, smogUniforms.model);
            const f32 clock =
                std::fmod(globalTime, kMaterialClockWrap);  // the material clock (+0x84), wrapped at 1000 s
            smogUniforms.noise[0] = item.material->smogNoise[0] * kInverseTwoPi;
            smogUniforms.noise[1] = item.material->smogNoise[1] * clock;
            smogUniforms.noise[2] = item.material->smogNoise[2];
            smogUniforms.mode[0] = item.material->smogMode;
            [encoder setVertexBytes:&smogUniforms length:sizeof(smogUniforms) atIndex:2];
            [encoder setFragmentBytes:&smogUniforms length:sizeof(smogUniforms) atIndex:2];
            drawIndexed(encoder, item, stats);
        }

        [encoder endEncoding];
        MTLRenderPassDescriptor* smogFinalDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        smogFinalDescriptor.colorAttachments[0].texture = hdrRT;
        smogFinalDescriptor.colorAttachments[0].loadAction = MTLLoadActionLoad;
        smogFinalDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        encoder = beginPass(commandBuffer, smogFinalDescriptor, "smog");
        [encoder setRenderPipelineState:smogFinalPass];
        [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
        [encoder setFragmentTexture:smogRT atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }

    // Forward (the transparency list, 0x4809E0): alpha-blended BasicRabbids and SplashRabbids.
    if (!capture) {
        for (const DrawItem& item : itemBlend) {
            const char* kind;
            if (item.material->projector)
                kind = "forward Projector";
            else if (item.material->sfx)
                kind = "forward SplashRabbids";
            else
                kind = "forward BasicRabbids";
            logItemDraw(item, kind, frustum);
        }
    }

    encodeForward(commandBuffer, frameUniforms, camera, frustum, frameLights, meshBlend, particleForward,
                  particleVertices, trailDraws, trailVertices, effectDraws, effectVertices, spriteDraws, spriteVertices,
                  stats);
    if (refraction) *refraction = {std::move(meshRefraction), std::move(particleRefraction), particleVertices};

    return frameUniforms;
}

bool Renderer::Impl::renderToPng(const Camera& camera, u32 width, u32 height, const std::string& path, u32 frames) {
    MTLTextureDescriptor* colorDescriptor =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:metalPixelFormat(kColorFormat)
                                                           width:width
                                                          height:height
                                                       mipmapped:NO];

    colorDescriptor.usage = MTLTextureUsageRenderTarget;
    colorDescriptor.storageMode = MTLStorageModePrivate;
    id<MTLTexture> color = [device newTextureWithDescriptor:colorDescriptor];

    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = color;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;

    applyPending(width, height);
    for (u32 i = 1; i < frames; i++) {
        id<MTLCommandBuffer> warm = [queue commandBuffer];
        encode(warm, pass, camera, width, height);
        [warm commit];
    }

    id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
    encode(commandBuffer, pass, camera, width, height);
    id<MTLBuffer> readback = [device newBufferWithLength:size_t(width) * height * kBytesPerPixel
                                                 options:MTLResourceStorageModeShared];
    id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];

    [blit copyFromTexture:color
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(width, height, 1)
                        toBuffer:readback
               destinationOffset:0
          destinationBytesPerRow:width * kBytesPerPixel
        destinationBytesPerImage:size_t(width) * height * kBytesPerPixel];
    [blit endEncoding];
    [commandBuffer commit];
    [commandBuffer waitUntilCompleted];
    if (commandBuffer.error) LOG_ERROR("frame failed: %s", commandBuffer.error.localizedDescription.UTF8String);
    if (const char* pickSpec = Gear::switchGet("ZD_PICK")) {
        u32 pickX = 0, pickY = 0;
        if (std::sscanf(pickSpec, "%u,%u", &pickX, &pickY) == 2 && pickX < width && pickY < height)
            pickWithMeshParticles(camera, width, height, pickX, pickY);
    }

    if (Gear::switchGet("ZD_LOG_FLARES")) {  // each flare's visibility after the last frame
        const f32* visibility = static_cast<const f32*>(flareVisibility.contents);
        for (size_t i = 0; i < flares.size(); i++) {
            const GpuLensFlare& flare = flares[i];
            const Gear::Vec3 edge{flare.cube[1][0] - flare.cube[0][0], flare.cube[1][1] - flare.cube[0][1],
                                  flare.cube[1][2] - flare.cube[0][2]};

            Gear::traceWrite(Gear::Channel::Flares,
                             "flare %zu at %.1f %.1f %.1f: visibility %.3f, registered %d, seen %d, query cube %.2f m, "
                             "bounds %.1f %.1f %.1f .. %.1f %.1f %.1f\n",
                             i, flare.position.x, flare.position.y, flare.position.z, visibility[i],
                             int(flare.registered), i < flareSeen.size() ? int(flareSeen[i]) : -1, Gear::length(edge),
                             flare.boundsMin.x, flare.boundsMin.y, flare.boundsMin.z, flare.boundsMax.x,
                             flare.boundsMax.y, flare.boundsMax.z);
        }
    }

    if (const char* prefix = Gear::switchGet("ZD_ENV_DUMP")) dumpEnvCaptures(prefix);
    if (const char* spec = Gear::switchGet("ZD_SHADOW_DUMP")) dumpShadowMaps(spec);
    if (Gear::switchGet("ZD_LIST_LODS")) {  // the levels the last frame drew
        const f32 lodFovY = camera.gameFovY > 0 ? camera.gameFovY : camera.fovY;
        updateLods(camera.position, lodFovY);
        for (size_t i = 0; i < lodGroups.size(); i++) {
            const LodGroup& lodGroup = lodGroups[i];
            Gear::traceWrite(Gear::Channel::Lods, "LOD %zu at %.1f %.1f %.1f: level %u (measure %.2f)\n", i,
                             lodGroup.center.x, lodGroup.center.y, lodGroup.center.z, unsigned(lodGroup.current),
                             std::max(Gear::length(lodGroup.center - camera.position) - lodGroup.halfDiagonal, 0.0f) *
                                 lodFovY);
        }
    }

    return writePng(path, readback.contents, width, height, false);
}

// --path: one frame per camera, committed back to back like the live window (no wait between
// frames, so they overlap on the GPU), each copied out to its own buffer.
bool Renderer::Impl::renderSequenceToPngs(const std::vector<Camera>& cameras, u32 width, u32 height,
                                          const std::vector<std::string>& paths,
                                          const std::function<void(size_t)>& beforeFrame) {
    MTLTextureDescriptor* colorDescriptor =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:metalPixelFormat(kColorFormat)
                                                           width:width
                                                          height:height
                                                       mipmapped:NO];

    colorDescriptor.usage = MTLTextureUsageRenderTarget;
    colorDescriptor.storageMode = MTLStorageModePrivate;
    std::vector<id<MTLBuffer>> readbacks;
    id<MTLCommandBuffer> last = nil;

    for (size_t i = 0; i < cameras.size(); i++) {
        const Camera& camera = cameras[i];
        if (beforeFrame) beforeFrame(i);
        id<MTLTexture> color = [device newTextureWithDescriptor:colorDescriptor];  // like a new drawable each frame
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = color;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        applyPending(width, height);
        id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
        encode(commandBuffer, pass, camera, width, height);
        id<MTLBuffer> readback = [device newBufferWithLength:size_t(width) * height * kBytesPerPixel
                                                     options:MTLResourceStorageModeShared];
        id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];

        [blit copyFromTexture:color
                         sourceSlice:0
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(width, height, 1)
                            toBuffer:readback
                   destinationOffset:0
              destinationBytesPerRow:width * kBytesPerPixel
            destinationBytesPerImage:size_t(width) * height * kBytesPerPixel];
        [blit endEncoding];
        [commandBuffer commit];
        readbacks.push_back(readback);
        last = commandBuffer;
    }

    if (last) [last waitUntilCompleted];
    bool ok = true;
    for (size_t i = 0; i < readbacks.size() && i < paths.size(); i++)
        ok &= writePng(paths[i], readbacks[i].contents, width, height, false);

    return ok;
}

void Renderer::Impl::captureOutput(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* pass,
                                   const std::string& path) {
    id<MTLTexture> color = pass.colorAttachments[0].texture;
    if (color
            .framebufferOnly) {  // a drawable that was not asked to be readable (Renderer::outputRead): nothing to copy
        LOG_ERROR("capture: the output is a framebuffer-only drawable, %s not written", path.c_str());
        return;
    }

    const u32 width = u32(color.width), height = u32(color.height);
    id<MTLBuffer> readback = [device newBufferWithLength:size_t(width) * height * kBytesPerPixel
                                                 options:MTLResourceStorageModeShared];
    id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];

    [blit copyFromTexture:color
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(width, height, 1)
                        toBuffer:readback
               destinationOffset:0
          destinationBytesPerRow:width * kBytesPerPixel
        destinationBytesPerImage:size_t(width) * height * kBytesPerPixel];
    [blit endEncoding];
    const std::string file = path;  // a copy: the block would capture the reference
    captureWrites.fetch_add(1);
    [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer>) {
      if (!writePng(file, readback.contents, width, height, false)) LOG_ERROR("capture: can't write %s", file.c_str());
      captureWrites.fetch_sub(1);
    }];
}

// PNG from 8-bit pixels: BGRA (the colour format) or RGBA.
bool Renderer::Impl::writePng(const std::string& path, void* pixels, u32 width, u32 height, bool rgba) {
    CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
    const CGBitmapInfo bitmapInfo =
        rgba ? CGBitmapInfo(kCGImageAlphaNoneSkipLast) | CGBitmapInfo(kCGBitmapByteOrder32Big)
             : CGBitmapInfo(kCGImageAlphaNoneSkipFirst) | CGBitmapInfo(kCGBitmapByteOrder32Little);
    CGContextRef context =
        CGBitmapContextCreate(pixels, width, height, kBitsPerComponent, width * kBytesPerPixel, colorSpace, bitmapInfo);
    CGImageRef image = CGBitmapContextCreateImage(context);
    NSURL* url = [NSURL fileURLWithPath:@(path.c_str())];
    CGImageDestinationRef destination =
        CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, nullptr);
    bool ok = destination != nullptr;

    if (destination) {
        CGImageDestinationAddImage(destination, image, nullptr);
        ok = CGImageDestinationFinalize(destination);
        CFRelease(destination);
    }

    CGImageRelease(image);
    CGContextRelease(context);
    CGColorSpaceRelease(colorSpace);
    return ok;
}

Renderer::Renderer(DeviceHandle device, const std::string& shaderDir)
    : impl_(std::make_unique<Impl>((__bridge id<MTLDevice>)device.native, shaderDir)) {}

Renderer::~Renderer() = default;

void Renderer::setScene(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) {
    impl_->applyPending();
    impl_->setScene(scene, assets);
}

bool Renderer::prepareSceneResources(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets, u64 generation) {
    return impl_->prepareSceneResources(scene, assets, generation);
}

// The setters write into the pending submission (FrameSubmission.h); the next encode applies it (Impl::apply)
void Renderer::setLightItems(const std::vector<LyN::K3D::LightItem>& items) {
    impl_->pending.lightItems = items;
    impl_->pending.touch(Field::LightItems);
}

void Renderer::setVisualItems(const std::vector<LyN::K3D::VisualItem>& items) {
    impl_->pending.visualItems = items;
    impl_->pending.touch(Field::VisualItems);
}

void Renderer::prepareVisualItems() {
    impl_->applyPending();
    impl_->collectVisualItems(0.0f);
}

// The systems are copied: the draw reads the frame's own state of them (the item's object may go before the draw does)
void Renderer::setRuntimeParticles(const std::vector<LyN::Particles::ParticleItem>& items) {
    FrameSubmission& pending = impl_->pending;
    pending.ownedSystems.clear();
    std::vector<LyN::Particles::ParticleItem> copies = items;
    for (LyN::Particles::ParticleItem& item : copies) {
        if (!item.system) continue;
        pending.ownedSystems.push_back(std::make_shared<const LyN::Particles::ParticleSystem>(*item.system));
        item.system = pending.ownedSystems.back().get();
    }

    pending.runtimeParticles = std::move(copies);
    pending.touch(Field::RuntimeParticles);
}

void Renderer::setTextureProjectors(const std::vector<LyN::K3D::TextureProjector>& projectors) {
    impl_->pending.textureProjectors = projectors;
    impl_->pending.touch(Field::TextureProjectors);
}

void Renderer::setObjectPlacements(const std::vector<LyN::K3D::ObjectPlacement>& placements) {
    impl_->pending.objectPlacements = placements;
    impl_->pending.touch(Field::ObjectPlacements);
}

// The source blocks' settings are copied with the view: the RDP modifiers own them
void Renderer::setRenderParams(const LyN::K3D::RenderParamsManager::View& view) {
    FrameSubmission& pending = impl_->pending;
    pending.renderBlocks.clear();
    for (const auto* block : view.source) {
        if (!block || !block->settings) continue;
        pending.renderBlocks.push_back({block->key, *block->settings});
    }

    pending.renderParams = view;
    pending.renderParams->source = {};
    pending.touch(Field::RenderParams);
}

// The trails' and effects' state as the frame has it (what the draw reads of them)
void Renderer::setTrailItems(const std::vector<LyN::K3D::TrailItem>& items) {
    std::vector<TrailRender> trails;
    for (const LyN::K3D::TrailItem& item : items) {
        if (!item.trail) continue;
        TrailRender& trail = trails.emplace_back();
        trail.def = item.trail->def();
        trail.points = item.trail->points();
        trail.alpha = item.trail->alpha();
        if (trail.points.size() >= 2) trail.edges = item.trail->smoothedEdges();
        trail.sectors = item.trail->sectors();
    }

    impl_->pending.trailItems = std::move(trails);
    impl_->pending.touch(Field::TrailItems);
}

void Renderer::setEffectItems(const std::vector<const LyN::K3D::EffectModifier*>& items) {
    std::vector<EffectRender> effects;
    for (const LyN::K3D::EffectModifier* modifier : items) {
        if (!modifier || !modifier->registered()) continue;
        effects.push_back({modifier->effect(), modifier->sectors()});
    }

    impl_->pending.effectItems = std::move(effects);
    impl_->pending.touch(Field::EffectItems);
}

// The frames are copied: the video's decoder owns the frame and writes the next one into it
void Renderer::setEventVideoFrames(const std::vector<LyN::Events::EventVideoFrame>& frames) {
    FrameSubmission& pending = impl_->pending;
    pending.ownedFrames.clear();
    std::vector<LyN::Events::EventVideoFrame> copies = frames;
    for (LyN::Events::EventVideoFrame& event : copies) {
        if (!event.frame) continue;
        pending.ownedFrames.push_back(std::make_shared<const LyN::Bink::Frame>(*event.frame));
        event.frame = pending.ownedFrames.back().get();
    }

    pending.eventVideoFrames = std::move(copies);
    pending.touch(Field::EventVideoFrames);
}

void Renderer::setBootImage(u32 textureKey, f32 alpha) {
    impl_->pending.bootImage = std::make_pair(textureKey, alpha);
    impl_->pending.touch(Field::BootImage);
}

// The render parameters' view (the session's after its frame): each parameter group shows its block, cross-fading from the
// one before. 0x6A6940 consumes the source blocks' current settings, including MDF_Setf curves. Loading the scene once
// must not freeze a world's RDP at its serialized values.
void Renderer::Impl::applyRenderParams(const LyN::K3D::RenderParamsManager::View& view,
                                       const std::vector<RenderBlock>& blocks) {
    renderParams = view;

    // 0x6A6940 consumes the source blocks' current settings, including MDF_Setf curves.
    // Loading the scene once must not freeze a world's RDP at its serialized values.
    if (!assets) return;

    // resolveSettings is a function of the block's settings (the assets and the options it reads don't change
    // between two setViewSettings), so a block is resolved again only when its settings are not the bytes they were
    // when it was last resolved (a bytewise compare of a trivially copyable struct can only call a block changed
    // that wasn't, never the reverse)
    static_assert(std::is_trivially_copyable_v<LyN::World::RenderSettings>);
    std::vector<u32>& updated = resolvedThisCall;
    updated.clear();
    for (const RenderBlock& block : blocks) {
        if (std::find(updated.begin(), updated.end(), block.key) != updated.end()) continue;
        updated.push_back(block.key);
        auto [kept, fresh] = resolvedBlocks.try_emplace(block.key);
        if (!fresh && std::memcmp(&kept->second, &block.settings, sizeof(LyN::World::RenderSettings)) == 0) continue;
        std::memcpy(&kept->second, &block.settings, sizeof(LyN::World::RenderSettings));
        for (auto& source : sources)
            if (!source.volume && source.key == block.key) source.settings = resolveSettings(block.settings, *assets);
    }
}

void Renderer::setCollision(const LyN::CollisionObject::World* world) { impl_->setCollision(world); }
void Renderer::setDynamicCollision(const LyN::MotionLibrary::World* world) { impl_->dynamicCollisionWorld = world; }
void Renderer::setNavMesh(const LyN::Pilot::NavMeshManager* meshes, const std::vector<Gear::Vec3>& path) {
    impl_->setNavMesh(meshes, path);
}

DebugSettings& Renderer::debugSettings() { return impl_->debug; }

void Renderer::pick(const Camera& camera, u32 width, u32 height, u32 x, u32 y) {
    if (x < width && y < height) impl_->pickWithMeshParticles(camera, width, height, x, y);
}

// ZD_PICK's list: the scene's draws and the mesh particles
void Renderer::Impl::pickWithMeshParticles(const Camera& camera, u32 width, u32 height, u32 x, u32 y) {
    std::vector<DrawItem> meshOpaque, meshMask, meshBlend, meshSfx;
    buildMeshParticles(meshOpaque, meshMask, meshBlend, meshSfx);
    meshOpaque.insert(meshOpaque.end(), meshBlend.begin(), meshBlend.end());
    pick(camera, width, height, x, y, meshOpaque);
}

void Renderer::setFire(std::vector<LyN::FIRe::Player*> players) {
    impl_->mainFire = std::move(players);
    impl_->pending.touch(Field::Fire);
}

void Renderer::setDisplays(std::vector<Display> displays) {
    impl_->mainDisplays = std::move(displays);
    impl_->pending.displays = impl_->mainDisplays;
    for (Display& display : *impl_->pending.displays) display.fire.clear();  // the players stay with the main thread
    impl_->pending.touch(Field::Displays);
}

void Renderer::setViewMasks(u32 required, u32 excluded) {
    impl_->pending.viewMasks = std::make_pair(required, excluded);
    impl_->pending.touch(Field::ViewMasks);
}

void Renderer::setDisplayGamma(f32 gamma) {
    impl_->pending.gamma = gamma;
    impl_->pending.touch(Field::Gamma);
}

void Renderer::setOverlay(Overlay overlay, std::function<void()> prepare) {
    impl_->overlay = std::move(overlay);
    impl_->overlayPrepare = std::move(prepare);
}

void Renderer::setDebugOverlay(Overlay overlay, std::function<void()> prepare) {
    impl_->debugOverlay = std::move(overlay);
    impl_->debugOverlayPrepare = std::move(prepare);
}

void Renderer::setConsoleOverlay(Overlay overlay, std::function<void()> prepare) {
    impl_->consoleOverlay = std::move(overlay);
    impl_->consoleOverlayPrepare = std::move(prepare);
}

void Renderer::advance(f32 dt) { impl_->pending.advance(dt); }

const std::string& Renderer::sectorStatus() const { return impl_->sectorStatus; }

void Renderer::setParticles(const LyN::Particles::ParticleWorld* world, LyN::K3D::Assets& assets) {
    impl_->applyPending();
    impl_->setParticles(world, assets);
}

FrameSubmission Renderer::takeSubmission(const Camera& camera, u32 width, u32 height) {
    impl_->snapshotLive(impl_->pending, width, height);
    FrameSubmission submission = std::move(impl_->pending);
    impl_->pending = FrameSubmission{};
    submission.camera = camera;
    submission.width = width;
    submission.height = height;

    return submission;
}

FrameStats Renderer::draw(FrameSubmission& submission, const Platform::FrameTarget& target) {
    const LyN::K3D::RenderGlobalsScope globals(submission.globals);  // the frame's own render globals
    impl_->apply(submission);
    FrameStats stats = impl_->encode((__bridge id<MTLCommandBuffer>)target.commandBuffer.native,
                                     (__bridge MTLRenderPassDescriptor*)target.pass.native, submission.camera,
                                     submission.width, submission.height);
    if (!submission.capturePath.empty())
        impl_->captureOutput((__bridge id<MTLCommandBuffer>)target.commandBuffer.native,
                             (__bridge MTLRenderPassDescriptor*)target.pass.native, submission.capturePath);

    return stats;
}

bool Renderer::outputRead(const FrameSubmission& submission) const {
    if (!submission.capturePath.empty()) return true;

    const std::vector<Display>& shown = submission.displays ? *submission.displays : impl_->displays;

    return std::any_of(shown.begin(), shown.end(), [](const Display& display) { return display.scene; });
}

void Renderer::drawOffscreen(FrameSubmission& submission) {
    submitOffscreenFrame(submission.width, submission.height,
                         [&](const Platform::FrameTarget& target) { draw(submission, target); });
}

FrameStats Renderer::encode(const Platform::FrameTarget& target, const Camera& camera) {
    impl_->applyPending(target.width, target.height);
    return impl_->encode((__bridge id<MTLCommandBuffer>)target.commandBuffer.native,
                         (__bridge MTLRenderPassDescriptor*)target.pass.native, camera, target.width, target.height);
}

void Renderer::captureOutput(const Platform::FrameTarget& target, const std::string& path) {
    impl_->captureOutput((__bridge id<MTLCommandBuffer>)target.commandBuffer.native,
                         (__bridge MTLRenderPassDescriptor*)target.pass.native, path);
}

bool Renderer::renderToPng(const Camera& camera, u32 width, u32 height, const std::string& path, u32 frames) {
    return impl_->renderToPng(camera, width, height, path, frames);
}

bool Renderer::renderSequenceToPngs(const std::vector<Camera>& cameras, u32 width, u32 height,
                                    const std::vector<std::string>& paths,
                                    const std::function<void(size_t)>& beforeFrame) {
    return impl_->renderSequenceToPngs(cameras, width, height, paths, beforeFrame);
}

}  // namespace Host::Render
