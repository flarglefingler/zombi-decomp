// Scene (source): the asset loader, and the assembly of a scene from the worlds' objects.
//  - Assets: the key -> parsed file loader (meshes, materials, textures, lights, curves, lens flares, occluders,
//    particle volumes, visual instances) over the BigFile library, with the generation counters that let a level
//    state's unused entries go (AssetCache, in the header). A key that fails to load is logged once and stays failed.
//  - buildScene: reads the worlds (the kit worlds first), follows their objects and prefab groups, works out each
//    object's transform, render and apply state, its sectors and every component the engine needs (visuals, lights,
//    flares, occluders, particles, render parameters, sound, collision, MOTION, the gamecode's objects), and samples
//    the probe clouds for the dynamic instances. sampleProbeClouds is 0x4D0570's cloud search.
// Was: scene.cpp
// Specified by: docs/formats/world.md, docs/formats/lighting.md, docs/formats/visual.md, docs/engine.md (scene
// assembly).

#include "K3D/Scene.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <unordered_map>
#include <functional>
#include <cstring>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "K3D/ObjectVolume.h"
#include "K3D/SectorItems.h"
#include "Events/EventModifier.h"
#include "Objects/Object.h"
#include "World/WorldGroup.h"
#include "World/World.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::K3D {

namespace {

// The coded log lines of this file (Gear::logCoded, tag "K3D"; docs/after-finishing/lyn-log-codes.md)
constexpr int kLogAssetUnreadable = 9001;         // Warning: a keyed asset failed to load (logged once per key)
constexpr int kLogWorldUnreadable = 9001;  // Error: a world failed to load (the same number, another severity)
constexpr int kLogModifierUnreadable = 9002;  // a world's modifier (.lml, .rdp) failed to load
constexpr int kLogKitWorldUnreadable = 9003;  // a kit world failed to load
constexpr int kLogGroupUnreadable = 9004;  // a prefab group failed to load
constexpr int kLogObjectUnreadable = 9005;  // an object failed to load or to be placed
constexpr int kLogRenderParamsUnreadable = 9006;  // an object's render-parameter volume failed to load
constexpr int kLogEventObjectUnreadable = 9007;  // an object's event modifier failed to load
constexpr int kLogEventTracksUnreadable = 9008;  // a light object's event tracks failed to load

// A resource file starts with a 0x18-byte header whose last bytes hold the tag (MAT_, MDF_, LML, RDP, TRE_...):
// four letters, or three followed by a zero byte
constexpr size_t kResourceHeaderSize = 0x18;
constexpr size_t kResourceTagOffset = 0x14;
constexpr size_t kResourceTagLength = 4;

// The object components the scene tells apart that Objects/Object.h has no name for (reference roles, as its list)
constexpr u32 kComponentAnimation = 14;  // .ani: a placed ANI must initialize and run even without AI
constexpr u32 kComponentSoundKit = 22;  // sound kit (the sound objects are zones 19, kits 22 and fields 23)
constexpr u32 kComponentSoundField = 23;  // sound field
constexpr u32 kComponentNavigationActor = 0x51;  // NMOB: must register before navigation Attach

// Flag bits of the files the scene reads
// The header's mu32_Flags bit 2 of a .lig, .lns or .vii: its modifier renders
// from the start (0x63EBC0 leaves the render flag 8 clear without it)
constexpr u32 kModifierRendersAtStart = 4;
constexpr u32 kGroupFlagMemberRenders = 4;  // the group's flag a member's render state needs (0x632D10)
constexpr u32 kGroupFlagMemberApplies = 1;  // the group's flag a member's apply state needs (0x632BA0)
constexpr u16 kTrackPlayOnLoad = 0x100;  // an event track's flag: the track runs from load (0x6FF6B0 copies it)

// [I] .obj +0x50 list bit 5 (weather uses bits 5 and 6): its particle
// system is started and driven by gamecode
constexpr u16 kListFlagGamecodeParticles = 0x20;

// Values of the object's own bytes
constexpr u8 kSpecialObjectSectorBox = 30;  // mu8_SpecialObject 30: a sector box (helper geometry, never drawn)
constexpr u8 kDynamicStateTakesSh = 3;  // mu8_DynamicState: 3 or more takes SH (0x529FF0); lower takes its lightmap

// A mesh part's material id past the material list's end (0x4EAAA0): the default material, [I] not drawn
constexpr u16 kDefaultMaterialId = 0xFFFF;

// A LOD set's levels (LodSet::levels): level 0 is the instance's own mesh
constexpr int kLodLevelCount = 6;

// Gear::Mat4 floats: the 16 of a matrix, where its translation row and its Y axis start (rows = axes)
constexpr size_t kMatrixFloatCount = 16;
constexpr size_t kMatrixTranslation = 12;
constexpr size_t kMatrixYAxis = 4;

// Lightmap::rnmKeys[1] and [2] are an RNM entry's slots 2 and 3 (stages 10 and 11): the copy ends at [3]
constexpr size_t kRnmKeysEnd = 3;

// Whether a resource file's header carries `tag` (a three-letter tag is followed by a zero byte)
bool hasTag(const std::vector<u8>& bytes, const char* tag) {
    return bytes.size() >= kResourceHeaderSize &&
           std::memcmp(bytes.data() + kResourceTagOffset, tag, std::strlen(tag)) == 0 &&
           (std::strlen(tag) == kResourceTagLength || bytes[kResourceTagOffset + std::strlen(tag)] == 0);
}

// world -> its .mdf (modifier list) -> .lml (lightmap list) and .rdp (world-wide render
// parameters, reference role 0x10028: component class 40 with flag 0x10000)
void collectWorldModifiers(const LyN::BigFile::Library& library, const LyN::World::World& world,
                           LightmapList& lightmaps, size_t& lightmapListCount,
                           std::vector<SceneRenderParams>& renderParams) {
    for (const LyN::Resource::Ref& ref : world.refs) {
        auto modifierListBytes = library.read(ref.key);
        if (!modifierListBytes || !hasTag(*modifierListBytes, "MDF_")) continue;

        // keep alive: the loop borrows its refs
        const LyN::Resource::Resource modifierList(std::move(*modifierListBytes));
        for (const LyN::Resource::Ref& modifierRef : modifierList.refs()) {
            auto bytes = library.read(modifierRef.key);
            if (!bytes) continue;

            try {
                if (hasTag(*bytes, "LML")) {
                    LightmapList list = parseLightmapList(LyN::Resource::Resource(std::move(*bytes)));
                    lightmaps.insert(list.begin(), list.end());
                    lightmapListCount++;
                } else if (hasTag(*bytes, "RDP")) {
                    SceneRenderParams params;
                    params.objectKey = modifierRef.key;
                    params.params = LyN::World::parseRenderParams(LyN::Resource::Resource(std::move(*bytes)));
                    renderParams.push_back(std::move(params));
                }
            } catch (const std::exception& error) {
                Gear::logCoded("K3D", Gear::Severity::Warning, kLogModifierUnreadable, "modifier $k%08X (%s): %s",
                               modifierRef.key, library.nameOf(modifierRef.key).c_str(), error.what());
            }
        }
    }
}

}  // namespace

bool sampleProbeClouds(const std::vector<SceneLight>& clouds, Gear::Vec3 point, f32 coefficients[kShCoefficientCount],
                       u8* group) {
    // 0x4D0570 walks the active clouds in list order. 0xB72310 first tests the point against
    // each cloud's box in the light object's space; 0x4CF790 then looks for a tetrahedron.
    for (const SceneLight& cloud : clouds) {
        if (!cloud.light || !cloud.light->probeCloud) continue;

        const Gear::Vec3 local = cloud.transform.inverse().transformPoint(point);
        const Gear::Vec3 halfSize = cloud.light->boxHalfSize;
        if (std::fabs(local.x) > halfSize.x || std::fabs(local.y) > halfSize.y || std::fabs(local.z) > halfSize.z) {
            continue;
        }

        if (cloud.light->probeCloud->sample(point, coefficients)) {
            if (group) *group = cloud.light->shGroup;  // 0x4D0570: the block's +0x40
            return true;
        }
    }

    return false;
}

std::optional<LyN::Resource::Resource> Assets::load(u32 key) {
    auto bytes = library_.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("key %08X not in any archive", key));

    return LyN::Resource::Resource(std::move(*bytes));
}

bool Assets::failedBefore(u32 key) { return failed_.count(key) != 0; }

void Assets::markFailed(u32 key, const char* what, const std::exception& error) {
    if (failed_.insert(key).second) {
        Gear::logCoded("K3D", Gear::Severity::Warning, kLogAssetUnreadable, "%s $k%08X (%s): %s", what, key,
                       library_.nameOf(key).c_str(), error.what());
    }
}

std::shared_ptr<const VisualInstance> Assets::visualInstance(u32 viiKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = visualInstances_.find(viiKey, generation_)) return *hit;
    if (failedBefore(viiKey)) return nullptr;

    try {
        auto visualInstance = std::make_shared<const VisualInstance>(parseVisualInstance(*load(viiKey)));
        visualInstances_.put(viiKey, visualInstance, generation_);
        return visualInstance;
    } catch (const std::exception& error) {
        markFailed(viiKey, "visual instance", error);
        return nullptr;
    }
}

std::shared_ptr<const Assets::Mesh> Assets::mesh(u32 visualKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = meshes_.find(visualKey, generation_)) return *hit;
    if (failedBefore(visualKey)) return nullptr;

    try {
        u32 key = visualKey;
        std::shared_ptr<const LodSet> lod;
        auto resource = load(key);
        Visual visual = parseVisual(*resource);

        // A .lod names its levels: the mesh is the first one (its other levels are Mesh::lod's)
        if (visual.type == VisualType::Lod) {
            lod = std::make_shared<LodSet>(visual.lod);
            key = visual.lod.levels[0];
            resource = load(key);
            visual = parseVisual(*resource);
            if (visual.type != VisualType::Mesh) throw Gear::LoadError("LOD level isn't a mesh");
        }

        auto loadedMesh = std::make_shared<Mesh>();
        loadedMesh->lod = std::move(lod);
        loadedMesh->render = buildRenderMesh(visual.mesh);
        if (visual.mesh.skin) {
            loadedMesh->skin = visual.mesh.skin;
            loadedMesh->skinned = buildSkinnedRenderMesh(visual.mesh);
        }

        // The mesh's material list: the first reference whose file is a MAT_
        for (const LyN::Resource::Ref& ref : resource->refs()) {
            auto bytes = library_.read(ref.key);
            if (bytes && bytes->size() >= kResourceHeaderSize &&
                std::memcmp(bytes->data() + kResourceTagOffset, "MAT_", kResourceTagLength) == 0) {
                loadedMesh->materialListKey = ref.key;
                break;
            }
        }

        meshes_.put(visualKey, loadedMesh, generation_);
        return loadedMesh;
    } catch (const std::exception& error) {
        markFailed(visualKey, "mesh", error);
        return nullptr;
    }
}

std::shared_ptr<const LodSet> Assets::lodSet(u32 visualKey) {
    const auto loadedMesh = mesh(visualKey);  // which reads the set
    return loadedMesh ? loadedMesh->lod : nullptr;
}

std::shared_ptr<const std::vector<u32>> Assets::materialList(u32 key) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = materialLists_.find(key, generation_)) return *hit;
    if (failedBefore(key)) return nullptr;

    try {
        auto list = std::make_shared<std::vector<u32>>(parseMaterialList(*load(key)));
        materialLists_.put(key, list, generation_);
        return list;
    } catch (const std::exception& error) {
        markFailed(key, "material list", error);
        return nullptr;
    }
}

std::shared_ptr<const Material> Assets::material(u32 key) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = materials_.find(key, generation_)) return *hit;
    if (failedBefore(key)) return nullptr;

    try {
        auto loadedMaterial = std::make_shared<Material>(parseMaterial(*load(key)));
        materials_.put(key, loadedMaterial, generation_);
        return loadedMaterial;
    } catch (const std::exception& error) {
        markFailed(key, "material", error);
        return nullptr;
    }
}

std::shared_ptr<const Assets::Texture> Assets::texture(u32 texKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = textures_.find(texKey, generation_)) return *hit;
    if (failedBefore(texKey)) return nullptr;

    try {
        auto loadedTexture = std::make_shared<Texture>();
        loadedTexture->desc = parseTex(*load(texKey));
        if (!loadedTexture->desc.videoKey) loadedTexture->data = parseTdt(*load(loadedTexture->desc.tdtKey));
        textures_.put(texKey, loadedTexture, generation_);

        return loadedTexture;
    } catch (const std::exception& error) {
        markFailed(texKey, "texture", error);
        return nullptr;
    }
}

std::shared_ptr<const Assets::Texture> Assets::texturePixels(u32 texKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = textures_.find(texKey, generation_)) {
        if (!(*hit)->pixelsReleased) return *hit;
    } else if (failedBefore(texKey)) {
        return nullptr;
    }

    // The pixels went to the GPU and were let go (releaseTexturePixels), or the texture was never
    // asked for: read the file again. The same bytes come out; the copy isn't kept.
    try {
        auto loadedTexture = std::make_shared<Texture>();
        loadedTexture->desc = parseTex(*load(texKey));
        if (!loadedTexture->desc.videoKey) loadedTexture->data = parseTdt(*load(loadedTexture->desc.tdtKey));
        return loadedTexture;
    } catch (const std::exception& error) {
        markFailed(texKey, "texture", error);
        return nullptr;
    }
}

void Assets::releaseTexturePixels(u32 texKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto* hit = textures_.find(texKey, generation_);
    if (!hit || (*hit)->pixelsReleased) return;

    // A copy with everything but the pixels; the old object goes with the last caller that holds it:
    // the description, the format and every level's size stay
    auto stripped = std::make_shared<Texture>();
    stripped->desc = (*hit)->desc;
    stripped->data.format = (*hit)->data.format;
    stripped->data.faces = (*hit)->data.faces;
    stripped->data.mips = (*hit)->data.mips;
    for (const TextureLevel& level : (*hit)->data.levels) {
        TextureLevel kept;
        kept.width = level.width;
        kept.height = level.height;
        stripped->data.levels.push_back(std::move(kept));
    }

    stripped->pixelsReleased = true;
    textures_.replace(texKey, std::move(stripped));
}

// Only called after the prewarm worker has handed its private cache back.
void Assets::takePrepared(Assets& batch) {
    std::lock_guard<std::mutex> lock(mutex_);
    meshes_.take(batch.meshes_, generation_);
    visualInstances_.take(batch.visualInstances_, generation_);
    materialLists_.take(batch.materialLists_, generation_);
    materials_.take(batch.materials_, generation_);
    textures_.take(batch.textures_, generation_);
    failed_.merge(batch.failed_);
}

void Assets::beginGeneration() {
    std::lock_guard<std::mutex> lock(mutex_);
    generation_++;
}

size_t Assets::dropUnused() {
    std::lock_guard<std::mutex> lock(mutex_);
    size_t dropped = 0;
    dropped += visualInstances_.dropUnused(generation_);
    dropped += meshes_.dropUnused(generation_);
    dropped += materialLists_.dropUnused(generation_);
    dropped += materials_.dropUnused(generation_);
    dropped += textures_.dropUnused(generation_);
    dropped += lights_.dropUnused(generation_);
    dropped += lensFlares_.dropUnused(generation_);
    dropped += occluders_.dropUnused(generation_);
    dropped += particleVolumes_.dropUnused(generation_);
    dropped += curves_.dropUnused(generation_);

    return dropped;
}

std::shared_ptr<const Light> Assets::light(u32 ligKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = lights_.find(ligKey, generation_)) return *hit;
    if (failedBefore(ligKey)) return nullptr;

    try {
        auto loadedLight = std::make_shared<Light>(parseLight(*load(ligKey)));
        lights_.put(ligKey, loadedLight, generation_);
        return loadedLight;
    } catch (const std::exception& error) {
        markFailed(ligKey, "light", error);
        return nullptr;
    }
}

std::shared_ptr<const LensFlare> Assets::lensFlare(u32 lnsKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = lensFlares_.find(lnsKey, generation_)) return *hit;
    if (failedBefore(lnsKey)) return nullptr;

    try {
        auto loadedFlare = std::make_shared<const LensFlare>(parseLensFlare(*load(lnsKey)));
        lensFlares_.put(lnsKey, loadedFlare, generation_);
        return loadedFlare;
    } catch (const std::exception& error) {
        markFailed(lnsKey, "lens flare", error);
        return nullptr;
    }
}

std::shared_ptr<const OccluderFile> Assets::occluder(u32 occKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = occluders_.find(occKey, generation_)) return *hit;
    if (failedBefore(occKey)) return nullptr;

    try {
        auto loadedOccluder = std::make_shared<const OccluderFile>(parseOccluder(*load(occKey)));
        occluders_.put(occKey, loadedOccluder, generation_);
        return loadedOccluder;
    } catch (const std::exception& error) {
        markFailed(occKey, "occluder", error);
        return nullptr;
    }
}

std::shared_ptr<const LyN::Particles::ParticleVolumeData> Assets::particleVolume(u32 parKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = particleVolumes_.find(parKey, generation_)) return *hit;
    if (failedBefore(parKey)) return nullptr;

    try {
        auto volumeData = std::make_shared<const LyN::Particles::ParticleVolumeData>(
            LyN::Particles::particleVolumeData(library_, parKey));
        particleVolumes_.put(parKey, volumeData, generation_);
        return volumeData;
    } catch (const std::exception& error) {
        markFailed(parKey, "particle system", error);
        return nullptr;
    }
}

std::shared_ptr<const Curve> Assets::curve(u32 crvKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = curves_.find(crvKey, generation_)) return *hit;
    if (failedBefore(crvKey)) return nullptr;

    try {
        auto loadedCurve = std::make_shared<Curve>(parseCurve(*load(crvKey)));
        curves_.put(crvKey, loadedCurve, generation_);
        return loadedCurve;
    } catch (const std::exception& error) {
        markFailed(crvKey, "curve", error);
        return nullptr;
    }
}

// Mirrors the exe's whole-scene walk in one routine. Cutting it into steps (loadWorlds, collectObjects, the per-object
// collect steps, sampleDynamicInstances) changed the compiled code (the compare and call counts), so it stays whole;
// the "Phase:" comments mark where the steps were.
Scene buildScene(Assets& assets, const std::vector<u32>& worldKeys, BuildActivity activity) {
    Scene scene;
    std::vector<Gear::Vec3> positions;
    const LyN::BigFile::Library& library = assets.library();

    // Phase: loadWorlds (the kit worlds, then the level state's)
    // Lightmap lists first: the lighting layer can come after the geometry layer.
    LightmapList lightmaps;
    std::vector<LyN::World::World> worlds;

    // The kit worlds (MAP_kit.wog, which the mission states pull in through their Common group):
    // most contain templates the game clones; some also contain live camera effects. Their world
    // modifiers are global render settings like any other's; _kit_RDP's Culling.rdp sets the
    // camera's clip planes. They load first, like the Common group.
    for (u32 worldKey : LyN::World::kitWorlds(library)) {
        if (std::find(worldKeys.begin(), worldKeys.end(), worldKey) != worldKeys.end()) continue;

        try {
            auto bytes = library.read(worldKey);
            if (!bytes) continue;

            const LyN::World::World kit = LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));
            size_t kitLightmapLists = 0;
            LightmapList unusedLightmaps;

            collectWorldModifiers(library, kit, unusedLightmaps, kitLightmapLists, scene.worldModifiers);

            // MAP_kit loads this world before any area (0x45B830 -> 0x610FA0).
            // These are live camera effects, not templates to duplicate. Some
            // Front Gates states also name the world directly; shelter/Swamp
            // starts do not. WeatherManager must resolve the same live objects
            // in either case, before its init takes their references.
            // [I, T10] The host still selects the required kit worlds here.
            // _kit_VFX_objects also contains placed objects that scripts apply
            // in place (e.g. the glyph doors' dust). Respect their authored
            // load flags and transforms, just as for the camera effects.
            const std::string name = library.nameOf(worldKey);
            if (name == "_kit_VFX_camera_rain.wor" || name == "_kit_VFX_objects.wor") worlds.push_back(kit);
        } catch (const std::exception& error) {
            Gear::logCoded("K3D", Gear::Severity::Warning, kLogKitWorldUnreadable, "kit world $k%08X: %s", worldKey,
                           error.what());
        }
    }

    // Phase: loadWorlds (the level state's worlds, after the kit worlds above)
    // The worlds the level state names
    for (u32 worldKey : worldKeys) {
        try {
            auto bytes = library.read(worldKey);
            if (!bytes) throw Gear::LoadError("not in any archive");

            worlds.push_back(LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes))));
            if (!scene.settings && worlds.back().settings) scene.settings = worlds.back().settings;

            collectWorldModifiers(library, worlds.back(), lightmaps, scene.lightmapLists, scene.worldModifiers);
        } catch (const std::exception& error) {
            Gear::logCoded("K3D", Gear::Severity::Error, kLogWorldUnreadable, "world $k%08X: %s", worldKey,
                           error.what());
        }
    }

    // Phase: the sectors
    // The sectors and portals (0x6EB110, 0x6028F0), before the objects are placed in them
    scene.sectors.build(worlds);

    // Phase: collectObjects
    // Every object: the ones the worlds list, and the members of the prefab groups they carry
    // (component class 4). Members are in world space and no world lists them; groups nest.
    struct Loaded {
        u32 key;
        LyN::Objects::Object object;
        Gear::Mat4 world;  // the object's transform composed with its father's
        bool placed = false;
        int rendered = -1;  // -1 not worked out yet
        u32 worldKey = 0;  // the world that listed it (or the group's that carried it)
        int applied = -1;  // -1 not worked out yet
    };

    std::vector<Loaded> objects;
    std::unordered_map<u32, size_t> byKey;
    std::unordered_set<u32> queued;
    std::unordered_map<u32, std::pair<u32, u32>> groups;  // member -> owner, GRP flags

    // The kit's prefab groups first (wor::kitGroups: the Safe House chest; the kit loads at the boot,
    // before any map), their members after each, at the kit world's: drawn, collided with, their
    // MOTION and their gamecode instances the level's like any placed object's ([I] the kit's other
    // objects stay templates the host doesn't place, docs/deviations.md T10, T179)
    struct Walk {
        u32 worldKey;
        std::vector<u32> keys;
    };

    std::vector<Walk> walks;
    for (const LyN::World::KitGroup& kitGroup : LyN::World::kitGroups(library)) {
        if (std::find(worldKeys.begin(), worldKeys.end(), kitGroup.worldKey) == worldKeys.end()) {
            walks.push_back({kitGroup.worldKey, {kitGroup.objectKey}});
        }
    }

    for (const LyN::World::World& world : worlds) {
        LOG_INFO(Gear::Module::K3D, "world %08X %s: %zu objects", world.key, library.nameOf(world.key).c_str(),
                 world.objectKeys.size());
        walks.push_back({world.key, world.objectKeys});
    }

    // Each walk follows its objects depth first, a group's members right after the group
    for (const Walk& walk : walks) {
        std::vector<u32> queue(walk.keys.rbegin(), walk.keys.rend());
        while (!queue.empty()) {
            const u32 objectKey = queue.back();
            queue.pop_back();
            if (!queued.insert(objectKey).second) continue;

            scene.objectCount++;
            try {
                auto bytes = library.read(objectKey);
                if (!bytes) throw Gear::LoadError("not in any archive");

                LyN::Objects::Object object = LyN::Objects::parse(LyN::Resource::Resource(std::move(*bytes)));
                if (const LyN::Resource::Ref* groupRef = object.component(LyN::Objects::kComponentGroup)) {
                    try {
                        auto groupBytes = library.read(groupRef->key);
                        if (!groupBytes) throw Gear::LoadError("not in any archive");

                        LyN::Objects::Group group =
                            LyN::Objects::parseGroup(LyN::Resource::Resource(std::move(*groupBytes)));
                        scene.groups++;
                        for (auto member = group.members.rbegin(); member != group.members.rend(); ++member) {
                            if (!member->key) continue;

                            groups[member->key] = {objectKey, group.flags};
                            queue.push_back(member->key);
                            scene.groupMembers++;
                        }
                    } catch (const std::exception& error) {
                        Gear::logCoded("K3D", Gear::Severity::Warning, kLogGroupUnreadable, "group $k%08X (%s): %s",
                                       groupRef->key, library.nameOf(groupRef->key).c_str(), error.what());
                    }
                }

                byKey[objectKey] = objects.size();
                objects.push_back({objectKey, std::move(object), {}, false, -1, walk.worldKey});
            } catch (const std::exception& error) {
                scene.objectsFailed++;
                Gear::logCoded("K3D", Gear::Severity::Warning, kLogObjectUnreadable, "object $k%08X (%s): %s",
                               objectKey, library.nameOf(objectKey).c_str(), error.what());
            }
        }
    }

    // Phase: object states (place, rendered, applied)
    // A child in a hierarchy stores its transform relative to its father (zd_OBJ_CreateHierarchy,
    // 0x62ED80). The composition rule isn't traced; the usual world = father * local fits.
    std::function<const Gear::Mat4&(size_t)> place = [&](size_t objectIndex) -> const Gear::Mat4& {
        Loaded& loaded = objects[objectIndex];
        if (loaded.placed) return loaded.world;

        loaded.placed = true;  // set first: a cycle ends at the local transform
        loaded.world = loaded.object.transform.matrix();
        if (loaded.object.fatherKey) {
            auto father = byKey.find(loaded.object.fatherKey);
            if (father != byKey.end() && father->second != objectIndex) {
                loaded.world = place(father->second) * loaded.world;
                scene.hierarchyChildren++;
            } else {
                scene.fatherlessChildren++;
            }
        }

        return loaded.world;
    };

    for (size_t objectIndex = 0; objectIndex < objects.size(); objectIndex++) place(objectIndex);

    // Control flag 0x10: the object renders from load (0x6322AC sets 0x20 from it; scripts toggle
    // it with OBJ_ControlRenderSet). A child renders only if its father does (0x632D10). Hidden
    // objects are level-design helpers, templates, collision overlays, cinematic props and
    // lights that scripts show. ZD_SHOW_HIDDEN=1 draws them anyway; ZD_HIDE=text[,text...] hides
    // the objects whose name contains one of the texts, and their children (a debugging aid, e.g.
    // to look through a closed door).
    const bool showHidden = Gear::switchGet("ZD_SHOW_HIDDEN") != nullptr;
    std::vector<std::string> hideNames;
    if (const char* hideSpec = Gear::switchGet("ZD_HIDE")) {
        std::string hideList = hideSpec;
        for (size_t position = 0; position <= hideList.size();) {
            size_t end = hideList.find(',', position);
            if (end == std::string::npos) end = hideList.size();
            if (end > position) hideNames.push_back(hideList.substr(position, end - position));
            position = end + 1;
        }
    }

    std::function<bool(size_t)> rendered = [&](size_t objectIndex) -> bool {
        Loaded& loaded = objects[objectIndex];
        if (loaded.rendered >= 0) return loaded.rendered != 0;

        // set first: a cycle ends here
        loaded.rendered = (loaded.object.controlFlags & LyN::Objects::kControlRenderInit) ? 1 : 0;
        if (!hideNames.empty()) {
            const std::string name = library.nameOf(loaded.key);
            for (const std::string& hideName : hideNames) {
                if (name.find(hideName) != std::string::npos) loaded.rendered = 0;
            }
        }

        if (loaded.rendered && loaded.object.fatherKey) {
            auto father = byKey.find(loaded.object.fatherKey);
            if (father != byKey.end() && father->second != objectIndex && !rendered(father->second)) {
                loaded.rendered = 0;
            }
        }

        // 0x7E0B40 assigns the containing modifier (+0x60); 0x632D10
        // requires both its render flag and its owner's rendered state.
        if (loaded.rendered) {
            if (auto membership = groups.find(loaded.key); membership != groups.end()) {
                const auto owner = byKey.find(membership->second.first);
                if (!(membership->second.second & kGroupFlagMemberRenders) ||
                    (owner != byKey.end() && !rendered(owner->second))) {
                    loaded.rendered = 0;
                }
            }
        }

        return loaded.rendered != 0;
    };

    // The run-time applied bit 0x400 an object's initialisation gives it: 0x632250 sets 0x8 from
    // the file's 0x4 (clears it without), then 0x632BA0 sets 0x400 from 0x8 and every father's
    // 0x400 up its hierarchy (+0x60) and clears it otherwise, whatever the file's own 0x400 says
    // (22 objects with a COB have 0x400 in their file without 0x4: the subway's fake shutter
    // GPE_MetalShutterDoor_SafeHouse_FAKE LEF, the second Safe House shutter, the commodes' free
    // shelves, COL_M15_Bloqueur...). [I] The hierarchy link's own apply flag (+0xC & 2) is taken
    // as set; the table-shape chain (+0x18 & 0x200) is for run-time objects only
    std::function<bool(size_t)> applied = [&](size_t objectIndex) -> bool {
        Loaded& loaded = objects[objectIndex];
        if (loaded.applied >= 0) return loaded.applied != 0;

        // set first: a cycle ends here
        loaded.applied = (loaded.object.controlFlags & LyN::Objects::kControlApplyInit) ? 1 : 0;
        if (loaded.applied && loaded.object.fatherKey) {
            auto father = byKey.find(loaded.object.fatherKey);
            if (father != byKey.end() && father->second != objectIndex && !applied(father->second)) {
                loaded.applied = 0;
            }
        }

        // The corresponding activity chain (0x632BA0).
        if (loaded.applied) {
            if (auto membership = groups.find(loaded.key); membership != groups.end()) {
                const auto owner = byKey.find(membership->second.first);
                if (!(membership->second.second & kGroupFlagMemberApplies) ||
                    (owner != byKey.end() && !applied(owner->second))) {
                    loaded.applied = 0;
                }
            }
        }

        return loaded.applied != 0;
    };

    // Phase: the object loop (render parameters, sound, collision, MOTION, the gamecode object, sectors, particles,
    // lens flares, occluders, lights, visuals)
    // Every placed object, in object order: what it gives the scene
    for (size_t objectIndex = 0; objectIndex < objects.size(); objectIndex++) {
        const Loaded& loaded = objects[objectIndex];
        const u32 objectKey = loaded.key;
        const LyN::Objects::Object& object = loaded.object;
        const Gear::Mat4& world = loaded.world;
        const Gear::Vec3 position{world.m[kMatrixTranslation], world.m[kMatrixTranslation + 1],
                                  world.m[kMatrixTranslation + 2]};

        positions.push_back(position);
        scene.placements.push_back({objectKey, position, (object.controlFlags & LyN::Objects::kControlApplyInit) != 0});
        try {
            if (const LyN::Resource::Ref* renderParamsRef = object.component(LyN::Objects::kComponentRenderParams)) {
                try {
                    auto renderParamsBytes = library.read(renderParamsRef->key);
                    if (!renderParamsBytes) throw Gear::LoadError("not in any archive");

                    SceneRenderParams renderParams;
                    renderParams.objectKey = objectKey;
                    renderParams.params =
                        LyN::World::parseRenderParams(LyN::Resource::Resource(std::move(*renderParamsBytes)));
                    renderParams.transform = world;
                    renderParams.objectApplied = (object.controlFlags & LyN::Objects::kControlApplyInit) != 0;
                    scene.renderParams.push_back(std::move(renderParams));
                } catch (const std::exception& error) {
                    Gear::logCoded("K3D", Gear::Severity::Warning, kLogRenderParamsUnreadable,
                                   "render parameters $k%08X (%s): %s", renderParamsRef->key,
                                   library.nameOf(renderParamsRef->key).c_str(), error.what());
                }
            }

            // Sound components are only collected here; snd::SoundWorld reads them.
            size_t soundAt = size_t(-1);  // its sectors are placed below, with the others'
            if (object.component(LyN::Objects::kComponentZone) || object.component(kComponentSoundKit) ||
                object.component(kComponentSoundField)) {
                soundAt = scene.soundObjects.size();
                scene.soundObjects.push_back({objectKey, object.controlFlags, world, object.refs});
            }

            // Collision objects (role 20) likewise, for cob::World: before the render filter, since
            // collision-only objects don't render
            const size_t firstCollision = scene.collisionObjects.size();
            for (const LyN::Resource::Ref* coi : object.components(LyN::Objects::kComponentCollision)) {
                SceneCollisionObject collision;
                collision.objectKey = objectKey;
                collision.coiKey = coi->key;
                collision.controlFlags = object.controlFlags;
                collision.hasFather = loaded.object.fatherKey && byKey.count(loaded.object.fatherKey);
                collision.applied = applied(objectIndex);
                if (collision.hasFather) {
                    collision.transform = LyN::Math::TrMatrix::fromMat4(world);
                } else {
                    const LyN::Objects::Transform& fileTransform = object.transform;
                    std::copy(fileTransform.transform, fileTransform.transform + kMatrixFloatCount,
                              collision.transform.m);
                    std::copy(fileTransform.rotation, fileTransform.rotation + kMatrixFloatCount,
                              collision.transform.r);
                    collision.transform.t = fileTransform.translation;
                    collision.transform.flags = fileTransform.flags;
                }

                scene.collisionObjects.push_back(collision);
            }

            // MOTION components (role 68) likewise, for the rays' surface stand-in (motion/world.h)
            for (const LyN::Resource::Ref* mtn : object.components(LyN::Objects::kComponentMotion)) {
                scene.motionObjects.push_back({objectKey, mtn->key, world, loaded.worldKey, applied(objectIndex)});
            }

            // AI components (role 69) likewise, for the objects the engine's world runs
            // and every one, for the objects the gamecode names (wor::Objects::levelObject)
            // A particle system's item has its box when the object is first placed if the object pass prepared it
            // before its first flush (0x63B9C0 -> 0x63D8B0 -> vt+0x3C): it is applied from load, its .par applies (in
            // objectVolume) and its sectors pass the gate (0x602FE0), which with the loads' activity (BuildActivity)
            // is every object, or those the init walk left in sector 0 (it placed each by its position, as made)
            // or that are active whatever their sectors (control flag 0x20000)
            bool boxAtLoad = false;
            if (applied(objectIndex) && !object.components(LyN::Objects::kComponentParticles).empty()) {
                boxAtLoad = activity == BuildActivity::Everywhere ||
                            (object.controlFlags & LyN::Objects::kControlActiveInit) != 0;
                if (!boxAtLoad) {
                    const SectorPlacement byPosition =
                        placeObject(scene.sectors, objectVolume(assets, object, false), object.controlFlags,
                                    object.sectoMask, object.sectoExceptions, world);

                    boxAtLoad = byPosition.sectors.count == 0 || byPosition.sectors.sector[0] == 0;
                }
            }

            const ObjectVolume volume = objectVolume(assets, object, boxAtLoad);

            // Keep the file's parent and local matrix as well as the initially composed
            // matrix. 0x62ED80 links the child to its father; 0x62F250 / 0x62F340
            // recompute it whenever that father turns (door tags and indicator lights).
            SceneAiObject placedObject;
            placedObject.objectKey = objectKey;
            placedObject.listFlagInit = object.listFlagInit;
            placedObject.transform = world;
            placedObject.volume = volume;
            placedObject.worldKey = loaded.worldKey;
            placedObject.fatherKey = object.fatherKey;
            placedObject.hierarchyLocal = object.transform.matrix();
            placedObject.controlFlags = object.controlFlags;
            placedObject.hasAnimation = object.component(kComponentAnimation) != nullptr;
            placedObject.hasNavigationActor = object.component(kComponentNavigationActor) != nullptr;
            placedObject.hasGroup = object.component(LyN::Objects::kComponentGroup) != nullptr;
            placedObject.sectoMask = object.sectoMask;
            placedObject.sectoExceptions = object.sectoExceptions;
            placedObject.renderedAtLoad = !((!showHidden || !hideNames.empty()) && !rendered(objectIndex));

            if (object.component(LyN::Objects::kComponentAi)) {
                scene.aiObjects.push_back(placedObject);
            } else if (object.component(LyN::Objects::kComponentZone)) {
                scene.zoneObjects.push_back(placedObject);
            } else if (const LyN::Resource::Ref* eventRef = object.component(LyN::Objects::kComponentEvents)) {
                // 0x6FF6B0 copies track bit 0x100 into its running state at
                // reset. An EVE needs no AI component to run: the menu's
                // CineEVT_CamsSnap is one such placed object.
                try {
                    auto event = LyN::Events::EventModifier::load(library, eventRef->key, objectKey);
                    const auto& tracks = event->component().timeline.tracks;
                    if (std::any_of(tracks.begin(), tracks.end(), [](const LyN::Events::EventTrackRef& track) {
                            return (track.flags & kTrackPlayOnLoad) != 0;
                        })) {
                        scene.autoEventObjects.push_back(placedObject);
                    }
                } catch (const std::exception& error) {
                    Gear::logCoded("K3D", Gear::Severity::Warning, kLogEventObjectUnreadable, "event object $k%08X: %s",
                                   objectKey, error.what());
                }
            }

            scene.placedObjects.push_back(std::move(placedObject));

            // Not rendered from load (control flag 0x10 clear, here or up the father chain): its
            // visuals, particles, flares and lights don't show. Its visuals are kept apart, not
            // registered (Scene::hiddenInstances), for a level object the engine's world runs and
            // the gamecode shows (OBJ_ControlRenderSet: a door's commode, docs/gpe/commodes.md);
            // with ZD_HIDE nothing is kept.
            bool hiddenAtLoad = false;
            if ((!showHidden || !hideNames.empty()) && !rendered(objectIndex)) {
                if (!object.components(LyN::Objects::kComponentVisual).empty() ||
                    object.component(LyN::Objects::kComponentLight)) {
                    scene.hiddenObjects++;
                }

                if (!hideNames.empty()) continue;

                hiddenAtLoad = true;
            }

            // Its sectors (0x63E1E0, after 0x63C700 once the sectors are registered): with its
            // secto mask, from its components' volume, or its position when they give none
            // (K3D/ObjectVolume.h)
            SectorList sectors;

            if (!scene.sectors.empty() || !object.sectoExceptions.empty()) {
                const SectorPlacement placed = placeObject(scene.sectors, volume, object.controlFlags, object.sectoMask,
                                                           object.sectoExceptions, world);
                sectors = placed.sectors;
                if (soundAt != size_t(-1)) scene.soundObjects[soundAt].sectors = sectors;

                for (size_t collisionIndex = firstCollision; collisionIndex < scene.collisionObjects.size();
                     collisionIndex++) {
                    scene.collisionObjects[collisionIndex].sectors = sectors;
                }

                const bool byBox = placed.hasVolume && !placed.byCenter;
                if (placed.outside && !hiddenAtLoad) {
                    scene.sectorless.push_back({objectKey, byBox ? placed.box.center : placed.point, sectors});
                }

                static const char* findText = Gear::switchGet("ZD_FIND");  // how the object was placed
                if (!hiddenAtLoad && findText && library.nameOf(objectKey).find(findText) != std::string::npos) {
                    std::string exceptionsText;
                    std::string sectorsText;
                    for (u16 sectoException : object.sectoExceptions) {
                        exceptionsText +=
                            Gear::format("%s%+d", exceptionsText.empty() ? "" : ",", int(i16(sectoException)));
                    }

                    for (u8 i = 0; i < sectors.count; i++) {
                        sectorsText += Gear::format("%s%u", i ? "," : "", sectors.sector[i]);
                    }

                    const Gear::Vec3 at = byBox ? placed.box.center : placed.point;

                    // The nested ternary stays: an if chain into a `placedBy` local compiles to other instructions.
                    Gear::traceWrite(
                        Gear::Channel::Find,
                        "placed %s: control flags %08X, secto mask %02X, exceptions [%s], by %s at %.2f %.2f %.2f "
                        "(half %.2f %.2f %.2f) -> sectors [%s]%s\n",
                        library.nameOf(objectKey).c_str(), object.controlFlags, object.sectoMask,
                        exceptionsText.c_str(),
                        placed.infinite   ? "nothing (infinite)"
                        : byBox           ? "its volume's box"
                        : placed.byCenter ? "its volume's centre"
                                          : "its position",
                        at.x, at.y, at.z, byBox ? placed.box.half.x : 0.0f, byBox ? placed.box.half.y : 0.0f,
                        byBox ? placed.box.half.z : 0.0f, sectorsText.empty() ? "0" : sectorsText.c_str(),
                        placed.outside ? " (outside every sector)" : "");
                }
            }

            // The items the object's modifiers register with the visibility manager (0x63DB30 hands each component
            // the object's state, in the object's component order, and each puts its item in the object's
            // sectors: 0x63F550 and the other item classes' flag 1), in the file's order of the components
            struct ItemRegistration {
                size_t component;  // the index in the object's refs
                SectorItemKey key;
                f32 distance;
            };

            std::vector<ItemRegistration> registrations;
            auto registerItem = [&](const LyN::Resource::Ref* ref, f32 distance) {
                registrations.push_back(
                    {size_t(ref - object.refs.data()), sectorItemKey(objectKey, ref->key), distance});
            };

            for (const LyN::Resource::Ref* particleRef : object.components(LyN::Objects::kComponentParticles)) {
                if (hiddenAtLoad) break;

                registerItem(particleRef, kItemViewDistance);

                SceneParticles particles;
                particles.objectKey = objectKey;
                particles.fatherKey = object.fatherKey;
                particles.parKey = particleRef->key;
                particles.transform = world;
                particles.scripted = object.component(LyN::Objects::kComponentAi) != nullptr ||
                                     (object.listFlagInit & kListFlagGamecodeParticles) != 0;
                particles.sectors = sectors;
                particles.applied = applied(objectIndex);
                particles.activeAlways = (object.controlFlags & LyN::Objects::kControlActiveInit) != 0;
                particles.boxAtLoad = boxAtLoad;
                scene.particles.push_back(particles);
            }

            // A flare is kept unregistered when its object isn't rendered from load or its file's
            // header lacks bit 2: a level object the engine's world runs registers it later
            // (OBJ_ControlRenderSet / MDF_ControlRenderSet, k3d::LensFlareModifier)
            if (const LyN::Resource::Ref* lensFlareRef = object.component(LyN::Objects::kComponentLensFlare)) {
                if (auto flare = assets.lensFlare(lensFlareRef->key)) {
                    SceneLensFlare sceneFlare;
                    sceneFlare.objectKey = objectKey;
                    sceneFlare.lnsKey = lensFlareRef->key;
                    sceneFlare.registered = !hiddenAtLoad && (flare->modifierFlags & kModifierRendersAtStart) != 0;
                    sceneFlare.flare = flare;
                    sceneFlare.transform = world;
                    sceneFlare.position = position;
                    sceneFlare.sectors = sectors;
                    if (sceneFlare.registered) registerItem(lensFlareRef, kItemViewDistance);
                    scene.lensFlares.push_back(std::move(sceneFlare));
                }
            }

            // Its occluders (0x7606C0): a quad or more of a rendered object is entered in the sectors
            // of the object (SectorSystem::addOccluder)
            for (const LyN::Resource::Ref* occluderRef : object.components(kComponentOccluder)) {
                auto file = assets.occluder(occluderRef->key);
                if (!file) continue;

                SceneOccluder sceneOccluder;
                sceneOccluder.objectKey = objectKey;
                sceneOccluder.occKey = occluderRef->key;
                sceneOccluder.polygon = file->worldPolygon(world);
                sceneOccluder.sectors = sectors;
                sceneOccluder.registered = file->registers(!hiddenAtLoad);
                if (sceneOccluder.registered) {
                    scene.sectors.addOccluder(Occluder::make(sceneOccluder.polygon), sectors);
                }

                scene.occluders.push_back(std::move(sceneOccluder));
            }

            // Every light component (0x63DB30 hands each component the object's state, and each
            // light registers its own item): some objects carry two. A light registers only while
            // its modifier renders (0x63F550: +0xC & 8), which the object's init takes from its
            // .lig header's bit 2 (vt+0x1C, 0x7592F0 -> 0x63EBC0): the Safe House's objective
            // placeholders (a green and a red spot each) don't, nor 10 more live lights; the
            // engine's world registers them when MDF_ControlRenderSet renders them
            // (K3D/LightModifier.h)
            for (const LyN::Resource::Ref* lightRef : object.components(LyN::Objects::kComponentLight)) {
                if (hiddenAtLoad) break;

                auto light = assets.light(lightRef->key);
                if (light && !(light->header.flags & kModifierRendersAtStart)) {
                    scene.unrenderedLights++;
                    continue;
                }

                if (light && !light->live()) scene.bakeOnlyLights++;
                if (light && light->live()) {
                    registerItem(lightRef, kItemViewDistance);
                    SceneLight sceneLight;
                    sceneLight.objectKey = objectKey;
                    sceneLight.ligKey = lightRef->key;
                    sceneLight.light = light;
                    sceneLight.transform = world;
                    sceneLight.position = position;
                    sceneLight.direction = Gear::normalize(
                        {world.m[kMatrixYAxis], world.m[kMatrixYAxis + 1], world.m[kMatrixYAxis + 2]});  // the Y axis
                    sceneLight.sectors = sectors;

                    // The object's event tracks (.eve -> .tre): only a spin is understood
                    if (const LyN::Resource::Ref* eventRef = object.component(LyN::Objects::kComponentEvents)) {
                        try {
                            if (auto eventBytes = library.read(eventRef->key)) {
                                LyN::Resource::Resource eventResource(std::move(*eventBytes));
                                for (const LyN::Resource::Ref& trackRef : eventResource.refs()) {
                                    auto trackBytes = library.read(trackRef.key);
                                    if (!trackBytes) continue;

                                    LyN::Resource::Resource trackResource(std::move(*trackBytes));
                                    if (trackResource.tag() == "TRE_") {
                                        sceneLight.spin = LyN::Events::parseEventSpin(trackResource);
                                    }
                                }
                            }
                        } catch (const std::exception& error) {
                            Gear::logCoded("K3D", Gear::Severity::Warning, kLogEventTracksUnreadable,
                                           "event tracks $k%08X (%s): %s", eventRef->key,
                                           library.nameOf(eventRef->key).c_str(), error.what());
                        }
                    }

                    if (light->type == LightType::PointCloud) {
                        if (light->probeCloud) scene.probeClouds.push_back(std::move(sceneLight));
                    } else {
                        scene.lights.push_back(std::move(sceneLight));
                    }
                }
            }

            // An object can carry several visuals (617 in the game: water surfaces with foam and
            // depth layers, for one); each is drawn.
            const auto visuals = object.components(LyN::Objects::kComponentVisual);
            if (visuals.empty() && !hiddenAtLoad) scene.objectsWithoutMesh++;

            for (const LyN::Resource::Ref* visual : visuals) {
                auto visualInstance = assets.visualInstance(visual->key);
                u32 visualKey = visualInstance ? visualInstance->visualKey : 0;
                auto mesh = visualKey ? assets.mesh(visualKey) : nullptr;

                if (!mesh) {
                    if (!hiddenAtLoad) scene.objectsWithoutMesh++;
                    continue;
                }

                // Helper geometry: sector boxes (mu8_SpecialObject 30) and meshes with no material
                // at all (collision proxies, spawner shapes). None shows in retail; how the game
                // skips a material-less mesh isn't traced.
                if (object.specialObject == kSpecialObjectSectorBox ||
                    (!mesh->materialListKey && !visualInstance->materialListKey)) {
                    if (!hiddenAtLoad) scene.helperMeshes++;
                    continue;
                }

                // A visual whose modifier isn't rendered at start (its header's mu32_Flags without
                // bit 2: 0x63EBC0 leaves the modifier's render flag 8 clear, and the object's
                // placement, 0x63DB30, then clears its draw bits +0x18 0x1000 / 0x800 for its
                // visual, +0x60): 506 in the game, the barricades' planks, metal shutters, fog
                // volumes and the like that scripts and the gamecode show (MDF_ControlRenderSet),
                // and the Safe House's MC_Home_crossablepart over the shop's counter. Kept apart
                // as a hidden instance (with ZD_HIDE, nothing), drawn once the engine's world
                // renders its modifier (the placements' hidden visuals, k3d::ObjectPlacement)
                bool visualHidden = false;
                if (!(visualInstance->modifierFlags & kModifierRendersAtStart) && !showHidden) {
                    if (!hiddenAtLoad) scene.hiddenObjects++;
                    if (!hideNames.empty()) continue;

                    visualHidden = true;
                }

                DrawInstance instance;
                instance.objectKey = objectKey;
                instance.viiKey = visual->key;
                instance.hiddenAtLoad = hiddenAtLoad || visualHidden;

                // Its lightmap (vi +0xC0), which the render instance takes only when the visual
                // instance isn't dynamic (0x5297C0: +0x70 < 3); a dynamic one takes SH (below)
                if (auto lightmap = lightmaps.find(visual->key);
                    lightmap != lightmaps.end() && object.dynamicState < kDynamicStateTakesSh) {
                    instance.lightmapKey = lightmap->second.textureKey;
                    if (lightmap->second.rnm()) {
                        std::copy(lightmap->second.rnmKeys + 1, lightmap->second.rnmKeys + kRnmKeysEnd,
                                  instance.lightmapRnmKeys);
                    }

                    instance.precompGroup = visualInstance->lightmapGroup;  // 0x529FF0: the .vii's +0x10D
                    if (!hiddenAtLoad) scene.instancesWithLightmap++;
                }

                instance.meshKey = visualKey;
                instance.zList = visualInstance->zList;
                instance.lightMask = visualInstance->lightMask;
                instance.dynamicState = object.dynamicState;
                instance.drawMask = visualInstance->drawMask;
                instance.viewportVisibility = visualInstance->viewportVisibility;
                instance.farCullFactor = visualInstance->farCullFactor;
                instance.spotShadowBiasFactor = visualInstance->spotShadowBiasFactor;
                instance.instanceFlags = visualInstance->instanceFlags;
                visualInstance->instanceColorRgba(instance.instanceColor);
                std::copy(visualInstance->extra, visualInstance->extra + kExtraParamCount, instance.extraParam);
                instance.transform = visualTransform(world, visualInstance->instanceFlags);
                instance.sectors = sectors;

                // The .vii's own material list replaces the mesh's (zd_VIS_LoadCallback 0x7DCEB0).
                // zd_MAT_Load (0x54B2B0) keeps a null in an empty slot; with no material there are
                // no layers to draw the part through (19 of the game's 17,963 groups: gore zones,
                // test tags, a collision mesh).
                auto partMaterials = [&](const Assets::Mesh& meshAsset, std::vector<u32>& materialKeys,
                                         std::vector<u8>& noMaterial) {
                    const u32 key =
                        visualInstance->materialListKey ? visualInstance->materialListKey : meshAsset.materialListKey;
                    auto materialList = key ? assets.materialList(key) : nullptr;

                    for (const MeshPart& part : meshAsset.render.parts) {
                        // 0x4EAAA0: past the list's end its last entry (0xFFFF, the default material:
                        // [I] not drawn)
                        u32 materialKey =
                            (materialList && !materialList->empty() && part.materialId != kDefaultMaterialId)
                                ? (*materialList)[std::min<size_t>(part.materialId, materialList->size() - 1)]
                                : 0;

                        materialKeys.push_back(materialKey);
                        noMaterial.push_back(materialList && !materialKey ? 1 : 0);
                    }
                };

                partMaterials(*mesh, instance.partMaterials, instance.partNoMaterial);

                // A LOD set's other levels (0x5379E0), each its own mesh with its own material list
                if (auto lod = assets.lodSet(visualKey)) {
                    if (std::count_if(std::begin(lod->levels), std::end(lod->levels),
                                      [](u32 levelKey) { return levelKey != 0; }) > 1) {
                        instance.lod = lod;
                        instance.lodLevels.resize(kLodLevelCount);
                        instance.lodLevels[0] = {visualKey, instance.partMaterials, instance.partNoMaterial};
                        for (int i = 1; i < kLodLevelCount; i++) {
                            auto levelMesh = lod->levels[i] ? assets.mesh(lod->levels[i]) : nullptr;
                            if (!levelMesh) continue;  // no level: the pick stops before it

                            DrawInstance::LodLevel& level = instance.lodLevels[i];
                            level.meshKey = lod->levels[i];
                            partMaterials(*levelMesh, level.partMaterials, level.partNoMaterial);
                        }
                    }
                }

                // 0x4D1D70: the render instance's view distance, from its first level's volume (0x4D1D50) and its
                // matrix at the object's first update. A hidden one registers when it is shown (its modifier), with
                // this distance
                const f32 distance = cullDistance(&mesh->render.volume, instance.transform, instance.farCullFactor);
                scene.sectors.items().firstDistance(sectorItemKey(objectKey, visual->key), distance);
                if (!instance.hiddenAtLoad) registerItem(visual, distance);

                (instance.hiddenAtLoad ? scene.hiddenInstances : scene.instances).push_back(std::move(instance));
            }

            // The registration, in the object's component order, with the object's sectors (0x4A3310)
            if (!scene.sectors.empty()) {
                std::stable_sort(registrations.begin(), registrations.end(),
                                 [](const ItemRegistration& left, const ItemRegistration& right) {
                                     return left.component < right.component;
                                 });

                for (const ItemRegistration& registration : registrations) {
                    scene.sectors.items().place(registration.key, registration.distance, sectors, scene.sectors);
                }
            }
        } catch (const std::exception& error) {
            scene.objectsFailed++;
            Gear::logCoded("K3D", Gear::Severity::Warning, kLogObjectUnreadable, "object $k%08X (%s): %s", objectKey,
                           library.nameOf(objectKey).c_str(), error.what());
        }
    }

    // Phase: sampleDynamicInstances (after the object loop)
    // Dynamic objects without a lightmap take spherical harmonics from the probe cloud, sampled
    // at their bounds centre. The visual instance update (0x529FF0) only samples the cloud
    // (0x4D04E0, which also adds USE_SH to the instance) when the visual instance's +0x70 is 3 or
    // more; that byte is the object's mu8_DynamicState (obj+0x4D, copied by 0x63F550). Static
    // objects (state 0, 22,388 of the 26,431 objects with a visual; every water surface) without
    // a lightmap get the ambient term only.
    for (auto* instanceList : {&scene.instances, &scene.hiddenInstances}) {
        for (DrawInstance& instance : *instanceList) {
            if (instance.lightmapKey || instance.dynamicState < kDynamicStateTakesSh) continue;

            // 0x529FF0 -> 0x4D04E0 adds USE_SH even on a miss. 0x5AE200 initially zeros
            // PS_SHData, and 0x4D0570 leaves it unchanged if no cloud contains this position.
            instance.hasSh = true;
            auto mesh = assets.mesh(instance.meshKey);
            Gear::Vec3 centre =
                instance.transform.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);

            sampleProbeClouds(scene.probeClouds, centre, instance.sh, &instance.precompGroup);
        }
    }

    // Phase: the scene focus, the median of the objects positions axis by axis
    if (!positions.empty()) {
        auto median = [&](f32 Gear::Vec3::* axis) {
            std::vector<f32> values;
            for (auto& objectPosition : positions) values.push_back(objectPosition.*axis);

            std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
            return values[values.size() / 2];
        };

        scene.focus = {median(&Gear::Vec3::x), median(&Gear::Vec3::y), median(&Gear::Vec3::z)};
    }

    return scene;
}

}  // namespace LyN::K3D
