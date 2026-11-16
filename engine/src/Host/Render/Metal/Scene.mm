// The draw lists from the scene: instances, LOD sets, sectors, the visibility test and the draws'
// transforms.
#include "Render/Metal/renderer_impl.h"

#include <bit>
#include <cstring>
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Render {

u32 Renderer::Impl::sectorListIndex(const LyN::K3D::SectorList& s) {
    if (s.count == 1 && s.sector[0] == 0) return 0;
    sectorLists.push_back(s);
    return u32(sectorLists.size() - 1);
}

// 0x47D990 for a view's camera (between the camera's clip planes), and the lights it leaves
// out. The main view's result also goes to the window title and the log.
void Renderer::Impl::updateSectors(const Camera& cam, const Gear::Mat4& vp, f32 aspect, bool capture) {
    if (sectorSystem && debug.sectors && !sectorSystem->empty()) {
        LyN::K3D::SectorCamera sc = LyN::K3D::SectorCamera::fromViewProj(vp, cam.position, clipNear, clipFar);

        // DAT_00D93CA4: 1.05 x the view's object distance or the clip range, whichever is less
        // (depthCull's distance while a view is drawn)
        if (depthCull.distance > 0) sc.farDistance = depthCull.distance;

        // The sectors' occluders (0x4A1FE0 with the device camera, 0x4A5860): the view's matrices from this camera
        // (K3D/Occluder/occlusion_view.h). The shadow views and the sun's cascades don't take them [I]: their
        // device cameras aren't traced.
        LyN::K3D::OcclusionView occlusion;
        if (debug.occluders && sectorSystem->occluderCount() > 0) {
            const Gear::Vec3 fw = cam.forward(), rt = cam.right();
            const Gear::Vec3 up = Gear::cross(rt, fw);  // the view's up (lookAt's)
            const f32 e[3] = {cam.position.x, cam.position.y, cam.position.z}, r[3] = {rt.x, rt.y, rt.z},
                      u[3] = {up.x, up.y, up.z}, f[3] = {fw.x, fw.y, fw.z};

            occlusion = LyN::K3D::occlusionViewForCamera(e, r, u, f, cam.fovY, aspect, clipNear, clipFar,
                                                         sc.frustum.planes[0].data(), sc.farDistance);
            sc.occlusion = &occlusion;
        }

        sectorSystem->traverse(sc, sectorView);
    } else {
        sectorView = LyN::K3D::SectorView{};
    }

    if (!capture) sectorStatus = sectorSystem && debug.sectors ? sectorSystem->describe(sectorView) : "";
    if (debug.logSectors && sectorSystem && !sectorSystem->empty() && !capture) {
        std::string list;
        for (size_t s = 1; s < sectorView.first.size(); s++)
            if (sectorView.first[s] >= 0) list += " " + sectorSystem->name(u16(s));
        const std::string line = sectorStatus + (list.empty() ? "" : ":" + list);
        if (line != loggedSectors) {
            LOG_INFO("sectors: %s", line.c_str());
            loggedSectors = line;
        }
    }

    // A light is an item of its object's sectors too (0x63F550), tested with its volume, and with its
    // viewport bits against the view's masks like any item (0x47D820: none of the shipped lights is in
    // the minimap's picture in picture, viewSees)
    // and in neither list (a light too dark at load stays registered, 0x4A93C0 tests it every frame)
    lightHidden.assign(lights.size(), 0);
    for (size_t i = 0; i < lights.size(); i++)
        if (!viewSees(i < lightViewports.size() ? lightViewports[i] : kItemViewports) ||
            (i < lightRenderMask.size() && !(lightRenderMask[i] & 0xC000)))
            lightHidden[i] = 1;
    lightPair.assign(lights.size(), 0);
    if (sectorView.everything) return;
    std::vector<f32> envReach(lights.size(), 0.0f);
    std::vector<u8> isEnv(lights.size(), 0);
    for (const EnvLight& e : envLights) {
        if (e.light >= lights.size()) continue;
        isEnv[e.light] = 1;
        envReach[e.light] = e.reach;
    }

    for (size_t i = 0; i < lights.size() && i < lightSectors.size(); i++) {
        const GpuLight& g = lights[i];
        const Gear::Vec3 pos{g.position[0], g.position[1], g.position[2]};

        // The pair (in traversal order) it is collected through, which orders the view's lists (0x47DDD0 hands the
        // pairs to 0x47D820 in the order the traversal recorded them)
        i32 pair;
        if (isEnv[i]) {  // an environment light: its reach, or everywhere (the infinite type: sector 0)
            pair = envReach[i] < 0 ? sectorView.firstPairAny(lightSectors[i])
                                   : sectorView.firstPair(lightSectors[i], pos, envReach[i]);
        } else if (g.misc[0] == 6) {
            pair = sectorView.firstPair(lightSectors[i], pos, boxReach(g));
        } else if (i < lightBounds.size() && lightBounds[i].box) {  // a spot: its cone's box (0xB79080 not traced)
            pair = sectorView.firstPairBox(lightSectors[i], lightBounds[i].min, lightBounds[i].max);
        } else if (i < lightBounds.size() && lightBounds[i].radius > 0) {  // an omni light: its far sphere
            pair = sectorView.firstPair(lightSectors[i], lightBounds[i].min, lightBounds[i].radius);
        } else {
            pair = sectorView.firstPair(lightSectors[i], pos, i < lightRadius.size() ? lightRadius[i] : 0.0f);
        }

        const bool seen = pair >= 0;
        lightPair[i] = pair < 0 ? 0 : pair;
        if (!seen) lightHidden[i] = 1;
    }

    if (debug.logSectors && !capture && library) {  // ZD_LOG_SECTORS: the lights left out, when that changes
        std::string names;
        for (size_t i = 0; i < lightHidden.size() && i < lightObjects.size(); i++)
            if (lightHidden[i]) names += " " + library->nameOf(lightObjects[i]);
        if (names != loggedHiddenLights) {
            LOG_INFO("lights of unreached sectors:%s", names.empty() ? " none" : names.c_str());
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
    for (LodGroup& g : lodGroups) {
        const f32 measure = std::max(Gear::length(g.center - camera) - g.halfDiagonal, 0.0f) * fovY;
        u8 level = 0;
        while (level < 5 && g.levels[level + 1] && measure > g.distances[level + 1]) level++;
        changed |= level != g.current && g.castsShadow;
        g.current = level;
    }

    return changed;
}

// The lightmap a render instance takes (0x5297C0): its plain lightmap (stage 9), or its RNM set, taken only when all three
// textures (slots 1 to 3) are there (stages 9, 10, 11); the first's colour scale and offset are the shader's PS_LMScale
// and PS_LMOffset either way. lmScale.w says which: 1 plain (USE_LIGHTMAP), 2 RNM (USE_RNM).
Renderer::Impl::LightmapSet Renderer::Impl::lightmapSet(const LightmapKeys& keys, LyN::K3D::Assets& assets,
                                                        DrawUniforms& du) {
    LightmapSet set;
    if (!keys.key) return set;
    auto t = assets.texture(keys.key);
    set.lightmap = t ? texture(keys.key, assets) : nil;
    if (!set.lightmap) return {};

    // ZD_NO_RNM=1: the first map as a plain lightmap, as the engine drew RNM sets before OT-0132 (to compare)
    static const bool noRnm = Gear::switchGet("ZD_NO_RNM") != nullptr;
    const bool rnm = keys.rnm[0] != 0 && !noRnm;
    if (rnm) {
        for (int i = 0; i < 2; i++) {
            set.rnm[i] = assets.texture(keys.rnm[i]) ? texture(keys.rnm[i], assets) : nil;
            if (!set.rnm[i]) return {};
        }
    }

    std::copy(t->desc.colorScale, t->desc.colorScale + 3, du.lmScale);
    std::copy(t->desc.colorOffset, t->desc.colorOffset + 3, du.lmOffset);
    du.lmScale[3] = rnm ? 2 : 1;
    return set;
}

// One instance's draws: a mesh (a LOD set's level when lodGroup >= 0) with its parts' materials.
void Renderer::Impl::addInstance(const LyN::K3D::DrawInstance& inst, u32 meshKey, const std::vector<u32>& partMaterials,
                                 const std::vector<u8>& partNoMaterial, i32 lodGroup, u8 lodLevel,
                                 LyN::K3D::Assets& assets) {
    {
        auto mesh = assets.mesh(meshKey);
        if (!mesh || mesh->render.vertices.empty()) return;
        const GpuMesh& gm = uploadMesh(meshKey, *mesh);
        const u32 sectors = sectorListIndex(inst.sectors);

        DrawUniforms du{};
        copyMatrix(inst.transform, du.model);
        du.features2[0] = mesh->render.hasColor ? 1 : 0;  // USE_RLI1
        std::copy(inst.instanceColor, inst.instanceColor + 4, du.instanceColor);
        std::copy(inst.extraParam, inst.extraParam + 3, du.extraParam);
        const LightmapSet lms =
            lightmapSet({inst.lightmapKey, {inst.lightmapRnmKeys[0], inst.lightmapRnmKeys[1]}}, assets, du);
        const id<MTLTexture> lightmap = lms.lightmap;

        if (inst.hasSh) {
            std::copy(inst.sh, inst.sh + 16, du.sh);
            du.params[0] = 1;
        }

        // The render instance's view distance (+0x64, 0x4D1D70): its volume is the visual's (a LOD set's
        // is its first level's, 0x4D1D50), through its matrix
        const auto firstLevel = inst.meshKey == meshKey ? mesh : assets.mesh(inst.meshKey);
        const f32 viewDistance =
            firstLevel ? LyN::K3D::cullDistance(&firstLevel->render.volume, inst.transform, inst.farCullFactor)
                       : LyN::K3D::cullDistance(nullptr, inst.transform, inst.farCullFactor);

        Gear::Vec3 localCenter = (mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f;
        Gear::Vec3 center = inst.transform.transformPoint(localCenter);
        f32 radius = 0;  // the bounds' corners in the world, around the centre

        for (int c = 0; c < 8; c++) {
            const Gear::Vec3 corner{(c & 1) ? mesh->render.boundsMax.x : mesh->render.boundsMin.x,
                                    (c & 2) ? mesh->render.boundsMax.y : mesh->render.boundsMin.y,
                                    (c & 4) ? mesh->render.boundsMax.z : mesh->render.boundsMin.z};

            radius = std::max(radius, Gear::length(inst.transform.transformPoint(corner) - center));
        }

        // The geometry's bounding sphere (0xB66420, from the points: the box centre and the
        // farthest point), per mesh
        auto [bv, fresh] = bvRadii.try_emplace(meshKey, 0.0f);
        if (fresh) {
            f32 r2 = 0;
            for (const LyN::K3D::Vertex& v : mesh->render.vertices) {
                const Gear::Vec3 d = Gear::Vec3{v.position[0], v.position[1], v.position[2]} - localCenter;
                r2 = std::max(r2, Gear::dot(d, d));
            }

            bv->second = std::sqrt(r2);
        }

        // 0x5A8540: culled when the .vii's draw mask has 0x4 (the view collection's +0xA0,
        // 0x47F5E0: the .vii's mask with bit 0x8 flipped per mirrored axis, instanceFlags bits
        // 1, 2, 4) and the part isn't double-sided (.mta flag 0x80); 0x8 flips the direction
        const u8 maskCull = (inst.drawMask & 0x4) ? ((std::popcount(inst.instanceFlags & 7u) & 1) ? 2 : 1) : 0;
        const u32 itemId = ++itemCounter;  // this instance's render item
        for (size_t p = 0; p < gm.parts.size(); p++) {
            if (p < partNoMaterial.size() && partNoMaterial[p]) continue;  // an empty material slot: not drawn
            const u32 mtaKey = p < partMaterials.size() ? partMaterials[p] : 0;
            auto mta = mtaKey ? assets.material(mtaKey) : nullptr;
            bool batchQueued = false;

            for (int layer : drawnLayers(mtaKey, assets)) {
                const GpuMaterial* mat = gpuMaterial(mtaKey, layer, assets);
                DrawItem item{&gm,    &gm.parts[p], mat,    lightmap ? lightmap : white,
                              du,     center,       radius, inst.objectKey,
                              mtaKey, layer};

                std::copy(lms.rnm, lms.rnm + 2, item.lightmapRnm);
                item.precompGroup = inst.precompGroup;
                item.viiKey = inst.viiKey;
                item.mirrorAxes = u8(inst.instanceFlags & 7u);
                item.hidden = inst.hiddenAtLoad;
                item.viewports = inst.viewportVisibility;
                item.meshKey = meshKey;
                item.instanceMeshKey = inst.meshKey;
                item.dynamicSh = !inst.lightmapKey && inst.dynamicState >= 3;
                item.zList = inst.zList;
                item.item = itemId;
                item.depthTest = (inst.drawMask & 0x4000) != 0;  // 0x5A6200
                item.lightMask = inst.lightMask;
                item.castsShadow = (inst.drawMask & 0x400000) != 0;
                item.stencil = gbufferStencilOf(inst.drawMask);
                item.bvRadius = bv->second;
                item.lodGroup = lodGroup;
                item.lodLevel = lodLevel;
                item.sectors = sectors;
                item.boxVolume = !mesh->render.volume.sphere;
                if (item.boxVolume) volumeWorldBox(inst.transform, mesh->render.volume, item.boundsMin, item.boundsMax);
                item.viewDistance = viewDistance;
                item.farCullFactor = inst.farCullFactor;
                if (!(mta && mta->doubleSided())) item.cull = maskCull;

                // Spot shadow maps (pass 2, 0x5A6580), for instances whose .vii casts
                // (0x400000, the collector 0x4A9850): a part in its mesh's depth batch is drawn
                // once, material-less (no alpha test), culled by the draw mask alone (the double-
                // sided flag is forced off); any other part only through a layer whose pass
                // mask has 2, which the .mta's +0x18 bit 2 adds (0x499AA0). BasicRabbids,
                // SplashRabbids and BasicOpaque have no pass 2 of their own; CrackDirt excludes it.
                if (item.castsShadow) {
                    if (gm.parts[p].depthBatch) {
                        item.spotShadow = 1;
                        if (!batchQueued) {
                            DrawItem b = item;
                            b.cull = maskCull;
                            shadowSolid.push_back(b);
                            batchQueued = true;
                        }
                    } else if (mta && mta->castsSpotShadow() && !mat->smog && !mat->decal && !mat->sky) {
                        // The flag gives every layer the pass, forward ones included (0x499AA0);
                        // 0x5A8A00 picks the shader: a G-buffer SplashRabbids layer with alpha test
                        // or noise (pass mask 0x10000000, 0x5034B0) its own tech_ZOnly with
                        // SHADOW_MAP, any other layer shadowMap.fx tech_ShadowMapDB, with USE_MASK
                        // when the layer has a shadow mask (alpha test and a diffuse)
                        item.spotShadow = 2;
                        const LyN::K3D::SplashParams* sp = mat->sfx ? &mat->sfx->p : nullptr;
                        const bool noise = sp && (sp->noiseIntensity[0] != 0 || sp->noiseIntensity[1] != 0 ||
                                                  sp->noiseIntensity[2] != 0);

                        if (sp && sp->blendMode == 0 && ((sp->flags & LyN::K3D::SplashFlags::kAlphaTest) || noise)) {
                            shadowSfx.push_back({item, 0});
                        } else if (sp && mat->shadowMask) {
                            shadowSfx.push_back({item, 1});
                        } else {
                            (mat->shadowMask ? shadowMasked : shadowSolid).push_back(item);
                        }
                    }
                }

                if (mat->smog) {
                    smogItems.push_back(item);
                    continue;
                }

                if (mat->sfx) {  // SplashRabbids: tech_GBuffer for blend mode 0, else forward
                    (mat->sfx->p.blendMode == 0 ? sfxOpaque : blend).push_back(item);
                    continue;
                }

                if (mat->decal) {
                    decals.push_back(item);
                    continue;
                }

                if (mat->sky) {
                    skies.push_back(item);
                    continue;
                }

                switch (mat->alpha) {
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
            for (const GpuMaterial* mat : refractionLayers(mtaKey, assets)) {
                DrawItem item{&gm, &gm.parts[p], mat, white, du, center, radius, inst.objectKey, mtaKey, 0};
                item.precompGroup = inst.precompGroup;
                item.viiKey = inst.viiKey;
                item.mirrorAxes = u8(inst.instanceFlags & 7u);
                item.hidden = inst.hiddenAtLoad;
                item.viewports = inst.viewportVisibility;
                item.meshKey = meshKey;
                item.instanceMeshKey = inst.meshKey;
                item.dynamicSh = !inst.lightmapKey && inst.dynamicState >= 3;
                item.zList = inst.zList;
                item.item = itemId;
                item.depthTest = (inst.drawMask & 0x4000) != 0;
                item.lodGroup = lodGroup;
                item.lodLevel = lodLevel;
                item.bvRadius = bv->second;
                item.sectors = sectors;
                item.boxVolume = !mesh->render.volume.sphere;
                if (item.boxVolume) volumeWorldBox(inst.transform, mesh->render.volume, item.boundsMin, item.boundsMax);
                item.viewDistance = viewDistance;
                item.farCullFactor = inst.farCullFactor;
                if (!(mta && mta->doubleSided())) item.cull = maskCull;
                refractionItems.push_back(item);
            }

            // The part's layers of the two post-chain lists, which draw into their own buffers: K3D_material_LDRBloom
            // (pass bit 0x100000: the bloom's batch buffer) and K3D_material_PostProcessMask (0x80000: the mask texture)
            auto postListItem = [&](const GpuMaterial* mat, int layer) {
                DrawItem item{&gm, &gm.parts[p], mat, white, du, center, radius, inst.objectKey, mtaKey, layer};
                item.precompGroup = inst.precompGroup;
                item.viiKey = inst.viiKey;
                item.mirrorAxes = u8(inst.instanceFlags & 7u);
                item.hidden = inst.hiddenAtLoad;
                item.viewports = inst.viewportVisibility;
                item.meshKey = meshKey;
                item.instanceMeshKey = inst.meshKey;
                item.zList = inst.zList;
                item.item = itemId;
                item.depthTest = (inst.drawMask & 0x4000) != 0;
                item.lodGroup = lodGroup;
                item.lodLevel = lodLevel;
                item.bvRadius = bv->second;
                item.sectors = sectors;
                item.boxVolume = !mesh->render.volume.sphere;
                if (item.boxVolume) volumeWorldBox(inst.transform, mesh->render.volume, item.boundsMin, item.boundsMax);
                item.viewDistance = viewDistance;
                item.farCullFactor = inst.farCullFactor;
                if (!(mta && mta->doubleSided())) item.cull = maskCull;

                return item;
            };

            for (const GpuMaterial* mat : ldrBloomLayers(mtaKey, assets)) ldrBloomItems.push_back(postListItem(mat, 0));
            for (int layer : postProcessMaskLayers(mtaKey, assets))
                postProcessMaskItems.push_back(postListItem(gpuMaterial(mtaKey, layer, assets), layer));

            // The part's K3D_material_CastShadowOnly layers: the spot shadow maps only (the layer's pass mask is 2,
            // or 3 with flags 1: 0x4FB2E0; nothing in the colour passes), when the instance casts (0x400000, the
            // collector 0x4A9850), through the shadow pass's own shader (0x5A8A00), solid or masked by the texture
            // when the flags are 1 (resources.mm). The layer's two draws (0x4FAFA0: the pass mask & ~0x20 and
            // & ~0x48, both 2) draw the same depth twice: once here
            if (inst.drawMask & 0x400000) {
                for (int layer : castShadowOnlyLayers(mtaKey, assets)) {
                    const GpuMaterial* mat = gpuMaterial(mtaKey, layer, assets);
                    DrawItem item{&gm,    &gm.parts[p], mat,    lightmap ? lightmap : white,
                                  du,     center,       radius, inst.objectKey,
                                  mtaKey, layer};

                    std::copy(lms.rnm, lms.rnm + 2, item.lightmapRnm);
                    item.viiKey = inst.viiKey;
                    item.mirrorAxes = u8(inst.instanceFlags & 7u);
                    item.hidden = inst.hiddenAtLoad;
                    item.viewports = inst.viewportVisibility;
                    item.meshKey = meshKey;
                    item.instanceMeshKey = inst.meshKey;
                    item.item = itemId;
                    item.castsShadow = true;
                    item.bvRadius = bv->second;
                    item.lodGroup = lodGroup;
                    item.lodLevel = lodLevel;
                    item.sectors = sectors;
                    item.boxVolume = !mesh->render.volume.sphere;

                    if (item.boxVolume)
                        volumeWorldBox(inst.transform, mesh->render.volume, item.boundsMin, item.boundsMax);
                    item.viewDistance = viewDistance;
                    item.farCullFactor = inst.farCullFactor;
                    if (!(mta && mta->doubleSided())) item.cull = maskCull;
                    item.spotShadow = 2;
                    (mat->shadowMask ? shadowMasked : shadowSolid).push_back(item);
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
void Renderer::Impl::placeItem(DrawItem& d, const Gear::Mat4& objectMatrix) {
    const Gear::Mat4 m = LyN::K3D::visualTransform(objectMatrix, d.mirrorAxes);
    copyMatrix(m, d.uniforms.model);
    if (!assets) return;
    if (auto mesh = d.meshKey ? assets->mesh(d.meshKey) : nullptr) {
        const Gear::Vec3 lo = mesh->render.boundsMin, hi = mesh->render.boundsMax;
        d.center = m.transformPoint((lo + hi) * 0.5f);
        f32 radius = 0;
        for (int c = 0; c < 8; c++) {
            const Gear::Vec3 corner{(c & 1) ? hi.x : lo.x, (c & 2) ? hi.y : lo.y, (c & 4) ? hi.z : lo.z};
            radius = std::max(radius, Gear::length(m.transformPoint(corner) - d.center));
        }

        d.radius = radius;
        if (d.boxVolume) volumeWorldBox(m, mesh->render.volume, d.boundsMin, d.boundsMax);

        // the view distance follows the matrix's scale (0x4D1D70 on the object's update flag 0x10)
        if (auto first = d.instanceMeshKey ? assets->mesh(d.instanceMeshKey) : nullptr)
            d.viewDistance = LyN::K3D::cullDistance(&first->render.volume, m, d.farCullFactor);
        if (d.lodGroup >= 0 && d.lodLevel == 0 && size_t(d.lodGroup) < lodGroups.size()) {
            LodGroup& g = lodGroups[size_t(d.lodGroup)];
            g.center = m.transformPoint((lo + hi) * 0.5f);
            g.halfDiagonal = Gear::length(m.transformPoint(hi - lo) - m.transformPoint({0, 0, 0})) * 0.5f;
        }
    }

    if (d.dynamicSh) {
        // 0x529FF0 -> 0x4D04E0 leaves USE_SH set and preserves PS_SHData on a miss.
        d.uniforms.params[0] = 1;
        if (auto mesh = d.instanceMeshKey ? assets->mesh(d.instanceMeshKey) : nullptr) {
            const Gear::Vec3 c = m.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);
            LyN::K3D::sampleProbeClouds(probeClouds, c, d.uniforms.sh, &d.precompGroup);
        }
    }
}

// 0x529FF0: the render instance's +0xC0, the view's settings' factor of its group (0x480D30: the
// current view's settings, +0xB0 + group x 4)
f32 Renderer::Impl::precompFactor(const DrawItem& d) const {
    // [I] A group past 3 would read the settings' next fields (+0xC0 on); none of the game's is (T170)
    return d.precompGroup < 4 ? precompFactors[d.precompGroup] : 1.0f;
}

// 0x5AF630: the SH's four vectors (with the instance's flag 4), else the lightmap's scale and
// offset but their w (flag 2), times the factor; a draw has one or the other
void Renderer::Impl::scalePrecomp(DrawUniforms& u, f32 factor) {
    if (factor == 1.0f) return;
    for (f32& c : u.sh) c *= factor;
    for (int i = 0; i < 3; i++) u.lmScale[i] *= factor, u.lmOffset[i] *= factor;
}

void Renderer::Impl::setObjectPlacements(const std::vector<LyN::K3D::ObjectPlacement>& placements) {
    sectorLists.resize(sceneSectorLists);  // (the visual items' lists come after, collectVisualItems)
    for (const LyN::K3D::ObjectPlacement& p : placements) {
        if (objectSectors.count(p.objectKey)) {
            objectSectors[p.objectKey] = p.sectors;
            if (particleWorld)
                for (const LyN::Particles::ParticleSystem& sys : particleWorld->systems())
                    if (sys.objectKey == p.objectKey)
                        for (const LyN::Particles::Emitter& e : sys.emitters)
                            if (auto gpu = emitterGpu.find(&e); gpu != emitterGpu.end())
                                gpu->second.sectors = p.sectors;
        }

        auto [it, fresh] = placedObjects.try_emplace(p.objectKey);
        PlacedObject& po = it->second;

        // 0x63F550 takes a level object's lights out of the visibility manager when
        // OBJ_ControlRenderSet clears its render bit. The event's SCR render commands
        // use this for the Safe House generator and other cinematic light changes.
        // Its light modifiers' multipliers (MDF_Setf 1) reach the render side's lights, and the
        // view's collection takes a light only while it's bright enough (0x506EB0)
        // Its render-parameter modifier's precomputed-light factors, as events set them (MDF_Setf
        // 0x6E..0x71, rdp::Modifier): its volume's settings
        if (p.precompGroups)
            for (SettingsSource& src : sources)
                if (src.volume && src.objectKey == p.objectKey)
                    std::copy(p.precompGroups->begin(), p.precompGroups->end(), src.settings.precompGroups);
        if (auto lit = placedStaticLights.find(p.objectKey); lit != placedStaticLights.end())
            for (size_t index : lit->second) {
                if (index >= sceneLightMasks.size()) continue;
                bool bright = true;
                if (index < lightSources.size())
                    for (const auto& [lig, multiplier] : p.lightMultipliers)
                        if (lig == lightSources[index].ligKey) {
                            staticLightMultiplierSet(index, multiplier);
                            const Gear::Vec3 c = lightSources[index].rgb;
                            bright =
                                (0.299f * c.x + 0.587f * c.y + 0.114f * c.z) * std::fabs(multiplier) >= 1.0f / 255.0f;

                            break;
                        }
                const u32 mask = p.lightsVisible && bright ? sceneLightMasks[index] : 0;
                if (mask && !lightRenderMask[index]) {  // its shadow map draws again
                    lightSwitchedOn(index);
                    LOG_INFO("renderer: light %s is collected at %.2f %.2f %.2f (multiplier %.3f, far %.2f m)",
                             library ? library->nameOf(p.objectKey).c_str() : "?", p.transform.m[12], p.transform.m[13],
                             p.transform.m[14], lightSources[index].multiplier,
                             index < lightRadius.size() ? lightRadius[index] : 0.0f);
                }

                lightRenderMask[index] = mask;
            }

        // Its lens flares: registered while the object's lens flare modifier's render instance is
        // (0x76D550 -> 0x63F550: the modifier renders and the object draws its visuals, so the
        // events' OBJ_ControlRenderSet takes them out with their lights), at its intensity (MDF_Setf 1)
        if (auto it = placedFlares.find(p.objectKey); it != placedFlares.end() && !p.lensFlares.empty())
            for (size_t index : it->second) {
                if (index >= flares.size()) continue;
                GpuLensFlare& g = flares[index];
                placeLensFlare(g, p.transform);
                flareSectors[index] = p.sectors;
                for (const LyN::K3D::ObjectPlacement::LensFlareState& s : p.lensFlares)
                    if (s.lnsKey == g.lnsKey) {
                        g.registered = s.registered;
                        g.intensity = s.intensity;
                        break;
                    }
            }

        // A scene sun the same way: shown with its object's lights, at its modifier's multiplier
        // (sun.mm collects it every frame)
        for (SunCandidate& s : sceneSuns) {
            if (s.placed.objectKey != p.objectKey) continue;
            s.visible = p.lightsVisible;
            for (const auto& [lig, multiplier] : p.lightMultipliers)
                if (lig == s.placed.ligKey) s.multiplier = multiplier;
        }

        if (fresh) {
            // Its scene draws, in every list (the casters' copies included), and what they hold now
            auto collect = [&](std::vector<DrawItem>& list) {
                for (DrawItem& d : list)
                    if (d.objectKey == p.objectKey) po.items.push_back(&d);
            };

            for (auto* list : {&opaque, &mask, &decals, &blend, &skies, &sfxOpaque, &refractionItems, &ldrBloomItems,
                               &postProcessMaskItems, &shadowSolid, &shadowMasked, &smogItems})
                collect(*list);
            for (SfxCaster& c : shadowSfx)
                if (c.item.objectKey == p.objectKey) po.items.push_back(&c.item);
            if (!po.items.empty()) {
                std::copy(std::begin(po.items[0]->uniforms.model), std::end(po.items[0]->uniforms.model),
                          po.transform.m);
                po.sectors = sectorLists[po.items[0]->sectors];
                po.hidden = {~0u};  // (the first placement sets every draw's: those not rendered from load are hidden)
            }
        }

        // 0x63F550 updates a child light's registered item after its hierarchy
        // matrix changes. The scene's light is static in this host renderer, so
        // move that item's omni position and sector with the child's placement.
        if (auto it = placedOmniLights.find(p.objectKey); it != placedOmniLights.end()) {
            for (size_t index : it->second) {
                if (index >= lights.size()) continue;
                GpuLight& light = lights[index];
                const Gear::Vec3 pos{p.transform.m[12], p.transform.m[13], p.transform.m[14]};
                if (light.position[0] != pos.x || light.position[1] != pos.y || light.position[2] != pos.z) {
                    light.position[0] = pos.x;
                    light.position[1] = pos.y;
                    light.position[2] = pos.z;
                    lightBounds[index].min = lightBounds[index].max = pos;
                    lightBounds[index].radius = lightRadius[index];
                }

                lightSectors[index] = p.sectors;
            }
        }

        if (po.items.empty()) continue;

        // Its matrix: every draw moved, and the spot shadow maps redrawn when one casts (the game
        // redraws them every frame; the engine when its casters change, shadows.mm)
        if (std::memcmp(po.transform.m, p.transform.m, sizeof(po.transform.m)) != 0) {
            po.transform = p.transform;
            for (DrawItem* d : po.items) {
                placeItem(*d, p.transform);
                d->placedAt = ++placementSeq;
            }
        }

        // Its sectors (placed by its volume, as the scene placed it): its draws in an entry of
        // their own
        const bool sameSectors = po.sectors.count == p.sectors.count &&
                                 std::equal(po.sectors.sector, po.sectors.sector + po.sectors.count, p.sectors.sector);
        if (!sameSectors) {
            po.sectors = p.sectors;
            if (!po.sectorList) {
                sectorLists.push_back(p.sectors);
                po.sectorList = u32(sectorLists.size() - 1);
                sceneSectorLists = sectorLists.size();
            }

            sectorLists[po.sectorList] = p.sectors;
            for (DrawItem* d : po.items) d->sectors = po.sectorList;
        }

        // Its visuals' viewport bits
        if (po.viewports != p.viewports) {
            po.viewports = p.viewports;
            for (DrawItem* d : po.items)
                for (const auto& [vii, bits] : po.viewports)
                    if (d->viiKey == vii) d->viewports = bits;
        }

        // Its visuals that don't render
        if (po.hidden != p.hiddenVisuals) {
            po.hidden = p.hiddenVisuals;
            size_t shown = 0;
            for (DrawItem* d : po.items) {
                d->hidden = std::find(po.hidden.begin(), po.hidden.end(), d->viiKey) != po.hidden.end();
                shown += !d->hidden;
            }

            // ZD_LOG_HIDDEN=<text>: the objects whose name has the text, as their hidden visuals change (a script or an
            // event shows them: tools/check_nursery_plaster.py)
            static const char* logHidden = Gear::switchGet("ZD_LOG_HIDDEN");
            if (logHidden && library && library->nameOf(p.objectKey).find(logHidden) != std::string::npos)
                LOG_INFO("hidden visuals: %s shows %zu of its %zu scene draws", library->nameOf(p.objectKey).c_str(),
                         shown, po.items.size());
        }
    }
}

void Renderer::Impl::setPassViewProj(const Gear::Mat4& proj, const Gear::Mat4& view) {
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++) {
            f64 sum = 0;
            for (int k = 0; k < 4; k++) sum += f64(proj.at(r, k)) * f64(view.at(k, c));
            passViewProj[c * 4 + r] = sum;
        }
}

// m_matWorldViewProj for a model matrix (column-major, like core::Mat4 and MSL's float4x4)
void Renderer::Impl::worldViewProj(const f32 model[16], f32 out[16]) const {
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++) {
            f64 sum = 0;
            for (int k = 0; k < 4; k++) sum += passViewProj[k * 4 + r] * f64(model[c * 4 + k]);
            out[c * 4 + r] = f32(sum);
        }
}

// The inverse of the view's projection x view, from the same double matrix as the draws, so
// positions rebuilt from the depth buffer (the deferred lights) agree with it.
void Renderer::Impl::passInverseViewProj(f32 out[16]) const {
    f64 a[4][8];
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 8; c++) a[r][c] = c < 4 ? passViewProj[c * 4 + r] : (c - 4 == r ? 1.0 : 0.0);
    for (int c = 0; c < 4; c++) {  // Gauss-Jordan with partial pivoting
        int pivot = c;
        for (int r = c + 1; r < 4; r++)
            if (std::fabs(a[r][c]) > std::fabs(a[pivot][c])) pivot = r;
        std::swap(a[c], a[pivot]);
        const f64 inv = a[c][c] != 0 ? 1.0 / a[c][c] : 0.0;
        for (int k = 0; k < 8; k++) a[c][k] *= inv;
        for (int r = 0; r < 4; r++) {
            if (r == c) continue;
            const f64 f = a[r][c];
            for (int k = 0; k < 8; k++) a[r][k] -= f * a[c][k];
        }
    }

    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) out[c * 4 + r] = f32(a[r][c + 4]);
}

// 0x47D820 with the view's flag 8: the far distance the item's volume is tested against is the smaller of the
// view's (DAT_00D93CA4: depthCull.distance) and the item's own view distance (+0x64) times the view's scale
// (+0x2F0); the volume is out when its nearest point lies beyond it along the view axis from the near plane.
// [I] The volume is the draw's world box (the AABB around the oriented box for a box volume, whose reach
// along the axis is a little more than the oriented box's), else the bounding sphere.
bool Renderer::Impl::itemBeyondView(const DrawItem& d) const {
    if (itemViewScale <= 0 || depthCull.distance <= 0) return false;
    f32 far = depthCull.distance;
    const f32 own = d.viewDistance * itemViewScale;
    if (own - far < 0.0f) far = own;
    Gear::Vec3 center = d.center;
    f32 reach = d.radius;
    if (d.boxVolume) {
        const Gear::Vec3 h = (d.boundsMax - d.boundsMin) * 0.5f;
        center = (d.boundsMax + d.boundsMin) * 0.5f;
        reach =
            std::fabs(depthCull.axis.x) * h.x + std::fabs(depthCull.axis.y) * h.y + std::fabs(depthCull.axis.z) * h.z;
    }

    const f32 depth = Gear::dot(center - depthCull.origin, depthCull.axis) - clipNear;
    return depth - reach > far;
}

// Whether a draw can reach the view. Only BasicRabbids and CrackDirt draws are culled: a
// SplashRabbids vertex shader can move vertices off the mesh (noise, sprites). In an
// environment light's capture, draws beyond its distance aren't drawn either (depthCull).
bool Renderer::Impl::visible(const Frustum& frustum, const DrawItem& d) const {
    if (!lodShown(d)) return false;
    if (!viewShown(d)) return false;  // the view's masks (0x47D820)
    if (!sectorVisible(d)) return false;  // every item, SplashRabbids included, goes through its sectors
    if (depthCull.distance > 0 &&
        Gear::dot(d.center - depthCull.origin, depthCull.axis) - d.radius > depthCull.distance)
        return false;
    if (itemBeyondView(d)) return false;  // its own view distance (0x47D820)
    if (!debug.frustumCulling || d.material->sfx) return true;

    return frustum.overlaps(d.center, d.radius * 1.001f + 0.01f);
}

}  // namespace Host::Render
