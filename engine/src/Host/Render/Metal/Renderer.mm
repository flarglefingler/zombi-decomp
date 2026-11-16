// The Metal renderer: its public functions, the scene and particles set-up, the frame (encode,
// encodeScene) and the offscreen renders. Renderer::Impl is declared in renderer_impl.h, and its
// other parts are in the files next to this one, by subsystem.
#include "Render/Metal/renderer_impl.h"
#include "FIRe/Draw.h"
#include "FIRe/FIRePlayer.h"
#include "Strings/StringSystem.h"
#include "K3D/display_viewport.h"
#include "K3D/natives.h"
#include "K3D/render_list.h"

#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <fstream>
#include <sstream>
#include <unordered_set>

#include "Gear/Core/Perf.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

// Frame structure, after the game's deferred renderer:
//   1. shadow maps for shadow-casting spot lights (static scene: rendered once) and the view's sun's cascades
//   2. G-buffer: albedo, normal, precomputed lighting (lightmap, or SH + ambient)
//   3. lighting: precomputed lighting * albedo + every live omni/spot light and the view's sun (0x4AEF60)
//   4. forward: alpha-blended materials over the lit scene
//   5. tone mapping (hdr_Rendering.fx) into the output
namespace Host::Render {

static bool hasAxes(const Camera& c) { return c.up.x != 0 || c.up.y != 0 || c.up.z != 0; }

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
    for (const LyN::K3D::SceneParticles& p : scene.particles) objectSectors[p.objectKey] = p.sectors;
    lodGroups.clear();
    placedObjects.clear();  // (their draws are the new scene's)

    // The scene's draws, then those of the objects not rendered from load, hidden (DrawItem::hidden)
    // until an object the engine's world runs shows them (setObjectPlacements)
    std::vector<const LyN::K3D::DrawInstance*> all;
    all.reserve(scene.instances.size() + scene.hiddenInstances.size());
    for (const LyN::K3D::DrawInstance& inst : scene.instances) all.push_back(&inst);
    for (const LyN::K3D::DrawInstance& inst : scene.hiddenInstances) all.push_back(&inst);
    viiLightmaps.clear();
    for (const LyN::K3D::DrawInstance* ip : all)
        if (ip->lightmapKey)
            viiLightmaps[ip->viiKey] = {ip->lightmapKey, {ip->lightmapRnmKeys[0], ip->lightmapRnmKeys[1]}};
    for (const LyN::K3D::DrawInstance* ip : all) {
        const LyN::K3D::DrawInstance& inst = *ip;
        if (inst.lodLevels.empty()) {
            addInstance(inst, inst.meshKey, inst.partMaterials, inst.partNoMaterial, -1, 0, assets);
            continue;
        }

        // A LOD set: every level's draws, one level shown per frame (updateLods)
        // The set's bounding volume is its first level's (0x4DBA70), the box around the mesh
        LodGroup g;
        auto first = assets.mesh(inst.lodLevels[0].meshKey);
        if (!first) continue;
        const Gear::Vec3 lo = first->render.boundsMin, hi = first->render.boundsMax;
        g.center = inst.transform.transformPoint((lo + hi) * 0.5f);
        g.halfDiagonal =
            Gear::length(inst.transform.transformPoint(hi - lo) - inst.transform.transformPoint({0, 0, 0})) * 0.5f;
        std::copy(inst.lod->distances, inst.lod->distances + 6, g.distances);
        for (int i = 0; i < 6; i++) g.levels[i] = inst.lodLevels[i].meshKey != 0;
        g.castsShadow = (inst.drawMask & 0x400000) != 0;
        const i32 id = i32(lodGroups.size());
        lodGroups.push_back(g);
        if (Gear::switchGet("ZD_LIST_LODS")) {  // debug: every LOD set's instance
            std::string levels;
            for (int i = 0; i < 6; i++)
                if (g.levels[i])
                    levels += Gear::format(" %d from %.1f (%s)", i, i ? g.distances[i] : 0.0f,
                                           assets.library().nameOf(inst.lodLevels[i].meshKey).c_str());
            LOG_INFO("LOD %s (%s) at %.2f %.2f %.2f, half diagonal %.2f:%s",
                     assets.library().nameOf(inst.objectKey).c_str(), assets.library().nameOf(inst.meshKey).c_str(),
                     g.center.x, g.center.y, g.center.z, g.halfDiagonal, levels.c_str());
        }

        for (u8 i = 0; i < 6; i++) {
            const LyN::K3D::DrawInstance::LodLevel& level = inst.lodLevels[i];
            if (level.meshKey)
                addInstance(inst, level.meshKey, level.partMaterials, level.partNoMaterial, id, i, assets);
        }
    }

    const double drawMs = profileLoad ? loadMs() : 0;
    {  // the instances' view distances (+0x64, k3d::cullDistance): how many a view with scale ~0.7 and far ~1575 caps
        size_t bands[5] = {};  // < 25 m, < 100, < 400, < 1500, more (the item's own distance, before the view's scale)
        size_t noVolume = 0;
        for (const LyN::K3D::DrawInstance* ip : all) {
            auto mesh = assets.mesh(ip->meshKey);
            if (!mesh) {
                noVolume++;
                continue;
            }

            const f32 dist = LyN::K3D::cullDistance(&mesh->render.volume, ip->transform, ip->farCullFactor);
            bands[dist < 25 ? 0 : dist < 100 ? 1 : dist < 400 ? 2 : dist < 1500 ? 3 : 4]++;
        }

        LOG_INFO(
            "renderer: instance view distances: %zu under 25 m, %zu under 100, %zu under 400, %zu under 1500, %zu more "
            "(%zu without a mesh)",
            bands[0], bands[1], bands[2], bands[3], bands[4], noVolume);
    }

    sceneSectorLists = sectorLists.size();  // the visual items' lists go after (collectVisualItems)
    probeClouds = scene.probeClouds;
    for (const DrawItem& d : smogItems)
        LOG_INFO(
            "renderer: smog volume %s at %.1f %.1f %.1f, radius %.1f, mode %u, noise scale %.2f speed %.2f intensity %.2f",
            assets.library().nameOf(d.objectKey).c_str(), d.center.x, d.center.y, d.center.z, d.radius,
            d.material->smogMode, d.material->smogNoise[0], d.material->smogNoise[1], d.material->smogNoise[2]);
    setLights(scene, assets);
    const double lightMs = profileLoad ? loadMs() : 0;
    size_t sfxForwardDraws = 0;
    size_t litBasic = 0;

    for (const DrawItem& d : blend) {
        if (d.material->sfx)
            sfxForwardDraws++;
        else if (litForward(d))
            litBasic++;
    }

    setViewSettings(scene, assets);
    const double settingsMs = profileLoad ? loadMs() : 0;
    setLensFlares(scene, assets);
    if (profileLoad)
        LOG_INFO("ZD_LOAD_PROFILE renderer setScene: draws %.1f ms, lights %.1f, settings %.1f, flares %.1f", drawMs,
                 lightMs - drawMs, settingsMs - lightMs, loadMs() - settingsMs);
    if (Gear::switchGet(
            "ZD_LIST_SHADOW_CASTERS")) {  // debug: the forward and SplashRabbids casters in each spot's frustum
        auto inFrustum = [](const Gear::Mat4& vp, Gear::Vec3 c) {
            const Gear::Vec3 p = vp.transformPoint(c);
            const f32 w = vp.at(3, 0) * c.x + vp.at(3, 1) * c.y + vp.at(3, 2) * c.z + vp.at(3, 3);
            return w > 0 && std::fabs(p.x / w) < 1 && std::fabs(p.y / w) < 1 && p.z / w > 0 && p.z / w < 1;
        };

        for (const ShadowJob& sj : shadowJobs) {
            auto report = [&](const DrawItem& d, const char* how) {
                if (inFrustum(sj.viewProj, d.center))
                    LOG_INFO("shadow caster (%s) %s %s in the map of the light at %.2f %.2f %.2f", how,
                             assets.library().nameOf(d.objectKey).c_str(), assets.library().nameOf(d.mtaKey).c_str(),
                             sj.position.x, sj.position.y, sj.position.z);
            };

            for (const SfxCaster& c : shadowSfx)
                report(c.item, c.mode == 0 ? "SplashRabbids, own shader" : "SplashRabbids, mask");
            for (const DrawItem& d : shadowSolid)
                if (d.spotShadow == 2 && (d.material->sfx || d.material->alpha == LyN::K3D::AlphaMode::Blend))
                    report(d, "forward, solid");
            for (const DrawItem& d : shadowMasked)
                if (d.material->alpha == LyN::K3D::AlphaMode::Blend) report(d, "forward, mask");
        }
    }

    if (warmedScene != &scene) {
        // Nothing prepared this scene's kit visuals (the boot's scene, a load without the worker): now
        warmKitMaterials.clear();
        for (u32 viiKey : scene.kitVisuals) warmKitVisual(viiKey, assets);
        for (size_t at = 0; at < warmKitMaterials.size(); at++) warmMaterial(warmKitMaterials[at], assets, true);
        if (Gear::switchGet("ZD_LOAD_PROFILE"))
            LOG_INFO("ZD_LOAD_PROFILE renderer kit visuals: %zu visuals, %zu materials", scene.kitVisuals.size(),
                     warmKitMaterials.size());
        warmKitMaterials.clear();
    }
    while (!prepareFirePipelines()) {}  // (the boot scene, a load without the worker: the pipelines now)
    warmedScene = nullptr;
    sweepScene = nullptr;
    sweepArmed = true;  // the earlier states' resources go some frames from now (sweepStep)

    sweepFrames = 0;
    LOG_INFO(
        "renderer: %zu meshes, %zu textures, %zu materials; draws: %zu opaque, %zu mask, %zu decal, %zu blend "
        "(%zu SplashRabbids, %zu lit BasicRabbids), %zu SplashRabbids G-buffer, %zu sky, %zu refraction, %zu LDR bloom; spot shadow "
        "casters: %zu solid (%zu depth batch), %zu alpha-tested, %zu SplashRabbids with their own shader or a "
        "mask; %zu instances of LOD sets with several levels",
        meshes.size(), textures.size(), materials.size(), opaque.size(), mask.size(), decals.size(), blend.size(),
        sfxForwardDraws, litBasic, sfxOpaque.size(), skies.size(), refractionItems.size(), ldrBloomItems.size(),
        shadowSolid.size(),
        size_t(
            std::count_if(shadowSolid.begin(), shadowSolid.end(), [](const DrawItem& d) { return d.spotShadow == 1; })),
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
        auto gather = [&](u32 meshKey, const std::vector<u32>& materials, const std::vector<u8>& noMaterial) {
            if (meshKey && seenMeshes.insert(meshKey).second) warmMeshes.push_back(meshKey);
            for (size_t i = 0; i < materials.size(); ++i)
                if ((i >= noMaterial.size() || !noMaterial[i]) && materials[i] &&
                    seenMaterials.insert(materials[i]).second)
                    warmMaterials.push_back(materials[i]);
        };

        auto instance = [&](const LyN::K3D::DrawInstance& inst) {
            if (inst.lightmapKey && seenLightmaps.insert(inst.lightmapKey).second)
                warmLightmaps.push_back(inst.lightmapKey);
            for (u32 key : inst.lightmapRnmKeys)
                if (key && seenLightmaps.insert(key).second) warmLightmaps.push_back(key);
            if (inst.lodLevels.empty())
                gather(inst.meshKey, inst.partMaterials, inst.partNoMaterial);
            else
                for (const auto& level : inst.lodLevels)
                    gather(level.meshKey, level.partMaterials, level.partNoMaterial);
        };

        for (const auto& inst : scene.instances) instance(inst);
        for (const auto& inst : scene.hiddenInstances) instance(inst);
    }

    const auto started = std::chrono::steady_clock::now();
    auto withinBudget = [&] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() < 5.0;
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
            if (Gear::switchGet("ZD_LOAD_PROFILE"))
                LOG_INFO(
                    "ZD_LOAD_PROFILE renderer prewarm: %zu meshes, %zu lightmaps, %zu materials, "
                    "%zu slices, max %.1f ms",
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
    for (const auto& m : sfxMaterials) updateSfx(*m, dt);
    sweepStep();
    for (auto& [key, video] : videoTextures) {
        if (!video.eventFrame && video.player && video.player->update(dt)) {
            uploadVideoPlanes(video, video.player->frame());
            video.dirty = true;
        }
    }
}

Renderer::Impl::EmitterGpu Renderer::Impl::emitterGpuMake(const LyN::Particles::Emitter& e,
                                                          const LyN::K3D::SectorList& sectors, u32 drawMask,
                                                          LyN::K3D::Assets& assets) {
    EmitterGpu g;
    g.sectors = sectors;
    g.stencil = gbufferStencilOf(drawMask);
    DrawUniforms& du = g.uniforms;
    copyMatrix(Gear::Mat4::identity(), du.model);
    std::fill(du.instanceColor, du.instanceColor + 4, 1.0f);
    du.features2[0] = 1;  // vertex colours
    const Gear::Vec3 center{e.matrix.m[12], e.matrix.m[13], e.matrix.m[14]};
    const LyN::Particles::EmitterDef& d = *e.def;
    const Gear::Vec3 half{0.5f * (d.boundsMax[0] - d.boundsMin[0]), 0.5f * (d.boundsMax[1] - d.boundsMin[1]),
                          0.5f * (d.boundsMax[2] - d.boundsMin[2])};

    // SH at the emitter (the probe cloud), like any object without a lightmap
    if (LyN::K3D::sampleProbeClouds(probeClouds, center, du.sh)) du.params[0] = 1;
    g.radius = std::max(Gear::length(half), 1.0f);
    if (d.renderType == 2) setupMeshParticles(g, e, assets);
    for (int layer : drawnLayers(e.materialKey, assets)) {
        const GpuMaterial* m = gpuMaterial(e.materialKey, layer, assets);
        if (m->sfx) g.layers.push_back(m);  // other sprite classes (8 BasicRabbids emitters) aren't drawn
    }

    g.refractionLayers = refractionLayers(e.materialKey, assets);
    return g;
}

const Renderer::Impl::EmitterGpu* Renderer::Impl::emitterGpuFind(const LyN::Particles::Emitter* e) const {
    if (auto it = emitterGpu.find(e); it != emitterGpu.end()) return &it->second;
    if (auto it = runtimeEmitterGpu.find(e); it != runtimeEmitterGpu.end()) return &it->second;
    return nullptr;
}

void Renderer::Impl::setRuntimeParticles(const std::vector<LyN::Particles::ParticleItem>& items) {
    runtimeParticles = items;
    runtimeEmitterGpu.clear();
    if (!assets) return;
    for (const LyN::Particles::ParticleItem& item : runtimeParticles)
        for (const LyN::Particles::Emitter& e : item.system->emitters)
            runtimeEmitterGpu.emplace(&e, emitterGpuMake(e, item.sectors, item.system->drawMask, *assets));
}

void Renderer::setTrailItems(const std::vector<LyN::K3D::TrailItem>& items) { impl_->runtimeTrails = items; }
void Renderer::setEffectItems(const std::vector<const LyN::K3D::EffectModifier*>& items) {
    impl_->runtimeEffects = items;
}
void Renderer::setEventVideoFrames(const std::vector<LyN::Events::EventVideoFrame>& frames) {
    impl_->eventVideoFrames = frames;
    if (Gear::traceOn(Gear::Channel::Eve))
        Gear::trace(Gear::Channel::Eve, "EVE render: %zu video frame(s), %zu video texture(s)\n", frames.size(),
                    impl_->videoTextures.size());
    for (auto& [key, video] : impl_->videoTextures) video.eventFrame = nullptr;
    if (!impl_->assets) return;
    for (const auto& event : frames) {
        if (Gear::traceOn(Gear::Channel::Eve))
            Gear::trace(Gear::Channel::Eve, "EVE render: target %08X frame %p full %d\n", event.textureKey, event.frame,
                        event.fullScreen);
        if (!event.frame || !event.textureKey) continue;

        // 0x796900 replaces the GPU texture the scene material already samples.
        impl_->texture(event.textureKey, *impl_->assets);
        if (auto it = impl_->videoTextures.find(event.textureKey); it != impl_->videoTextures.end()) {
            it->second.eventFrame = event.frame;

            // 0x4DA1A0 supplies the active video to the texture draw (0x4B8060).
            // Upload when assigned, including a capture with no later clock tick.
            impl_->uploadVideoPlanes(it->second, event.frame);
            it->second.dirty = true;
        } else if (Gear::traceOn(Gear::Channel::Eve))
            LOG_WARN("EVE render: texture %08X is not an animated TEX", event.textureKey);
    }
}

void Renderer::setBootImage(u32 textureKey, f32 alpha) {
    impl_->bootImageKey = textureKey;
    impl_->bootImageAlpha = std::clamp(alpha, 0.0f, 1.0f);
}

void Renderer::Impl::setParticles(const LyN::Particles::ParticleWorld* world, LyN::K3D::Assets& assets) {
    particleWorld = world;
    emitterGpu.clear();
    if (!world) return;
    size_t layers = 0, refractionEmitters = 0;
    for (const LyN::Particles::ParticleSystem& sys : world->systems()) {
        for (const LyN::Particles::Emitter& e : sys.emitters) {
            LyN::K3D::SectorList sectors;
            if (auto it = objectSectors.find(sys.objectKey); it != objectSectors.end()) sectors = it->second;
            EmitterGpu g = emitterGpuMake(e, sectors, sys.drawMask, assets);
            layers += g.layers.size();
            refractionEmitters += !g.refractionLayers.empty();
            emitterGpu.emplace(&e, std::move(g));
        }
    }

    LOG_INFO("renderer: %zu emitters, %zu particle material layers, %zu emitters with refraction layers",
             emitterGpu.size(), layers, refractionEmitters);
}

FrameStats Renderer::Impl::encode(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w,
                                  u32 h) {
    // The game draws everything (the 3D view, the post chain, the cinematic bars, FIRe, STR) into a
    // viewport of the window at the screen ratio the gamecode set, 16:9 (0x48D2D0), and clears the
    // rest of the back buffer each frame (0x482BB0 -> 0x4828E0, K3D_ClearUncoveredScreenSet). In a
    // window of that aspect the viewport is the window; otherwise the frame is drawn at the
    // viewport's size into viewportTarget and set into the window after the ramp (docs/formats/
    // postprocess.md, The game's viewport in the window)
    const LyN::K3D::RenderGlobals& globals = LyN::K3D::renderGlobals();
    const LyN::K3D::Viewport viewport = LyN::K3D::displayViewport(globals.ratio, w, h);
    MTLRenderPassDescriptor* const windowOutput = output;
    const u32 windowWidth = w, windowHeight = h;
    const bool boxed = !viewport.covers(w, h) && viewport.width > 0 && viewport.height > 0;

    if (boxed) {
        if (!viewportTarget || viewportTarget.width != viewport.width || viewportTarget.height != viewport.height) {
            MTLTextureDescriptor* d =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormat(kColorFormat)
                                                                   width:viewport.width
                                                                  height:viewport.height
                                                               mipmapped:NO];

            d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            d.storageMode = MTLStorageModePrivate;
            viewportTarget = [device newTextureWithDescriptor:d];
        }

        output = [MTLRenderPassDescriptor renderPassDescriptor];
        output.colorAttachments[0].texture = viewportTarget;
        output.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        output.colorAttachments[0].storeAction = MTLStoreActionStore;
        w = viewport.width;
        h = viewport.height;
    }

    // 0x5A02B0 builds a 256-entry gamma ramp and sets it on the D3D device
    // after the frame. [I] Metal has no per-window hardware ramp: render the
    // entire retail frame (including FIRe) into a temporary target, then map
    // its final eight-bit colour into the drawable. The developer overlay is
    // host-only and is drawn after this conversion.
    MTLRenderPassDescriptor* frameOutput = output;
    if (std::fabs(displayGamma - 1.0f) > 1e-5f) {
        if (!gammaTarget || gammaTarget.width != w || gammaTarget.height != h) {
            MTLTextureDescriptor* d =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormat(kColorFormat)
                                                                   width:w
                                                                  height:h
                                                               mipmapped:NO];

            d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            d.storageMode = MTLStorageModePrivate;
            gammaTarget = [device newTextureWithDescriptor:d];
        }

        frameOutput = [MTLRenderPassDescriptor renderPassDescriptor];
        frameOutput.colorAttachments[0].texture = gammaTarget;
        frameOutput.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        frameOutput.colorAttachments[0].storeAction = MTLStoreActionStore;
    }

    encodeVideo(cb);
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
        ensureTargets(w, h);
    }

    collectLightItems();  // the run-time objects' lights, after the scene's
    encodeView(cb, frameOutput, cam, w, h, false, stats);
    encodeFullScreenVideo(cb, frameOutput, w, h);
    encodeBorder(cb, frameOutput, w, h);  // 0x4B8F70: after the scene's post chain or the video, before FIRe
    encodeBootImage(cb, frameOutput, w, h);

    // With a later display entry's view, the TV view's image as its scene and post chain left it: the
    // exe's later view draws over the shared targets the TV view filled, before the TV's FIRe players
    // reach the back buffer's rectangle (0x47FD00's 0x4C1050 is the TV view's), so its rectangle shows
    // that image where it draws nothing ([I] docs/deviations.md T250)
    if (std::any_of(displays.begin(), displays.end(), [](const Renderer::Display& d) { return d.scene; })) {
        id<MTLTexture> frame = frameOutput.colorAttachments[0].texture;
        if (!tvViewCopy || tvViewCopy.width != frame.width || tvViewCopy.height != frame.height ||
            tvViewCopy.pixelFormat != frame.pixelFormat) {
            MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:frame.pixelFormat
                                                                                          width:frame.width
                                                                                         height:frame.height
                                                                                      mipmapped:NO];

            td.usage = MTLTextureUsageShaderRead;
            td.storageMode = MTLStorageModePrivate;
            tvViewCopy = [device newTextureWithDescriptor:td];
        }

        id<MTLBlitCommandEncoder> be = beginBlit(cb, "display: the TV view's image");
        [be copyFromTexture:frame toTexture:tvViewCopy];
        [be endEncoding];
    }

    // ZD_SHOW_COLLISION (debug.mm)
    if (debug.collision && ensureCollision()) encodeCollision(cb, frameOutput, cam, w, h);

    // ZD_SHOW_NAVMESH (debug.mm)
    if (debug.navMesh && ensureNavMesh()) encodeNavMesh(cb, frameOutput, cam, w, h);
    {
        Gear::perf::Scope scope(Gear::perf::kFireEncode);
        if (!firePlayers.empty()) encodeFire(cb, frameOutput, w, h, firePlayers, kFullRect);
    }  // the HUD (fire.mm)

    // 0x4802C0 -> 0x47F5E0 -> 0x48E550(1,...,0): 2D STR is queued before
    // the scene, but its batch flag 1 excludes it from 0x47FD00's early flush.
    // Draw after that function's post/FIRe passes, before the display gamma ramp.
    encodeStr(cb, frameOutput, w, h);

    // The later display entries the TV shows, each in its rectangle: its view of the level with one,
    // its FIRe players, then its STR viewport's 2D text (the same order as view 0's: 0x47FD00's scene and
    // FIRe, then 0x47F5E0's 2D batch)
    for (const Renderer::Display& d : displays) {
        Renderer::Display content = d;
        const bool fitMap = d.scene && d.strViewport == 1 && !d.fire.empty();
        if (fitMap) {
            // [I, T282] Map geometry and STR share the authored FIRe stage's bounds.
            // 0x4772B0 scissors to the display rectangle, and 0xADF8F0 fits its stage.
            // Apply the same fit when the native drawable is taller or wider than the stage.
            const LyN::FIRe::Rect& stage = d.fire.front()->movie().stage();

            // The fit is on FIRe's display (800 x 450 for the game's ratio, 0x4C1620), which the entry's
            // rectangle is stretched over, so its places are fractions of the display
            u32 dw = 0, dh = 0;
            LyN::FIRe::fireDisplaySize(globals.ratio, w, h, w, h, dw, dh);
            const LyN::FIRe::Affine fit = LyN::FIRe::stageFit(stage, dw, dh);
            const f32 x = stage.xMin * fit.a + fit.tx;
            const f32 y = stage.yMin * fit.d + fit.ty;
            const f32 width = (stage.xMax - stage.xMin) * fit.a;
            const f32 height = (stage.yMax - stage.yMin) * fit.d;

            content.rect[0] += d.rect[2] * x / dw;
            content.rect[1] += d.rect[3] * y / dh;
            content.rect[2] *= width / dw;
            content.rect[3] *= height / dh;
            content.camera.aspect = (width / dw * d.rect[2] * w) / (height / dh * d.rect[3] * h);
        }

        if (content.scene) encodeDisplayView(cb, frameOutput, content, w, h, stats);
        if (!d.fire.empty()) encodeFire(cb, frameOutput, w, h, d.fire, d.rect, fitMap ? content.rect : nullptr);
        encodeStr(cb, frameOutput, w, h, d.strViewport, content.rect);
    }

    if (frameOutput != output) {
        id<MTLRenderCommandEncoder> e = beginPass(cb, output, "display: gamma ramp");
        [e setRenderPipelineState:gammaPass];
        const f32 inverse = 1.0f / displayGamma;
        [e setFragmentBytes:&inverse length:sizeof(inverse) atIndex:0];
        [e setFragmentTexture:gammaTarget atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e endEncoding];
    }

    if (boxed) {
        // The uncovered part: the whole back buffer cleared, then the viewport over it. The exe's clear
        // (0x482BB0 -> 0x4828E0, a D3DCOLOR) is set by the gamecode to 0x121212 (K3D_ClearUncoveredScreenSet),
        // which our ramp pass would brighten to a clear gray; the retail game's bars are BLACK (the user's
        // retail observation, 2026-11-14), so they are cleared to black and the traced colour is not
        // used here (docs/deviations.md T313 (2)). Black stays black through the ramp.
        MTLRenderPassDescriptor* const compose = [windowOutput copy];
        compose.colorAttachments[0].loadAction = MTLLoadActionClear;
        compose.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 1.0);
        id<MTLRenderCommandEncoder> e = beginPass(cb, compose, "display: viewport");
        {
            [e setRenderPipelineState:viewportPass];
            [e setViewport:MTLViewport{f64(viewport.x), f64(viewport.y), f64(viewport.width), f64(viewport.height), 0,
                                       1}];
            const u32 origin[2] = {viewport.x, viewport.y};
            [e setFragmentBytes:origin length:sizeof(origin) atIndex:0];
            [e setFragmentTexture:viewportTarget atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        }

        [e endEncoding];
    }

    if (overlay)  // the host's
        overlay((__bridge void*)cb, (__bridge void*)windowOutput.colorAttachments[0].texture, windowWidth,
                windowHeight);
    if (debugOverlay)  // the developer features' text, over the console's
        debugOverlay((__bridge void*)cb, (__bridge void*)windowOutput.colorAttachments[0].texture, windowWidth,
                     windowHeight);
    if (profiler)
        profiler->endFrame(cb,
                           std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - cpuStart).count());

    return stats;
}

void Renderer::Impl::encodeView(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w,
                                u32 h, bool display, FrameStats& stats) {
    const ViewSettings vs = settingsAt(cam.position);
    if (!display) tvBorder = vs.border;  // 0x480D30's settings, which 0x4B8F70 draws the border from
    std::copy(vs.precompGroups, vs.precompGroups + 4, precompFactors);  // 0x529FF0's, this view's
    if (!display) {
        // The run-time objects' visuals (the first-person body), with the camera's +0x120 (the
        // settings' camera block +0xDC) for their depth range
        {
            Gear::perf::Scope scope(Gear::perf::kVisualCollect);
            collectVisualItems(vs.camera.dc);
        }

        updateSpinningLights(globalTime);
        updateShadowLevels(cam.position);

        // The LOD sets' levels from this camera (0x537810); the spot shadow maps draw the casters' levels as
        // the view picks them, so a map whose kept casters' levels changed redraws (updateShadowCasters)
        viewFovY = cam.fovY;
        updateLods(cam.position, viewFovY);

        // Each map's casters from its shadow camera (0x4B3A90 -> 0x47D990): a map whose kept casters changed, or
        // that keeps a level object's caster that moved (setObjectPlacements: a door), redraws
        updateShadowCasters();

        // Moving casters (SplashRabbids with their clocks, the run-time objects' visuals) redraw every map every
        // frame in the original; here the maps they would draw something different into (updateShadowRedraws)
        updateShadowRedraws();
        {
            Gear::perf::Scope scope(Gear::perf::kShadows);
            if (shadowsDirty) renderShadowMaps(cb, stats);
        }

        if (const char* path = Gear::switchGet("ZD_SHADOW_HASH")) hashShadowMaps(cb, path);
    }

    // The camera's clip planes, every frame from the settings (0x4B5FB0 -> 0x4A0910): the far
    // plane when it's positive, the near plane kept within [far x 5e-6, far x 0.999]
    objectDistanceScale = vs.camera.distanceScale > 0 ? vs.camera.distanceScale * 0.01f : 1.0f;
    if (vs.camera.far > 0) clipFar = vs.camera.far;
    clipNear = std::min(std::max(vs.camera.near, clipFar * 5e-6f), clipFar * 0.999f);

    // The view's sectors first: its light lists hold only the lights of the sectors it reaches
    // (the environment lights' too)
    depthCull = {std::min(vs.camera.objectDistance, clipFar - clipNear) * 1.05f, cam.position, cam.forward()};
    const f32 aspect = cam.aspect > 0 ? cam.aspect : f32(w) / f32(std::max(h, 1u));
    updateSectors(cam, Gear::Mat4::perspective(cam.fovY, aspect, clipNear, clipFar) * cam.view(), aspect, display);
    depthCull.distance = 0;

    // The view's sun, and its shadow buffer's cascades drawn with the other shadow buffers before
    // the scene (0x4B3F30; sun.mm). The captures below are views of their own without it.
    pickSun(cam);
    if (sun.shadowed) {
        setupSunShadow(cam, f32(w) / f32(std::max(h, 1u)));
        renderSunShadowMap(cb, cam, stats);
    }

    // The environment lights this frame, capturing the cubes they lack (0x4B13C0, at the start of
    // the scene's render 0x47FD00)
    {
        Gear::perf::Scope scope(Gear::perf::kEnvCaptures);
        prepareEnvLights(cb, cam, w, h, vs, stats);
    }

    // This frame's lights (the scene's and the run-time objects'), with this frame's environment maps
    std::vector<GpuLight> frameList = lights;
    for (const EnvLight& e : envLights) frameList[e.light].misc[2] = envSlotOf(e.light);
    Gear::Mat4 vp;

    // The view's object distance (settings +0xE4 -> view +0x358, 0x480C60), 100000 in every
    // block the engine reaches: in practice the far plane x 1.05
    depthCull = {std::min(vs.camera.objectDistance, clipFar - clipNear) * 1.05f, cam.position, cam.forward()};
    SceneRefraction refraction;
    FrameUniforms fu;
    {
        Gear::perf::Scope scope(Gear::perf::kSceneEncode);
        fu = encodeScene(cb, cam, w, h, vs, frameList, false, stats, vp, &refraction);
    }

    depthCull.distance = 0;
    {
        Gear::perf::Scope scope(Gear::perf::kPostEncode);
        encodePost(cb, output, cam, w, h, vs, fu, vp, refraction, stats);
    }
}

void Renderer::Impl::encodeDisplayView(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output,
                                       const Renderer::Display& d, u32 w, u32 h, FrameStats& stats) {
    // [I] The exe draws the view into its viewport of the back buffer at the viewport's size; here it's
    // drawn at the window's size (the same aspect) into its own target, then into the rectangle with a
    // linear filter (docs/deviations.md T222). Its masks and render parameters are its own; the frame's
    // noise (frameIndex) and the LOD levels are left as the main view had them
    if (!displayTarget || displayTarget.width != w || displayTarget.height != h) {
        MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormat(kColorFormat)
                                                                                      width:w
                                                                                     height:h
                                                                                  mipmapped:NO];

        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModePrivate;
        displayTarget = [device newTextureWithDescriptor:td];
    }

    if (!displayViewPass) {
        MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = [shaderLibrary("core/utils") newFunctionWithName:@"vs_Copy"];
        pd.fragmentFunction = [shaderLibrary("zd/core/display_view") newFunctionWithName:@"ps_DisplayView"];
        pd.colorAttachments[0].pixelFormat = MTLPixelFormat(kColorFormat);
        NSError* error = nil;
        displayViewPass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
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
    viewRequired = d.required;
    viewExcluded = d.excluded;
    renderParams = d.params;
    viewIndex = d.strViewport;  // its CAM view (the settings' composite shows by it, 0x6A6940)
    MTLRenderPassDescriptor* target = [MTLRenderPassDescriptor renderPassDescriptor];
    target.colorAttachments[0].texture = displayTarget;
    target.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    target.colorAttachments[0].storeAction = MTLStoreActionStore;
    encodeView(cb, target, d.camera, w, h, true, stats);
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
    // drew), filtered with its colour
    MTLRenderPassDescriptor* into = [MTLRenderPassDescriptor renderPassDescriptor];
    into.colorAttachments[0].texture = output.colorAttachments[0].texture;
    into.colorAttachments[0].loadAction = MTLLoadActionLoad;
    into.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = beginPass(cb, into, "display: view");
    const f64 W = f64(w), H = f64(h);
    [e setViewport:(MTLViewport){d.rect[0] * W, d.rect[1] * H, d.rect[2] * W, d.rect[3] * H, 0.0, 1.0}];
    [e setRenderPipelineState:displayViewPass];
    [e setFragmentTexture:displayTarget atIndex:0];
    [e setFragmentTexture:depthRT atIndex:1];
    [e setFragmentTexture:tvViewCopy atIndex:2];

    // The rectangle's pixel footprint in the view's target (the window's size over the rectangle's)
    const f32 footprint[2] = {f32(1.0 / std::max(d.rect[2] * W, 1.0)), f32(1.0 / std::max(d.rect[3] * H, 1.0))};
    [e setFragmentBytes:footprint length:sizeof(footprint) atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [e endEncoding];
}

// Renders the scene for one view into hdrRT, the lit scene before the post chain: the
// G-buffer, the deferred lights, fog and smog, the skies and the transparency list (0x47FD00).
// `capture`: an environment light's capture face (no debug views, the frame's noise left alone).
// Returns the frame's constants, which the post chain reads too, and the refraction draws for it
// in `refraction` when given.
FrameUniforms Renderer::Impl::encodeScene(id<MTLCommandBuffer> cb, const Camera& cam, u32 w, u32 h,
                                          const ViewSettings& vs, const std::vector<GpuLight>& frameLightList,
                                          bool capture, FrameStats& stats, Gear::Mat4& vp,
                                          SceneRefraction* refraction) {
    FrameUniforms fu{};
    zReadRT = depthRT;  // until a draw with a depth range is drawn (encodeGBufferDepth)

    // Each view picks its own LOD levels (the collection calls the visuals' update), measured
    // with the camera's field of view (camera +0x84), which a capture doesn't change
    updateLods(cam.position, viewFovY);
    const f32 aspect = cam.aspect > 0 ? cam.aspect : f32(w) / f32(std::max(h, 1u));
    Gear::Mat4 proj = Gear::Mat4::perspective(cam.fovY, aspect, clipNear, clipFar);
    vp = proj * cam.view();

    // The view's object distance scale (view +0x2F0, 0x47C7B0): a perspective projection (its _34 is not 0)
    // takes the smaller of _11 and _22 x 0.6553853, times the settings' +0xE0 / 100
    itemViewScale = debug.viewDistances
                        ? std::min(proj.at(0, 0), proj.at(1, 1)) * 0.6553853f * (vs.camera.distanceScale * 0.01f)
                        : 0.0f;
    setPassViewProj(proj, cam.view());
    copyMatrix(vp, fu.viewProj);
    passInverseViewProj(fu.invViewProj);
    fu.zBufferParam[0] = proj.at(2, 3);  // GBufferZRead's linear z (fGetLinearZ), from the projection
    fu.zBufferParam[1] = -proj.at(2, 2);  // the draws were transformed with
    fu.cameraPos[0] = cam.position.x;
    fu.cameraPos[1] = cam.position.y;
    fu.cameraPos[2] = cam.position.z;
    std::copy(vs.ambient, vs.ambient + 3, fu.ambient);
    std::copy(vs.fillColor, vs.fillColor + 3, fu.fillColor);
    fu.viewport[0] = f32(w);
    fu.viewport[1] = f32(h);
    fu.viewport[2] = 1.0f / f32(w);
    fu.viewport[3] = 1.0f / f32(h);
    fu.exposure[0] = vs.exposure;
    fu.exposure[1] = kLumWhite;
    fu.exposure[2] = debug.toneMap ? 0.0f : 1.0f;
    fu.counts[1] = capture ? 0 : debug.debugView;

    // This view's sectors (0x47D990 from its camera; a capture face is a view of its own,
    // 0x4B2ED0 with sectors on): the lights of sectors it doesn't reach aren't collected, so
    // nothing of theirs is drawn (also kept out of the tiles and the forward list below)
    updateSectors(cam, vp, aspect, capture);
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

    fu.counts[0] = u32(std::min<size_t>(frameLightList.size(), kMaxCulledLights));
    fu.debug[0] = debug.sectionCut;
    fu.time[0] = globalTime;
    std::copy(vs.rimColor, vs.rimColor + 3, fu.rimColor);
    fu.lighting[0] = vs.lightFactor;
    fu.lighting[1] = vs.envIntensity;

    // The AO (group 0x8, view +0x2E68 / +0x2E6C, 0x480C60): applied in the lighting pass
    fu.lighting[2] = vs.ao ? 1.0f : 0.0f;
    fu.lighting[3] = vs.aoContrast;
    fu.post[0] = vs.saturation;
    fu.post[1] = vs.noise * 0.25f;
    fu.post[2] = vs.noise * -0.125f;
    fu.post[3] = vs.remap ? 1.0f : 0.0f;

    // The vignette runs when the effect's bit is set and a texture is (0x521F10: the new one, +0x2CC, or the old one, +0x2D0).
    // 0x521DF0: with both, the old is samp_VignettingPrevious and ENABLE_VIGNETTING_BLEND blends the two by +0x2D4; with
    // the old alone it is read as the vignette (the new one gone: the group's target has none); the constants are the same
    if ((vs.vignette || vs.vignetteOld) && (vs.effects & 0x4000)) {
        f32 lo = vs.vignetteCenter - vs.vignetteWidth;
        f32 range = (vs.vignetteWidth + vs.vignetteCenter) - lo;
        fu.vignette[0] = vs.vignetteBlend;
        fu.vignette[1] = range == 0 ? 0 : 1.0f / range;
        fu.vignette[2] = range == 0 ? 0 : -(fu.vignette[1] * lo);
        fu.vignette[3] = vs.vignetteStrength;
        fu.postExtra[0] = vs.vignetteOld && vs.vignette && !debug.noVignetteBlend ? 1.0f : 0.0f;
    }

    for (int i = 0; i < 16; i++)
        for (int c = 0; c < 3; c++) fu.remap[i][c] = vs.remapLut[i][c];

    // +0x4 is always on; the mask decides, and the bloom test (0x4BC8A0) needs a blur weight.
    const bool bloomWeights = vs.bloomWeight >= 1.0f / 255.0f || vs.bloomAlphaWeight >= 1.0f / 255.0f;
    fu.bloom[0] = !debug.noBloom && (vs.effects & 1) && bloomWeights ? 1.0f : 0.0f;
    const Gear::Vec3 forward = cam.forward();
    fu.cameraForward[0] = forward.x;
    fu.cameraForward[1] = forward.y;
    fu.cameraForward[2] = forward.z;
    if (fu.bloom[0] > 0 && vs.bloomExtra.depthFog) {
        // bloomDepthFogParams (0x4BC6D0): colours per byte / 255; the ramp over the bloom
        // value per channel, the other over view depth.
        const ViewSettings::BloomExtra& be = vs.bloomExtra;
        for (int k = 0; k < 3; k++) {
            auto byteOf = [k](u32 c) { return f32((c >> (8 * k)) & 0xFF) / 255.0f; };
            const f32 lo = byteOf(be.fogColorLow), hi = byteOf(be.fogColorHigh), range = byteOf(be.fogBloomRange);
            fu.fogCoef[k] = range > 0 ? (hi - lo) / range : 1e6f;
            fu.fogOffset[k] = lo;
        }

        const f32 depthRange = be.fogDepth[1] - be.fogDepth[0];
        fu.fogCoef[3] = 1.0f / depthRange;
        fu.fogOffset[3] = -be.fogDepth[0] / depthRange;
        fu.fogParams[0] = be.fogSaturation;
        fu.fogParams[1] = be.mergeScale;
        fu.fogParams[2] = be.fogDensity;
        fu.fogParams[3] = be.fogStrength;  // x +0xD8, the cross-fade weight (1 when settled)
        fu.bloom[2] = 1.0f;
    }

    // 0x51EBA0: strength and opacity must both exceed 0.01.
    fu.zoomBlur[0] = (vs.effects & 0x100) && vs.zoomBlur[2] > 0.01f && vs.zoomBlur[3] > 0.01f ? 1.0f : 0.0f;
    fu.dof[0] = (vs.effects & 0x4) ? 1.0f : 0.0f;  // the DOF test (0x521BE0) always passes
    std::copy(vs.fog.color, vs.fog.color + 3, fu.worldFog);  // also the smog colour

    // Smog (0x4BE2E0 / 0x4BE060): when the settings allow it and a smog volume is in view
    bool smogThisFrame = false;
    if (vs.fog.smog && smogObjectsPass) {
        const Frustum view(vp);
        for (const DrawItem& d : smogItems) smogThisFrame |= visible(view, d);
    }

    if (smogThisFrame) {
        fu.smog[0] = vs.fog.smogDensity * 0.1f;  // PS_GlobalSmog3D.f4_SmogCurve
        fu.smog[1] = vs.fog.smogPower;
        fu.smog[2] = 1;
        fu.smog[3] = debug.smogScale;

        // VS_Smog3D.f4_NearPlane (0x4FD470): the forward axis through a point 1 cm past the near plane
        const Gear::Vec3 f = cam.forward(), p = cam.position + f * (clipNear + 0.01f);
        fu.smogNearPlane[0] = f.x, fu.smogNearPlane[1] = f.y, fu.smogNearPlane[2] = f.z;
        fu.smogNearPlane[3] = -Gear::dot(f, p);
    }

    if (vs.fog.on) {  // 0x4BE4B0
        fu.worldFog[3] = std::log2(std::max(1.0f - vs.fog.density * 1e-4f, 1e-6f));
        fu.worldFogRange[0] = 1.0f - vs.fog.maxFog;
        fu.worldFogRange[1] = 1.0f;
    }

    if ((vs.effects & 0x8000) && vs.fullscreenColor != 0) {  // test 0x522070, constant 0x521FF0
        for (int k = 0; k < 4; k++) fu.fullscreen[k] = f32((vs.fullscreenColor >> (8 * k)) & 0xFF) / 255.0f;
    }

    if (vs.effects & 0x2) {  // AA (slot 1), constants 0x51C940 / 0x51CAD0
        const f32 sum = vs.aa.weights[0] + vs.aa.weights[1] + vs.aa.weights[2];
        for (int k = 0; k < 3; k++) fu.aaWeights[k] = sum != 0 ? vs.aa.weights[k] / sum : 0.0f;
        fu.aaWeights[3] = vs.aa.threshold;
        fu.aaParams[0] = vs.aa.step;
        fu.aaParams[1] = vs.aa.zWeight;
        fu.aaParams[2] = (vs.aa.flags & 1) ? 1.0f : 0.0f;
    }

    if ((vs.effects & 0x10000) && vs.chromaticAberration > 0.0f) {  // 0x5221D0, 0x522150
        fu.chromatic[0] = 1.0f - vs.chromaticAberration * 0.01f;
        fu.chromatic[1] = 1.0f - vs.chromaticAberration * 0.02f;
        fu.chromatic[3] = 1.0f;
    }

    if (!capture) {
        // 0x51FFE0: the noise tiles about once per 32 pixels, rescaled and moved each
        // frame from a random table (+0x178 / +0x17C taken as 1). The Y scale mixes width
        // and height exactly as the original does.
        auto rnd = [this](u32 k) {
            u32 h = (frameIndex * 4 + k) * 2654435761u;
            h ^= h >> 15;
            return f32(h & 0xFFFF) / 65535.0f;
        };

        f32 fw = f32(w) / 32.0f, fh = f32(h) / 32.0f;
        fu.noiseTransform[0] = (fw * 1.2f - fw * 1.1f) * rnd(0) + fw * 1.1f;
        fu.noiseTransform[1] = (fw * 1.2f - fh * 1.1f) * rnd(1) + fh * 1.1f;
        fu.noiseTransform[2] = (fw + fw) * rnd(2) - fw;
        fu.noiseTransform[3] = (fh + fh) * rnd(3) - fh;
        frameIndex++;
    }

    // Particles: this frame's quads (the G-buffer takes blend mode 0, the forward pass the rest)
    std::vector<LyN::Particles::ParticleVertex> particleQuads;
    std::vector<LyN::Particles::ParticleBatch> particleBatches;
    std::vector<ParticleDraw> particleDraws, particleOpaque, particleForward, particleRefraction;
    id<MTLBuffer> particleVertices =
        buildParticles(cam, particleQuads, particleBatches, particleDraws, particleRefraction);

    for (const ParticleDraw& p : particleDraws)
        (p.material->sfx->p.blendMode == 0 ? particleOpaque : particleForward).push_back(p);
    std::vector<TrailVertex> trailVerts;
    std::vector<TrailDraw> trailDraws;
    id<MTLBuffer> trailVertices = buildTrails(cam, trailVerts, trailDraws);
    std::vector<LyN::Particles::ParticleVertex> effectVerts;
    std::vector<EffectDraw> effectDraws;
    id<MTLBuffer> effectVertices = buildEffects(cam, effectVerts, effectDraws);
    std::vector<LyN::K3D::SpriteRecord> spriteRecords;
    std::vector<GpuSpriteDraw> spriteDraws;
    id<MTLBuffer> spriteVertices = buildGpuSprites(cam, spriteRecords, spriteDraws, fu.worldFogRange[1] > 0);

    // Mesh particles, drawn like scene objects
    std::vector<DrawItem> meshOpaque, meshMask, meshBlend, meshSfxOpaque, meshRefraction;
    buildMeshParticles(meshOpaque, meshMask, meshBlend, meshSfxOpaque, &meshRefraction);

    // G-buffer
    MTLRenderPassDescriptor* gpass = [MTLRenderPassDescriptor renderPassDescriptor];
    id<MTLTexture> gtargets[4] = {albedoRT, normalRT, precompRT, lightParamsRT};
    for (int i = 0; i < 4; i++) {
        gpass.colorAttachments[i].texture = gtargets[i];
        gpass.colorAttachments[i].loadAction = MTLLoadActionClear;
        gpass.colorAttachments[i].storeAction = MTLStoreActionStore;
        gpass.colorAttachments[i].clearColor = MTLClearColorMake(0, 0, 0, 0);
    }

    gpass.depthAttachment.texture = depthRT;
    gpass.depthAttachment.loadAction = MTLLoadActionClear;
    gpass.depthAttachment.storeAction = MTLStoreActionStore;
    gpass.depthAttachment.clearDepth = 1.0;
    gpass.stencilAttachment.texture = stencilRT;
    gpass.stencilAttachment.loadAction = MTLLoadActionClear;
    gpass.stencilAttachment.storeAction = MTLStoreActionStore;
    gpass.stencilAttachment.clearStencil = 0;
    id<MTLRenderCommandEncoder> enc = beginPass(cb, gpass, "G-buffer");

    // Every set of the pass's pipeline, depth-stencil state, stencil reference, cull mode, textures, sampler
    // and vertex slots 0, 3, 5 and 6 goes through the encoder's state cache (encoder_state.h), the pass's draw
    // functions' too: a set of what the encoder already has reaches Metal no more
    EncoderState& state = EncoderState::of(enc);
    state.cullMode(MTLCullModeNone);

    // Each draw marks the stencil with its reference (DrawItem::stencil): 0x81 where the texture
    // projectors may paint, 0x01 elsewhere (texture_projection.mm)
    state.depthStencil(gbufferStencil);
    const Frustum frustum(vp);
    [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
    [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
    state.fragmentSampler(sampler, 0);
    collectForwardLights(frameLightList, frustum);

    // The G-buffer list (view +0x10, flag 0x20): every render item with a G-buffer draw, sorted front to
    // back by 0x4A9F40 (the key of 0x4D10D0: the item's ZList, then the view depth of its volume's centre,
    // near first; sorted by 0x4A6BA0), each item's draw records drawn together (0x480EF0). The engine
    // collects them by kind (the scene's draws, the run-time objects' visuals, SplashRabbids,
    // particles); the entries take that order as the collection order, deviations.md T312.
    struct GEntry {
        enum Kind { kBasic, kVisual, kVisualMask, kSfx, kVisualSfx, kParticles } kind;
        const DrawItem* d = nullptr;
        const ParticleDraw* p = nullptr;
        u64 group = 0;
        u32 sub = 0;
        u8 zList = 3;
        Gear::Vec3 centre;
    };

    constexpr u64 kInstance = 1ull << 62, kSystem = 2ull << 62, kMeshItem = 3ull << 62;
    std::vector<GEntry> gEntries;
    auto addDraw = [&](GEntry::Kind kind, const DrawItem& d) {
        GEntry e{kind, &d};
        e.zList = d.zList;
        e.centre = d.center;
        if (d.system) {  // a mesh particle: its emitter's mesh item (0x490470), a child of its system's item (0x4DCAA0)
            const LyN::Particles::Emitter& emitter = d.system->emitters[d.emitterIndex];
            e.group = kMeshItem | (u64(reinterpret_cast<uintptr_t>(&emitter)) << 8) | d.meshItem;
            e.zList = d.system->zList;  // copied from the system's item (0x490850)
            e.centre = LyN::Particles::meshItemCentre(*d.system, emitter);  // its volume through its matrix (0x4D10D0)
        } else if (d.item) {
            e.group = kInstance | d.item;
            e.sub = d.mesh && d.part ? u32(d.part - d.mesh->parts.data()) * 64 + u32(d.layer & 63) : 0;
        }

        gEntries.push_back(e);
    };

    for (const std::vector<DrawItem>* list : {&opaque, &meshOpaque, &mask, &meshMask})
        for (const DrawItem& d : *list)
            if (visible(frustum, d)) addDraw(GEntry::kBasic, d);

    // the run-time objects' visuals (visual_items.mm): the first-person body's parts, skinned
    for (int k = 0; k < 2; k++) {
        for (const DrawItem& d : k == 0 ? itemOpaque : itemMask) {
            if (!capture) logItemDraw(d, k == 0 ? "opaque" : "alpha-tested", frustum);
            if (visible(frustum, d)) addDraw(k == 0 ? GEntry::kVisual : GEntry::kVisualMask, d);
        }
    }

    for (const std::vector<DrawItem>* list : {&sfxOpaque, &meshSfxOpaque})  // SplashRabbids blend mode 0 (tech_GBuffer)
        for (const DrawItem& d : *list)
            if (lodShown(d) && viewShown(d) && sectorVisible(d)) addDraw(GEntry::kSfx, d);
    for (const DrawItem& d : itemSfxOpaque) {  // the run-time objects' SplashRabbids layers of blend mode 0
        if (!capture) logItemDraw(d, "G-buffer SplashRabbids", frustum);
        if (visible(frustum, d)) addDraw(GEntry::kVisualSfx, d);
    }

    if (!debug.noParticles) {  // particles with blend mode 0 (tech_GBuffer)
        for (const ParticleDraw& p : particleOpaque) {
            GEntry e{GEntry::kParticles, nullptr, &p};
            e.group = kSystem | reinterpret_cast<uintptr_t>(p.batch->system);
            e.sub = u32(p.batch->emitter - p.batch->system->emitters.data());
            e.zList = p.batch->system->zList;
            e.centre =
                LyN::Particles::itemCentre(*p.batch->system);  // its volume's centre through its matrix (0x4D10D0)
            gEntries.push_back(e);
        }
    }

    {
        const Gear::Vec3 forward = cam.forward();
        const f32 translation = -Gear::dot(cam.position, forward);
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

        std::vector<u32> keys(items.size());
        for (size_t g = 0; g < items.size(); g++) {
            std::stable_sort(items[g].begin(), items[g].end(),
                             [&](size_t a, size_t b) { return gEntries[a].sub < gEntries[b].sub; });
            const GEntry& first = gEntries[items[g].front()];
            keys[g] = LyN::K3D::renderListKey(LyN::K3D::renderListDepth(first.centre, forward, translation, false, 0),
                                              first.zList);
        }

        std::vector<GEntry> sorted;
        sorted.reserve(gEntries.size());
        static const bool collectionOrder = Gear::switchGet("ZD_LIST_COLLECTION_ORDER") &&
                                            std::strchr(Gear::switchGet("ZD_LIST_COLLECTION_ORDER"), 'g');
        if (!collectionOrder) {  // (the diagnostic keeps the draws as collected, this engine's old order)
            for (u32 g : LyN::K3D::renderListSort(keys))
                for (size_t i : items[g]) sorted.push_back(gEntries[i]);
            gEntries = std::move(sorted);
        }
    }

    // The draws in that order. The draw record's mask bit 0x4000 picks the depth-tested state (the
    // pass's state 1) over state 0, which neither tests nor writes depth (0x5A6200, 0x4BCD00)
    bool depthRangeDrawn = false;
    const u32 gw = u32(albedoRT.width), gh = u32(albedoRT.height);
    for (const GEntry& e : gEntries) {
        const bool tested = e.d ? e.d->depthTest : true;
        state.depthStencil(tested ? gbufferStencil : gbufferStencilNoDepth);
        switch (e.kind) {
            case GEntry::kBasic: {
                const DrawItem& d = *e.d;
                state.pipeline(d.material->basicOpaque
                                   ? basicOpaquePass
                                   : (d.material->alpha == LyN::K3D::AlphaMode::Mask ? gbufferMask : gbufferOpaque));
                state.stencilReference(d.stencil);
                drawItem(enc, d, stats, true);

                break;
            }
            case GEntry::kVisual:
            case GEntry::kVisualMask: {
                const DrawItem& d = *e.d;
                const bool masked = e.kind == GEntry::kVisualMask;
                state.pipeline(!masked ? (d.palette ? gbufferOpaqueSkinned : gbufferOpaque)
                                       : (d.palette ? gbufferMaskSkinned : gbufferMask));
                state.stencilReference(d.stencil);
                drawVisualItem(enc, d, stats, true, gw, gh);
                depthRangeDrawn |= d.maxZ < 1.0f;

                break;
            }
            case GEntry::kSfx: {
                const DrawItem& d = *e.d;
                state.pipeline(sfxGBuffer);
                state.vertexBuffer(frameLights, 0, kLightsSlot);
                const SfxMaterial& m = *d.material->sfx;
                bindSfx(enc, m, sfxUniforms(m, d.uniforms, ForwardLights{}, false, precompFactor(d)), d.lightmap, nil);
                state.stencilReference(d.stencil);
                drawIndexedCached(enc, d, stats);

                break;
            }
            case GEntry::kVisualSfx: {
                // The run-time objects' SplashRabbids layers of blend mode 0 (visual_items.mm), culled by their
                // instance's volume as the items' other draws, with their skinning and depth range. [I] Their
                // draws don't keep the depth range in the normal's w as rabbids/basic.metal's do (no run-time
                // object with a depth range has such a layer)
                const DrawItem& d = *e.d;
                state.vertexBuffer(frameLights, 0, kLightsSlot);
                state.pipeline(d.palette ? sfxGBufferSkinned : sfxGBuffer);
                const SfxMaterial& m = *d.material->sfx;
                SfxUniforms u = sfxUniforms(m, d.uniforms, ForwardLights{}, false, precompFactor(d));
                if (d.matAnim) {  // an instance's values (K3D/MaterialAnimation/material_anim.h)
                    std::copy(d.matAnim->curves, d.matAnim->curves + 4, u.curves);
                    u.color[3] = d.matAnim->colorAlpha;
                }

                bindSfx(enc, m, u, d.lightmap, nil);
                state.stencilReference(d.stencil);
                if (d.maxZ < 1.0f) [enc setViewport:(MTLViewport){0, 0, double(gw), double(gh), 0, double(d.maxZ)}];
                if (d.palette) {
                    state.vertexBuffer(d.mesh->blend, 0, kSkinBlendSlot);  // include/OpGeom.h kSkinBlendBuffer
                    state.vertexBuffer(d.palette, 0, kSkinPaletteSlot);  // kSkinPaletteBuffer
                }

                drawIndexedCached(enc, d, stats);
                if (d.maxZ < 1.0f) [enc setViewport:(MTLViewport){0, 0, double(gw), double(gh), 0, 1}];
                depthRangeDrawn |= d.maxZ < 1.0f;
                break;
            }
            case GEntry::kParticles: {
                const ParticleDraw& p = *e.p;
                state.pipeline(psfxGBuffer);
                state.vertexBuffer(frameLights, 0, kLightsSlot);
                const SfxMaterial& m = *p.material->sfx;
                bindSfx(enc, m, sfxUniforms(m, p.gpu->uniforms, ForwardLights{}, false), nil, nil);
                state.stencilReference(p.gpu->stencil);
                drawParticles(enc, p, particleVertices, stats);

                break;
            }
        }
    }

    // CrackDirt decals, in scene order, without a depth bias: the PC build sets none for them
    // (crackDirt.fx's USE_DEPTHBIAS is never defined, and the exe's only depth-bias writes are
    // the shadow maps', 0x5A8A00). They sit a few millimetres off their surfaces, which the
    // per-draw worldViewProj keeps resolvable.
    state.depthStencil(depthDecal);
    for (const DrawItem& d : decals) {
        if (!visible(frustum, d)) continue;
        state.pipeline(decalPipelines[d.material->decalBlend][d.material->decalTargets]);
        drawItem(enc, d, stats, true);
    }

    // The run-time objects' CrackDirt layers (visual_items.mm: the zombies' hair bands and beards),
    // skinned, culled by their instance's volume as the items' other draws. [I] After the scene's:
    // the game's decal list takes the items in its collection's order (sector by sector), which
    // isn't mirrored
    {
        const u32 gw = u32(albedoRT.width), gh = u32(albedoRT.height);
        for (const DrawItem& d : itemDecals) {
            if (!capture) logItemDraw(d, "decal", frustum);
            if (!visible(frustum, d)) continue;
            const u32 b = d.material->decalBlend, t = d.material->decalTargets;
            state.pipeline(d.palette ? decalPipelinesSkinned[b][t] : decalPipelines[b][t]);
            drawVisualItem(enc, d, stats, true, gw, gh);
        }
    }

    [enc endEncoding];

    // The lens flares' occlusion queries, at the end of the G-buffer pass (0x4CA3C0 -> 0xC13AC0)
    if (!capture) encodeLensFlareQueries(cb, fu);

    // The depth the G-buffer's readers take, with the drawn depth ranges undone
    if (depthRangeDrawn) encodeGBufferDepth(cb);

    // The texture projectors, after the CrackDirt decals (texture_projection.mm)
    encodeTextureProjection(cb, fu, vp, stats);

    // The AO's compute (0x4AEF60 -> 0x51A6B0) runs only when the switch is on and the project
    // isn't "Rabbids" (0x4AF1E9: *DAT_00D935F8 != 1). ZOMBI is Rabbids (0x45B8EF; default.cfg's
    // ProjectID = RABBIDS keeps it, 0x606760), so it never computes; the apply (0x51A570) still
    // runs with the switch on and samples the AOResult it never made: the device's fallback
    // texture, Internal/White (0x4ACD10 -> device +0x5C, 0x4818C0). ZD_AO_LYNGAME=1 computes it
    // as the engine's "LyNGame" project would (diagnostic).
    static const bool lynGameProject = Gear::switchGet("ZD_AO_LYNGAME") != nullptr;
    const bool aoComputed = vs.ao && lynGameProject && !capture;
    if (aoComputed) encodeAmbientOcclusion(cb, cam, fu, w, h);

    // The view's sun's shadow mask, before the light pass reads it (sun.mm)
    const bool sunDrawn = !capture && sun.drawn;
    if (sunDrawn && sun.shadowed) encodeSunShadowMask(cb, fu, w, h);

    // Lighting
    cullLights(cb, frameLightList, cam, proj, w, h);
    MTLRenderPassDescriptor* lpass = [MTLRenderPassDescriptor renderPassDescriptor];
    lpass.colorAttachments[0].texture = hdrRT;
    lpass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    lpass.colorAttachments[0].storeAction = MTLStoreActionStore;
    enc = beginPass(cb, lpass, "deferred lights");
    [enc setRenderPipelineState:lighting];
    [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
    [enc setFragmentBuffer:frameLights offset:0 atIndex:3];
    [enc setFragmentBuffer:tileMasks offset:0 atIndex:4];
    [enc setFragmentTexture:albedoRT atIndex:0];
    [enc setFragmentTexture:normalRT atIndex:1];
    [enc setFragmentTexture:precompRT atIndex:2];
    [enc setFragmentTexture:zReadRT atIndex:3];  // GBufferZRead
    [enc setFragmentTexture:shadowMaps atIndex:4];
    [enc setFragmentTexture:lightParamsRT atIndex:5];
    [enc setFragmentTexture:aoComputed ? aoResultRT : white atIndex:6];
    const SunLightConsts sunConsts = sunDrawn ? sun.consts : SunLightConsts{};
    [enc setFragmentBytes:&sunConsts length:sizeof(sunConsts) atIndex:5];
    [enc setFragmentTexture:sunDrawn && sun.shadowed ? sun.mask : white atIndex:7];
    for (u32 i = 0; i < kMaxEnvMaps; i++) {
        [enc setFragmentTexture:!capture && i < frameEnvMaps.size() ? frameEnvMaps[i] : blackCube atIndex:8 + i];
    }

    for (u32 i = 0; i < kMaxSpotMasks; i++) {
        [enc setFragmentTexture:i < spotMasks.size() ? spotMasks[i] : white atIndex:18 + i];
    }

    [enc setFragmentSamplerState:clampSampler atIndex:2];
    [enc setFragmentSamplerState:sampler atIndex:0];
    [enc setFragmentSamplerState:shadowSampler atIndex:1];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];

    // Volumetric shafts (0x4AEF60 -> 0x4C8510, blur 0x4C80D0): into the quarter-size shaft
    // target, composited after the transparent draws
    shaftsThisFrame = !shaftJobs.empty() && shadowMaps && Gear::switchGet("ZD_NO_SHAFTS") == nullptr;
    if (shaftsThisFrame) {
        MTLRenderPassDescriptor* sp = [MTLRenderPassDescriptor renderPassDescriptor];
        sp.colorAttachments[0].texture = shaftRT;
        sp.colorAttachments[0].loadAction = MTLLoadActionClear;
        sp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        sp.colorAttachments[0].storeAction = MTLStoreActionStore;
        enc = beginPass(cb, sp, "shafts");
        [enc setRenderPipelineState:shaftPass];
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBuffer:shaftVertices offset:0 atIndex:0];
        [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
        [enc setFragmentTexture:shadowMaps atIndex:1];
        [enc setFragmentSamplerState:shadowSampler atIndex:0];
        [enc setFragmentSamplerState:clampSampler atIndex:1];
        [enc setFragmentSamplerState:sampler atIndex:2];  // samp_ShaftMod: wrap (its coordinates scroll without bound)
        bool clockRan = false;
        for (size_t k = 0; k < shaftJobs.size(); k++) {
            ShaftJob j = shaftJobs[k];
            if (j.lightPos[3] <= 0) continue;  // no shadow map this frame: no shaft (0x4B4950 fails)
            if (const u32 li = shadowJobs[j.misc[0]].light; li < lightHidden.size() && lightHidden[li]) continue;
            if (!clockRan) {  // 0x4C8510, with the frame's first shaft
                shaftClock += frameDt * 0.1f;
                if (shaftClock > 100.0f) shaftClock -= 100.0f;
                clockRan = true;
            }

            j.modParam[0] *= shaftClock;
            [enc setVertexBytes:&j length:sizeof(j) atIndex:2];
            [enc setFragmentBytes:&j length:sizeof(j) atIndex:2];
            [enc setFragmentTexture:shaftShapes[k] ? shaftShapes[k] : white atIndex:2];
            [enc setFragmentTexture:shaftMods[k] ? shaftMods[k] : white atIndex:3];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:shaftIndexCount
                             indexType:MTLIndexTypeUInt32
                           indexBuffer:shaftIndices
                     indexBufferOffset:0];
            stats.drawCalls++;
        }

        [enc endEncoding];
        for (int pass = 0; pass < 2; pass++) {  // horizontally into the temp, vertically back
            MTLRenderPassDescriptor* bp = [MTLRenderPassDescriptor renderPassDescriptor];
            bp.colorAttachments[0].texture = pass == 0 ? shaftTempRT : shaftRT;
            bp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            bp.colorAttachments[0].storeAction = MTLStoreActionStore;
            enc = beginPass(cb, bp, pass == 0 ? "shafts: blur H" : "shafts: blur V");
            [enc setRenderPipelineState:pass == 0 ? shaftBlurH : shaftBlurV];

            // 0x4C80D0 steps both passes by 1.5 / width (known-bugs.md #17)
            const f32 step[2] = {pass == 0 ? 1.5f / f32(shaftRT.width) : 0.0f,
                                 pass == 0 ? 0.0f : 1.5f / f32(shaftRT.width)};
            [enc setFragmentBytes:step length:sizeof(step) atIndex:0];
            [enc setFragmentTexture:pass == 0 ? shaftRT : shaftTempRT atIndex:0];
            [enc setFragmentSamplerState:clampSampler atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [enc endEncoding];
        }
    }

    // Fog (0x4C3550, core/fog.fx tech_Fog_Smog): over the lit scene where there's geometry,
    // before the transparent draws.
    if (fu.worldFogRange[1] > 0) {
        MTLRenderPassDescriptor* gp = [MTLRenderPassDescriptor renderPassDescriptor];
        gp.colorAttachments[0].texture = hdrRT;
        gp.colorAttachments[0].loadAction = MTLLoadActionLoad;
        gp.colorAttachments[0].storeAction = MTLStoreActionStore;
        enc = beginPass(cb, gp, "fog");
        [enc setRenderPipelineState:fogPass];
        [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    }

    // Skies (the sky renderer, view+0x2F18, mask 0x20000; formats/render_order.md): after the lights
    // and the fog, before the smog (0x47FD00: 0x4862E0 draws the fog, then the sky pass, then the smog
    // objects and "Smog Final", 0x4BE060), unlit, depth-tested against the scene without writing depth.
    if (!skies.empty()) {
        MTLRenderPassDescriptor* sp = [MTLRenderPassDescriptor renderPassDescriptor];
        sp.colorAttachments[0].texture = hdrRT;
        sp.colorAttachments[0].loadAction = MTLLoadActionLoad;
        sp.colorAttachments[0].storeAction = MTLStoreActionStore;
        sp.depthAttachment.texture = depthRT;
        sp.depthAttachment.loadAction = MTLLoadActionLoad;
        sp.depthAttachment.storeAction = MTLStoreActionStore;
        enc = beginPass(cb, sp, "sky");
        [enc setRenderPipelineState:skyPass];
        [enc setDepthStencilState:depthDecal];  // less-equal, no depth writes
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentSamplerState:sampler atIndex:0];
        for (const DrawItem& d : skies) {
            if (!lodShown(d)) continue;
            if (!viewShown(d) || !sectorVisible(d)) continue;  // skies are items of their sectors like the rest
            const GpuMaterial& m = *d.material;
            SkyUniforms su{};
            std::copy(&m.skyConst[0][0], &m.skyConst[0][0] + 64, &su.c[0][0]);
            if (d.matAnim && d.matAnim->sky) {
                // The render instance's SkyMat copy (0x4EB000), after SCR's
                // MATANIM_SetFloat4 command 6 (0x4EAEC0). The source .mta
                // remains immutable and supplies the other sky constants.
                const auto& sky = *d.matAnim->sky;
                for (int c = 0; c < 3; ++c) {
                    su.c[0][c] = sky.colorUp[c];
                    su.c[1][c] = sky.colorDown[c];
                    su.c[4][c] = sky.sunColor[c];
                    su.c[5][c] = sky.haloColor[c];
                    su.c[7][c] = sky.colorBack[c];
                }

                for (int layer = 0; layer < 4; ++layer) std::copy_n(sky.layers[layer].color, 4, su.c[9 + 2 * layer]);
            }

            su.flags[0] = m.skyFlags;
            [enc setVertexBuffer:d.mesh->vertices offset:0 atIndex:0];
            DrawUniforms du = d.uniforms;
            worldViewProj(du.model, du.modelViewProj);
            [enc setVertexBytes:&du length:sizeof(DrawUniforms) atIndex:2];
            [enc setFragmentBytes:&su length:sizeof(su) atIndex:3];
            for (int i = 0; i < 4; i++) [enc setFragmentTexture:m.skyLayers[i] ? m.skyLayers[i] : white atIndex:i];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:d.part->indexCount
                             indexType:MTLIndexTypeUInt32
                           indexBuffer:d.mesh->indices
                     indexBufferOffset:d.part->firstIndex * sizeof(u32)];
            stats.drawCalls++;
        }

        [enc endEncoding];
    }

    // Smog: the volumes' depths into the smog buffer, then the scene fogged by the thickness
    // in front of each pixel (after the sky, so the sky is fogged too: 0x47FD00); forward draws read
    // the buffer too
    if (fu.smog[2] > 0) {
        MTLRenderPassDescriptor* sp = [MTLRenderPassDescriptor renderPassDescriptor];
        sp.colorAttachments[0].texture = smogRT;
        sp.colorAttachments[0].loadAction = MTLLoadActionClear;
        sp.colorAttachments[0].storeAction = MTLStoreActionStore;

        // (0, -settings +0xD4, 0, 0), 0x4BE2E0
        sp.colorAttachments[0].clearColor = MTLClearColorMake(0, -vs.camera.far, 0, 0);
        enc = beginPass(cb, sp, "smog objects");
        [enc setRenderPipelineState:smogObjectsPass];
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
        const Frustum view(vp);

        for (const DrawItem& d : smogItems) {
            if (!visible(view, d)) continue;
            struct {
                f32 model[16];
                f32 noise[4];
                u32 mode[4];
            } sd{};
            std::copy(d.uniforms.model, d.uniforms.model + 16, sd.model);
            const f32 clock = std::fmod(globalTime, 1000.0f);  // the material clock (+0x84), wrapped at 1000 s
            sd.noise[0] = d.material->smogNoise[0] * 0.15915494f;
            sd.noise[1] = d.material->smogNoise[1] * clock;
            sd.noise[2] = d.material->smogNoise[2];
            sd.mode[0] = d.material->smogMode;
            [enc setVertexBytes:&sd length:sizeof(sd) atIndex:2];
            [enc setFragmentBytes:&sd length:sizeof(sd) atIndex:2];
            drawIndexed(enc, d, stats);
        }

        [enc endEncoding];
        MTLRenderPassDescriptor* fp = [MTLRenderPassDescriptor renderPassDescriptor];
        fp.colorAttachments[0].texture = hdrRT;
        fp.colorAttachments[0].loadAction = MTLLoadActionLoad;
        fp.colorAttachments[0].storeAction = MTLStoreActionStore;
        enc = beginPass(cb, fp, "smog");
        [enc setRenderPipelineState:smogFinalPass];
        [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentTexture:smogRT atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    }

    // Forward (the transparency list, 0x4809E0): alpha-blended BasicRabbids and SplashRabbids.
    if (!capture)
        for (const DrawItem& d : itemBlend)
            logItemDraw(d,
                        d.material->projector ? "forward Projector"
                        : d.material->sfx     ? "forward SplashRabbids"
                                              : "forward BasicRabbids",
                        frustum);
    encodeForward(cb, fu, cam, frustum, frameLights, meshBlend, particleForward, particleVertices, trailDraws,
                  trailVertices, effectDraws, effectVertices, spriteDraws, spriteVertices, stats);
    if (refraction) *refraction = {std::move(meshRefraction), std::move(particleRefraction), particleVertices};

    return fu;
}

bool Renderer::Impl::renderToPng(const Camera& cam, u32 w, u32 h, const std::string& path, u32 frames) {
    MTLTextureDescriptor* cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormat(kColorFormat)
                                                                                  width:w
                                                                                 height:h
                                                                              mipmapped:NO];

    cd.usage = MTLTextureUsageRenderTarget;
    cd.storageMode = MTLStorageModePrivate;
    id<MTLTexture> color = [device newTextureWithDescriptor:cd];

    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = color;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;

    for (u32 i = 1; i < frames; i++) {
        id<MTLCommandBuffer> warm = [queue commandBuffer];
        encode(warm, pass, cam, w, h);
        [warm commit];
    }

    id<MTLCommandBuffer> cb = [queue commandBuffer];
    encode(cb, pass, cam, w, h);
    id<MTLBuffer> readback = [device newBufferWithLength:size_t(w) * h * 4 options:MTLResourceStorageModeShared];
    id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
    [blit copyFromTexture:color
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(w, h, 1)
                        toBuffer:readback
               destinationOffset:0
          destinationBytesPerRow:w * 4
        destinationBytesPerImage:size_t(w) * h * 4];
    [blit endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    if (cb.error) LOG_ERROR("frame failed: %s", cb.error.localizedDescription.UTF8String);
    if (const char* v = Gear::switchGet("ZD_PICK")) {
        u32 px = 0, py = 0;
        if (std::sscanf(v, "%u,%u", &px, &py) == 2 && px < w && py < h) pickWithMeshParticles(cam, w, h, px, py);
    }

    if (Gear::switchGet("ZD_LOG_FLARES")) {  // each flare's visibility after the last frame
        const f32* v = static_cast<const f32*>(flareVisibility.contents);
        for (size_t i = 0; i < flares.size(); i++) {
            const GpuLensFlare& g = flares[i];
            const Gear::Vec3 edge{g.cube[1][0] - g.cube[0][0], g.cube[1][1] - g.cube[0][1],
                                  g.cube[1][2] - g.cube[0][2]};

            LOG_INFO("flare %zu at %.1f %.1f %.1f: visibility %.3f, registered %d, seen %d, query cube %.2f m, "
                     "bounds %.1f %.1f %.1f .. %.1f %.1f %.1f",
                     i, g.position.x, g.position.y, g.position.z, v[i], int(g.registered),
                     i < flareSeen.size() ? int(flareSeen[i]) : -1, Gear::length(edge), g.boundsMin.x, g.boundsMin.y,
                     g.boundsMin.z, g.boundsMax.x, g.boundsMax.y, g.boundsMax.z);
        }
    }

    if (const char* prefix = Gear::switchGet("ZD_ENV_DUMP")) dumpEnvCaptures(prefix);
    if (const char* spec = Gear::switchGet("ZD_SHADOW_DUMP")) dumpShadowMaps(spec);
    if (Gear::switchGet("ZD_LIST_LODS")) {  // the levels the last frame drew
        updateLods(cam.position, cam.fovY);
        for (size_t i = 0; i < lodGroups.size(); i++) {
            const LodGroup& g = lodGroups[i];
            LOG_INFO("LOD %zu at %.1f %.1f %.1f: level %u (measure %.2f)", i, g.center.x, g.center.y, g.center.z,
                     unsigned(g.current),
                     std::max(Gear::length(g.center - cam.position) - g.halfDiagonal, 0.0f) * cam.fovY);
        }
    }

    return writePng(path, readback.contents, w, h, false);
}

// --path: one frame per camera, committed back to back like the live window (no wait between
// frames, so they overlap on the GPU), each copied out to its own buffer.
bool Renderer::Impl::renderSequenceToPngs(const std::vector<Camera>& cams, u32 w, u32 h,
                                          const std::vector<std::string>& paths,
                                          const std::function<void(size_t)>& beforeFrame) {
    MTLTextureDescriptor* cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormat(kColorFormat)
                                                                                  width:w
                                                                                 height:h
                                                                              mipmapped:NO];

    cd.usage = MTLTextureUsageRenderTarget;
    cd.storageMode = MTLStorageModePrivate;
    std::vector<id<MTLBuffer>> readbacks;
    id<MTLCommandBuffer> last = nil;

    for (size_t i = 0; i < cams.size(); i++) {
        const Camera& cam = cams[i];
        if (beforeFrame) beforeFrame(i);
        id<MTLTexture> color = [device newTextureWithDescriptor:cd];  // like a new drawable each frame
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = color;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLCommandBuffer> cb = [queue commandBuffer];
        encode(cb, pass, cam, w, h);
        id<MTLBuffer> readback = [device newBufferWithLength:size_t(w) * h * 4 options:MTLResourceStorageModeShared];
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        [blit copyFromTexture:color
                         sourceSlice:0
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(w, h, 1)
                            toBuffer:readback
                   destinationOffset:0
              destinationBytesPerRow:w * 4
            destinationBytesPerImage:size_t(w) * h * 4];
        [blit endEncoding];
        [cb commit];
        readbacks.push_back(readback);
        last = cb;
    }

    if (last) [last waitUntilCompleted];
    bool ok = true;
    for (size_t i = 0; i < readbacks.size() && i < paths.size(); i++)
        ok &= writePng(paths[i], readbacks[i].contents, w, h, false);

    return ok;
}

void Renderer::Impl::captureOutput(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* pass, const std::string& path) {
    id<MTLTexture> color = pass.colorAttachments[0].texture;
    const u32 w = u32(color.width), h = u32(color.height);
    id<MTLBuffer> readback = [device newBufferWithLength:size_t(w) * h * 4 options:MTLResourceStorageModeShared];
    id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];

    [blit copyFromTexture:color
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(w, h, 1)
                        toBuffer:readback
               destinationOffset:0
          destinationBytesPerRow:w * 4
        destinationBytesPerImage:size_t(w) * h * 4];
    [blit endEncoding];
    const std::string file = path;  // a copy: the block would capture the reference
    [cb addCompletedHandler:^(id<MTLCommandBuffer>) {
      if (!writePng(file, readback.contents, w, h, false)) LOG_ERROR("capture: can't write %s", file.c_str());
    }];
}

// PNG from 8-bit pixels: BGRA (the colour format) or RGBA.
bool Renderer::Impl::writePng(const std::string& path, void* pixels, u32 w, u32 h, bool rgba) {
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    const CGBitmapInfo info = rgba
                                  ? CGBitmapInfo(kCGImageAlphaNoneSkipLast) | CGBitmapInfo(kCGBitmapByteOrder32Big)
                                  : CGBitmapInfo(kCGImageAlphaNoneSkipFirst) | CGBitmapInfo(kCGBitmapByteOrder32Little);
    CGContextRef ctx = CGBitmapContextCreate(pixels, w, h, 8, w * 4, cs, info);
    CGImageRef img = CGBitmapContextCreateImage(ctx);
    NSURL* url = [NSURL fileURLWithPath:@(path.c_str())];
    CGImageDestinationRef dest =
        CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, nullptr);
    bool ok = dest != nullptr;

    if (dest) {
        CGImageDestinationAddImage(dest, img, nullptr);
        ok = CGImageDestinationFinalize(dest);
        CFRelease(dest);
    }

    CGImageRelease(img);
    CGContextRelease(ctx);
    CGColorSpaceRelease(cs);
    return ok;
}

Renderer::Renderer(void* device, const std::string& shaderDir)
    : impl_(std::make_unique<Impl>((__bridge id<MTLDevice>)device, shaderDir)) {}

Renderer::~Renderer() = default;

void Renderer::setScene(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) { impl_->setScene(scene, assets); }
bool Renderer::prepareSceneResources(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets, u64 generation) {
    return impl_->prepareSceneResources(scene, assets, generation);
}

void Renderer::setLightItems(const std::vector<LyN::K3D::LightItem>& items) { impl_->lightItems = items; }
void Renderer::setVisualItems(const std::vector<LyN::K3D::VisualItem>& items) { impl_->visualItems = items; }
void Renderer::prepareVisualItems() { impl_->collectVisualItems(0.0f); }
void Renderer::setRuntimeParticles(const std::vector<LyN::Particles::ParticleItem>& items) {
    impl_->setRuntimeParticles(items);
}
void Renderer::setTextureProjectors(const std::vector<LyN::K3D::TextureProjector>& projectors) {
    impl_->setTextureProjectors(projectors);
}

void Renderer::setObjectPlacements(const std::vector<LyN::K3D::ObjectPlacement>& placements) {
    impl_->setObjectPlacements(placements);
}

void Renderer::setRenderParams(const LyN::K3D::RenderParamsManager::View& view) {
    impl_->renderParams = view;

    // 0x6A6940 consumes the source blocks' current settings, including MDF_Setf curves.
    // Loading the scene once must not freeze a world's RDP at its serialized values.
    if (!impl_->assets) return;

    // resolveSettings is a function of the block's settings (the assets and the options it reads don't change
    // between two setViewSettings), so a block is resolved again only when its settings are not the bytes they were
    // when it was last resolved (a bytewise compare of a trivially copyable struct can only call a block changed
    // that wasn't, never the reverse)
    static_assert(std::is_trivially_copyable_v<LyN::World::RenderSettings>);
    std::vector<u32>& updated = impl_->resolvedThisCall;
    updated.clear();
    for (const auto* block : view.source) {
        if (!block || !block->settings) continue;
        if (std::find(updated.begin(), updated.end(), block->key) != updated.end()) continue;
        updated.push_back(block->key);
        auto [kept, fresh] = impl_->resolvedBlocks.try_emplace(block->key);
        if (!fresh && std::memcmp(&kept->second, block->settings, sizeof(LyN::World::RenderSettings)) == 0) continue;
        std::memcpy(&kept->second, block->settings, sizeof(LyN::World::RenderSettings));
        for (auto& source : impl_->sources)
            if (!source.volume && source.key == block->key)
                source.settings = impl_->resolveSettings(*block->settings, *impl_->assets);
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
void Renderer::Impl::pickWithMeshParticles(const Camera& cam, u32 w, u32 h, u32 x, u32 y) {
    std::vector<DrawItem> meshOpaque, meshMask, meshBlend, meshSfx;
    buildMeshParticles(meshOpaque, meshMask, meshBlend, meshSfx);
    meshOpaque.insert(meshOpaque.end(), meshBlend.begin(), meshBlend.end());
    pick(cam, w, h, x, y, meshOpaque);
}

void Renderer::setFire(std::vector<LyN::FIRe::Player*> players) { impl_->firePlayers = std::move(players); }
void Renderer::setDisplays(std::vector<Display> displays) { impl_->displays = std::move(displays); }
void Renderer::setViewMasks(u32 required, u32 excluded) {
    impl_->viewRequired = required;
    impl_->viewExcluded = excluded;
}

void Renderer::setDisplayGamma(f32 gamma) { impl_->displayGamma = std::max(0.01f, gamma); }
void Renderer::setOverlay(Overlay overlay) { impl_->overlay = std::move(overlay); }
void Renderer::setDebugOverlay(Overlay overlay) { impl_->debugOverlay = std::move(overlay); }

void Renderer::advance(f32 dt) { impl_->advance(dt); }

const std::string& Renderer::sectorStatus() const { return impl_->sectorStatus; }

void Renderer::setParticles(const LyN::Particles::ParticleWorld* world, LyN::K3D::Assets& assets) {
    impl_->setParticles(world, assets);
}

FrameStats Renderer::encode(void* commandBuffer, void* pass, const Camera& camera, u32 width, u32 height) {
    return impl_->encode((__bridge id<MTLCommandBuffer>)commandBuffer, (__bridge MTLRenderPassDescriptor*)pass, camera,
                         width, height);
}

void Renderer::captureOutput(void* commandBuffer, void* pass, const std::string& path) {
    impl_->captureOutput((__bridge id<MTLCommandBuffer>)commandBuffer, (__bridge MTLRenderPassDescriptor*)pass, path);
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
