// zd_scene <Data dir> <world key hex | wog:LevelState>...
// Builds a scene and loads every mesh, material and texture it uses, then prints totals.
//
// The ZD_* switches (Gear/Logging/DebugSwitches.h) pick what else is printed, one block each, in the order of the
// blocks in main: ZD_PARTICLE_VOLUMES and ZD_RNM_CENSUS (each is all that run does), ZD_FIND_DIFFUSE, ZD_LIST_LIGHTS,
// ZD_PROBE, ZD_LIST_FLARES, ZD_LIST_SFX, ZD_FIND, ZD_SECTORS, ZD_OCCLUDERS, ZD_SECTOR_CAMERA, ZD_DUMP_VERTS and
// ZD_LIST_DECALS. The census scripts under tools/ parse these lines, so a printed line never changes.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Gear/Logging/Fatal.h"
#include "Gear/Logging/Log.h"
#include "K3D/ObjectVolume.h"
#include "K3D/Scene.h"
#include "Objects/Object.h"
#include "World/WorldGroup.h"
#include "Gear/Logging/DebugSwitches.h"

namespace {

// The command line: the data folder and at least one world (or level state) after the program name
constexpr int kMinimumArgumentCount = 3;
constexpr int kFirstWorldArgument = 2;
constexpr int kUsageExitCode = 2;

// "wog:Name" names a level state (the prefix's length); a world key is written in hexadecimal
constexpr size_t kLevelStatePrefixLength = 4;
constexpr int kHexadecimalBase = 16;

// A colour printed as RGB: the low 24 bits of a packed colour
constexpr int kRgbMask = 0xFFFFFF;

// A file name's extension (".mta") is four characters
constexpr size_t kExtensionLength = 4;

// A mesh has three indices to a triangle, and a bounding box eight corners
constexpr size_t kIndicesPerTriangle = 3;
constexpr int kBoxCornerCount = 8;

// The alpha modes of a material (opaque, mask, blend): the totals' array
constexpr size_t kAlphaModeCount = 3;

// A dynamic instance (state 3 or more) with a lightmap: the exe takes SH (0x5297C0)
constexpr int kFirstShDynamicState = 3;

// The light totals: one counter for each light type value (the type's low four bits); the types the line names
constexpr size_t kLightTypeSlots = 16;
constexpr u8 kLightTypeMask = 15;
constexpr size_t kLightTypeOmni = 0;
constexpr size_t kLightTypeSpot = 4;
constexpr size_t kLightTypeBox = 5;
constexpr size_t kLightTypeEnvFirst = 6;  // the three environment types, 6 to 8, are one column
constexpr size_t kLightTypeEnvSecond = 7;
constexpr size_t kLightTypeEnvThird = 8;
constexpr size_t kLightTypeArea = 14;

// ZD_PROBE: a point is inside an instance's bounds with this margin, so that flat meshes count
constexpr f32 kFlatMeshMargin = 0.05f;

// ZD_PROBE: the start of the running minimum and maximum of a box (any real coordinate replaces them)
constexpr f32 kBoxStart = 1e30f;

// ZD_PROBE: a vertex colour has four channels (red, green, blue, alpha)
constexpr int kColourChannelCount = 4;

// ZD_SECTOR_CAMERA: the camera's defaults (the argument list leaves them out), and its near and far planes
constexpr f32 kDefaultFieldOfViewDegrees = 60;
constexpr f32 kDefaultAspectRatio = 16.0f / 9.0f;
constexpr f32 kCameraNearPlane = 0.05f;
constexpr f32 kCameraFarPlane = 3000.0f;

// ZD_RNM_CENSUS: the pixel shader define bits of basic.fx's list that the key builder 0x4FFDC0 sets (bit i of the
// file's mask); each is named by what makes the code set it
constexpr u32 kDefineDiffuseLighting = 1u << 0;   // the layer's diffuse lighting flag (forward draws only)
constexpr u32 kDefineSpecularLighting = 1u << 1;  // the layer's specular lighting flag (forward draws only)
constexpr u32 kDefineDxt1Alpha = 1u << 2;         // alpha test on a DXT1 first texture
constexpr u32 kDefineForward = 1u << 4;           // a forward (blended) draw: blend mode 1 to 4
constexpr u32 kDefineAlphaTest = 1u << 5;         // the layer's alpha test flag
constexpr u32 kDefineRgbaoFirst = 1u << 6;        // the RGBAO texture, mode bit 1
constexpr u32 kDefineNormalMap = 1u << 7;         // the layer has a normal map
constexpr u32 kDefineBc5Normal = 1u << 10;        // the normal map is BC5
constexpr u32 kDefineRim = 1u << 11;              // the layer's rim flag
constexpr u32 kDefineRimVertexNormal = 1u << 12;  // the layer's rim-with-vertex-normal flag
constexpr u32 kDefineRgbaoSecond = 1u << 13;      // the RGBAO texture, mode bit 2
constexpr u32 kDefineUv1Params = 1u << 14;        // the layer has UV1 parameters
constexpr u32 kDefineUv2Details = 1u << 15;       // the RGBAO texture with the UV2 details flag

// ZD_RNM_CENSUS: the blend modes of a forward draw (1 to 4)
constexpr int kFirstForwardBlendMode = 1;
constexpr int kLastForwardBlendMode = 4;

// ZD_RNM_CENSUS: a lit forward draw sets both lighting bits; the cache compares the mask without them
constexpr u32 kLightingBits = 0x3u;

// ZD_RNM_CENSUS=1 (and nothing else is done): the instances that take an RNM lightmap set (a type 3 .lml entry,
// docs/formats/lighting.md Lightmaps: USE_RNM, OT-0132) with the three textures and, per part, each active
// layer's class and for BasicRabbids the pixel shader's define bits as the key builder 0x4FFDC0 sets them
// (basic.fx's list, bit i of the file's mask) against the ten USE_RNM variants the PC cache has for basic.fx
// (file 45: G-buffer masks 0x20, 0x4480, 0x4080, 0, 0x44A4, 0xA0, 0x4000, 0x480, 0x4024; forward 0x4493 with
// the RGB10A2 and box environment bits). One line per instance part, then the totals.
void censusRnmLightmaps(LyN::BigFile::Library& library, LyN::K3D::Assets& assets, LyN::K3D::Scene& scene) {
    // the PC cache's G-buffer masks (file 45), and the forward one
    constexpr u32 kCachedG[] = {0x20, 0x4480, 0x4080, 0x0, 0x44A4, 0xA0, 0x4000, 0x480, 0x4024};
    constexpr u32 kCachedForward = 0x4493;

    size_t instances = 0;
    size_t parts = 0;
    size_t basicLayers = 0;
    size_t otherLayers = 0;
    size_t withVariant = 0;
    size_t withoutVariant = 0;
    std::map<std::string, size_t> classes;

    const auto census = [&](const LyN::K3D::DrawInstance& instance, const char* where) {
        if (!instance.lightmapRnmKeys[0]) return;

        instances++;
        const Gear::Vec3 position = instance.transform.transformPoint({});
        std::printf("rnm %-6s %-44s vii %-32s at %.1f %.1f %.1f  RNM %s %s %s\n", where,
                    library.nameOf(instance.objectKey).c_str(), library.nameOf(instance.viiKey).c_str(), position.x,
                    position.y, position.z, library.nameOf(instance.lightmapKey).c_str(),
                    library.nameOf(instance.lightmapRnmKeys[0]).c_str(),
                    library.nameOf(instance.lightmapRnmKeys[1]).c_str());

        // PS_LMScale / PS_LMOffset: the first map's
        if (auto lightmapTexture = assets.texture(instance.lightmapKey)) {
            const auto& desc = lightmapTexture->desc;
            std::printf("      lmScale %.3f %.3f %.3f lmOffset %.3f %.3f %.3f\n", desc.colorScale[0],
                        desc.colorScale[1], desc.colorScale[2], desc.colorOffset[0], desc.colorOffset[1],
                        desc.colorOffset[2]);
        }

        for (size_t partIndex = 0; partIndex < instance.partMaterials.size(); partIndex++) {
            if (partIndex < instance.partNoMaterial.size() && instance.partNoMaterial[partIndex]) continue;

            auto material =
                instance.partMaterials[partIndex] ? assets.material(instance.partMaterials[partIndex]) : nullptr;
            if (!material) continue;

            parts++;
            for (size_t layerIndex = 0; layerIndex < material->layers.size(); layerIndex++) {
                const LyN::K3D::MaterialLayer& layer = material->layers[layerIndex];
                if (layer.inactive) continue;

                classes[layer.className]++;
                if (!layer.isClass("BasicRabbids")) {
                    otherLayers++;
                    std::printf("      part %zu %s layer %zu class %s\n", partIndex,
                                library.nameOf(instance.partMaterials[partIndex]).c_str(), layerIndex,
                                layer.className.c_str());

                    continue;
                }

                basicLayers++;
                namespace Flags = LyN::K3D::BasicRabbidsFlags;
                u32 mask = 0;
                const bool forward =
                    layer.blendMode >= kFirstForwardBlendMode && layer.blendMode <= kLastForwardBlendMode;

                if (forward) {
                    mask |= kDefineForward;
                    if (layer.classFlags & Flags::kDiffuseLighting) mask |= kDefineDiffuseLighting;
                    if (layer.classFlags & Flags::kSpecularLighting) mask |= kDefineSpecularLighting;
                }

                if (layer.classFlags & Flags::kAlphaTest) {
                    mask |= kDefineAlphaTest;
                    auto alphaTexture = assets.texture(layer.slotKey(0));
                    if (alphaTexture && alphaTexture->data.format == LyN::K3D::PixelFormat::DXT1)
                        mask |= kDefineDxt1Alpha;
                }

                if (layer.rgbaoKey()) {
                    if (layer.rgbaoMode & 1) mask |= kDefineRgbaoFirst;
                    if (layer.rgbaoMode & 2) mask |= kDefineRgbaoSecond;
                    if (layer.classFlags & Flags::kUv2Details) mask |= kDefineUv2Details;
                }

                if (layer.normalMapKey()) {
                    mask |= kDefineNormalMap;
                    auto normalTexture = assets.texture(layer.normalMapKey());
                    if (normalTexture && normalTexture->data.format == LyN::K3D::PixelFormat::BC5)
                        mask |= kDefineBc5Normal;
                }

                // (USE_INSTANCECOLOR and USE_INSTANCECOLOR2, bits 8 and 9, are vertex shader defines only:
                // 0x4FFDC0 sets them in the key's +0x38/+0x3c words, not the pixel shader's +0x40/+0x44)
                if (layer.classFlags & Flags::kRim) mask |= kDefineRim;
                if (layer.classFlags & Flags::kRimVertexNormal) mask |= kDefineRimVertexNormal;
                if (layer.uv1ParamsKey()) mask |= kDefineUv1Params;

                bool cached = false;
                if (forward) {
                    // lit forward draws
                    cached = (mask & ~kLightingBits) == (kCachedForward & ~kLightingBits) && (mask & 3) == 3;
                } else {
                    for (u32 cachedMask : kCachedG) cached |= cachedMask == mask;
                }

                // (the counter to bump is picked by the result: kept as the one expression of the original)
                (cached ? withVariant : withoutVariant)++;
                std::printf("      part %zu %s layer %zu BasicRabbids mask %04X %s%s\n", partIndex,
                            library.nameOf(instance.partMaterials[partIndex]).c_str(), layerIndex, mask,
                            forward ? "forward " : "", cached ? "cached" : "NO CACHED USE_RNM VARIANT");
            }
        }
    };

    for (const auto& instance : scene.instances) census(instance, "scene");
    for (const auto& instance : scene.hiddenInstances) census(instance, "hidden");

    std::printf("RNM instances %zu, their parts %zu, BasicRabbids layers %zu "
                "(%zu with a cached USE_RNM variant, %zu without), "
                "other active layers %zu\n",
                instances, parts, basicLayers, withVariant, withoutVariant, otherLayers);
    for (const auto& [name, count] : classes) std::printf("  class %-24s %zu\n", name.c_str(), count);
}

// The render settings, world modifiers and render parameters the scene holds, one line each (and a transform line)
void printRenderSettings(LyN::K3D::Assets& assets, LyN::K3D::Scene& scene) {
    if (scene.settings) {
        const auto& settings = *scene.settings;
        std::printf(
            "render settings v%u: priority %u, groups %08X, effects %05X, ambient %06X, light factor %.2f, HDR v%u "
            "luminance control %.2f %.2f\n",
            settings.version, settings.priority, settings.groups, settings.post.effects, settings.ambient & kRgbMask,
            settings.lightFactor, settings.hdr.version, settings.hdr.luminanceControl[0],
            settings.hdr.luminanceControl[1]);
    }

    for (const auto& modifier : scene.worldModifiers) {
        const auto& settings = modifier.params.settings;
        std::printf("world modifier %s (%s): priority %u, layer %u, viewports %02X, fades %.2f / %.2f s, groups %08X, "
                    "effects %05X, ambient %06X, saturation %.2f, noise %.2f, vignette %s (strength %.2f, centre %.2f, "
                    "width %.2f)\n",
                    assets.library().nameOf(modifier.objectKey).c_str(),
                    modifier.params.applied ? "applied" : "script-driven", settings.priority, settings.layer,
                    settings.viewports, settings.fadeIn, settings.fadeOut, settings.groups, settings.post.effects,
                    settings.ambient & kRgbMask, settings.post.saturation, settings.post.noise,
                    assets.library().nameOf(settings.post.vignetteTexture).c_str(), settings.post.vignetteStrength,
                    settings.post.vignetteCenter, settings.post.vignetteWidth);
    }

    for (const auto& renderParameters : scene.renderParams) {
        const auto& post = renderParameters.params.settings.post;
        std::printf("render parameters %s (%s, priority %u, layer %u, groups %08X): ambient %06X, light factor %.2f, "
                    "remap %s (%s), saturation %.2f, noise %.2f, box near %.1f %.1f %.1f far %.1f %.1f %.1f\n",
                    assets.library().nameOf(renderParameters.objectKey).c_str(),
                    renderParameters.params.applied ? "applied" : "script-driven",
                    renderParameters.params.settings.priority, renderParameters.params.settings.layer,
                    renderParameters.params.settings.groups, renderParameters.params.settings.ambient & kRgbMask,
                    renderParameters.params.settings.lightFactor, post.remapEnabled ? "on" : "off",
                    assets.library().nameOf(post.remapCurves[3]).c_str(), post.saturation, post.noise,
                    renderParameters.params.boxNear[0], renderParameters.params.boxNear[1],
                    renderParameters.params.boxNear[2], renderParameters.params.boxFar[0],
                    renderParameters.params.boxFar[1], renderParameters.params.boxFar[2]);

        const Gear::Mat4& transform = renderParameters.transform;
        std::printf(
            "  transform: x axis %.2f %.2f %.2f, y axis %.2f %.2f %.2f, z axis %.2f %.2f %.2f, origin %.2f %.2f %.2f\n",
            transform.m[0], transform.m[1], transform.m[2], transform.m[4], transform.m[5], transform.m[6],
            transform.m[8], transform.m[9], transform.m[10], transform.m[12], transform.m[13], transform.m[14]);
    }
}

}  // namespace

// main is the option list of the tool: the scene is built, then each ZD_* switch has its block, in the order of the
// file's header comment. Only the two blocks that the assembly proved harmless to cut are functions above
// (censusRnmLightmaps and printRenderSettings, checked in wave 6b with cleanup_asm_compare.py: main's code is the same
// and the census lambda moves with its function). Every other block was tried as a function as well, one at a time and
// all together, and each changed main's stack frame and register use (4000 to 9000 differing assembly lines, and the
// header functions Mat4::lookAt and Mat4::operator* came and went), so they stay here as the original had them.
int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < kMinimumArgumentCount) {
        std::fprintf(stderr, "usage: zd_scene <Data dir> <world key hex>...\n");
        return kUsageExitCode;
    }

    auto startTime = std::chrono::steady_clock::now();
    LyN::BigFile::Library library(argv[1]);
    auto libraryLoadedTime = std::chrono::steady_clock::now();
    LyN::K3D::Assets assets(library);
    std::vector<u32> worlds;

    for (int i = kFirstWorldArgument; i < argc; i++) {
        // "wog:Name": a level state's worlds, as the game loads it (wor::worldsToLoad)
        if (std::strncmp(argv[i], "wog:", kLevelStatePrefixLength) == 0) {
            const u32 group = library.keyByName(std::string(argv[i] + kLevelStatePrefixLength) + ".wog");
            if (!group) {
                std::fprintf(stderr, "no level state %s\n", argv[i] + kLevelStatePrefixLength);
                return kUsageExitCode;
            }

            const auto levelWorlds = LyN::World::worldsToLoad(library, group);
            worlds.insert(worlds.end(), levelWorlds.begin(), levelWorlds.end());
        } else {
            worlds.push_back(u32(std::strtoul(argv[i], nullptr, kHexadecimalBase)));
        }
    }

    // ZD_AS_LOADED=1: the worlds as a play session's asynchronous load places them (k3d::BuildActivity::AsLoaded), where an
    // object's particle system has its box at the first placement only when the object is active then
    const bool asLoaded = Gear::switchGet("ZD_AS_LOADED") != nullptr;
    LyN::K3D::Scene scene = LyN::K3D::buildScene(
        assets, worlds, asLoaded ? LyN::K3D::BuildActivity::AsLoaded : LyN::K3D::BuildActivity::Everywhere);

    // ZD_PARTICLE_VOLUMES=1 (and nothing else is done): every object with a sector mask and a particle system (component
    // class 10) the worlds place, with its .par's header flags, its item's box (Particles/ParticleVolume.h), how the scene placed
    // it and what each volume would place it by: its position (the volume object as made, a point), and the item's box.
    // One line per object, then the totals (tools/data_census.py particles, docs/formats/census.md 7.2)
    if (Gear::switchGet("ZD_PARTICLE_VOLUMES")) {
        std::unordered_map<u32, const LyN::K3D::SceneAiObject*> placedByObject;
        for (const auto& placedObject : scene.placedObjects) placedByObject[placedObject.objectKey] = &placedObject;

        size_t total = 0;
        size_t applied = 0;
        size_t boxed = 0;
        size_t differ = 0;
        size_t positionDiffer = 0;
        size_t outside = 0;

        for (const auto& placedObject : scene.placedObjects) {
            if (!placedObject.sectoMask) continue;

            auto bytes = library.read(placedObject.objectKey);
            if (!bytes) continue;

            const LyN::Objects::Object object = LyN::Objects::parse(LyN::Resource::Resource(std::move(*bytes)));
            const auto particleComponents = object.components(LyN::Objects::kComponentParticles);
            if (particleComponents.empty()) continue;

            total++;
            const bool isApplied = placedObject.controlFlags & LyN::Objects::kControlApplyInit;

            for (const LyN::Resource::Ref* particleRef : particleComponents) {
                auto volumeData = assets.particleVolume(particleRef->key);
                if (!volumeData) continue;

                const bool prepared = isApplied && (volumeData->modifierFlags & 1);
                const LyN::K3D::ObjectVolume asMade = LyN::K3D::objectVolume(assets, object, false);
                const LyN::K3D::ObjectVolume asBox = LyN::K3D::objectVolume(assets, object, true);

                // the sectors the scene's own placement code gives a volume, as the list "a,b,c" (or "0") and the
                // flag that it fell outside every sector
                auto sectorsOfVolume = [&](const LyN::K3D::ObjectVolume& volume) {
                    const LyN::K3D::SectorPlacement placement =
                        LyN::K3D::placeObject(scene.sectors, volume, placedObject.controlFlags, placedObject.sectoMask,
                                              placedObject.sectoExceptions, placedObject.transform);
                    std::string sectorList;

                    for (u8 i = 0; i < placement.sectors.count; i++)
                        sectorList += Gear::format("%s%u", i ? "," : "", placement.sectors.sector[i]);
                    return std::make_pair(sectorList.empty() ? std::string("0") : sectorList, placement.outside);
                };

                const auto [byMade, outMade] = sectorsOfVolume(asMade);
                const auto [byBox, outBox] = sectorsOfVolume(asBox);
                const auto [byPosition, outPosition] = sectorsOfVolume(LyN::K3D::ObjectVolume{});
                const auto [byScene, outScene] = sectorsOfVolume(placedObject.volume);

                applied += prepared;
                boxed += byBox != byMade;
                differ += byBox != byPosition;
                positionDiffer += byMade != byPosition;
                outside += outPosition;
                std::printf("particles %-44s par %-36s flags %02X ctrl %08X applied %d slots %zu emitters %zu "
                            "box %.3f %.3f %.3f .. %.3f %.3f %.3f "
                            "sectors by position [%s]%s as made [%s] by box [%s] scene [%s]%s\n",
                            library.nameOf(placedObject.objectKey).c_str(), library.nameOf(particleRef->key).c_str(),
                            volumeData->modifierFlags, placedObject.controlFlags, int(prepared), volumeData->slots,
                            volumeData->emitters, volumeData->box.lo.x, volumeData->box.lo.y, volumeData->box.lo.z,
                            volumeData->box.hi.x, volumeData->box.hi.y, volumeData->box.hi.z, byPosition.c_str(),
                            outPosition ? " (outside)" : "", byMade.c_str(), byBox.c_str(), byScene.c_str(),
                            byBox != byPosition ? " DIFFERS-BY-BOX" : "");
            }
        }

        size_t boxAtLoad = 0;
        size_t particleObjects = 0;
        for (const LyN::K3D::SceneParticles& sceneParticles : scene.particles) {
            particleObjects++;
            boxAtLoad += sceneParticles.boxAtLoad;
        }

        std::printf("scene particle objects (any mask): %zu, with the item's box at the first placement (%s): %zu\n",
                    particleObjects, asLoaded ? "as loaded" : "everywhere", boxAtLoad);
        std::printf("particle objects with a mask: %zu, prepared (applied, the .par applies): %zu, "
                    "box differs from position: %zu, "
                    "as made differs from position: %zu, outside every sector by position: %zu\n",
                    total, applied, differ, positionDiffer, outside);

        return 0;
    }

    // ZD_RNM_CENSUS=1 (and nothing else is done): see censusRnmLightmaps
    if (Gear::switchGet("ZD_RNM_CENSUS")) {
        censusRnmLightmaps(library, assets, scene);
        return 0;
    }

    // ZD_FIND_DIFFUSE=name: the materials that use the texture of that name, and the instances drawn with them
    if (const char* textureName = Gear::switchGet("ZD_FIND_DIFFUSE")) {
        const u32 textureKey = library.keyByName(textureName);
        std::set<u32> checked;

        for (const auto& archive : library.archives()) {
            for (const auto& entry : archive->entries()) {
                if (entry.name.size() < kExtensionLength ||
                    entry.name.substr(entry.name.size() - kExtensionLength) != ".mta" ||
                    !checked.insert(entry.key).second)
                    continue;

                auto material = assets.material(entry.key);
                if (!material) continue;

                bool found = false;
                for (const auto& layer : material->layers) {
                    for (u32 slot : layer.textureSlots) found |= slot == textureKey;
                }

                if (found) std::printf("material video texture %s (%08X)\n", entry.name.c_str(), entry.key);
            }
        }

        const auto inspect = [&](const auto& instance) {
            for (u32 materialKey : instance.partMaterials) {
                auto material = materialKey ? assets.material(materialKey) : nullptr;
                if (!material) continue;

                bool found = false;
                for (const auto& layer : material->layers) {
                    for (u32 slot : layer.textureSlots) found |= slot == textureKey;
                }

                if (!found) continue;

                auto mesh = assets.mesh(instance.meshKey);
                const auto center =
                    instance.transform.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);

                std::printf("diffuse %-32s %-32s at %.3f %.3f %.3f\n", library.nameOf(instance.objectKey).c_str(),
                            library.nameOf(materialKey).c_str(), center.x, center.y, center.z);
            }
        };

        for (const auto& instance : scene.instances) inspect(instance);
        for (const auto& instance : scene.hiddenInstances) inspect(instance);
    }

    // The totals: the meshes, materials and textures the scene's instances use
    std::set<u32> meshes;
    std::set<u32> materials;
    size_t triangles = 0;
    size_t textured = 0;
    size_t untextured = 0;
    size_t alpha[kAlphaModeCount] = {};

    for (const auto& instance : scene.instances) {
        if (meshes.insert(instance.meshKey).second)
            triangles += assets.mesh(instance.meshKey)->render.indices.size() / kIndicesPerTriangle;

        for (u32 materialKey : instance.partMaterials) {
            if (!materialKey || !materials.insert(materialKey).second) continue;

            auto material = assets.material(materialKey);
            if (!material) continue;

            alpha[int(material->alpha())]++;

            // (the counter to bump is picked by the result: kept as the one expression of the original)
            (material->diffuseKey() && assets.texture(material->diffuseKey()) ? textured : untextured)++;
        }
    }

    auto sceneBuiltTime = std::chrono::steady_clock::now();
    auto millisecondsBetween = [](auto from, auto to) {
        return (long)std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count();
    };

    std::printf("objects %zu, instances %zu, without mesh %zu, failed %zu; prefab groups %zu with %zu members, "
                "hierarchy children %zu (%zu without their father), helper meshes %zu, hidden %zu\n",
                scene.objectCount, scene.instances.size(), scene.objectsWithoutMesh, scene.objectsFailed, scene.groups,
                scene.groupMembers, scene.hierarchyChildren, scene.fatherlessChildren, scene.helperMeshes,
                scene.hiddenObjects);
    std::printf("unique meshes %zu (%zu triangles), materials %zu: textured %zu, untextured %zu; "
                "opaque %zu, mask %zu, blend %zu\n",
                meshes.size(), triangles, materials.size(), textured, untextured, alpha[0], alpha[1], alpha[2]);

    size_t dynamicLightmapped = 0;  // dynamic (state 3 or more) with a lightmap: the exe takes SH (0x5297C0)
    for (const auto& instance : scene.instances)
        dynamicLightmapped += instance.lightmapKey && instance.dynamicState >= kFirstShDynamicState;
    std::printf("lightmap lists %zu, instances with a lightmap %zu of %zu (%zu of them dynamic)\n", scene.lightmapLists,
                scene.instancesWithLightmap, scene.instances.size(), dynamicLightmapped);

    size_t byType[kLightTypeSlots] = {};
    size_t shadowed = 0;
    size_t withSh = 0;

    for (const auto& sceneLight : scene.lights) {
        byType[u8(sceneLight.light->type) & kLightTypeMask]++;
        if (sceneLight.light->flags & LyN::K3D::LightFlags::kCastShadows) shadowed++;
    }

    for (const auto& instance : scene.instances) withSh += instance.hasSh;

    // the probe clouds with their precomputed-light groups (the influence's +0x39)
    std::string clouds = scene.probeClouds.empty() ? "no" : "yes, groups";
    for (const auto& cloud : scene.probeClouds) clouds += Gear::format(" %u", unsigned(cloud.light->shGroup));
    std::printf("lights %zu (omni %zu, spot %zu, box %zu, env %zu, area %zu), casting shadows %zu, bake-only %zu; "
                "probe cloud %s, instances with SH %zu\n",
                scene.lights.size(), byType[kLightTypeOmni], byType[kLightTypeSpot], byType[kLightTypeBox],
                byType[kLightTypeEnvFirst] + byType[kLightTypeEnvSecond] + byType[kLightTypeEnvThird],
                byType[kLightTypeArea], shadowed, scene.bakeOnlyLights, clouds.c_str(), withSh);

    // ZD_LIST_LIGHTS: every light with its position, direction, colour, radii, cone and sectors, and the environment
    // data of the environment lights
    if (Gear::switchGet("ZD_LIST_LIGHTS")) {
        for (const auto& sceneLight : scene.lights) {
            const LyN::K3D::Light& light = *sceneLight.light;
            auto colour = light.rgb();
            std::string sectors;

            for (u8 i = 0; i < sceneLight.sectors.count; i++)
                sectors += Gear::format("%s%u", i ? "," : "", sceneLight.sectors.sector[i]);
            std::printf(
                "  %-28s type %2u flags %08X pos %7.2f %7.2f %6.2f dir %5.2f %5.2f %5.2f rgb %.2f %.2f %.2f x%.2f "
                "near %.2f far %.2f cone %.2f-%.2f nAtt %.2f shadow lod %.2f shaft %.2f %.2f %.2f sectors %s "
                "render mask %08X viewports %08X light mask %02X\n",
                assets.library().nameOf(sceneLight.objectKey).c_str(), unsigned(light.type), light.flags,
                sceneLight.position.x, sceneLight.position.y, sceneLight.position.z, sceneLight.direction.x,
                sceneLight.direction.y, sceneLight.direction.z, colour.x, colour.y, colour.z, light.multiplier,
                light.nearRadius, light.farRadius, light.littleAlpha, light.bigAlpha, light.normalAttFactor,
                light.shadowLodDist, light.shaft[0], light.shaft[1], light.shaft[2], sectors.c_str(),
                light.editableRenderMask, light.viewportVisibility, unsigned(light.lightMask));

            if (light.type >= LyN::K3D::LightType::BoxEnv && light.type <= LyN::K3D::LightType::InfiniteEnv) {
                const LyN::K3D::EnvData& environment = light.env;
                std::printf(
                    "      environment: cubemap %08X (%s), twist %.2f, capture offset %.2f %.2f %.2f distance %.1f "
                    "background %08X, filter %.3f contrast %.3f pivot %.3f saturation %.3f, render mask %04X\n",
                    environment.cubemap,
                    environment.cubemap ? assets.library().nameOf(environment.cubemap).c_str() : "captured at run time",
                    environment.twist, environment.offset.x, environment.offset.y, environment.offset.z,
                    environment.cullDistance, environment.background, environment.filter, environment.contrast,
                    environment.contrastPivot, environment.saturation, light.editableRenderMask);
            }
        }
    }

    // the render settings, the world modifiers and the render parameters
    printRenderSettings(assets, scene);

    // ZD_PROBE="x,y,z": the instances whose world bounds contain the point, with their materials.
    if (const char* probeText = Gear::switchGet("ZD_PROBE")) {
        Gear::Vec3 point{};
        std::sscanf(probeText, "%f,%f,%f", &point.x, &point.y, &point.z);

        const auto& library = assets.library();
        for (const auto& instance : scene.instances) {
            auto mesh = assets.mesh(instance.meshKey);
            Gear::Vec3 lo{kBoxStart, kBoxStart, kBoxStart};
            Gear::Vec3 hi{-kBoxStart, -kBoxStart, -kBoxStart};

            for (int i = 0; i < kBoxCornerCount; i++) {
                Gear::Vec3 corner{(i & 1) ? mesh->render.boundsMax.x : mesh->render.boundsMin.x,
                                  (i & 2) ? mesh->render.boundsMax.y : mesh->render.boundsMin.y,
                                  (i & 4) ? mesh->render.boundsMax.z : mesh->render.boundsMin.z};
                Gear::Vec3 worldCorner = instance.transform.transformPoint(corner);

                lo = {std::min(lo.x, worldCorner.x), std::min(lo.y, worldCorner.y), std::min(lo.z, worldCorner.z)};
                hi = {std::max(hi.x, worldCorner.x), std::max(hi.y, worldCorner.y), std::max(hi.z, worldCorner.z)};
            }

            const f32 margin = kFlatMeshMargin;  // flat meshes
            if (point.x < lo.x - margin || point.y < lo.y - margin || point.z < lo.z - margin ||
                point.x > hi.x + margin || point.y > hi.y + margin || point.z > hi.z + margin)
                continue;

            std::printf("%s (%s), lightmap %s, dynamic state %u, bounds %.1f %.1f %.1f .. %.1f %.1f %.1f\n",
                        library.nameOf(instance.objectKey).c_str(), library.nameOf(instance.meshKey).c_str(),
                        library.nameOf(instance.lightmapKey).c_str(), instance.dynamicState, lo.x, lo.y, lo.z, hi.x,
                        hi.y, hi.z);

            if (instance.lightmapKey) {
                if (auto lightmapTexture = assets.texture(instance.lightmapKey)) {
                    const auto& desc = lightmapTexture->desc;
                    std::printf("  lightmap scale %.3f %.3f %.3f, offset %.3f %.3f %.3f\n", desc.colorScale[0],
                                desc.colorScale[1], desc.colorScale[2], desc.colorOffset[0], desc.colorOffset[1],
                                desc.colorOffset[2]);
                }
            }

            if (mesh->render.hasColor) {
                f32 minimum[kColourChannelCount] = {1, 1, 1, 1};
                f32 maximum[kColourChannelCount] = {};
                f32 average[kColourChannelCount] = {};

                for (const auto& vertex : mesh->render.vertices) {
                    for (int channel = 0; channel < kColourChannelCount; channel++) {
                        minimum[channel] = std::min(minimum[channel], vertex.color[channel]);
                        maximum[channel] = std::max(maximum[channel], vertex.color[channel]);
                        average[channel] += vertex.color[channel] / f32(mesh->render.vertices.size());
                    }
                }

                std::printf("  colour 0 over %zu vertices: min %.2f %.2f %.2f %.2f, max %.2f %.2f %.2f %.2f, "
                            "mean %.2f %.2f %.2f %.2f\n",
                            mesh->render.vertices.size(), minimum[0], minimum[1], minimum[2], minimum[3], maximum[0],
                            maximum[1], maximum[2], maximum[3], average[0], average[1], average[2], average[3]);
            }

            for (u32 materialKey : instance.partMaterials) {
                auto material = materialKey ? assets.material(materialKey) : nullptr;
                if (!material) continue;

                std::printf("  %s\n", library.nameOf(materialKey).c_str());
                for (const auto& layer : material->layers) {
                    f32 multiplier[4];
                    layer.diffuseMultiplier(multiplier);
                    std::printf("    %s v%u flags %08X mul %.2f %.2f %.2f:", layer.className.c_str(),
                                layer.classVersion, layer.classFlags, multiplier[0], multiplier[1], multiplier[2]);

                    for (size_t slot = 0; slot < layer.textureSlots.size(); slot++) {
                        bool enabled = slot >= layer.slotParams.size() || layer.slotParams[slot].enabled;
                        if (layer.textureSlots[slot])
                            std::printf(" [%zu]%s%s", slot, library.nameOf(layer.textureSlots[slot]).c_str(),
                                        enabled ? "" : " (off)");
                    }

                    std::printf("\n");
                    if (layer.className == "CrackDirt") {
                        const auto& crackDirt = layer.crackDirt;
                        std::printf(
                            "    alpha %.2f, blend %u, fade %.0f-%.0f, hardness %.2f +/- %.2f, uv scale %.2f %.2f\n",
                            crackDirt.alpha, crackDirt.blendMode, crackDirt.fadeNear, crackDirt.fadeFar,
                            crackDirt.hardnessCenter, crackDirt.hardnessWidth, crackDirt.uvScale[0],
                            crackDirt.uvScale[1]);
                    }
                }
            }
        }
    }

    // ZD_LIST_FLARES: every lens flare with its box, its size in the world, its flags and its elements
    if (Gear::switchGet("ZD_LIST_FLARES")) {
        for (const auto& sceneFlare : scene.lensFlares) {
            std::printf("flare %-40s at %7.1f %7.1f %6.1f, %zu elements, box %.1f %.1f %.1f .. %.1f %.1f %.1f\n",
                        assets.library().nameOf(sceneFlare.objectKey).c_str(), sceneFlare.position.x,
                        sceneFlare.position.y, sceneFlare.position.z, sceneFlare.flare->elements.size(),
                        sceneFlare.flare->boxMin[0], sceneFlare.flare->boxMin[1], sceneFlare.flare->boxMin[2],
                        sceneFlare.flare->boxMax[0], sceneFlare.flare->boxMax[1], sceneFlare.flare->boxMax[2]);
            {
                const Gear::Mat4& transform = sceneFlare.transform;

                // the length of the transform's axis `axis` (a row of its first three)
                auto axisScale = [&](int axis) {
                    return std::sqrt(transform.m[axis * 4] * transform.m[axis * 4] +
                                     transform.m[axis * 4 + 1] * transform.m[axis * 4 + 1] +
                                     transform.m[axis * 4 + 2] * transform.m[axis * 4 + 2]);
                };

                std::printf("  object scale %.3f %.3f %.3f: box size in the world %.2f x %.2f x %.2f m\n", axisScale(0),
                            axisScale(1), axisScale(2),
                            (sceneFlare.flare->boxMax[0] - sceneFlare.flare->boxMin[0]) * axisScale(0),
                            (sceneFlare.flare->boxMax[1] - sceneFlare.flare->boxMin[1]) * axisScale(1),
                            (sceneFlare.flare->boxMax[2] - sceneFlare.flare->boxMin[2]) * axisScale(2));
            }

            std::printf("  flags %X, intensity %.2f, fade in %.1f..%.1f, out %.1f..%.1f\n", sceneFlare.flare->flags,
                        sceneFlare.flare->intensity, sceneFlare.flare->fadeIn[0], sceneFlare.flare->fadeIn[1],
                        sceneFlare.flare->fadeOut[0], sceneFlare.flare->fadeOut[1]);

            for (const auto& element : sceneFlare.flare->elements) {
                std::printf("  %-20s dirt %-18s flags %2X blend %2u size %5.2f %5.2f pos %5.2f edge %4.1f "
                            "intensity %5.2f colour %06X alpha %4.2f %4.2f aspect %5.2f %5.2f rot %.0f\n",
                            assets.library().nameOf(element.texture).c_str(),
                            element.dirt ? assets.library().nameOf(element.dirt).c_str() : "-", element.flags,
                            element.blend, element.size[0], element.size[1], element.position, element.edgeFade,
                            element.intensity, element.color & kRgbMask, element.alpha[0], element.alpha[1],
                            element.aspect[0], element.aspect[1], element.rotation);
            }
        }
    }

    // ZD_LIST_SFX=1 (or =text to filter by object or material name): every draw whose material
    // has a SplashRabbids or Refraction layer or more than one layer, with each layer's parameters.
    if (const char* filter = Gear::switchGet("ZD_LIST_SFX")) {
        const auto& library = assets.library();
        const bool all = std::strcmp(filter, "1") == 0;

        for (const auto& instance : scene.instances) {
            auto mesh = assets.mesh(instance.meshKey);
            for (size_t partIndex = 0;
                 partIndex < mesh->render.parts.size() && partIndex < instance.partMaterials.size(); partIndex++) {
                auto material =
                    instance.partMaterials[partIndex] ? assets.material(instance.partMaterials[partIndex]) : nullptr;
                if (!material) continue;

                bool splash = false;
                for (const auto& layer : material->layers)
                    splash |= layer.className == "SplashRabbids" || layer.className == "Refraction";
                if (!splash && material->layers.size() < 2) continue;

                const std::string objectName = library.nameOf(instance.objectKey);
                const std::string materialName = library.nameOf(instance.partMaterials[partIndex]);
                if (!all && objectName.find(filter) == std::string::npos &&
                    materialName.find(filter) == std::string::npos)
                    continue;

                Gear::Vec3 centre =
                    instance.transform.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);
                std::printf("%-40s %-36s at %7.1f %7.1f %6.1f%s%s\n", objectName.c_str(), materialName.c_str(),
                            centre.x, centre.y, centre.z, mesh->render.hasColor ? "" : " (no vertex colours)",
                            instance.lightmapKey ? " (lightmap)" : "");

                for (const auto& layer : material->layers) {
                    std::printf("    %-13s %-30s%s group %u", layer.className.c_str(), layer.name.c_str(),
                                layer.inactive ? " INACTIVE" : "", layer.groupId);
                    if (layer.isClass("BasicRabbids")) {
                        std::printf(" v%u flags %06X blend %u colour %.2f %.2f %.2f %.2f x %.2f rim %.2f %.2f %.2f "
                                    "cube %.2f rgbao %u",
                                    layer.classVersion, layer.classFlags, layer.blendMode, layer.slotParams[0].color[0],
                                    layer.slotParams[0].color[1], layer.slotParams[0].color[2],
                                    layer.slotParams[0].color[3], layer.slotParams[0].intensity, layer.rim[0],
                                    layer.rim[1], layer.rim[2], layer.rim[3], layer.rgbaoMode);
                    }

                    if (layer.isClass("SplashRabbids")) {
                        const auto& splashParams = layer.splash;
                        std::printf(
                            " blend %u flags %06X colour %.2f %.2f %.2f %.2f self-illum %.2f depth %.2f spec %.2f/%.0f "
                            "cube %.2f/%.2f anim %.0fx%.0f @%.2f near %.2f ang %.2f refract %.3f%s",
                            splashParams.blendMode, splashParams.flags, layer.slotParams[0].color[0],
                            layer.slotParams[0].color[1], layer.slotParams[0].color[2], layer.slotParams[0].color[3],
                            splashParams.selfIllum, splashParams.depthFactor, splashParams.specIntensity,
                            splashParams.specPower, splashParams.cubeIntensity, splashParams.cubeBlur,
                            splashParams.animColumns, splashParams.animLines, splashParams.animSpeed,
                            splashParams.nearFade, splashParams.angularFade, splashParams.refractionIntensity,
                            splashParams.onlyRefract ? " only" : "");

                        for (int curveIndex = 0; curveIndex < 4; curveIndex++) {
                            if (splashParams.curves[curveIndex].key)
                                std::printf(" curve%d %s", curveIndex,
                                            library.nameOf(splashParams.curves[curveIndex].key).c_str());
                        }

                        std::printf(" U %.3f V %.3f", splashParams.curves[2].value, splashParams.curves[3].value);
                        for (int uvIndex = 0; uvIndex < 3; uvIndex++) {
                            for (const auto& uvModifier : splashParams.uv[uvIndex].modifiers)
                                std::printf(" uv%d:mod%u(%.2f %.2f)", uvIndex, uvModifier.type, uvModifier.value[0],
                                            uvModifier.value[1]);
                        }
                    }

                    if (layer.isClass("Refraction")) {
                        const auto& refraction = layer.refraction;
                        std::printf(" v%u intensity %.3f alpha mask %u anim %u (%.1f columns @%.2f)",
                                    layer.classVersion, refraction.intensity, refraction.alphaMask,
                                    refraction.animFlags, refraction.animColumns, refraction.animSpeed);

                        for (int uvIndex = 0; uvIndex < 2; uvIndex++) {
                            for (const auto& uvModifier : refraction.uv[uvIndex].modifiers)
                                std::printf(" uv%d:mod%u(%.3f %.3f)", uvIndex, uvModifier.type, uvModifier.value[0],
                                            uvModifier.value[1]);
                        }
                    }

                    for (size_t slot = 0; slot < layer.textureSlots.size(); slot++) {
                        bool enabled = slot >= layer.slotParams.size() || layer.slotParams[slot].enabled;
                        if (layer.textureSlots[slot])
                            std::printf(" [%zu]%s%s", slot, library.nameOf(layer.textureSlots[slot]).c_str(),
                                        enabled ? "" : " (off)");
                    }

                    std::printf("\n");
                }
            }
        }
    }

    // ZD_FIND=text: instances whose object or mesh name contains the text, with their centres.
    if (const char* findText = Gear::switchGet("ZD_FIND")) {
        const auto& library = assets.library();
        for (const auto& instance : scene.instances) {
            std::string objectName = library.nameOf(instance.objectKey);
            std::string meshName = library.nameOf(instance.meshKey);
            if (objectName.find(findText) == std::string::npos && meshName.find(findText) == std::string::npos)
                continue;

            auto mesh = assets.mesh(instance.meshKey);
            Gear::Vec3 centre =
                instance.transform.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);
            const Gear::Mat4& transform = instance.transform;
            const f32 scaleX = std::sqrt(transform.m[0] * transform.m[0] + transform.m[1] * transform.m[1] +
                                         transform.m[2] * transform.m[2]);
            const f32 scaleY = std::sqrt(transform.m[4] * transform.m[4] + transform.m[5] * transform.m[5] +
                                         transform.m[6] * transform.m[6]);
            const f32 scaleZ = std::sqrt(transform.m[8] * transform.m[8] + transform.m[9] * transform.m[9] +
                                         transform.m[10] * transform.m[10]);
            std::string sectors;

            for (u8 i = 0; i < instance.sectors.count; i++)
                sectors += Gear::format("%s%u", i ? "," : "", instance.sectors.sector[i]);
            std::printf("found %-44s %-40s at %7.1f %7.1f %6.1f scale %.2f %.2f %.2f draw mask %08X flags %X zList %u "
                        "viewports %08X sectors %s\n",
                        objectName.c_str(), meshName.c_str(), centre.x, centre.y, centre.z, scaleX, scaleY, scaleZ,
                        instance.drawMask, instance.instanceFlags, instance.zList, instance.viewportVisibility,
                        sectors.c_str());
        }
    }

    // ZD_SECTORS=1: the loaded sectors, their boxes, visible lists and portals, and how many
    // instances each holds. ZD_SECTOR_CAMERA=x,y,z,yawDeg,pitchDeg[,fovDeg[,aspect]]: the
    // sectors a view from there reaches (K3D/Visibility.h) and the instances it keeps.
    if (Gear::switchGet("ZD_SECTORS")) {
        scene.sectors.print();

        std::map<u16, size_t> perSector;
        for (const auto& instance : scene.instances) {
            for (u8 i = 0; i < instance.sectors.count; i++) perSector[instance.sectors.sector[i]]++;
        }

        for (auto [sector, count] : perSector)
            std::printf("  %4zu instances in %s (%u)\n", count, scene.sectors.name(sector).c_str(), sector);

        // The objects placed outside every sector: in sector 0 (drawn from everywhere), or only
        // in the sectors their exceptions add
        size_t inZero = 0;
        for (const auto& sectorless : scene.sectorless)
            inZero += sectorless.sectors.count == 1 && sectorless.sectors.sector[0] == 0;
        std::printf("objects in no sector: %zu, %zu of them in sector 0, %zu only in their exceptions' sectors\n",
                    scene.sectorless.size(), inZero, scene.sectorless.size() - inZero);

        for (const auto& sectorless : scene.sectorless) {
            if (sectorless.sectors.count == 1 && sectorless.sectors.sector[0] == 0) continue;

            std::string names;
            for (u8 i = 0; i < sectorless.sectors.count; i++)
                names += (i ? ", " : "") + scene.sectors.name(sectorless.sectors.sector[i]);
            std::printf("  %-48s at %8.1f %8.1f %7.1f only in %s\n",
                        assets.library().nameOf(sectorless.objectKey).c_str(), sectorless.point.x, sectorless.point.y,
                        sectorless.point.z, names.c_str());
        }
    }

    // ZD_OCCLUDERS=1: the occluders the worlds place (component class 35): polygon in the world, sectors, whether
    // registered with the visibility manager (K3D/Occluder/)
    if (Gear::switchGet("ZD_OCCLUDERS")) {
        size_t registered = 0;
        for (const auto& occluder : scene.occluders) {
            registered += occluder.registered;

            std::string names;
            for (u8 i = 0; i < occluder.sectors.count; i++)
                names += (i ? ", " : "") + scene.sectors.name(occluder.sectors.sector[i]);
            std::printf("occluder %-44s %zu points%s in %s\n", assets.library().nameOf(occluder.objectKey).c_str(),
                        occluder.polygon.size(), occluder.registered ? ", registered" : ", not registered",
                        names.c_str());

            for (const auto& point : occluder.polygon)
                std::printf("    %9.2f %9.2f %9.2f\n", point.x, point.y, point.z);
        }

        std::printf("occluders: %zu placed, %zu registered\n", scene.occluders.size(), registered);
    }

    if (const char* cameraText = Gear::switchGet("ZD_SECTOR_CAMERA")) {
        f32 x = 0;
        f32 y = 0;
        f32 z = 0;
        f32 yaw = 0;
        f32 pitch = 0;
        f32 fov = kDefaultFieldOfViewDegrees;
        f32 aspect = kDefaultAspectRatio;

        std::sscanf(cameraText, "%f,%f,%f,%f,%f,%f,%f", &x, &y, &z, &yaw, &pitch, &fov, &aspect);

        const f32 degreesToRadians = 3.14159265f / 180.0f;
        const Gear::Vec3 eye{x, y, z};
        const Gear::Vec3 forward{std::cos(pitch * degreesToRadians) * std::cos(yaw * degreesToRadians),
                                 std::cos(pitch * degreesToRadians) * std::sin(yaw * degreesToRadians),
                                 std::sin(pitch * degreesToRadians)};
        const Gear::Mat4 viewProjection =
            Gear::Mat4::perspective(fov * degreesToRadians, aspect, kCameraNearPlane, kCameraFarPlane) *
            Gear::Mat4::lookAt(eye, eye + forward, {0, 0, 1});
        LyN::K3D::SectorView view;
        LyN::K3D::SectorCamera camera =
            LyN::K3D::SectorCamera::fromViewProj(viewProjection, eye, kCameraNearPlane, kCameraFarPlane);
        LyN::K3D::OcclusionView occlusion;

        if (scene.sectors.occluderCount() > 0 && !Gear::switchGet("ZD_NO_OCCLUDERS")) {
            const Gear::Vec3 right = Gear::normalize(Gear::cross(forward, {0, 0, 1}));
            const Gear::Vec3 up = Gear::cross(right, forward);
            const f32 eyeComponents[3] = {eye.x, eye.y, eye.z};
            const f32 rightComponents[3] = {right.x, right.y, right.z};
            const f32 upComponents[3] = {up.x, up.y, up.z};
            const f32 forwardComponents[3] = {forward.x, forward.y, forward.z};

            occlusion = LyN::K3D::occlusionViewForCamera(
                eyeComponents, rightComponents, upComponents, forwardComponents, fov * degreesToRadians, aspect,
                kCameraNearPlane, kCameraFarPlane, camera.frustum.planes[0].data(), camera.farDistance);
            camera.occlusion = &occlusion;
        }

        scene.sectors.traverse(camera, view);

        size_t withGroups = 0;
        for (const auto& sectorPair : view.pairs) withGroups += !sectorPair.groups.empty();
        std::printf("sector view: %s; %zu pairs (%zu with occluder groups), %zu volumes\n",
                    scene.sectors.describe(view).c_str(), view.pairs.size(), withGroups, view.volumes.size());

        for (size_t sectorIndex = 0; sectorIndex < view.first.size(); sectorIndex++) {
            if (view.first[sectorIndex] < 0) continue;

            size_t pairs = 0;
            for (i32 pairIndex = view.first[sectorIndex]; pairIndex >= 0;
                 pairIndex = view.pairs[size_t(pairIndex)].next)
                pairs++;

            size_t instancesInSector = 0;
            size_t kept = 0;
            for (const auto& instance : scene.instances) {
                if (!instance.sectors.contains(u16(sectorIndex))) continue;

                instancesInSector++;
                auto mesh = assets.mesh(instance.meshKey);
                const Gear::Vec3 centre =
                    instance.transform.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);
                f32 radiusSquared = 0;

                for (const auto& vertex : mesh->render.vertices) {
                    const Gear::Vec3 offset = Gear::Vec3{vertex.position[0], vertex.position[1], vertex.position[2]} -
                                              (mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f;
                    radiusSquared = std::max(radiusSquared, Gear::dot(offset, offset));
                }

                LyN::K3D::SectorList only;
                only.sector[0] = u16(sectorIndex);
                kept += view.accepts(only, centre, std::sqrt(radiusSquared));
            }

            std::printf("  %-32s (%3zu) through %zu volume(s): %zu of its %zu instances in view\n",
                        scene.sectors.name(u16(sectorIndex)).c_str(), sectorIndex, pairs, kept, instancesInSector);
        }

        size_t drawn = 0;
        for (const auto& instance : scene.instances) {
            auto mesh = assets.mesh(instance.meshKey);
            const Gear::Vec3 localCentre = (mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f;
            f32 radiusSquared = 0;

            for (const auto& vertex : mesh->render.vertices) {
                const Gear::Vec3 offset =
                    Gear::Vec3{vertex.position[0], vertex.position[1], vertex.position[2]} - localCentre;
                radiusSquared = std::max(radiusSquared, Gear::dot(offset, offset));
            }

            drawn += view.accepts(instance.sectors, instance.transform.transformPoint(localCentre),
                                  std::sqrt(radiusSquared));
        }

        std::printf("instances kept: %zu of %zu\n", drawn, scene.instances.size());

        // The lights whose sectors weren't reached, with their sectors
        for (const auto& sceneLight : scene.lights) {
            if (view.sees(sceneLight.sectors)) continue;

            std::string sectors;
            for (u8 i = 0; i < sceneLight.sectors.count; i++)
                sectors += Gear::format("%s%u", i ? "," : "", sceneLight.sectors.sector[i]);
            std::printf("  light left out: %-36s type %2u at %7.2f %7.2f %6.2f far %.2f, sectors %s\n",
                        assets.library().nameOf(sceneLight.objectKey).c_str(), unsigned(sceneLight.light->type),
                        sceneLight.position.x, sceneLight.position.y, sceneLight.position.z,
                        sceneLight.light->farRadius, sectors.c_str());
        }
    }

    // ZD_DUMP_VERTS=text: the world-space triangles of the instances whose object name contains
    // the text, as "o <name>" then "t x y z x y z x y z" lines (for measuring decals against walls).
    if (const char* dumpText = Gear::switchGet("ZD_DUMP_VERTS")) {
        const auto& library = assets.library();
        for (const auto& instance : scene.instances) {
            const std::string objectName = library.nameOf(instance.objectKey);
            if (objectName.find(dumpText) == std::string::npos) continue;

            auto mesh = assets.mesh(instance.meshKey);
            std::printf("o %s\n", objectName.c_str());

            const auto& vertices = mesh->render.vertices;
            for (size_t i = 0; i + 2 < mesh->render.indices.size(); i += kIndicesPerTriangle) {
                std::printf("t");
                for (int corner = 0; corner < 3; corner++) {
                    const auto& position = vertices[mesh->render.indices[i + corner]].position;
                    const Gear::Vec3 world = instance.transform.transformPoint({position[0], position[1], position[2]});
                    std::printf(" %.5f %.5f %.5f", world.x, world.y, world.z);
                }

                std::printf("\n");
            }
        }
    }

    // ZD_LIST_DECALS: every CrackDirt draw, with its vertex alpha range.
    if (Gear::switchGet("ZD_LIST_DECALS")) {
        const auto& library = assets.library();
        for (const auto& instance : scene.instances) {
            auto mesh = assets.mesh(instance.meshKey);
            for (size_t partIndex = 0;
                 partIndex < mesh->render.parts.size() && partIndex < instance.partMaterials.size(); partIndex++) {
                auto material =
                    instance.partMaterials[partIndex] ? assets.material(instance.partMaterials[partIndex]) : nullptr;
                const char* filter = Gear::switchGet("ZD_LIST_DECALS");
                bool byName = filter[0] != '1' &&
                              library.nameOf(instance.partMaterials[partIndex]).find(filter) != std::string::npos;

                if (!material || (!material->crackDirt() && !byName)) continue;

                const auto& part = mesh->render.parts[partIndex];
                f32 lo = 1;
                f32 hi = 0;

                for (u32 i = 0; i < part.indexCount; i++) {
                    f32 alphaValue = mesh->render.vertices[mesh->render.indices[part.firstIndex + i]].color[3];
                    lo = std::min(lo, alphaValue);
                    hi = std::max(hi, alphaValue);
                }

                Gear::Vec3 centre =
                    instance.transform.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);
                std::printf("decal %-40s %-36s at %7.1f %7.1f %6.1f, vertex alpha %.2f-%.2f%s\n",
                            library.nameOf(instance.objectKey).c_str(),
                            library.nameOf(instance.partMaterials[partIndex]).c_str(), centre.x, centre.y, centre.z, lo,
                            hi, mesh->render.hasColor ? "" : " (no colours)");
            }
        }
    }

    std::printf("focus %.1f %.1f %.1f; library %ld ms, scene + assets %ld ms\n", scene.focus.x, scene.focus.y,
                scene.focus.z, millisecondsBetween(startTime, libraryLoadedTime),
                millisecondsBetween(libraryLoadedTime, sceneBuiltTime));
    return 0;
}
