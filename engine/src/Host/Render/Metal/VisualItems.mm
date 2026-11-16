// The run-time objects' visual items (k3d::VisualItem, Renderer::setVisualItems): the first-person
// body's parts. Their draws are made every frame from the items as the last frame left them, like
// the scene's instances (scene.mm, addInstance) but with the skinned mesh and its palette when a
// skeleton bound it (docs/formats/visual.md, Skinned meshes), and with the depth range of draw mask
// 0x100. The G-buffer pass draws them after the scene's opaque and alpha-tested draws, the spot
// shadow maps after the scene's casters. A part whose .mat entry has a material animation instance
// (K3D/MaterialAnimation/material_anim.h) draws the instance's active layers instead of its material's.
// Every layer draws in the pass its class and settings pick, as the scene's do (the draw loop is the
// same for every render instance, 0x5A6EA0): SplashRabbids of blend mode 0 in the G-buffer after the
// scene's (tech_GBuffer); the other SplashRabbids and the forward BasicRabbids (a transparency, +0x58:
// the zombies' eyes' wet layer, the explosive's and the nurses' hair, the armoured helmets' visors)
// in the forward pass, sorted with the scene's; the CrackDirt decals (the hair bands and beards) in
// the G-buffer after the scene's decals; each skinned when a skeleton bound it (FW_vs_Main_Skinning,
// GM_vs_Main_Skinning: the PC cache has tech_Forward's and tech_CrackDirt_GM's USE_GEOM1 vertex
// shaders); its Projector layers with projections in the forward pass too (projector_material.mm).
// What isn't the game's yet: docs/deviations.md T21.
#include "Render/Metal/renderer_impl.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdlib>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Render {

namespace {

// 0x4EAAA0: a part's .mat entry, clamped to the .mat's last, and the first instance registered for it
const LyN::K3D::MatAnimDraw* matAnimOf(const LyN::K3D::VisualItem& it, u32 materialId, size_t entries) {
    if (it.matAnims.empty() || entries == 0) return nullptr;
    const u32 sub = std::min<u32>(materialId, u32(entries - 1));
    for (const LyN::K3D::MatAnimDraw& d : it.matAnims)
        if (d.sub == sub) return &d;

    return nullptr;
}

}  // namespace

const GpuMesh* Renderer::Impl::uploadSkinnedMesh(u32 key, const LyN::K3D::RenderMesh& rm) {
    auto [it, inserted] = skinnedMeshes.try_emplace(key);
    GpuMesh& gm = it->second;
    if (inserted) {
        gm.vertices = [device newBufferWithBytes:rm.vertices.data()
                                          length:rm.vertices.size() * sizeof(LyN::K3D::Vertex)
                                         options:MTLResourceStorageModeShared];
        gm.indices = [device newBufferWithBytes:rm.indices.data()
                                         length:rm.indices.size() * sizeof(u32)
                                        options:MTLResourceStorageModeShared];
        gm.blend = [device newBufferWithBytes:rm.blend.data()
                                       length:rm.blend.size() * sizeof(LyN::K3D::BlendVertex)
                                      options:MTLResourceStorageModeShared];
        gm.parts = rm.parts;
    }

    return &gm;
}

// The frame's draws of the visual items. cameraDepthFactor: the camera's +0x120 (the settings'
// camera block +0xDC, 0x4A0C50), for the depth range of the items whose .vii has none.
void Renderer::Impl::collectVisualItems(f32 cameraDepthFactor) {
    const bool profileVisuals = Gear::switchGet("ZD_CPU_PROFILE") != nullptr;
    auto logSlow = [&](const char* stage, u32 key, const std::chrono::steady_clock::time_point& start) {
        if (!profileVisuals) return;
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        if (ms >= 2.0) LOG_INFO("ZD_CPU_PROFILE visual %s %08X: %.1f ms", stage, key, ms);
    };

    itemOpaque.clear();
    itemMask.clear();
    itemBlend.clear();
    itemSfxOpaque.clear();
    itemDecals.clear();
    itemShadowSolid.clear();
    itemShadowMasked.clear();
    itemPostProcessMask.clear();
    sectorLists.resize(sceneSectorLists);
    itemDepthRange = false;
    if (!assets) return;
    static std::unordered_map<u64, bool> logged;  // what isn't drawn yet, once per material layer
    for (const LyN::K3D::VisualItem& it : visualItems) {
        const LyN::K3D::VisualInstance& vi = *it.vi;
        const auto meshStart =
            profileVisuals ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        auto mesh = vi.visualKey ? assets->mesh(vi.visualKey) : nullptr;

        logSlow("mesh", vi.visualKey, meshStart);
        if (!mesh) continue;

        // Helper geometry (no material list at all) isn't drawn, as the scene's (K3D/Scene.cpp).
        // [I] A .lod's other levels aren't picked: the first is drawn (every first-person part's
        // set has one level).
        if (!mesh->materialListKey && !vi.materialListKey) continue;
        const bool skinned = it.skinned && !mesh->skinned.vertices.empty();
        const LyN::K3D::RenderMesh& rm = skinned ? mesh->skinned : mesh->render;
        if (rm.vertices.empty()) continue;
        const auto uploadStart =
            profileVisuals ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        const GpuMesh* gm = skinned ? uploadSkinnedMesh(vi.visualKey, rm) : &uploadMesh(vi.visualKey, *mesh);

        logSlow("upload", vi.visualKey, uploadStart);

        // The render instance's matrix: the binding's (the skeleton's object's) for a skinned draw
        // (0x529FF0 -> the Skin modifier's vt+0x34, 0x51A490), else the item's (0x4D3E70)
        const Gear::Mat4 visual = LyN::K3D::visualTransform(it.transform, vi.instanceFlags);
        const Gear::Mat4& model = skinned ? it.skinTransform : visual;
        DrawUniforms du{};

        copyMatrix(model, du.model);
        du.features2[0] = rm.hasColor ? 1 : 0;  // USE_RLI1
        for (int c = 0; c < 4; ++c) du.instanceColor[c] = f32((it.instanceColor >> (8 * c)) & 0xFF) / 255.0f;
        std::copy(it.extra, it.extra + 3, du.extraParam);

        // The culling volume: the visual instance's (+0x60, which the visual modifier's vt+0x4C
        // returns, 0x7DDE10) through the item's own matrix (vi +0x20), not the skinned draw's. A
        // sector's items are kept when that box is inside the volume the sector was seen through
        // (0x47D820 -> 0xB70D30: the box through the item's matrix; formats/world.md, Per view),
        // tested here as the sphere around it, as for the scene's instances. The instance's volume
        // is the .geo's stored one (the visual's +0x10), or, for a skinned visual of an object a
        // table links on a bone (the outfits' parts, the zombies' heads), that box moved into the
        // bone's space (0x63EDD0, K3D/Visual/visual_modifier.h): the object sits at the bone, and the
        // stored box, in the skeleton's object's space, would land a bone's height too high (the
        // head linked to Neck: its box 1.5 m above the head, out of the view at close range). A
        // skinned mesh's stored box covers its animated poses (the arms 01: z 0.51 to 2.06 m, y
        // -0.60 to 0.70, where their bind pose spans z 1.16 to 1.53, y -0.14 to 0.12): culled by
        // the bind pose's bounds, the arms vanished in the vault while the animation held them in
        // front of the camera.
        const Gear::Mat4& cullMatrix = visual;
        const LyN::K3D::RenderMesh::Volume& vol = it.volume;

        // ([I] A mesh without a stored volume, none of the first-person parts, takes its vertices'
        // bounds.)
        const bool stored =
            vol.sphere ? vol.radius > 0.0f : (vol.half.x > 0.0f || vol.half.y > 0.0f || vol.half.z > 0.0f);
        const Gear::Vec3 r3{vol.radius, vol.radius, vol.radius};
        const Gear::Vec3 lo = !stored ? rm.boundsMin : vol.sphere ? vol.center - r3 : vol.center - vol.half;
        const Gear::Vec3 hi = !stored ? rm.boundsMax : vol.sphere ? vol.center + r3 : vol.center + vol.half;
        const Gear::Vec3 center = cullMatrix.transformPoint((lo + hi) * 0.5f);

        // The item's view distance (+0x64, 0x4D1D70): its volume's radius and its matrix's scale
        // ([I] a mesh without a stored volume takes the box around its vertices)
        LyN::K3D::RenderMesh::Volume boundsVolume;
        boundsVolume.center = (lo + hi) * 0.5f;
        boundsVolume.half = (hi - lo) * 0.5f;
        const f32 viewDistance = LyN::K3D::cullDistance(stored ? &vol : &boundsVolume, cullMatrix, vi.farCullFactor);
        f32 radius = 0;
        for (int c = 0; c < 8; c++) {
            const Gear::Vec3 corner{(c & 1) ? hi.x : lo.x, (c & 2) ? hi.y : lo.y, (c & 4) ? hi.z : lo.z};
            radius = std::max(radius, Gear::length(cullMatrix.transformPoint(corner) - center));
        }

        // 0x5297C0, the render instance made: a visual instance that isn't dynamic (+0x70 < 3) with
        // a lightmap (+0xC0, from its world's .lml) is lightmapped (0x5AE120's lightmap type and
        // flag, then 0x529FF0's +0x58 bit 2), whether a skeleton bound it or not (the skin's vt+0x40
        // and vt+0x34 don't touch it): the hung zombie's rope (GPE_cable_pendu_LM, state 0); a
        // dynamic one never is, and takes SH below (the strip curtain 4, the carcasses 3: neither
        // has a lightmap)
        LightmapSet lms;
        u8 precompGroup = 0;  // 0x529FF0: the .vii's +0x10D lightmapped, the SH block's +0x40 else
        if (it.dynamicState < 3)
            if (auto f = viiLightmaps.find(it.viiKey); f != viiLightmaps.end()) {
                lms = lightmapSet(f->second, *assets, du);
                if (lms.lightmap) precompGroup = vi.lightmapGroup;
            }
        const id<MTLTexture> lightmap = lms.lightmap;

        // 0x529FF0 -> 0x4D04E0: a dynamic, unlightmapped instance has USE_SH on either a hit
        // or a miss. 0x5AE200 zeros the block at creation; 0x4D0570 changes it only on a hit.
        // Its +0x44 frame stamp and +0xC flag 0x80000 skip a second successful lookup in the
        // same frame. [I] T21: this renderer's one collection per visual per frame stands in for
        // the exe's visibility-manager update timing. Copies of the same .obj don't share SH.
        if (it.dynamicState >= 3) {
            du.params[0] = 1;
            const Gear::Vec3 p = skinned ? it.skinPosition : center;
            if (it.shData) {
                if (!it.shData->hasHit || it.shData->frameStamp != shFrameStamp) {
                    if (LyN::K3D::sampleProbeClouds(probeClouds, p, it.shData->coefficients, &it.shData->group)) {
                        it.shData->hasHit = true;
                        it.shData->frameStamp = shFrameStamp;
                    }
                }

                std::copy(it.shData->coefficients, it.shData->coefficients + 16, du.sh);
                precompGroup = it.shData->group;
            } else {
                LyN::K3D::sampleProbeClouds(probeClouds, p, du.sh, &precompGroup);
            }
        }

        // The depth range (draw mask 0x100, 0x4D3E70 / 0x497E30): +0xBC = 1 - min(0.05 x f, 0.999),
        // f the .vii's +0xAC, or the camera's +0x120 when that's 0; the draw sets it as the
        // viewport's MaxZ (0x5A5B80 / 0x5A5EC0 / 0x5A6200 -> 0x5A24D0, SetViewport)
        f32 maxZ = 1;
        if (it.drawMask & 0x100) {
            const f32 f = vi.depthFactor != 0.0f ? vi.depthFactor : cameraDepthFactor;
            const f32 t = f * 0.05f;
            const f32 cut = t - 0.999f < 0.0f ? t : 0.999f;

            maxZ = 1.0f - cut;
            du.params[3] = cut;  // the G-buffer's normal w (rabbids/basic.metal)
        }

        id<MTLBuffer> palette = nil;
        u32 paletteBytes = 0;
        if (skinned) {
            // A recycled buffer for this frame (frame_buffers.h); an empty palette is 16 zeroed bytes
            const size_t bytes = std::max<size_t>(it.palette.size() * sizeof(f32), 16);
            paletteBytes = u32(bytes);
            if (it.palette.size() * sizeof(f32) >= bytes) {
                palette = frameBuffers.take(device, shFrameStamp, it.palette.data(), bytes);
            } else {
                f32 padded[4] = {};  // (fewer than four floats: padded with zeros to the 16 bytes)
                std::copy(it.palette.begin(), it.palette.end(), padded);
                palette = frameBuffers.take(device, shFrameStamp, padded, bytes);
            }
        }

        const u32 sectors = sectorListIndex(it.sectors);
        const u8 maskCull = (it.drawMask & 0x4) ? ((std::popcount(vi.instanceFlags & 7u) & 1) ? 2 : 1) : 0;
        const bool castsShadow = (it.drawMask & 0x400000) != 0;
        const u32 itemId = ++itemCounter;  // this visual's render item

        // The parts' materials: the .vii's own list, else the mesh's (scene.cpp)
        const u32 listKey = vi.materialListKey ? vi.materialListKey : mesh->materialListKey;
        auto list = listKey ? assets->materialList(listKey) : nullptr;
        const bool log = !debug.logItems.empty() && logItem(it.objectKey);

        if (log) {
            // ZD_LOG_ITEMS: the item as collected: its LOD level, volume and culling sphere
            auto lod = assets->lodSet(vi.visualKey);
            int levels = 1;
            if (lod) {
                levels = 0;
                for (u32 l : lod->levels) levels += l != 0;
            }

            LOG_INFO(
                "item %s (%s, draw mask %08X, G-buffer stencil 0x%02X): %s level 0 of %d drawn (%s), %s; volume %s, "
                "centre %.3f %.3f %.3f radius %.3f",
                library->nameOf(it.objectKey).c_str(), library->nameOf(vi.visualKey).c_str(), it.drawMask,
                gbufferStencilOf(it.drawMask), lod ? "LOD set," : "mesh,", levels,
                lod ? "the first level only, T21" : "one level", skinned ? "skinned" : "rigid",
                !stored         ? "the vertices' bounds"
                : it.volumeBone ? Gear::format("in bone %08X's space (0x63EDD0)", it.volumeBone).c_str()
                                : "the visual's own",
                center.x, center.y, center.z, radius);
        }

        for (size_t p = 0; p < gm->parts.size(); p++) {
            const LyN::K3D::MeshPart& part = gm->parts[p];

            // 0x4EAAA0: the part's entry, past the list's end its last (the ghost's one-entry
            // CINE material over the nurse's two-part bodies); 0xFFFF, the default material: [I] not drawn
            const u32 mtaKey = list && !list->empty() && part.materialId != 0xFFFF
                                   ? (*list)[std::min<size_t>(part.materialId, list->size() - 1)]
                                   : 0;

            if (list && !mtaKey) {  // an empty slot: not drawn
                if (log) LOG_INFO("  part %zu: no material, not drawn", p);
                continue;
            }

            auto mta = mtaKey ? assets->material(mtaKey) : nullptr;

            // The layers drawn: the material's (drawnLayers), or its instance's active ones (0x4EAAA0:
            // each its own draw, by the same rules; the source .mta and layer give the renderer's
            // material, the instance its SplashRabbids values)
            struct Drawn {
                u32 mtaKey;
                int layer;
                const LyN::K3D::MatAnimDraw::Layer* anim;
                bool shadowOnly = false;  // a K3D_material_CastShadowOnly layer: the spot shadow maps only
                bool maskList = false;    // a K3D_material_PostProcessMask layer: the post-process mask list only
            };

            std::vector<Drawn> drawn;
            if (const LyN::K3D::MatAnimDraw* anim = list ? matAnimOf(it, part.materialId, list->size()) : nullptr) {
                for (size_t i = 0; i < anim->layers.size(); i++) {
                    const LyN::K3D::MatAnimDraw::Layer& l = anim->layers[i];
                    auto src = l.active ? assets->material(l.mtaKey) : nullptr;
                    if (!src || l.index >= src->layers.size()) continue;
                    const LyN::K3D::MaterialLayer& ml = src->layers[l.index];
                    if (ml.isClass("CastShadowOnly")) {
                        drawn.push_back({l.mtaKey, int(l.index), &l, true});
                        continue;
                    }

                    if (ml.isClass("PostProcessMask")) {  // the mask list while its enable (+0x180) is set (0x4F4280)
                        if (l.maskEnabled) drawn.push_back({l.mtaKey, int(l.index), &l, false, true});
                        continue;
                    }

                    if (neverInSceneColour(ml)) continue;
                    if (!ml.classDecoded && i != 0) continue;
                    if (ml.isClass("Refraction")) continue;

                    // A Projector layer draws only with a projection (its pass mask, 0x4FE890: none
                    // without, unless FORCE_PROJECTION, which the loader clears)
                    if (ml.isClass("Projector") && !l.projector &&
                        !(ml.projector.flags & LyN::K3D::ProjectorFlags::kForce))
                        continue;
                    drawn.push_back({l.mtaKey, int(l.index), &l});
                    if (firstLayerOnly) break;
                }
            } else {
                for (int layer : drawnLayers(mtaKey, *assets)) drawn.push_back({mtaKey, layer, nullptr});
                for (int layer : castShadowOnlyLayers(mtaKey, *assets)) drawn.push_back({mtaKey, layer, nullptr, true});
                for (int layer : postProcessMaskLayers(mtaKey, *assets))
                    drawn.push_back({mtaKey, layer, nullptr, false, true});
            }

            // Each part of the depth batch casts once (its layers share the draw), as the scene's
            // (scene.mm, addInstance): together they are the batch's merged range, which the game
            // draws in one call (0x5A6580)
            bool batchQueued = false;
            for (const Drawn& dl : drawn) {
                const int layer = dl.layer;
                const auto materialStart =
                    profileVisuals ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
                const GpuMaterial* mat = gpuMaterial(dl.mtaKey, layer, *assets);

                logSlow("material", dl.mtaKey, materialStart);
                DrawItem item{gm,           &part,     mat,  lightmap ? lightmap : white, du, center, radius,
                              it.objectKey, dl.mtaKey, layer};
                std::copy(lms.rnm, lms.rnm + 2, item.lightmapRnm);
                item.matAnim = dl.anim;
                item.precompGroup = precompGroup;
                item.zList = vi.zList;
                item.item = itemId;
                item.depthTest = (it.drawMask & 0x4000) != 0;  // 0x5A6200
                item.lightMask = vi.lightMask;
                item.castsShadow = castsShadow;
                item.stencil = gbufferStencilOf(it.drawMask);
                item.sectors = sectors;
                item.viewDistance = viewDistance;
                item.farCullFactor = vi.farCullFactor;

                // The forward light pick tests the render instance's volume (item +0x60) through the item's own
                // matrix, a box's world box when the volume is a box (0x4CF280, vt+0x38): the visual's, or the
                // box moved into a bone's space (0x63EDD0); a sphere volume keeps the sphere path
                item.boxVolume = stored ? !vol.sphere : true;
                if (item.boxVolume)
                    volumeWorldBox(cullMatrix, stored ? vol : boundsVolume, item.boundsMin, item.boundsMax);
                item.palette = palette;
                item.paletteBytes = paletteBytes;
                item.maxZ = maxZ;
                if (!(mta && mta->doubleSided())) item.cull = maskCull;
                if (dl.maskList) {  // pass mask 0x80000 only: the post chain's mask texture (post_process_mask.mm)
                    itemPostProcessMask.push_back(item);
                    continue;
                }

                // pass mask 2 only (0x4FB2E0): the shadow pass's shader, solid or through the texture (flags 1)
                if (dl.shadowOnly) {
                    if (castsShadow) {
                        item.spotShadow = 2;
                        (mat->shadowMask ? itemShadowMasked : itemShadowSolid).push_back(item);
                    }

                    continue;
                }

                // The spot shadow maps (pass 2), as addInstance: the depth batch once, material-less,
                // or a part whose .mta casts (+0x18 bit 2), solid or through its mask
                const char* shadowRoute = "no shadow: the draw mask lacks 0x400000";
                if (castsShadow) {
                    shadowRoute = "no shadow: not in the depth batch, its material lacks the shadow flag";
                    if (part.depthBatch) {
                        shadowRoute = "shadow: in the depth batch (cast with the part's first layer)";
                        if (!batchQueued) {
                            DrawItem b = item;
                            b.cull = maskCull;
                            b.spotShadow = 1;
                            itemShadowSolid.push_back(b);
                            batchQueued = true;
                        }
                    } else if (mta && mta->castsSpotShadow() && mat->projector) {
                        shadowRoute = "no shadow: a Projector layer (it excludes pass 2, 0x54A8B0)";
                    } else if (mta && mta->castsSpotShadow() && !mat->sfx && !mat->smog && !mat->decal && !mat->sky) {
                        item.spotShadow = 2;
                        (mat->shadowMask ? itemShadowMasked : itemShadowSolid).push_back(item);
                        shadowRoute =
                            mat->shadowMask ? "shadow: its material, through its mask" : "shadow: its material, solid";
                    } else if (mta && mta->castsSpotShadow()) {
                        // [I] A SplashRabbids layer whose material casts (the scene's go through
                        // tech_ZOnly or the mask, scene.mm): none of the run-time objects' does
                        shadowRoute = "no shadow: a SplashRabbids, smog, decal or sky layer";
                    }
                }

                const bool projector = mat->projector != nullptr;
                const bool basic = !projector && !mat->sfx && !mat->decal && !mat->sky && !mat->smog;
                const bool gbuffer = basic && mat->alpha != LyN::K3D::AlphaMode::Blend;

                // A forward BasicRabbids layer (a transparency, +0x58: tech_Forward): the transparency
                // list's, as the scene's
                const bool forwardBasic = basic && mat->alpha == LyN::K3D::AlphaMode::Blend;

                // A SplashRabbids layer (an instance's with the instance's values): blend mode 0 in the
                // G-buffer (tech_GBuffer), the others in the forward pass (encodeForward), one that
                // refracts with its copy pass as the scene's (a pickup's shimmer, the weapons' library's
                // Pickable layer). [I] Not a skinned one (the copy and refraction pipelines aren't
                // skinned; no skinned run-time object's material refracts)
                const bool sfxGBuffer = mat->sfx && mat->sfx->p.blendMode == 0;
                const bool forward = mat->sfx && mat->sfx->p.blendMode != 0 && (!mat->sfx->refraction || !palette);

                // A CrackDirt layer: the G-buffer's decals (tech_CrackDirt_GM), after the scene's
                const bool decal = mat->decal;
                if (log)
                    LOG_INFO("  part %zu (%u indices%s) %s layer %d%s: %s; %s", p, part.indexCount,
                             part.depthBatch ? ", depth batch" : "", library->nameOf(dl.mtaKey).c_str(), layer,
                             dl.anim ? " (an instance's)" : "",
                             forward        ? "forward, SplashRabbids"
                             : forwardBasic ? "forward, BasicRabbids"
                             : projector    ? "forward, Projector"
                             : sfxGBuffer   ? "G-buffer, SplashRabbids"
                             : decal        ? "G-buffer, CrackDirt decal"
                             : !gbuffer     ? "not drawn (a refracting SplashRabbids, smog or sky layer, T21)"
                             : mat->alpha == LyN::K3D::AlphaMode::Mask ? "G-buffer, alpha-tested"
                                                                       : "G-buffer, opaque",
                             shadowRoute);

                if (gbuffer) {
                    (mat->alpha == LyN::K3D::AlphaMode::Mask ? itemMask : itemOpaque).push_back(item);
                    itemDepthRange |= maxZ < 1.0f;
                } else if (forward || forwardBasic || projector) {
                    itemBlend.push_back(item);
                } else if (sfxGBuffer) {
                    itemSfxOpaque.push_back(item);
                } else if (decal) {
                    itemDecals.push_back(item);
                } else if (logged.emplace((u64(dl.mtaKey) << 8) | u64(layer), true).second) {
                    // [I] A run-time item's refracting SplashRabbids, smog or sky layer isn't drawn
                    // (no run-time object's material has one)
                    LOG_WARN("renderer: %s, layer %d of %s: a run-time item's %s layer isn't drawn yet",
                             assets->library().nameOf(it.objectKey).c_str(), layer,
                             assets->library().nameOf(dl.mtaKey).c_str(),
                             mat->sfx   ? "refracting SplashRabbids"
                             : mat->sky ? "sky"
                                        : "smog");
                }
            }
        }
    }
}

bool Renderer::Impl::logItem(u32 objectKey) const {
    // ZD_LOG_ITEMS: 1 every item, else those whose object's name contains the text
    return library && (debug.logItems == "1" || library->nameOf(objectKey).find(debug.logItems) != std::string::npos);
}

void Renderer::Impl::logItemDraw(const DrawItem& d, const char* pass, const Frustum& frustum) const {
    // ZD_LOG_ITEMS: a run-time item's draw in the main view: drawn, or culled because none of its
    // sectors is reached, or it's outside the volumes they're seen through, or outside the frustum
    // (a SplashRabbids draw isn't frustum-culled, visible())
    if (debug.logItems.empty() || !logItem(d.objectKey)) return;
    const LyN::K3D::SectorList& sl = sectorLists[d.sectors];
    std::string s;
    for (u8 i = 0; i < sl.count; i++) s += Gear::format("%s%u", i ? "," : "", sl.sector[i]);
    const bool reached = sectorView.sees(sl), accepted = sectorVisible(d);
    const bool inFrustum = d.material->sfx || frustum.overlaps(d.center, d.radius * 1.001f + 0.01f);
    LOG_INFO("item %s part %td %s layer %d (%s): %s; sectors [%s], centre %.3f %.3f %.3f radius %.3f",
             library ? library->nameOf(d.objectKey).c_str() : "?", d.part - d.mesh->parts.data(),
             library ? library->nameOf(d.mtaKey).c_str() : "?", d.layer, pass,
             !reached     ? "culled: no sector reached"
             : !accepted  ? "culled: outside the sectors' volumes"
             : !inFrustum ? "culled: outside the frustum"
                          : "drawn",
             s.c_str(), d.center.x, d.center.y, d.center.z, d.radius);
}

void Renderer::Impl::drawVisualItem(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats,
                                    bool bindTextures, u32 w, u32 h, u32 y0) {
    if (d.maxZ < 1.0f) [enc setViewport:(MTLViewport){0, double(y0), double(w), double(h), 0, double(d.maxZ)}];
    if (d.palette) {
        EncoderState& state = EncoderState::of(enc);
        state.vertexBuffer(d.mesh->blend, 0, kSkinBlendSlot);
        state.vertexBuffer(d.palette, 0, kSkinPaletteSlot);
    }

    drawItem(enc, d, stats, bindTextures);
    if (d.maxZ < 1.0f) [enc setViewport:(MTLViewport){0, double(y0), double(w), double(h), 0, 1}];
}

// The G-buffer's depth for its readers when a drawn item had a depth range (zd/core/gbufferDepth.metal).
void Renderer::Impl::encodeGBufferDepth(id<MTLCommandBuffer> cb) {
    frameBuffers.attach(shFrameStamp, cb);
    if (!zFixRT || zFixRT.width != depthRT.width || zFixRT.height != depthRT.height)
        zFixRT = makeTarget(MTLPixelFormat(kDepthFormat), u32(depthRT.width), u32(depthRT.height));
    MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
    p.depthAttachment.texture = zFixRT;
    p.depthAttachment.loadAction = MTLLoadActionDontCare;
    p.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = beginPass(cb, p, "G-buffer depth");
    EncoderState& state = EncoderState::of(enc);
    state.pipeline(gbufferDepthPass);
    state.depthStencil(depthAlwaysWrite);
    state.fragmentTexture(depthRT, 0);
    state.fragmentTexture(normalRT, 1);
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
    zReadRT = zFixRT;
}

}  // namespace Host::Render
