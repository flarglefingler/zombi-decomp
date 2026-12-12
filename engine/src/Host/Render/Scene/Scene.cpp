// The draw lists the renderer builds from the scene, and the tests that decide what a view draws.
//   - addInstance: one scene instance becomes its draws, sorted into the lists (opaque, mask, blend, decals, skies,
//     SplashRabbids, refraction, bloom, post-process mask, spot shadows); lightmapSet picks its lightmaps.
//   - updateLods: which level of each LOD set is shown (0x537810). updateSectors: the sector traversal for a view's
//     camera and the lights it leaves out (0x47D990). sectorListIndex: the sector lists the draws point to.
//   - setObjectPlacements and placeItem: a level object's new matrix, lights, flares, sectors and hidden visuals
//     reach its draws. precompFactor and scalePrecomp: the precomputed-light factor (0x529FF0, 0x5AF630).
//   - setPassViewProj, worldViewProj, passInverseViewProj: the view's matrices in double, and the draws' transforms.
//   - itemBeyondView and visible: the visibility test of a draw (0x47D820).
// Specified by the comments below (addresses of ZOMBI.exe); the sector traversal is K3D/Occluder/Occluder.h.
#include "Render/Metal/RendererImpl.h"

#include <bit>
#include <cstring>
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "K3D/WorldVisuals.h"

namespace Host::Render {

namespace {

// A .vii's draw mask (inst.drawMask): the bits this file reads
constexpr u32 kDrawMaskBackFaceCulled = 0x4;  // 0x5A8540: culled when the mask has it (the part isn't double-sided)
constexpr u32 kDrawMaskDepthTest = 0x4000;  // 0x5A6200
constexpr u32 kDrawMaskCastsShadow = 0x400000;  // the collector 0x4A9850

// The .vii's instanceFlags bits 1, 2 and 4: a mirrored axis each (0x47F5E0)
constexpr u32 kMirrorAxisBits = 7u;

// A light's mu32_EditableRenderMask (RendererImpl.h lightRenderMask): 0x4000 the deferred list, 0x8000 the forward
// list; a light with neither is in no list (0x4A93C0)
constexpr u32 kLightRenderMaskInLists = 0xC000;

// GpuLight::misc[0] of an environment light with a box reach (RendererImpl.h isEnvLight: types 6 to 8)
constexpr u32 kLightTypeEnvironmentBox = 6;

// The object's mu8_DynamicState from which the instance takes SH (0x529FF0)
constexpr int kDynamicStateTakesSh = 3;

// A LOD set has levels 0 to 5 (0x537810)
constexpr int kLodLastLevel = 5;

// The precomputed-light groups of the view's settings (0x480D30: +0xB0 + group x 4)
constexpr int kPrecompGroupCount = 4;

// A box's corners (the bounds' corner c takes the max of axis x, y, z when bit 1, 2, 4 of c is set)
constexpr int kBoxCornerCount = 8;

// The luminance weights of a static light's colour (Rec. 601) and the least luminance x multiplier the view's
// collection takes a light at (0x506EB0)
constexpr f32 kLumaRed = 0.299f;
constexpr f32 kLumaGreen = 0.587f;
constexpr f32 kLumaBlue = 0.114f;
constexpr f32 kLightBrightEnough = 1.0f / 255.0f;

// [I] The sphere test's slack around a draw's culling sphere (a little more than its radius, so rounding in the
// matrices never culls a draw that touches the view)
constexpr f32 kCullSphereScale = 1.001f;
constexpr f32 kCullSphereMargin = 0.01f;

// The matrices of the view and its inverse (column-major, like core::Mat4 and MSL's float4x4)
constexpr int kMatrixDimension = 4;
constexpr int kAugmentedColumnCount = 8;  // the matrix and an identity side by side, for the Gauss-Jordan inverse

}  // namespace

u32 Renderer::Impl::sectorListIndex(const LyN::K3D::SectorList& sectorList) {
    if (sectorList.count == 1 && sectorList.sector[0] == 0) return 0;

    sectorLists.push_back(sectorList);
    return u32(sectorLists.size() - 1);
}

// 0x47D990 for a view's camera (between the camera's clip planes), and the lights it leaves
// out. The main view's result also goes to the window title and the log.
void Renderer::Impl::updateSectors(const Camera& camera, const Gear::Mat4& viewProj, f32 aspect, bool capture) {
    if (sectorSystem && debug.sectors && !sectorSystem->empty()) {
        LyN::K3D::SectorCamera sectorCamera =
            LyN::K3D::SectorCamera::fromViewProj(viewProj, camera.position, clipNear, clipFar);

        // DAT_00D93CA4: 1.05 x the view's object distance or the clip range, whichever is less
        // (depthCull's distance while a view is drawn)
        if (depthCull.distance > 0) sectorCamera.farDistance = depthCull.distance;

        // The sectors' occluders (0x4A1FE0 with the device camera, 0x4A5860): the view's matrices from this camera
        // (K3D/Occluder/Occluder.h). The shadow views and the sun's cascades don't take them [I]: their
        // device cameras aren't traced.
        LyN::K3D::OcclusionView occlusion;
        if (debug.occluders && sectorSystem->occluderCount() > 0) {
            const Gear::Vec3 forward = camera.forward();
            const Gear::Vec3 right = camera.right();
            const Gear::Vec3 up = Gear::cross(right, forward);  // the view's up (lookAt's)
            const f32 eyeArray[3] = {camera.position.x, camera.position.y, camera.position.z};
            const f32 rightArray[3] = {right.x, right.y, right.z};
            const f32 upArray[3] = {up.x, up.y, up.z};
            const f32 forwardArray[3] = {forward.x, forward.y, forward.z};

            occlusion = LyN::K3D::occlusionViewForCamera(
                eyeArray, rightArray, upArray, forwardArray, camera.fovY, aspect, clipNear, clipFar,
                sectorCamera.frustum.planes[0].data(), sectorCamera.farDistance);
            sectorCamera.occlusion = &occlusion;
        }

        sectorSystem->traverse(sectorCamera, sectorView);
    } else {
        sectorView = LyN::K3D::SectorView{};
    }

    if (!capture) {
        sectorStatus = sectorSystem && debug.sectors ? sectorSystem->describe(sectorView) : "";
    }

    if (debug.logSectors && sectorSystem && !sectorSystem->empty() && !capture) {
        std::string list;
        for (size_t sector = 1; sector < sectorView.first.size(); sector++) {
            if (sectorView.first[sector] >= 0) list += " " + sectorSystem->name(u16(sector));
        }

        const std::string line = sectorStatus + (list.empty() ? "" : ":" + list);
        if (line != loggedSectors) {
            Gear::traceWrite(Gear::Channel::Sectors, "sectors: %s\n", line.c_str());
            loggedSectors = line;
        }
    }

    // A light is an item of its object's sectors too (0x63F550), tested with its volume, and with its
    // viewport bits against the view's masks like any item (0x47D820: none of the shipped lights is in
    // the minimap's picture in picture, viewSees)
    // and in neither list (a light too dark at load stays registered, 0x4A93C0 tests it every frame)
    lightHidden.assign(lights.size(), 0);
    for (size_t i = 0; i < lights.size(); i++) {
        if (!viewSees(i < lightViewports.size() ? lightViewports[i] : kItemViewports) ||
            (i < lightRenderMask.size() && !(lightRenderMask[i] & kLightRenderMaskInLists))) {
            lightHidden[i] = 1;
        }
    }

    lightPair.assign(lights.size(), 0);
    if (sectorView.everything) return;

    std::vector<f32> envReach(lights.size(), 0.0f);
    std::vector<u8> isEnv(lights.size(), 0);
    for (const EnvLight& envLight : envLights) {
        if (envLight.light >= lights.size()) continue;

        isEnv[envLight.light] = 1;
        envReach[envLight.light] = envLight.reach;
    }

    for (size_t i = 0; i < lights.size() && i < lightSectors.size(); i++) {
        const GpuLight& gpuLight = lights[i];
        const Gear::Vec3 position{gpuLight.position[0], gpuLight.position[1], gpuLight.position[2]};

        // The pair (in traversal order) it is collected through, which orders the view's lists (0x47DDD0 hands the
        // pairs to 0x47D820 in the order the traversal recorded them)
        i32 pair;
        if (isEnv[i]) {  // an environment light: its reach, or everywhere (the infinite type: sector 0)
            pair = envReach[i] < 0 ? sectorView.firstPairAny(lightSectors[i])
                                   : sectorView.firstPair(lightSectors[i], position, envReach[i]);
        } else if (gpuLight.misc[0] == kLightTypeEnvironmentBox) {
            pair = sectorView.firstPair(lightSectors[i], position, boxReach(gpuLight));
        } else if (i < lightBounds.size() && lightBounds[i].box) {  // a spot: its cone (0xB79080)
            pair = sectorView.firstPair(lightSectors[i], lightBounds[i].volume);
        } else if (i < lightBounds.size() && lightBounds[i].radius > 0) {  // an omni light: its far sphere
            pair = sectorView.firstPair(lightSectors[i], lightBounds[i].min, lightBounds[i].radius);
        } else {
            pair = sectorView.firstPair(lightSectors[i], position, i < lightRadius.size() ? lightRadius[i] : 0.0f);
        }

        const bool seen = pair >= 0;
        lightPair[i] = pair < 0 ? 0 : pair;
        if (!seen) lightHidden[i] = 1;
    }

    if (debug.logSectors && !capture && library) {  // ZD_LOG_SECTORS: the lights left out, when that changes
        std::string names;
        for (size_t i = 0; i < lightHidden.size() && i < lightObjects.size(); i++) {
            if (lightHidden[i]) names += " " + library->nameOf(lightObjects[i]);
        }

        if (names != loggedHiddenLights) {
            Gear::traceWrite(Gear::Channel::Sectors, "lights of unreached sectors:%s\n",
                             names.empty() ? " none" : names.c_str());
            loggedHiddenLights = names;
        }
    }
}

// 0x537810 for every LOD set's instance, from a camera: the first level i whose next level is
// missing or whose next distance isn't exceeded by max(0, |camera - box centre| - half the box's
// diagonal) x the vertical field of view (0x4A0980). The script-set offset (K3D_LodOffsetSet,
// DAT_00d9717c) and the low-detail view flag (view +0x278 & 8) are 0 here. True when a level
// that casts spot shadows changed.
bool Renderer::Impl::updateLods(Gear::Vec3 camera, f32 fovY) {
    bool changed = false;
    for (LodGroup& group : lodGroups) {
        const f32 measure = std::max(Gear::length(group.center - camera) - group.halfDiagonal, 0.0f) * fovY;
        u8 level = 0;
        while (level < kLodLastLevel && group.levels[level + 1] && measure > group.distances[level + 1]) level++;

        changed |= level != group.current && group.castsShadow;
        group.current = level;
    }

    return changed;
}

// The lightmap a render instance takes (0x5297C0): its plain lightmap (stage 9), or its RNM set, taken only when all
// three textures (slots 1 to 3) are there (stages 9, 10, 11); the first's colour scale and offset are the shader's
// PS_LMScale and PS_LMOffset either way. lmScale.w says which: 1 plain (USE_LIGHTMAP), 2 RNM (USE_RNM).
Renderer::Impl::LightmapSet Renderer::Impl::lightmapSet(const LightmapKeys& keys, LyN::K3D::Assets& assets,
                                                        DrawUniforms& drawUniforms) {
    LightmapSet set;
    if (!keys.key) return set;

    auto lightmapTexture = assets.texture(keys.key);
    set.lightmap = lightmapTexture ? id<MTLTexture>::borrow(textureBorrowed(keys.key, assets)) : nil;
    if (!set.lightmap) return {};

    // ZD_NO_RNM=1: the first map as a plain lightmap, as the engine drew RNM sets before OT-0132 (to compare)
    static const bool noRnm = Gear::switchGet("ZD_NO_RNM") != nullptr;
    const bool rnm = keys.rnm[0] != 0 && !noRnm;
    if (rnm) {
        for (int i = 0; i < 2; i++) {
            set.rnm[i] =
                assets.texture(keys.rnm[i]) ? id<MTLTexture>::borrow(textureBorrowed(keys.rnm[i], assets)) : nil;
            if (!set.rnm[i]) return {};
        }
    }

    std::copy(lightmapTexture->desc.colorScale, lightmapTexture->desc.colorScale + 3, drawUniforms.lmScale);
    std::copy(lightmapTexture->desc.colorOffset, lightmapTexture->desc.colorOffset + 3, drawUniforms.lmOffset);
    drawUniforms.lmScale[3] = rnm ? 2 : 1;
    return set;
}

// One instance's draws: a mesh (a LOD set's level when lodGroup >= 0) with its parts' materials.
// [This function stays whole: its locals (the uniforms, the culling sphere, the bounding radius, the lightmaps) are
// shared by every list it fills, and step functions would need new members of Renderer::Impl (a header this file may
// not edit) or a long list of references, which changes how the draws are pushed in the lists.]
void Renderer::Impl::addInstance(const LyN::K3D::DrawInstance& instance, u32 meshKey,
                                 const std::vector<u32>& partMaterials, const std::vector<u8>& partNoMaterial,
                                 i32 lodGroup, u8 lodLevel, LyN::K3D::Assets& assets) {
    {
        auto mesh = assets.mesh(meshKey);
        if (!mesh || mesh->render.vertices.empty()) return;

        const GpuMesh& gpuMesh = uploadMesh(meshKey, *mesh);
        const u32 sectors = sectorListIndex(instance.sectors);

        DrawUniforms drawUniforms{};
        copyMatrix(instance.transform, drawUniforms.model);
        drawUniforms.features2[0] = mesh->render.hasColor ? 1 : 0;  // USE_RLI1
        std::copy(instance.instanceColor, instance.instanceColor + 4, drawUniforms.instanceColor);
        std::copy(instance.extraParam, instance.extraParam + 3, drawUniforms.extraParam);

        const LightmapSet lightmaps = lightmapSet(
            {instance.lightmapKey, {instance.lightmapRnmKeys[0], instance.lightmapRnmKeys[1]}}, assets, drawUniforms);
        const id<MTLTexture> lightmap = lightmaps.lightmap;

        if (instance.hasSh) {
            std::copy(instance.sh, instance.sh + LyN::K3D::kShCoefficientCount, drawUniforms.sh);
            drawUniforms.params[0] = 1;
        }

        // The render instance's view distance (+0x64, 0x4D1D70): its volume is the visual's (a LOD set's
        // is its first level's, 0x4D1D50), through its matrix
        const auto firstLevel = instance.meshKey == meshKey ? mesh : assets.mesh(instance.meshKey);
        const f32 viewDistance =
            firstLevel ? LyN::K3D::cullDistance(&firstLevel->render.volume, instance.transform, instance.farCullFactor)
                       : LyN::K3D::cullDistance(nullptr, instance.transform, instance.farCullFactor);

        // the render instance's volume under its matrix (0x47D820: the visual's, a LOD set's its first level's)
        const LyN::K3D::CullVolume instanceVolume =
            firstLevel ? cullVolumeOf(instance.transform, firstLevel->render.volume) : LyN::K3D::CullVolume{};

        Gear::Vec3 localCenter = (mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f;
        Gear::Vec3 center = instance.transform.transformPoint(localCenter);
        f32 radius = 0;  // the bounds' corners in the world, around the centre

        for (int c = 0; c < kBoxCornerCount; c++) {
            const Gear::Vec3 corner{(c & 1) ? mesh->render.boundsMax.x : mesh->render.boundsMin.x,
                                    (c & 2) ? mesh->render.boundsMax.y : mesh->render.boundsMin.y,
                                    (c & 4) ? mesh->render.boundsMax.z : mesh->render.boundsMin.z};

            radius = std::max(radius, Gear::length(instance.transform.transformPoint(corner) - center));
        }

        // The geometry's bounding sphere (0xB66420, from the points: the box centre and the
        // farthest point), per mesh
        auto [boundingRadius, fresh] = bvRadii.try_emplace(meshKey, 0.0f);
        if (fresh) {
            f32 radiusSquared = 0;
            for (const LyN::K3D::Vertex& vertex : mesh->render.vertices) {
                const Gear::Vec3 offset =
                    Gear::Vec3{vertex.position[0], vertex.position[1], vertex.position[2]} - localCenter;
                radiusSquared = std::max(radiusSquared, Gear::dot(offset, offset));
            }

            boundingRadius->second = std::sqrt(radiusSquared);
        }

        // 0x5A8540: culled when the .vii's draw mask has 0x4 (the view collection's +0xA0,
        // 0x47F5E0: the .vii's mask with bit 0x8 flipped per mirrored axis, instanceFlags bits
        // 1, 2, 4) and the part isn't double-sided (.mta flag 0x80); 0x8 flips the direction
        const u8 maskCull = (instance.drawMask & kDrawMaskBackFaceCulled)
                                ? ((std::popcount(instance.instanceFlags & kMirrorAxisBits) & 1) ? 2 : 1)
                                : 0;
        const u32 itemId = ++itemCounter;  // this instance's render item

        for (size_t partIndex = 0; partIndex < gpuMesh.parts.size(); partIndex++) {
            // an empty material slot: not drawn
            if (partIndex < partNoMaterial.size() && partNoMaterial[partIndex]) continue;

            const u32 mtaKey = partIndex < partMaterials.size() ? partMaterials[partIndex] : 0;
            auto mta = mtaKey ? assets.material(mtaKey) : nullptr;
            bool batchQueued = false;

            for (int layer : drawnLayers(mtaKey, assets)) {
                const GpuMaterial* material = gpuMaterial(mtaKey, layer, assets);
                DrawItem item{&gpuMesh,     &gpuMesh.parts[partIndex],
                              material,     lightmap ? lightmap : white,
                              drawUniforms, center,
                              radius,       instance.objectKey,
                              mtaKey,       layer};

                std::copy(lightmaps.rnm, lightmaps.rnm + 2, item.lightmapRnm);
                item.precompGroup = instance.precompGroup;
                item.viiKey = instance.viiKey;
                item.mirrorAxes = u8(instance.instanceFlags & kMirrorAxisBits);
                item.hidden = instance.hiddenAtLoad;
                item.viewports = instance.viewportVisibility;
                item.meshKey = meshKey;
                item.instanceMeshKey = instance.meshKey;
                item.dynamicSh = !instance.lightmapKey && instance.dynamicState >= kDynamicStateTakesSh;
                item.zList = instance.zList;
                item.item = itemId;
                item.depthTest = (instance.drawMask & kDrawMaskDepthTest) != 0;  // 0x5A6200
                item.lightMask = instance.lightMask;
                item.castsShadow = (instance.drawMask & kDrawMaskCastsShadow) != 0;
                item.stencil = gbufferStencilOf(instance.drawMask);
                item.bvRadius = boundingRadius->second;
                item.lodGroup = lodGroup;
                item.lodLevel = lodLevel;
                item.sectors = sectors;
                item.boxVolume = !mesh->render.volume.sphere;
                if (item.boxVolume) {
                    volumeWorldBox(instance.transform, mesh->render.volume, item.boundsMin, item.boundsMax);
                }

                item.viewDistance = viewDistance;
                item.cullVolume = instanceVolume;
                item.farCullFactor = instance.farCullFactor;
                item.spotShadowBiasFactor = instance.spotShadowBiasFactor;
                if (!(mta && mta->doubleSided())) item.cull = maskCull;

                // Spot shadow maps (pass 2, 0x5A6580), for instances whose .vii casts
                // (0x400000, the collector 0x4A9850): a part in its mesh's depth batch is drawn
                // once, material-less (no alpha test), culled by the draw mask alone (the double-
                // sided flag is forced off); any other part only through a layer whose pass
                // mask has 2, which the .mta's +0x18 bit 2 adds (0x499AA0). BasicRabbids,
                // SplashRabbids and BasicOpaque have no pass 2 of their own; CrackDirt excludes it.
                if (item.castsShadow) {
                    if (gpuMesh.parts[partIndex].depthBatch) {
                        item.spotShadow = 1;
                        if (!batchQueued) {
                            DrawItem batchItem = item;
                            batchItem.cull = maskCull;
                            shadowSolid.push_back(batchItem);
                            batchQueued = true;
                        }
                    } else if (mta && mta->castsSpotShadow() && !material->smog && !material->decal && !material->sky) {
                        // The flag gives every layer the pass, forward ones included (0x499AA0);
                        // 0x5A8A00 picks the shader: a G-buffer SplashRabbids layer with alpha test
                        // or noise (pass mask 0x10000000, 0x5034B0) its own tech_ZOnly with
                        // SHADOW_MAP, any other layer shadowMap.fx tech_ShadowMapDB, with USE_MASK
                        // when the layer has a shadow mask (alpha test and a diffuse)
                        item.spotShadow = 2;
                        const LyN::K3D::SplashParams* splashParams = material->sfx ? &material->sfx->p : nullptr;
                        const bool noise = splashParams && (splashParams->noiseIntensity[0] != 0 ||
                                                            splashParams->noiseIntensity[1] != 0 ||
                                                            splashParams->noiseIntensity[2] != 0);

                        if (splashParams && splashParams->blendMode == 0 &&
                            ((splashParams->flags & LyN::K3D::SplashFlags::kAlphaTest) || noise)) {
                            shadowSfx.push_back({item, 0});
                        } else if (splashParams && material->shadowMask) {
                            shadowSfx.push_back({item, 1});
                        } else {
                            (material->shadowMask ? shadowMasked : shadowSolid).push_back(item);
                        }
                    }
                }

                if (material->smog) {
                    smogItems.push_back(item);
                    continue;
                }

                if (material->sfx) {  // SplashRabbids: tech_GBuffer for blend mode 0, else forward
                    (material->sfx->p.blendMode == 0 ? sfxOpaque : blend).push_back(item);
                    continue;
                }

                if (material->decal) {
                    decals.push_back(item);
                    continue;
                }

                if (material->sky) {
                    skies.push_back(item);
                    continue;
                }

                switch (material->alpha) {
                    case LyN::K3D::AlphaMode::Opaque:
                        opaque.push_back(item);
                        break;
                    case LyN::K3D::AlphaMode::Mask:
                        mask.push_back(item);
                        break;
                    case LyN::K3D::AlphaMode::Blend:
                        blend.push_back(item);
                        break;
                }
            }

            // The part's K3D_material_Refraction layers: the refraction list (pass bit 0x10)
            for (const GpuMaterial* material : refractionLayers(mtaKey, assets)) {
                DrawItem item{&gpuMesh, &gpuMesh.parts[partIndex], material, white, drawUniforms, center,
                              radius,   instance.objectKey,        mtaKey,   0};

                item.precompGroup = instance.precompGroup;
                item.viiKey = instance.viiKey;
                item.mirrorAxes = u8(instance.instanceFlags & kMirrorAxisBits);
                item.hidden = instance.hiddenAtLoad;
                item.viewports = instance.viewportVisibility;
                item.meshKey = meshKey;
                item.instanceMeshKey = instance.meshKey;
                item.dynamicSh = !instance.lightmapKey && instance.dynamicState >= kDynamicStateTakesSh;
                item.zList = instance.zList;
                item.item = itemId;
                item.depthTest = (instance.drawMask & kDrawMaskDepthTest) != 0;
                item.lodGroup = lodGroup;
                item.lodLevel = lodLevel;
                item.bvRadius = boundingRadius->second;
                item.sectors = sectors;
                item.boxVolume = !mesh->render.volume.sphere;
                if (item.boxVolume) {
                    volumeWorldBox(instance.transform, mesh->render.volume, item.boundsMin, item.boundsMax);
                }

                item.viewDistance = viewDistance;
                item.cullVolume = instanceVolume;
                item.farCullFactor = instance.farCullFactor;
                item.spotShadowBiasFactor = instance.spotShadowBiasFactor;
                if (!(mta && mta->doubleSided())) item.cull = maskCull;

                refractionItems.push_back(item);
            }

            // The part's layers of the two post-chain lists, which draw into their own buffers:
            // K3D_material_LDRBloom (pass bit 0x100000: the bloom's batch buffer) and K3D_material_PostProcessMask
            // (0x80000: the mask texture)
            auto postListItem = [&](const GpuMaterial* material, int layer) {
                DrawItem item{&gpuMesh, &gpuMesh.parts[partIndex], material, white, drawUniforms, center,
                              radius,   instance.objectKey,        mtaKey,   layer};

                item.precompGroup = instance.precompGroup;
                item.viiKey = instance.viiKey;
                item.mirrorAxes = u8(instance.instanceFlags & kMirrorAxisBits);
                item.hidden = instance.hiddenAtLoad;
                item.viewports = instance.viewportVisibility;
                item.meshKey = meshKey;
                item.instanceMeshKey = instance.meshKey;
                item.zList = instance.zList;
                item.item = itemId;
                item.depthTest = (instance.drawMask & kDrawMaskDepthTest) != 0;
                item.lodGroup = lodGroup;
                item.lodLevel = lodLevel;
                item.bvRadius = boundingRadius->second;
                item.sectors = sectors;
                item.boxVolume = !mesh->render.volume.sphere;
                if (item.boxVolume) {
                    volumeWorldBox(instance.transform, mesh->render.volume, item.boundsMin, item.boundsMax);
                }

                item.viewDistance = viewDistance;
                item.cullVolume = instanceVolume;
                item.farCullFactor = instance.farCullFactor;
                item.spotShadowBiasFactor = instance.spotShadowBiasFactor;
                if (!(mta && mta->doubleSided())) item.cull = maskCull;

                return item;
            };

            for (const GpuMaterial* material : ldrBloomLayers(mtaKey, assets)) {
                ldrBloomItems.push_back(postListItem(material, 0));
            }

            for (int layer : postProcessMaskLayers(mtaKey, assets)) {
                postProcessMaskItems.push_back(postListItem(gpuMaterial(mtaKey, layer, assets), layer));
            }

            // The part's K3D_material_CastShadowOnly layers: the spot shadow maps only (the layer's pass mask is 2,
            // or 3 with flags 1: 0x4FB2E0; nothing in the colour passes), when the instance casts (0x400000, the
            // collector 0x4A9850), through the shadow pass's own shader (0x5A8A00), solid or masked by the texture
            // when the flags are 1 (resources.mm). The layer's two draws (0x4FAFA0: the pass mask & ~0x20 and
            // & ~0x48, both 2) draw the same depth twice: once here
            if (instance.drawMask & kDrawMaskCastsShadow) {
                for (int layer : castShadowOnlyLayers(mtaKey, assets)) {
                    const GpuMaterial* material = gpuMaterial(mtaKey, layer, assets);
                    DrawItem item{&gpuMesh,     &gpuMesh.parts[partIndex],
                                  material,     lightmap ? lightmap : white,
                                  drawUniforms, center,
                                  radius,       instance.objectKey,
                                  mtaKey,       layer};

                    std::copy(lightmaps.rnm, lightmaps.rnm + 2, item.lightmapRnm);
                    item.viiKey = instance.viiKey;
                    item.mirrorAxes = u8(instance.instanceFlags & kMirrorAxisBits);
                    item.hidden = instance.hiddenAtLoad;
                    item.viewports = instance.viewportVisibility;
                    item.meshKey = meshKey;
                    item.instanceMeshKey = instance.meshKey;
                    item.item = itemId;
                    item.castsShadow = true;
                    item.bvRadius = boundingRadius->second;
                    item.lodGroup = lodGroup;
                    item.lodLevel = lodLevel;
                    item.sectors = sectors;
                    item.boxVolume = !mesh->render.volume.sphere;

                    if (item.boxVolume) {
                        volumeWorldBox(instance.transform, mesh->render.volume, item.boundsMin, item.boundsMax);
                    }

                    item.viewDistance = viewDistance;
                    item.cullVolume = instanceVolume;
                    item.farCullFactor = instance.farCullFactor;
                    item.spotShadowBiasFactor = instance.spotShadowBiasFactor;
                    if (!(mta && mta->doubleSided())) item.cull = maskCull;

                    item.spotShadow = 2;
                    (material->shadowMask ? shadowMasked : shadowSolid).push_back(item);
                }
            }
        }
    }
}

// A scene draw of a level object the engine's world runs, at the object's new matrix: its model
// matrix, its culling sphere (the mesh's bounds through the matrix, as addInstance), its SH again
// at its instance's bounds centre for a dynamic object (0x529FF0 samples the probe cloud for the
// visual instance every update; the scene's assembly did it once, scene.cpp), and its LOD set's
// box (0x4DBA70).
void Renderer::Impl::placeItem(DrawItem& item, const Gear::Mat4& objectMatrix) {
    const Gear::Mat4 matrix = LyN::K3D::visualTransform(objectMatrix, item.mirrorAxes);
    copyMatrix(matrix, item.uniforms.model);
    if (!assets) return;

    if (auto mesh = item.meshKey ? assets->mesh(item.meshKey) : nullptr) {
        const Gear::Vec3 boundsLow = mesh->render.boundsMin;
        const Gear::Vec3 boundsHigh = mesh->render.boundsMax;
        item.center = matrix.transformPoint((boundsLow + boundsHigh) * 0.5f);

        f32 radius = 0;
        for (int c = 0; c < kBoxCornerCount; c++) {
            const Gear::Vec3 corner{(c & 1) ? boundsHigh.x : boundsLow.x, (c & 2) ? boundsHigh.y : boundsLow.y,
                                    (c & 4) ? boundsHigh.z : boundsLow.z};

            radius = std::max(radius, Gear::length(matrix.transformPoint(corner) - item.center));
        }

        item.radius = radius;
        if (item.boxVolume) volumeWorldBox(matrix, mesh->render.volume, item.boundsMin, item.boundsMax);

        // the view distance follows the matrix's scale (0x4D1D70 on the object's update flag 0x10)
        if (auto first = item.instanceMeshKey ? assets->mesh(item.instanceMeshKey) : nullptr) {
            item.viewDistance = LyN::K3D::cullDistance(&first->render.volume, matrix, item.farCullFactor);
            item.cullVolume = cullVolumeOf(matrix, first->render.volume);
        }

        if (item.lodGroup >= 0 && item.lodLevel == 0 && size_t(item.lodGroup) < lodGroups.size()) {
            LodGroup& group = lodGroups[size_t(item.lodGroup)];
            group.center = matrix.transformPoint((boundsLow + boundsHigh) * 0.5f);
            group.halfDiagonal =
                Gear::length(matrix.transformPoint(boundsHigh - boundsLow) - matrix.transformPoint({0, 0, 0})) * 0.5f;
        }
    }

    if (item.dynamicSh) {
        // 0x529FF0 -> 0x4D04E0 leaves USE_SH set and preserves PS_SHData on a miss.
        item.uniforms.params[0] = 1;
        if (auto mesh = item.instanceMeshKey ? assets->mesh(item.instanceMeshKey) : nullptr) {
            const Gear::Vec3 boundsCenter =
                matrix.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);
            LyN::K3D::sampleProbeClouds(probeClouds, boundsCenter, item.uniforms.sh, &item.precompGroup);
        }
    }
}

// 0x529FF0: the render instance's +0xC0, the view's settings' factor of its group (0x480D30: the
// current view's settings, +0xB0 + group x 4)
f32 Renderer::Impl::precompFactor(const DrawItem& item) const {
    // [I] A group past 3 would read the settings' next fields (+0xC0 on); none of the game's is (T170)
    return item.precompGroup < kPrecompGroupCount ? precompFactors[item.precompGroup] : 1.0f;
}

// 0x5AF630: the SH's four vectors (with the instance's flag 4), else the lightmap's scale and
// offset but their w (flag 2), times the factor; a draw has one or the other
void Renderer::Impl::scalePrecomp(DrawUniforms& uniforms, f32 factor) {
    if (factor == 1.0f) return;

    for (f32& coefficient : uniforms.sh) coefficient *= factor;
    for (int i = 0; i < 3; i++) {
        uniforms.lmScale[i] *= factor;
        uniforms.lmOffset[i] *= factor;
    }
}

// [This function stays whole: it is one pass over the placements whose steps (the lights, the flares, the suns, the
// draws' lists, the matrix, the sectors, the viewport bits, the hidden visuals) all read the placement `placement` and
// the placed object `placed`; step functions would need new members of Renderer::Impl (a header this file may not
// edit).]
void Renderer::Impl::setObjectPlacements(const std::vector<LyN::K3D::ObjectPlacement>& placements) {
    sectorLists.resize(sceneSectorLists);  // (the visual items' lists come after, collectVisualItems)
    for (const LyN::K3D::ObjectPlacement& placement : placements) {
        if (objectSectors.count(placement.objectKey)) {
            objectSectors[placement.objectKey] = placement.sectors;
            if (particleWorld) {
                for (const LyN::Particles::ParticleSystem& system : particleWorld->systems()) {
                    if (system.objectKey != placement.objectKey) continue;

                    for (const LyN::Particles::Emitter& emitter : system.emitters) {
                        if (auto gpu = emitterGpu.find(&emitter); gpu != emitterGpu.end()) {
                            gpu->second.sectors = placement.sectors;
                        }
                    }
                }
            }
        }

        auto [placedIterator, fresh] = placedObjects.try_emplace(placement.objectKey);
        PlacedObject& placed = placedIterator->second;

        // 0x63F550 takes a level object's lights out of the visibility manager when
        // OBJ_ControlRenderSet clears its render bit. The event's SCR render commands
        // use this for the Safe House generator and other cinematic light changes.
        // Its light modifiers' multipliers (MDF_Setf 1) reach the render side's lights, and the
        // view's collection takes a light only while it's bright enough (0x506EB0)
        // Its render-parameter modifier's precomputed-light factors, as events set them (MDF_Setf
        // 0x6E..0x71, rdp::Modifier): its volume's settings
        if (placement.precompGroups) {
            for (SettingsSource& source : sources) {
                if (source.volume && source.objectKey == placement.objectKey) {
                    std::copy(placement.precompGroups->begin(), placement.precompGroups->end(),
                              source.settings.precompGroups);
                }
            }
        }

        if (auto staticLights = placedStaticLights.find(placement.objectKey);
            staticLights != placedStaticLights.end()) {
            for (size_t index : staticLights->second) {
                if (index >= sceneLightMasks.size()) continue;

                bool bright = true;
                if (index < lightSources.size()) {
                    for (const auto& [lightKey, multiplier] : placement.lightMultipliers) {
                        if (lightKey == lightSources[index].ligKey) {
                            staticLightMultiplierSet(index, multiplier);
                            const Gear::Vec3 color = lightSources[index].rgb;
                            bright = (kLumaRed * color.x + kLumaGreen * color.y + kLumaBlue * color.z) *
                                         std::fabs(multiplier) >=
                                     kLightBrightEnough;

                            break;
                        }
                    }
                }

                const u32 mask = placement.lightsVisible && bright ? sceneLightMasks[index] : 0;
                if (mask && !lightRenderMask[index]) {  // its shadow map draws again
                    lightSwitchedOn(index);
                    LOG_INFO("renderer: light %s is collected at %.2f %.2f %.2f (multiplier %.3f, far %.2f m)",
                             library ? library->nameOf(placement.objectKey).c_str() : "?", placement.transform.m[12],
                             placement.transform.m[13], placement.transform.m[14], lightSources[index].multiplier,
                             index < lightRadius.size() ? lightRadius[index] : 0.0f);
                }

                lightRenderMask[index] = mask;
            }
        }

        // Its lens flares: registered while the object's lens flare modifier's render instance is
        // (0x76D550 -> 0x63F550: the modifier renders and the object draws its visuals, so the
        // events' OBJ_ControlRenderSet takes them out with their lights), at its intensity (MDF_Setf 1)
        if (auto objectFlares = placedFlares.find(placement.objectKey);
            objectFlares != placedFlares.end() && !placement.lensFlares.empty()) {
            for (size_t index : objectFlares->second) {
                if (index >= flares.size()) continue;

                GpuLensFlare& flare = flares[index];
                placeLensFlare(flare, placement.transform);
                flareSectors[index] = placement.sectors;
                for (const LyN::K3D::ObjectPlacement::LensFlareState& state : placement.lensFlares) {
                    if (state.lnsKey == flare.lnsKey) {
                        flare.registered = state.registered;
                        flare.intensity = state.intensity;
                        break;
                    }
                }
            }
        }

        // A scene sun the same way: shown with its object's lights, at its modifier's multiplier
        // (sun.mm collects it every frame)
        for (SunCandidate& sun : sceneSuns) {
            if (sun.placed.objectKey != placement.objectKey) continue;

            sun.visible = placement.lightsVisible;
            for (const auto& [lightKey, multiplier] : placement.lightMultipliers) {
                if (lightKey == sun.placed.ligKey) sun.multiplier = multiplier;
            }
        }

        if (fresh) {
            // Its scene draws, in every list (the casters' copies included), and what they hold now
            auto collectItems = [&](std::vector<DrawItem>& list) {
                for (DrawItem& item : list) {
                    if (item.objectKey == placement.objectKey) placed.items.push_back(&item);
                }
            };

            for (auto* list : {&opaque, &mask, &decals, &blend, &skies, &sfxOpaque, &refractionItems, &ldrBloomItems,
                               &postProcessMaskItems, &shadowSolid, &shadowMasked, &smogItems}) {
                collectItems(*list);
            }

            for (SfxCaster& caster : shadowSfx) {
                if (caster.item.objectKey == placement.objectKey) placed.items.push_back(&caster.item);
            }

            if (!placed.items.empty()) {
                std::copy(std::begin(placed.items[0]->uniforms.model), std::end(placed.items[0]->uniforms.model),
                          placed.transform.m);
                placed.sectors = sectorLists[placed.items[0]->sectors];

                // (the first placement sets every draw's: those not rendered from load are hidden)
                placed.hidden = {~0u};
            }
        }

        // 0x63F550 updates a child light's registered item after its hierarchy
        // matrix changes. The scene's light is static in this host renderer, so
        // move that item's omni position and sector with the child's placement.
        if (auto omniLights = placedOmniLights.find(placement.objectKey); omniLights != placedOmniLights.end()) {
            for (size_t index : omniLights->second) {
                if (index >= lights.size()) continue;

                GpuLight& light = lights[index];
                const Gear::Vec3 position{placement.transform.m[12], placement.transform.m[13],
                                          placement.transform.m[14]};

                if (light.position[0] != position.x || light.position[1] != position.y ||
                    light.position[2] != position.z) {
                    light.position[0] = position.x;
                    light.position[1] = position.y;
                    light.position[2] = position.z;
                    lightBounds[index].min = lightBounds[index].max = position;
                    lightBounds[index].radius = lightRadius[index];
                }

                lightSectors[index] = placement.sectors;
            }
        }

        if (placed.items.empty()) continue;

        // Its matrix: every draw moved, and the spot shadow maps redrawn when one casts (the game
        // redraws them every frame; the engine when its casters change, shadows.mm)
        if (std::memcmp(placed.transform.m, placement.transform.m, sizeof(placed.transform.m)) != 0) {
            placed.transform = placement.transform;
            for (DrawItem* item : placed.items) {
                placeItem(*item, placement.transform);
                item->placedAt = ++placementSeq;
            }
        }

        // Its sectors (placed by its volume, as the scene placed it): its draws in an entry of
        // their own
        const bool sameSectors =
            placed.sectors.count == placement.sectors.count &&
            std::equal(placed.sectors.sector, placed.sectors.sector + placed.sectors.count, placement.sectors.sector);

        if (!sameSectors) {
            placed.sectors = placement.sectors;
            if (!placed.sectorList) {
                sectorLists.push_back(placement.sectors);
                placed.sectorList = u32(sectorLists.size() - 1);
                sceneSectorLists = sectorLists.size();
            }

            sectorLists[placed.sectorList] = placement.sectors;
            for (DrawItem* item : placed.items) item->sectors = placed.sectorList;
        }

        // Its visuals' viewport bits
        if (placed.viewports != placement.viewports) {
            placed.viewports = placement.viewports;
            for (DrawItem* item : placed.items) {
                for (const auto& [viiKey, bits] : placed.viewports) {
                    if (item->viiKey == viiKey) item->viewports = bits;
                }
            }
        }

        // Its visuals that don't render
        if (placed.hidden != placement.hiddenVisuals) {
            placed.hidden = placement.hiddenVisuals;
            size_t shown = 0;
            for (DrawItem* item : placed.items) {
                item->hidden =
                    std::find(placed.hidden.begin(), placed.hidden.end(), item->viiKey) != placed.hidden.end();
                shown += !item->hidden;
            }

            // ZD_LOG_HIDDEN=<text>: the objects whose name has the text, as their hidden visuals change (a script or an
            // event shows them: tools/check_nursery_plaster.py)
            static const char* logHidden = Gear::switchGet("ZD_LOG_HIDDEN");
            if (logHidden && library && library->nameOf(placement.objectKey).find(logHidden) != std::string::npos) {
                Gear::traceWrite(Gear::Channel::Hidden, "hidden visuals: %s shows %zu of its %zu scene draws\n",
                                 library->nameOf(placement.objectKey).c_str(), shown, placed.items.size());
            }
        }
    }
}

void Renderer::Impl::setPassViewProj(const Gear::Mat4& proj, const Gear::Mat4& view) {
    for (int c = 0; c < kMatrixDimension; c++) {
        for (int r = 0; r < kMatrixDimension; r++) {
            f64 sum = 0;
            for (int k = 0; k < kMatrixDimension; k++) sum += f64(proj.at(r, k)) * f64(view.at(k, c));

            passViewProj[c * kMatrixDimension + r] = sum;
        }
    }
}

// m_matWorldViewProj for a model matrix (column-major, like core::Mat4 and MSL's float4x4)
void Renderer::Impl::worldViewProj(const f32 model[16], f32 out[16]) const {
    for (int c = 0; c < kMatrixDimension; c++) {
        for (int r = 0; r < kMatrixDimension; r++) {
            f64 sum = 0;
            for (int k = 0; k < kMatrixDimension; k++) {
                sum += passViewProj[k * kMatrixDimension + r] * f64(model[c * kMatrixDimension + k]);
            }

            out[c * kMatrixDimension + r] = f32(sum);
        }
    }
}

// The inverse of the view's projection x view, from the same double matrix as the draws, so
// positions rebuilt from the depth buffer (the deferred lights) agree with it.
void Renderer::Impl::passInverseViewProj(f32 out[16]) const {
    f64 augmented[kMatrixDimension][kAugmentedColumnCount];
    for (int r = 0; r < kMatrixDimension; r++) {
        for (int c = 0; c < kAugmentedColumnCount; c++) {
            augmented[r][c] =
                c < kMatrixDimension ? passViewProj[c * kMatrixDimension + r] : (c - kMatrixDimension == r ? 1.0 : 0.0);
        }
    }

    for (int c = 0; c < kMatrixDimension; c++) {  // Gauss-Jordan with partial pivoting
        int pivot = c;
        for (int r = c + 1; r < kMatrixDimension; r++) {
            if (std::fabs(augmented[r][c]) > std::fabs(augmented[pivot][c])) pivot = r;
        }

        std::swap(augmented[c], augmented[pivot]);
        const f64 inverse = augmented[c][c] != 0 ? 1.0 / augmented[c][c] : 0.0;
        for (int k = 0; k < kAugmentedColumnCount; k++) augmented[c][k] *= inverse;

        for (int r = 0; r < kMatrixDimension; r++) {
            if (r == c) continue;

            const f64 factor = augmented[r][c];
            for (int k = 0; k < kAugmentedColumnCount; k++) augmented[r][k] -= factor * augmented[c][k];
        }
    }

    for (int r = 0; r < kMatrixDimension; r++) {
        for (int c = 0; c < kMatrixDimension; c++)
            out[c * kMatrixDimension + r] = f32(augmented[r][c + kMatrixDimension]);
    }
}

// 0x47D820 with the view's flag 8: the far distance the item's volume is tested against is the smaller of the
// view's (DAT_00D93CA4: depthCull.distance) and the item's own view distance (+0x64) times the view's scale
// (+0x2F0); the volume is out when its nearest point lies beyond it along the view axis from the near plane.
// [I] The volume is the draw's world box (the AABB around the oriented box for a box volume, whose reach
// along the axis is a little more than the oriented box's), else the bounding sphere.
bool Renderer::Impl::itemBeyondView(const DrawItem& item) const {
    if (itemViewScale <= 0 || depthCull.distance <= 0) return false;

    f32 far = depthCull.distance;
    const f32 ownDistance = item.viewDistance * itemViewScale;
    if (ownDistance - far < 0.0f) far = ownDistance;

    Gear::Vec3 center = item.center;
    f32 reach = item.radius;
    if (item.boxVolume) {
        const Gear::Vec3 halfExtent = (item.boundsMax - item.boundsMin) * 0.5f;
        center = (item.boundsMax + item.boundsMin) * 0.5f;
        reach = std::fabs(depthCull.axis.x) * halfExtent.x + std::fabs(depthCull.axis.y) * halfExtent.y +
                std::fabs(depthCull.axis.z) * halfExtent.z;
    }

    const f32 depth = Gear::dot(center - depthCull.origin, depthCull.axis) - clipNear;
    return depth - reach > far;
}

u64 Renderer::Impl::collectionRank(const DrawItem& draw) const {
    if (!sectorSystem || sectorView.everything || draw.hidden || !draw.viiKey || draw.system)
        return LyN::K3D::kNoCollectionRank;

    // the first pair, in traversal order, of the item's sectors that reaches it (what 0x47D820 stamps it through)
    const i32 pair = draw.cullVolume.kind != LyN::K3D::CullVolume::Kind::None
                         ? sectorView.firstPair(sectorLists[draw.sectors], draw.cullVolume, itemFarDistance(draw))
                         : sectorView.firstPair(sectorLists[draw.sectors], draw.center, draw.radius);
    if (pair < 0) return LyN::K3D::kNoCollectionRank;

    const u16 sector = sectorView.pairs[size_t(pair)].sector;
    const i32 index = sectorSystem->items().indexOf(sector, LyN::K3D::sectorItemKey(draw.objectKey, draw.viiKey));
    if (index < 0) return LyN::K3D::kNoCollectionRank;

    return LyN::K3D::collectionRank(u32(pair), u32(index));
}

u64 Renderer::Impl::collectionRank(const LyN::Particles::ParticleSystem& system,
                                   const LyN::K3D::SectorList& sectors) const {
    if (!sectorSystem || sectorView.everything) return LyN::K3D::kNoCollectionRank;

    const i32 pair =
        sectorView.firstPairOrientedVolume(sectors, system.matrix, system.volume.center, system.volume.half);
    if (pair < 0) return LyN::K3D::kNoCollectionRank;

    const u16 sector = sectorView.pairs[size_t(pair)].sector;
    const i32 index = sectorSystem->items().indexOf(sector, LyN::K3D::sectorItemKey(system.objectKey, system.parKey));
    if (index < 0) return LyN::K3D::kNoCollectionRank;

    return LyN::K3D::collectionRank(u32(pair), u32(index));
}

// Whether a draw can reach the view (0x47D820): its volume under its matrix inside the volume its sector was reached
// through (the camera's frustum or a portal's narrowing of it), within the item's own far distance. A draw with a
// volume needs no test of its own against the frustum: the pair's planes are the frustum's. A draw without one
// (sprite packs, particles) and a view that sees every sector (no sector worlds) keep the sphere against the frustum,
// the capture's depth cull and the item's own distance as the engine's own stand-in.
bool Renderer::Impl::visible(const Frustum& frustum, const DrawItem& item) const {
    if (!lodShown(item)) return false;
    if (!viewShown(item)) return false;  // the view's masks (0x47D820)
    if (!sectorVisible(item)) return false;  // every item goes through its sectors and its volume

    if (item.cullVolume.kind != LyN::K3D::CullVolume::Kind::None && !sectorView.everything) return true;

    if (depthCull.distance > 0 &&
        Gear::dot(item.center - depthCull.origin, depthCull.axis) - item.radius > depthCull.distance) {
        return false;
    }

    if (itemBeyondView(item)) return false;  // its own view distance (0x47D820)
    if (!debug.frustumCulling || item.material->sfx) return true;

    return frustum.overlaps(item.center, item.radius * kCullSphereScale + kCullSphereMargin);
}

}  // namespace Host::Render
