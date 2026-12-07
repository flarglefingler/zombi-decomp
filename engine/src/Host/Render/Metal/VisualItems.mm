// The run-time objects' visual items (k3d::VisualItem, Renderer::setVisualItems): the first-person
// body's parts. Their draws are made every frame from the items as the last frame left them, like
// the scene's instances (scene.mm, addInstance) but with the skinned mesh and its palette when a
// skeleton bound it (docs/formats/visual.md, Skinned meshes), and with the depth range of draw mask
// 0x100. The G-buffer pass draws them after the scene's opaque and alpha-tested draws, the spot
// shadow maps after the scene's casters. A part whose .mat entry has a material animation instance
// (K3D/MaterialAnimation/MaterialAnimation.h) draws the instance's active layers instead of its material's.
// Every layer draws in the pass its class and settings pick, as the scene's do (the draw loop is the
// same for every render instance, 0x5A6EA0): SplashRabbids of blend mode 0 in the G-buffer after the
// scene's (tech_GBuffer); the other SplashRabbids and the forward BasicRabbids (a transparency, +0x58:
// the zombies' eyes' wet layer, the explosive's and the nurses' hair, the armoured helmets' visors)
// in the forward pass, sorted with the scene's; the CrackDirt decals (the hair bands and beards) in
// the G-buffer after the scene's decals; each skinned when a skeleton bound it (FW_vs_Main_Skinning,
// GM_vs_Main_Skinning: the PC cache has tech_Forward's and tech_CrackDirt_GM's USE_GEOM1 vertex
// shaders); its Projector layers with projections in the forward pass too (Projectors.mm).
// What isn't the game's yet: docs/deviations.md T21.
//   uploadSkinnedMesh      a skinned mesh's buffers, made once per mesh
//   collectVisualItems     the frame's draws of every visual item, sorted into the passes' lists
//   logItem, logItemDraw   the ZD_LOG_ITEMS lines
//   drawVisualItem         one item's draw, with its depth range and its skin palette
//   encodeGBufferDepth     the G-buffer's depth for its readers when an item had a depth range
#include "Render/Metal/RendererImpl.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdlib>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"

namespace Host::Render {

namespace {

// The slowest a stage of the collection may take before ZD_CPU_PROFILE reports it
constexpr double kSlowStageMilliseconds = 2.0;

// A part's .mat entry of 0xFFFF is the default material (0x4EAAA0)
constexpr u16 kDefaultMaterialId = 0xFFFF;

// The draw mask's bits the collection reads (the item's +0x18, VIS_DrawMaskSet)
constexpr u32 kDrawMaskDepthRange = 0x100;      // the depth range, 0x4D3E70 / 0x497E30
constexpr u32 kDrawMaskCullBackFaces = 0x4;     // [I] named by its use: the draw's cull mode comes from it
constexpr u32 kDrawMaskDepthTest = 0x4000;      // 0x5A6200
constexpr u32 kDrawMaskCastsShadow = 0x400000;  // the spot shadow casters

// The instance flags' bits 1, 2 and 4 mirror an axis each (0x5A8540)
constexpr u32 kInstanceMirrorBits = 7;

// A dynamic render instance has vi +0x70 of 3 or more (0x529FF0): it takes SH, never a lightmap
constexpr u8 kFirstDynamicState = 3;

// The depth range (0x4D3E70 / 0x497E30): +0xBC = 1 - min(0.05 x f, 0.999)
constexpr f32 kDepthRangeScale = 0.05f;
constexpr f32 kDepthRangeLimit = 0.999f;

// A skinned draw's palette buffer is at least 16 bytes: an empty palette is 16 zeroed bytes
constexpr size_t kMinPaletteBytes = 16;

// A box has eight corners
constexpr int kBoxCornerCount = 8;

// A colour is four bytes, red in the lowest
constexpr int kColorComponents = 4;
constexpr int kBitsPerChannel = 8;
constexpr u32 kChannelMask = 0xFF;
constexpr f32 kChannelMax = 255.0f;

// 0x4EAAA0: a part's .mat entry, clamped to the .mat's last, and the first instance registered for it
const LyN::K3D::MatAnimDraw* matAnimOf(const LyN::K3D::VisualItem& visualItem, u32 materialId, size_t entries) {
    if (visualItem.matAnims.empty() || entries == 0) return nullptr;

    const u32 sub = std::min<u32>(materialId, u32(entries - 1));
    for (const LyN::K3D::MatAnimDraw& instance : visualItem.matAnims)
        if (instance.sub == sub) return &instance;

    return nullptr;
}

}  // namespace

const GpuMesh* Renderer::Impl::uploadSkinnedMesh(u32 key, const LyN::K3D::RenderMesh& renderMesh) {
    auto [entry, inserted] = skinnedMeshes.try_emplace(key);
    GpuMesh& gpuMesh = entry->second;
    if (inserted) {
        gpuMesh.vertices = [device newBufferWithBytes:renderMesh.vertices.data()
                                               length:renderMesh.vertices.size() * sizeof(LyN::K3D::Vertex)
                                              options:MTLResourceStorageModeShared];
        gpuMesh.indices = [device newBufferWithBytes:renderMesh.indices.data()
                                              length:renderMesh.indices.size() * sizeof(u32)
                                             options:MTLResourceStorageModeShared];
        gpuMesh.blend = [device newBufferWithBytes:renderMesh.blend.data()
                                            length:renderMesh.blend.size() * sizeof(LyN::K3D::BlendVertex)
                                           options:MTLResourceStorageModeShared];
        gpuMesh.parts = renderMesh.parts;
    }

    return &gpuMesh;
}

// The frame's draws of the visual items. cameraDepthFactor: the camera's +0x120 (the settings'
// camera block +0xDC, 0x4A0C50), for the depth range of the items whose .vii has none.
// One function of ~375 lines, kept whole: every step reads the locals the steps before it made (the model, the
// culling volume, the SH or lightmap, the palette, the sector list), about thirty in all; step functions would pass
// them in a struct and give the per-part loop another frame, and the loop retains Metal objects (the palette, the
// lightmap) that the steps would then retain and release in other places.
// The nested ternaries below (the volume's bounds, the log's texts) stay ternaries: an if chain, or a text hoisted
// into a local, changed the compiled code of this function (checked with cleanup_asm_compare.py).
void Renderer::Impl::collectVisualItems(f32 cameraDepthFactor) {
    const bool profileVisuals = Gear::switchGet("ZD_CPU_PROFILE") != nullptr;
    auto logSlow = [&](const char* stage, u32 key, const std::chrono::steady_clock::time_point& start) {
        if (!profileVisuals) return;
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        if (ms >= kSlowStageMilliseconds)
            Gear::trace(Gear::Channel::Profile, "ZD_CPU_PROFILE visual %s %08X: %.1f ms\n", stage, key, ms);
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

    for (const LyN::K3D::VisualItem& visualItem : visualItems) {
        const LyN::K3D::VisualInstance& instance = *visualItem.vi;
        const auto meshStart =
            profileVisuals ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        auto mesh = instance.visualKey ? assets->mesh(instance.visualKey) : nullptr;

        logSlow("mesh", instance.visualKey, meshStart);
        if (!mesh) continue;

        // Helper geometry (no material list at all) isn't drawn, as the scene's (K3D/Scene.cpp).
        // [I] A .lod's other levels aren't picked: the first is drawn (every first-person part's
        // set has one level).
        if (!mesh->materialListKey && !instance.materialListKey) continue;

        const bool skinned = visualItem.skinned && !mesh->skinned.vertices.empty();
        const LyN::K3D::RenderMesh& renderMesh = skinned ? mesh->skinned : mesh->render;
        if (renderMesh.vertices.empty()) continue;

        const auto uploadStart =
            profileVisuals ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        const GpuMesh* gpuMesh =
            skinned ? uploadSkinnedMesh(instance.visualKey, renderMesh) : &uploadMesh(instance.visualKey, *mesh);

        logSlow("upload", instance.visualKey, uploadStart);

        // The render instance's matrix: the binding's (the skeleton's object's) for a skinned draw
        // (0x529FF0 -> the Skin modifier's vt+0x34, 0x51A490), else the item's (0x4D3E70)
        const Gear::Mat4 visual = LyN::K3D::visualTransform(visualItem.transform, instance.instanceFlags);
        const Gear::Mat4& model = skinned ? visualItem.skinTransform : visual;
        DrawUniforms uniforms{};

        copyMatrix(model, uniforms.model);
        uniforms.features2[0] = renderMesh.hasColor ? 1 : 0;  // USE_RLI1
        for (int c = 0; c < kColorComponents; ++c)
            uniforms.instanceColor[c] =
                f32((visualItem.instanceColor >> (kBitsPerChannel * c)) & kChannelMask) / kChannelMax;

        std::copy(visualItem.extra, visualItem.extra + LyN::K3D::kExtraParamCount, uniforms.extraParam);

        // The culling volume: the visual instance's (+0x60, which the visual modifier's vt+0x4C
        // returns, 0x7DDE10) through the item's own matrix (vi +0x20), not the skinned draw's. A
        // sector's items are kept when that box is inside the volume the sector was seen through
        // (0x47D820 -> 0xB70D30: the box through the item's matrix; formats/world.md, Per view),
        // tested here as the sphere around it, as for the scene's instances. The instance's volume
        // is the .geo's stored one (the visual's +0x10), or, for a skinned visual of an object a
        // table links on a bone (the outfits' parts, the zombies' heads), that box moved into the
        // bone's space (0x63EDD0, K3D/Visual/VisualModifier.h): the object sits at the bone, and the
        // stored box, in the skeleton's object's space, would land a bone's height too high (the
        // head linked to Neck: its box 1.5 m above the head, out of the view at close range). A
        // skinned mesh's stored box covers its animated poses (the arms 01: z 0.51 to 2.06 m, y
        // -0.60 to 0.70, where their bind pose spans z 1.16 to 1.53, y -0.14 to 0.12): culled by
        // the bind pose's bounds, the arms vanished in the vault while the animation held them in
        // front of the camera.
        const Gear::Mat4& cullMatrix = visual;
        const LyN::K3D::RenderMesh::Volume& volume = visualItem.volume;

        // ([I] A mesh without a stored volume, none of the first-person parts, takes its vertices'
        // bounds.)
        const bool stored = volume.sphere ? volume.radius > 0.0f
                                          : (volume.half.x > 0.0f || volume.half.y > 0.0f || volume.half.z > 0.0f);
        const Gear::Vec3 radiusExtent{volume.radius, volume.radius, volume.radius};
        const Gear::Vec3 boundsLow = !stored         ? renderMesh.boundsMin
                                     : volume.sphere ? volume.center - radiusExtent
                                                     : volume.center - volume.half;
        const Gear::Vec3 boundsHigh = !stored         ? renderMesh.boundsMax
                                      : volume.sphere ? volume.center + radiusExtent
                                                      : volume.center + volume.half;
        const Gear::Vec3 center = cullMatrix.transformPoint((boundsLow + boundsHigh) * 0.5f);

        // The item's view distance (+0x64, 0x4D1D70): its volume's radius and its matrix's scale
        // ([I] a mesh without a stored volume takes the box around its vertices)
        LyN::K3D::RenderMesh::Volume boundsVolume;
        boundsVolume.center = (boundsLow + boundsHigh) * 0.5f;
        boundsVolume.half = (boundsHigh - boundsLow) * 0.5f;
        const f32 viewDistance =
            LyN::K3D::cullDistance(stored ? &volume : &boundsVolume, cullMatrix, instance.farCullFactor);
        f32 radius = 0;

        for (int c = 0; c < kBoxCornerCount; c++) {
            const Gear::Vec3 corner{(c & 1) ? boundsHigh.x : boundsLow.x, (c & 2) ? boundsHigh.y : boundsLow.y,
                                    (c & 4) ? boundsHigh.z : boundsLow.z};
            radius = std::max(radius, Gear::length(cullMatrix.transformPoint(corner) - center));
        }

        // 0x5297C0, the render instance made: a visual instance that isn't dynamic (+0x70 < 3) with
        // a lightmap (+0xC0, from its world's .lml) is lightmapped (0x5AE120's lightmap type and
        // flag, then 0x529FF0's +0x58 bit 2), whether a skeleton bound it or not (the skin's vt+0x40
        // and vt+0x34 don't touch it): the hung zombie's rope (GPE_cable_pendu_LM, state 0); a
        // dynamic one never is, and takes SH below (the strip curtain 4, the carcasses 3: neither
        // has a lightmap)
        LightmapSet lightmaps;
        u8 precompGroup = 0;  // 0x529FF0: the .vii's +0x10D lightmapped, the SH block's +0x40 else
        if (visualItem.dynamicState < kFirstDynamicState)
            if (auto found = viiLightmaps.find(visualItem.viiKey); found != viiLightmaps.end()) {
                lightmaps = lightmapSet(found->second, *assets, uniforms);
                if (lightmaps.lightmap) precompGroup = instance.lightmapGroup;
            }
        const id<MTLTexture> lightmap = lightmaps.lightmap;

        // 0x529FF0 -> 0x4D04E0: a dynamic, unlightmapped instance has USE_SH on either a hit
        // or a miss. 0x5AE200 zeros the block at creation; 0x4D0570 changes it only on a hit.
        // Its +0x44 frame stamp and +0xC flag 0x80000 skip a second successful lookup in the
        // same frame. [I] T21: this renderer's one collection per visual per frame stands in for
        // the exe's visibility-manager update timing. Copies of the same .obj don't share SH.
        if (visualItem.dynamicState >= kFirstDynamicState) {
            uniforms.params[0] = 1;
            const Gear::Vec3 samplePosition = skinned ? visualItem.skinPosition : center;
            if (visualItem.shData) {
                if (!visualItem.shData->hasHit || visualItem.shData->frameStamp != shFrameStamp) {
                    if (LyN::K3D::sampleProbeClouds(probeClouds, samplePosition, visualItem.shData->coefficients,
                                                    &visualItem.shData->group)) {
                        visualItem.shData->hasHit = true;
                        visualItem.shData->frameStamp = shFrameStamp;
                    }
                }

                std::copy(visualItem.shData->coefficients,
                          visualItem.shData->coefficients + LyN::K3D::kShCoefficientCount, uniforms.sh);
                precompGroup = visualItem.shData->group;
            } else {
                LyN::K3D::sampleProbeClouds(probeClouds, samplePosition, uniforms.sh, &precompGroup);
            }
        }

        // The depth range (draw mask 0x100, 0x4D3E70 / 0x497E30): +0xBC = 1 - min(0.05 x f, 0.999),
        // f the .vii's +0xAC, or the camera's +0x120 when that's 0; the draw sets it as the
        // viewport's MaxZ (0x5A5B80 / 0x5A5EC0 / 0x5A6200 -> 0x5A24D0, SetViewport)
        f32 maxZ = 1;
        if (visualItem.drawMask & kDrawMaskDepthRange) {
            const f32 depthFactor = instance.depthFactor != 0.0f ? instance.depthFactor : cameraDepthFactor;
            const f32 scaledFactor = depthFactor * kDepthRangeScale;
            const f32 cut = scaledFactor - kDepthRangeLimit < 0.0f ? scaledFactor : kDepthRangeLimit;

            maxZ = 1.0f - cut;
            uniforms.params[3] = cut;  // the G-buffer's normal w (rabbids/basic.hlsl)
        }

        id<MTLBuffer> palette = nil;
        u32 paletteBytes = 0;
        if (skinned) {
            // A recycled buffer for this frame (frame_buffers.h); an empty palette is 16 zeroed bytes
            const size_t bytes = std::max<size_t>(visualItem.palette.size() * sizeof(f32), kMinPaletteBytes);
            paletteBytes = u32(bytes);
            if (visualItem.palette.size() * sizeof(f32) >= bytes) {
                palette = frameBuffers.take(device, shFrameStamp, visualItem.palette.data(), bytes);
            } else {
                f32 padded[4] = {};  // (fewer than four floats: padded with zeros to the 16 bytes)
                std::copy(visualItem.palette.begin(), visualItem.palette.end(), padded);
                palette = frameBuffers.take(device, shFrameStamp, padded, bytes);
            }
        }

        const u32 sectorList = sectorListIndex(visualItem.sectors);
        u8 maskCull = 0;
        if (visualItem.drawMask & kDrawMaskCullBackFaces)
            maskCull = (std::popcount(instance.instanceFlags & kInstanceMirrorBits) & 1) ? 2 : 1;
        const bool castsShadow = (visualItem.drawMask & kDrawMaskCastsShadow) != 0;
        const u32 itemId = ++itemCounter;  // this visual's render item

        // The parts' materials: the .vii's own list, else the mesh's (scene.cpp)
        const u32 listKey = instance.materialListKey ? instance.materialListKey : mesh->materialListKey;
        auto materialList = listKey ? assets->materialList(listKey) : nullptr;
        const bool log = !debug.logItems.empty() && logItem(visualItem.objectKey);

        if (log) {
            // ZD_LOG_ITEMS: the item as collected: its LOD level, volume and culling sphere
            auto lod = assets->lodSet(instance.visualKey);
            int levels = 1;
            if (lod) {
                levels = 0;
                for (u32 level : lod->levels) levels += level != 0;
            }

            Gear::traceWrite(
                Gear::Channel::Items,
                "item %s (%s, draw mask %08X, G-buffer stencil 0x%02X): %s level 0 of %d drawn (%s), %s; volume %s, "
                "centre %.3f %.3f %.3f radius %.3f\n",
                library->nameOf(visualItem.objectKey).c_str(), library->nameOf(instance.visualKey).c_str(),
                visualItem.drawMask, gbufferStencilOf(visualItem.drawMask), lod ? "LOD set," : "mesh,", levels,
                lod ? "the first level only, T21" : "one level", skinned ? "skinned" : "rigid",
                !stored                 ? "the vertices' bounds"
                : visualItem.volumeBone ? Gear::format("in bone %08X's space (0x63EDD0)", visualItem.volumeBone).c_str()
                                        : "the visual's own",
                center.x, center.y, center.z, radius);
        }

        for (size_t partIndex = 0; partIndex < gpuMesh->parts.size(); partIndex++) {
            const LyN::K3D::MeshPart& part = gpuMesh->parts[partIndex];

            // 0x4EAAA0: the part's entry, past the list's end its last (the ghost's one-entry
            // CINE material over the nurse's two-part bodies); 0xFFFF, the default material: [I] not drawn
            const u32 mtaKey = materialList && !materialList->empty() && part.materialId != kDefaultMaterialId
                                   ? (*materialList)[std::min<size_t>(part.materialId, materialList->size() - 1)]
                                   : 0;

            if (materialList && !mtaKey) {  // an empty slot: not drawn
                if (log) Gear::traceWrite(Gear::Channel::Items, "  part %zu: no material, not drawn\n", partIndex);
                continue;
            }

            auto mtaMaterial = mtaKey ? assets->material(mtaKey) : nullptr;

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
            if (const LyN::K3D::MatAnimDraw* anim =
                    materialList ? matAnimOf(visualItem, part.materialId, materialList->size()) : nullptr) {
                for (size_t i = 0; i < anim->layers.size(); i++) {
                    const LyN::K3D::MatAnimDraw::Layer& animLayer = anim->layers[i];
                    auto source = animLayer.active ? assets->material(animLayer.mtaKey) : nullptr;
                    if (!source || animLayer.index >= source->layers.size()) continue;

                    const LyN::K3D::MaterialLayer& sourceLayer = source->layers[animLayer.index];
                    if (sourceLayer.isClass("CastShadowOnly")) {
                        drawn.push_back({animLayer.mtaKey, int(animLayer.index), &animLayer, true});
                        continue;
                    }

                    // the mask list while its enable (+0x180) is set (0x4F4280)
                    if (sourceLayer.isClass("PostProcessMask")) {
                        if (animLayer.maskEnabled)
                            drawn.push_back({animLayer.mtaKey, int(animLayer.index), &animLayer, false, true});
                        continue;
                    }

                    if (neverInSceneColour(sourceLayer)) continue;
                    if (!sourceLayer.classDecoded && i != 0) continue;
                    if (sourceLayer.isClass("Refraction")) continue;

                    // A Projector layer draws only with a projection (its pass mask, 0x4FE890: none
                    // without, unless FORCE_PROJECTION, which the loader clears)
                    if (sourceLayer.isClass("Projector") && !animLayer.projector &&
                        !(sourceLayer.projector.flags & LyN::K3D::ProjectorFlags::kForce))
                        continue;
                    drawn.push_back({animLayer.mtaKey, int(animLayer.index), &animLayer});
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
            for (const Drawn& drawnLayer : drawn) {
                const int layer = drawnLayer.layer;
                const auto materialStart =
                    profileVisuals ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
                const GpuMaterial* material = gpuMaterial(drawnLayer.mtaKey, layer, *assets);

                logSlow("material", drawnLayer.mtaKey, materialStart);
                DrawItem draw{gpuMesh,           &part,  material, lightmap ? lightmap : white,
                              uniforms,          center, radius,   visualItem.objectKey,
                              drawnLayer.mtaKey, layer};

                std::copy(lightmaps.rnm, lightmaps.rnm + 2, draw.lightmapRnm);
                draw.matAnim = drawnLayer.anim;
                draw.precompGroup = precompGroup;
                draw.zList = instance.zList;
                draw.item = itemId;
                draw.viiKey = visualItem.viiKey;  // with its object's key, the item's place in the sectors' arrays
                draw.depthTest = (visualItem.drawMask & kDrawMaskDepthTest) != 0;  // 0x5A6200
                draw.lightMask = instance.lightMask;
                draw.castsShadow = castsShadow;
                draw.stencil = gbufferStencilOf(visualItem.drawMask);
                draw.sectors = sectorList;
                draw.viewDistance = viewDistance;
                draw.cullVolume = cullVolumeOf(cullMatrix, stored ? volume : boundsVolume);
                draw.farCullFactor = instance.farCullFactor;
                draw.spotShadowBiasFactor = instance.spotShadowBiasFactor;

                // The forward light pick tests the render instance's volume (item +0x60) through the item's own
                // matrix, a box's world box when the volume is a box (0x4CF280, vt+0x38): the visual's, or the
                // box moved into a bone's space (0x63EDD0); a sphere volume keeps the sphere path
                draw.boxVolume = stored ? !volume.sphere : true;
                if (draw.boxVolume)
                    volumeWorldBox(cullMatrix, stored ? volume : boundsVolume, draw.boundsMin, draw.boundsMax);
                draw.palette = palette;
                draw.paletteBytes = paletteBytes;
                draw.maxZ = maxZ;
                if (!(mtaMaterial && mtaMaterial->doubleSided())) draw.cull = maskCull;
                if (drawnLayer.maskList) {  // pass mask 0x80000 only: the post chain's mask texture (PostProcessing.mm)
                    itemPostProcessMask.push_back(draw);
                    continue;
                }

                // pass mask 2 only (0x4FB2E0): the shadow pass's shader, solid or through the texture (flags 1)
                if (drawnLayer.shadowOnly) {
                    if (castsShadow) {
                        draw.spotShadow = 2;
                        (material->shadowMask ? itemShadowMasked : itemShadowSolid).push_back(draw);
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
                            DrawItem depthBatchDraw = draw;
                            depthBatchDraw.cull = maskCull;
                            depthBatchDraw.spotShadow = 1;
                            itemShadowSolid.push_back(depthBatchDraw);
                            batchQueued = true;
                        }
                    } else if (mtaMaterial && mtaMaterial->castsSpotShadow() && material->projector) {
                        shadowRoute = "no shadow: a Projector layer (it excludes pass 2, 0x54A8B0)";
                    } else if (mtaMaterial && mtaMaterial->castsSpotShadow() && !material->sfx && !material->smog &&
                               !material->decal && !material->sky) {
                        draw.spotShadow = 2;
                        (material->shadowMask ? itemShadowMasked : itemShadowSolid).push_back(draw);
                        shadowRoute = material->shadowMask ? "shadow: its material, through its mask"
                                                           : "shadow: its material, solid";
                    } else if (mtaMaterial && mtaMaterial->castsSpotShadow() && material->sfx && !material->smog &&
                               !material->decal && !material->sky) {
                        // A SplashRabbids layer whose material casts (0x499AA0 gives every layer the pass): 0x5A8A00 draws
                        // a G-buffer one with alpha test or noise through tech_ZOnly, a masked one through its mask, and any
                        // other (the forward effect layers: a zombie's scan or virucide shell, a crate's overlay) solid
                        // through shadowMap.fx like the scene's (scene.mm). The two with their own shaders aren't built for
                        // a run-time item (OT-0088: tech_ZOnly's skinned variant, the mask's threshold curve)
                        const LyN::K3D::SplashParams& splash = material->sfx->p;
                        const bool noise = splash.noiseIntensity[0] != 0 || splash.noiseIntensity[1] != 0 ||
                                           splash.noiseIntensity[2] != 0;
                        const bool ownShader =
                            splash.blendMode == 0 && ((splash.flags & LyN::K3D::SplashFlags::kAlphaTest) || noise);
                        if (!ownShader && !material->shadowMask) {
                            draw.spotShadow = 2;
                            itemShadowSolid.push_back(draw);
                            shadowRoute = "shadow: its SplashRabbids layer, solid";
                        } else {
                            shadowRoute = "no shadow: a SplashRabbids layer through tech_ZOnly or its mask (not built)";
                        }
                    } else if (mtaMaterial && mtaMaterial->castsSpotShadow()) {
                        shadowRoute = "no shadow: a smog, decal or sky layer";
                    }
                }

                const bool projector = material->projector != nullptr;
                const bool basic =
                    !projector && !material->sfx && !material->decal && !material->sky && !material->smog;
                const bool gbuffer = basic && material->alpha != LyN::K3D::AlphaMode::Blend;

                // A forward BasicRabbids layer (a transparency, +0x58: tech_Forward): the transparency
                // list's, as the scene's
                const bool forwardBasic = basic && material->alpha == LyN::K3D::AlphaMode::Blend;

                // A SplashRabbids layer (an instance's with the instance's values): blend mode 0 in the
                // G-buffer (tech_GBuffer), the others in the forward pass (encodeForward), one that
                // refracts with its copy pass as the scene's (a pickup's shimmer, the weapons' library's
                // Pickable layer). [I] Not a skinned one (the copy and refraction pipelines aren't
                // skinned; no skinned run-time object's material refracts)
                const bool sfxGBuffer = material->sfx && material->sfx->p.blendMode == 0;
                const bool forward =
                    material->sfx && material->sfx->p.blendMode != 0 && (!material->sfx->refraction || !palette);

                // A CrackDirt layer: the G-buffer's decals (tech_CrackDirt_GM), after the scene's
                const bool decal = material->decal;
                if (log)
                    Gear::traceWrite(Gear::Channel::Items, "  part %zu (%u indices%s) %s layer %d%s: %s; %s\n",
                                     partIndex, part.indexCount, part.depthBatch ? ", depth batch" : "",
                                     library->nameOf(drawnLayer.mtaKey).c_str(), layer,
                                     drawnLayer.anim ? " (an instance's)" : "",
                                     forward        ? "forward, SplashRabbids"
                                     : forwardBasic ? "forward, BasicRabbids"
                                     : projector    ? "forward, Projector"
                                     : sfxGBuffer   ? "G-buffer, SplashRabbids"
                                     : decal        ? "G-buffer, CrackDirt decal"
                                     : !gbuffer     ? "not drawn (a refracting SplashRabbids, smog or sky layer, T21)"
                                     : material->alpha == LyN::K3D::AlphaMode::Mask ? "G-buffer, alpha-tested"
                                                                                    : "G-buffer, opaque",
                                     shadowRoute);

                if (gbuffer) {
                    (material->alpha == LyN::K3D::AlphaMode::Mask ? itemMask : itemOpaque).push_back(draw);
                    itemDepthRange |= maxZ < 1.0f;
                } else if (forward || forwardBasic || projector) {
                    itemBlend.push_back(draw);
                } else if (sfxGBuffer) {
                    itemSfxOpaque.push_back(draw);
                } else if (decal) {
                    itemDecals.push_back(draw);
                }
                // [I] A run-time item's refracting SplashRabbids, smog or sky layer isn't drawn (no run-time
                // object's material has one: OT-0495, T44 (8))
            }
        }
    }
}

bool Renderer::Impl::logItem(u32 objectKey) const {
    // ZD_LOG_ITEMS: 1 every item, else those whose object's name contains the text
    return library && (debug.logItems == "1" || library->nameOf(objectKey).find(debug.logItems) != std::string::npos);
}

void Renderer::Impl::logItemDraw(const DrawItem& draw, const char* pass, const Frustum& frustum) const {
    // ZD_LOG_ITEMS: a run-time item's draw in the main view: drawn, or culled because none of its
    // sectors is reached, or it's outside the volumes they're seen through, or outside the frustum
    // (a SplashRabbids draw isn't frustum-culled, visible())
    if (debug.logItems.empty() || !logItem(draw.objectKey)) return;

    const LyN::K3D::SectorList& sectorList = sectorLists[draw.sectors];
    std::string sectorText;
    for (u8 i = 0; i < sectorList.count; i++) sectorText += Gear::format("%s%u", i ? "," : "", sectorList.sector[i]);

    const bool reached = sectorView.sees(sectorList);
    const bool accepted = sectorVisible(draw);
    const bool inFrustum = draw.material->sfx || frustum.overlaps(draw.center, draw.radius * 1.001f + 0.01f);

    Gear::traceWrite(Gear::Channel::Items,
                     "item %s part %td %s layer %d (%s): %s; sectors [%s], centre %.3f %.3f %.3f radius %.3f\n",
                     library ? library->nameOf(draw.objectKey).c_str() : "?", draw.part - draw.mesh->parts.data(),
                     library ? library->nameOf(draw.mtaKey).c_str() : "?", draw.layer, pass,
                     !reached     ? "culled: no sector reached"
                     : !accepted  ? "culled: outside the sectors' volumes"
                     : !inFrustum ? "culled: outside the frustum"
                                  : "drawn",
                     sectorText.c_str(), draw.center.x, draw.center.y, draw.center.z, draw.radius);
}

void Renderer::Impl::drawVisualItem(id<MTLRenderCommandEncoder> encoder, const DrawItem& draw, FrameStats& stats,
                                    bool bindTextures, u32 width, u32 height, u32 originY) {
    if (draw.maxZ < 1.0f)
        [encoder setViewport:(MTLViewport){0, double(originY), double(width), double(height), 0, double(draw.maxZ)}];
    if (draw.palette) {
        EncoderState& state = EncoderState::of(encoder);
        state.vertexBuffer(draw.mesh->blend, 0, kSkinBlendSlot);
        state.vertexBuffer(draw.palette, 0, kSkinPaletteSlot);
    }

    drawItem(encoder, draw, stats, bindTextures);
    if (draw.maxZ < 1.0f) [encoder setViewport:(MTLViewport){0, double(originY), double(width), double(height), 0, 1}];
}

// The G-buffer's depth for its readers when a drawn item had a depth range (zd/core/gbufferDepth.hlsl).
void Renderer::Impl::encodeGBufferDepth(id<MTLCommandBuffer> commandBuffer) {
    frameBuffers.attach(shFrameStamp, commandBuffer);
    if (!zFixRT || zFixRT.width != depthRT.width || zFixRT.height != depthRT.height)
        zFixRT = makeTarget(metalPixelFormat(kDepthFormat), u32(depthRT.width), u32(depthRT.height));

    MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    descriptor.depthAttachment.texture = zFixRT;
    descriptor.depthAttachment.loadAction = MTLLoadActionDontCare;
    descriptor.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, descriptor, "G-buffer depth");
    EncoderState& state = EncoderState::of(encoder);
    state.pipeline(gbufferDepthPass);
    state.depthStencil(depthAlwaysWrite);
    state.fragmentTexture(depthRT, 0);
    state.fragmentTexture(normalRT, 1);
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    zReadRT = zFixRT;
}

}  // namespace Host::Render
