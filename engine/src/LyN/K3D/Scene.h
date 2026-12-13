#pragma once

#include <array>
#include <memory>
#include <optional>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "Events/TrackList.h"
#include "K3D/Curve.h"
#include "K3D/LensFlare.h"
#include "K3D/Occluder/OccluderFile.h"
#include "K3D/Lights.h"
#include "K3D/Textures.h"
#include "K3D/Material.h"
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "K3D/ObjectVolume.h"
#include "K3D/Visibility.h"
#include "K3D/Visual/Visual.h"
#include "Math/Vectors.h"
#include "Particles/ParticleVolume.h"
#include "World/World.h"
#include "Gear/Types.h"

// Scene (header): the loader of the parsed assets, and the scene the level's worlds are placed into.
//  - AssetCache: one of the loader's key -> parsed file maps; each entry remembers the generation of its last use.
//  - Assets: loads a parsed file by key (meshes, materials, textures, lights, curves, lens flares, occluders, particle
//    volumes, visual instances) and caches it, like the engine's key-based loader.
//  - DrawInstance, SceneLight, LightItem, VisualShData, VisualItem, SceneLensFlare, SceneOccluder, SceneRenderParams,
//    SceneParticles: what a placed object gives the renderer (its visuals, lights, flares, occluders, volumes and
//    particle systems), or what a run-time object's modifier registers with the visibility manager.
//  - SceneSoundObject, ScenePlacement, SceneCollisionObject, SceneMotionObject, SceneAiObject: what a placed object
//    gives the engine's other systems (sound, collision, MOTION, the gamecode's objects).
//  - ObjectPlacement: a level object the engine's world runs, as the renderer takes it every frame.
//  - Scene: every list of the above for a set of worlds, filled by buildScene; sampleProbeClouds finds an
//    instance's SH.
// Was: scene.h, asset_cache.h
// Specified by: docs/formats/world.md, docs/formats/lighting.md, docs/formats/visual.md, docs/engine.md (scene
// assembly, level objects that move).

namespace LyN::K3D {

// The numbers the scene's structures are sized by (the SH block's, kShCoefficientCount, is K3D/Lights.h's)
constexpr size_t kInstanceColorChannels = 4;  // f4_ExtraColor: red, green, blue, alpha
constexpr size_t kExtraParamCount = 3;        // f3_ExtraParam, VIS_InstanceExtraSet: three floats
constexpr size_t kPrecompGroupCount = 4;  // the precomputed-light group factors (rdp::Modifier params 0x6E..0x71)

// What a draw instance or a visual item holds before its visual instance sets it
constexpr u8 kDefaultZList = 3;  // the .vii's u8_ZList
constexpr u8 kAllLightsMask = 0xFF;  // mu8_LightMask: a forward light needs a bit in common (0x4CF280)
constexpr u32 kAllViewportsVisible = 0xFFFF;  // vi +0x1C: visible in every viewport
constexpr u32 kWhiteInstanceColor = 0xFFFFFFFF;  // 0x7DB1E0: the colour before VIS_InstanceColorSet

// One of k3d::Assets' key -> parsed file maps. Each entry remembers the generation of its last use
// (Assets::beginGeneration: a level state's change), so the entries the new level state never asked
// for can be let go once nothing else holds them (`dropUnused`); a file parsed again makes the same
// object, so a dropped entry costs only that parse.
template <class T>
class AssetCache {
public:
    // The entry for `key` (a null pointer is a valid entry: a LOD set's plain mesh), or nullptr
    // when there is none. Marks it used in `generation`.
    const std::shared_ptr<const T>* find(u32 key, u64 generation) {
        auto entry = entries_.find(key);
        if (entry == entries_.end()) return nullptr;

        entry->second.generation = generation;
        return &entry->second.value;
    }

    void put(u32 key, std::shared_ptr<const T> value, u64 generation) {
        entries_[key] = Entry{std::move(value), generation};
    }

    // Replaces an entry's value without counting as a use (its owner changes it in place)
    void replace(u32 key, std::shared_ptr<const T> value) {
        if (auto entry = entries_.find(key); entry != entries_.end()) entry->second.value = std::move(value);
    }

    // Lets go of the entries last used before `generation` that only this map holds. Returns how many.
    size_t dropUnused(u64 generation) {
        size_t dropped = 0;
        for (auto entry = entries_.begin(); entry != entries_.end();) {
            if (entry->second.generation < generation && entry->second.value.use_count() <= 1) {
                entry = entries_.erase(entry);
                dropped++;
            } else {
                ++entry;
            }
        }

        return dropped;
    }

    // Move missing entries from a private loader batch into the live generation.
    void take(AssetCache& batch, u64 generation) {
        for (auto& [key, entry] : batch.entries_) {
            if (!find(key, generation)) put(key, std::move(entry.value), generation);
        }
    }

    size_t size() const { return entries_.size(); }

private:
    struct Entry {
        std::shared_ptr<const T> value;
        u64 generation = 0;
    };

    std::unordered_map<u32, Entry> entries_;
};

// Loads parsed assets by key and caches them, like the engine's key-based loader.
// A key that fails to load is remembered, logged once, and returns nullptr afterwards.
class Assets {
public:
    explicit Assets(const LyN::BigFile::Library& library) : library_(library) {}

    const LyN::BigFile::Library& library() const { return library_; }

    struct Mesh {
        RenderMesh render;
        u32 materialListKey = 0;  // the .mat this mesh references

        // A skinned mesh's skin, and its GPU vertices with their blend data for the draws a
        // skeleton poses (`render` is its bind pose, as the scene draws it)
        std::shared_ptr<const Skin> skin;
        RenderMesh skinned;
        std::shared_ptr<const LodSet> lod;  // the .lod this key named, nullptr for a plain mesh
    };

    std::shared_ptr<const Mesh> mesh(u32 visualKey);  // follows .lod to its first level
    std::shared_ptr<const LodSet> lodSet(u32 visualKey);  // nullptr: not a LOD set (Mesh::lod)
    std::shared_ptr<const std::vector<u32>> materialList(u32 key);
    std::shared_ptr<const Material> material(u32 key);
    struct Texture {
        TextureDesc desc;
        TextureData data;

        // The pixels were let go (releaseTexturePixels): `data` keeps its format, faces, mips and the
        // levels' sizes, and every level's `pixels` is empty
        bool pixelsReleased = false;
    };

    // .tex + its .tdt pixels (until the texture's pixels are released: then the same without them, for
    // whoever only needs the description or the format)
    std::shared_ptr<const Texture> texture(u32 texKey);

    // The texture with its pixels: texture()'s own while it still has them, else read again from the
    // archive (not kept). For what uploads or reads the pixels.
    std::shared_ptr<const Texture> texturePixels(u32 texKey);

    // The texture's pixels are on the GPU: let the CPU copy go (about half a GB over a level's
    // textures); texturePixels() brings them back if something asks again
    void releaseTexturePixels(u32 texKey);

    // The caches follow the level state: beginGeneration() when a new state starts to load, and
    // dropUnused() once it runs lets go of what it never asked for (an entry some other holder
    // still uses stays). Returns how many entries went.
    void takePrepared(Assets& batch);
    void beginGeneration();
    size_t dropUnused();
    std::shared_ptr<const Light> light(u32 ligKey);
    std::shared_ptr<const Curve> curve(u32 crvKey);
    std::shared_ptr<const LensFlare> lensFlare(u32 lnsKey);
    std::shared_ptr<const OccluderFile> occluder(u32 occKey);

    // A particle system's item box and header flags (vfx::particleVolumeData: the .par and its .pam files, read once)
    std::shared_ptr<const LyN::Particles::ParticleVolumeData> particleVolume(u32 parKey);

    std::shared_ptr<const VisualInstance> visualInstance(u32 viiKey);

private:
    std::optional<LyN::Resource::Resource> load(u32 key);
    bool failedBefore(u32 key);
    void markFailed(u32 key, const char* what, const std::exception& error);

    const LyN::BigFile::Library& library_;
    std::mutex mutex_;
    u64 generation_ = 1;  // beginGeneration's count
    AssetCache<Mesh> meshes_;
    AssetCache<std::vector<u32>> materialLists_;
    AssetCache<Material> materials_;
    AssetCache<Texture> textures_;
    AssetCache<Light> lights_;
    AssetCache<Curve> curves_;
    AssetCache<LensFlare> lensFlares_;
    AssetCache<OccluderFile> occluders_;
    AssetCache<LyN::Particles::ParticleVolumeData> particleVolumes_;
    AssetCache<VisualInstance> visualInstances_;
    std::unordered_set<u32> failed_;
};

struct DrawInstance {
    u32 objectKey = 0;
    u32 viiKey = 0;  // visual instance

    // lightmap .tex from the world's .lml, 0 if none or dynamic (0x5297C0); an RNM entry's slot 1
    u32 lightmapKey = 0;
    u32 lightmapRnmKeys[2] = {};  // an RNM entry's slots 2 and 3 (stages 10 and 11); 0 for a plain lightmap
    bool hasSh = false;  // 0x4D04E0: dynamic and unlightmapped uses SH even when no cloud hits
    u8 dynamicState = 0;  // the object's mu8_DynamicState: 3 or more takes SH (0x529FF0)
    f32 sh[kShCoefficientCount] = {};  // PS_SHData c0..c3; 0x5AE200 zeros the block before its first hit

    // The render-parameter settings' precomputed-light group whose factor scales its lightmap or
    // its SH (0x529FF0 -> the render instance's +0xC0, 0x5AF630): a lightmapped instance's the
    // .vii's (+0x10D), an SH one's the cloud's of its last hit (the block's +0x40, 0 before one)
    u8 precompGroup = 0;
    f32 instanceColor[kInstanceColorChannels] = {1, 1, 1, 1};  // f4_ExtraColor (the .vii's instanceColor)
    f32 extraParam[kExtraParamCount] = {};  // f3_ExtraParam (the .vii's extra)
    u32 meshKey = 0;
    Gear::Mat4 transform;
    std::vector<u32> partMaterials;  // .mta key per mesh part (0 = none)
    std::vector<u8> partNoMaterial;  // 1: the material list's slot for this part is empty; the game has

    // no material to draw it with, so it isn't drawn
    u8 zList = kDefaultZList;  // the .vii's u8_ZList: the transparent list sorts by it first (0x4D10D0)
    u8 lightMask = kAllLightsMask;  // the .vii's mu8_LightMask: a forward light needs a bit in common (0x4CF280)
    u32 drawMask = 0;  // the .vii's fileDrawMask: 0x400000 casts shadows (0x4D0AB0), 0x4 back-face culled
    u32 viewportVisibility = 0;  // the .vii's viewportVisibilityFlags (+0x88)

    // the .vii's mf32_AutoFarCullDistFactor (+0xA8): the item's view distance (cullDistance)
    f32 farCullFactor = 1;
    f32 spotShadowBiasFactor = 1;  // the .vii's +0xA4: the spot shadow casters' bias factor (0x5A6580)
    u32 instanceFlags = 0;  // the .vii's instanceFlags: bits 1, 2, 4 mirror an axis (each flips the culling)
    SectorList sectors;  // its object's sectors (0x63E1E0): drawn only when a view reaches one of them

    // A LOD set with more than one level (.lod): each level's mesh and materials, level 0 being
    // meshKey / partMaterials. The renderer picks one per frame (0x537810). Empty otherwise.
    struct LodLevel {
        u32 meshKey = 0;  // 0: the set has no such level
        std::vector<u32> partMaterials;
        std::vector<u8> partNoMaterial;
    };

    std::vector<LodLevel> lodLevels;
    std::shared_ptr<const LodSet> lod;

    // Its object isn't rendered from load (Scene::hiddenInstances): not drawn until the object the
    // engine's world runs is shown (k3d::ObjectPlacement)
    bool hiddenAtLoad = false;
};

// A light component placed by its object.
struct SceneLight {
    u32 objectKey = 0;
    u32 ligKey = 0;
    std::shared_ptr<const Light> light;
    Gear::Mat4 transform;  // object transform (rows = axes)
    Gear::Vec3 position;
    Gear::Vec3 direction;  // the object's Y axis: where spots and box lights point
    std::optional<LyN::Events::EventSpin> spin;  // its event track turns it (the Ravens Flat disco lights)
    SectorList sectors;  // its object's sectors
};

// A light item of a run-time object (its light modifier's, K3D/LightModifier.h): placed like a
// scene light, with the multiplier and flags its light has now (the gamecode sets them with
// MDF_Setf / MDF_Seti). It exists while it's registered with the visibility manager, which is
// while its object shows its lights (0x63F550); the renderer collects the registered items every
// frame like the scene's lights (Renderer::setLightItems).
struct LightItem {
    SceneLight placed;  // placed.light: the .lig as loaded
    f32 multiplier = 0;  // LIG +0xB0 now
    u32 flags = 0;  // LIG +0xA4 now
};

// A visual item of a run-time object (its visual modifier's, K3D/Visual/VisualModifier.h): the visual
// instance placed by its object. It exists while it's registered with the visibility manager,
// which is while its object shows its visuals (0x63F550); the renderer draws the registered items
// every frame like the scene's instances (Renderer::setVisualItems). A skinned mesh a skeleton
// bound (the first-person body's parts) draws with the skeleton's object's matrix and this frame's
// palette instead (docs/formats/visual.md, Skinned meshes).
// The run-time render instance's SH block is located by its +0x68 offset. 0x5AE200 zeros its
// 0x50 bytes (16 coefficients, +0x40 group, +0x44 cloud epoch) and starts its cached tetrahedron
// (+0x48) at -1, whenever 0x5AE120 builds or rebuilds the instance (0x5297C0, when the visual's
// render instance is missing or its +0x40 differs from the generation counter DAT_00D310E0).
// 0x4D0570 overwrites the coefficients, group, cloud epoch (DAT_00D93CB0 + 0x420, the number of
// point-cloud registration changes, not a frame stamp) and tetrahedron only on a hit; 0x529FF0
// leaves them after a miss. frameStamp is [I] this renderer's stand-in: the exe re-looks-up when
// the epoch differs or the visual's +0xC flag 0x80000 (set by 0x4D1B70 when its matrix changed,
// and by 0x5297C0) is set, and a hit clears the flag.
struct VisualShData {
    f32 coefficients[kShCoefficientCount] = {};
    u8 group = 0;  // +0x40: the hit cloud's precomputed-light group (its influence's +0x39)
    u64 frameStamp = 0;  // [I] the render frame of the last hit (see above)
    bool hasHit = false;
};

struct VisualItem {
    u32 objectKey = 0;  // its object's .obj (its model's, for a copy)
    u32 viiKey = 0;
    std::shared_ptr<const VisualInstance> vi;  // the draw mask, lists, colours and the visual (.geo / .lod)
    u32 instanceColor = kWhiteInstanceColor;  // 0x7DB1E0: per-copy VIS_InstanceColorSet
    f32 extra[kExtraParamCount] = {};  // 0x7DB7B0: per-copy VIS_InstanceExtraSet
    Gear::Mat4 transform;  // the item's matrix (vi +0x20): its object's (0x63F550, flag 2)
    u8 dynamicState = 0;  // vi +0x70 (0x63F550, flag 8): 3 or more takes SH (0x529FF0)
    std::shared_ptr<VisualShData> shData;  // the render instance's persistent SH block
    u32 drawMask = 0;  // vi +0x18 as it is (VIS_DrawMaskSet): the depth range 0x100, the casters 0x400000
    u32 viewportVisibility = kAllViewportsVisible;  // vi +0x1C, render command 0x45 (OBJ_SetViewportVisibility)
    SectorList sectors;  // its object's sectors

    // Its volume (vi +0x60), which the views and the spot shadow maps test through `transform`
    // (0x47D820): the visual's own (+0x10), or for a skinned visual a table links, that box in its
    // bone's space (0x63EDD0, K3D/Visual/VisualModifier.h); volumeBone: that bone's hash, 0 for none
    RenderMesh::Volume volume;
    u32 volumeBone = 0;

    // The skin binding (vi +0xB0, 0x4D3200), when a skeleton bound the mesh's skin
    bool skinned = false;

    // +0x00: the skeleton's object's world matrix, the skinned draw's (0x529FF0 -> 0x51A490)
    Gear::Mat4 skinTransform;
    Gear::Vec3 skinPosition;  // +0x40: its Hips' world position, where the SH are sampled (0x4D04E0)
    std::vector<f32> palette;  // this frame's matrices, 3 float4 per skin bone (0x5199A0)

    // Its material animation instances (vi +0xD4, K3D/MaterialAnimation/MaterialAnimation.h): a part whose .mat entry has
    // one draws its layers instead of the material's (0x4EAAA0: the entry clamped to the last, the
    // first instance registered for it)
    std::vector<MatAnimDraw> matAnims;
};

// A lens flare placed by its object.
struct SceneLensFlare {
    u32 objectKey = 0;
    u32 lnsKey = 0;

    // Its render instance registered at load (0x63F550): its object rendered from load and the
    // .lns header's bit 2 (0x63EBC0). The objects the engine's world runs change it
    // (ObjectPlacement::lensFlares)
    bool registered = true;
    std::shared_ptr<const LensFlare> flare;
    Gear::Mat4 transform;
    Gear::Vec3 position;
    SectorList sectors;  // its object's sectors
};

// An occluder (component class 35) placed by its object: the polygon in the world and whether it was
// registered with the visibility manager (SectorSystem::addOccluder; a triangle, or an object not
// rendered from load, is not: OccluderFile::registers).
struct SceneOccluder {
    u32 objectKey = 0;
    u32 occKey = 0;
    bool registered = false;
    std::vector<Gear::Vec3> polygon;  // the welded points in the world (0x7607B0)
    SectorList sectors;  // its object's sectors
};

// A render-parameter volume placed by its object.
struct SceneRenderParams {
    u32 objectKey = 0;
    LyN::World::RenderParams params;
    Gear::Mat4 transform;  // object transform; scales the boxes

    // Its object applies at load (control flag 0x4): the exe's object pass prepares an object's modifiers only
    // while it applies (0x602FE0), and the volume registers itself in that preparation (0x747380)
    bool objectApplied = true;
};

// An object with sound components (event zones 19, sound kits 22, sound fields 23), for snd.
struct SceneSoundObject {
    u32 objectKey = 0;
    u32 controlFlags = 0;  // mu32_ControlFlags: bit 0x4 = applied (active) at load
    Gear::Mat4 transform;  // world transform (rows = axes)
    std::vector<LyN::Resource::Ref> refs;  // the object's references; component class in the role

    // its object's sectors (0x63E1E0): the object pass applies it only while one is active (0x602FE0)
    SectorList sectors;
};

// Where a level object stands at load and whether it is requested active (control flag 0x8, from the file's 0x4:
// 0x632250), for what finds an object by its key before the world runs it (snd: a sound kit's localizer objects,
// whose loader keeps the object's pointer, 0x80B8B0).
struct ScenePlacement {
    u32 objectKey = 0;
    Gear::Vec3 position;
    bool requested = false;
};

// An object with a collision object (component class 20, .coi), for cob::World. Collected whether
// or not the object renders: collision-only objects (DEC_MAP_*, COL_*) are hidden and have no visual.
struct SceneCollisionObject {
    u32 objectKey = 0;
    u32 coiKey = 0;
    LyN::Math::TrMatrix transform;  // the object's world transform block (its own when it has no father)
    u32 controlFlags = 0;  // mu32_ControlFlags
    bool hasFather = false;  // composed with its father's (the block then comes from the matrix)

    // The run-time applied bit (0x400) its initialisation leaves it (0x632250: 0x8 from the file's
    // 0x4; 0x632BA0: 0x400 from 0x8 and its fathers'), whatever the file's own 0x400 says
    bool applied = false;

    // Its object's sectors (0x63E1E0), which the DYN's pair test reads (0x602FE0): count 0 or sector 0
    // is none
    SectorList sectors;
};

// An object with MOTION rigid bodies (component class 68, .mtn), for the rays' surface stand-in
// (motion/world.h). Collected whether or not the object renders.
struct SceneMotionObject {
    u32 objectKey = 0;
    u32 mtnKey = 0;
    Gear::Mat4 transform;  // the object's world transform
    u32 worldKey = 0;  // the world that listed it (a prefab group's member: the group's world)
    bool applied = true;  // 0x632250: object's initial apply state, including its fathers
};

// An object with a gamecode instance (component class 69, .ai), for the engine's world
// (wor::Objects::loadLevel), or any placed object (Scene::placedObjects). Collected whether or not
// the object renders.
struct SceneAiObject {
    u32 objectKey = 0;
    u16 listFlagInit = 0;  // .obj +0x50: LST_ObjectGet/NbGet lists (weather uses bits 5 and 6)
    Gear::Mat4 transform;  // the object's world transform
    ObjectVolume volume;  // its components' volume, which places it in the sectors (K3D/ObjectVolume.h)
    u32 worldKey = 0;  // the world that listed it (a prefab group's member: the group's world), which

    // an area change's unload drops it with (wor::Objects::worldsDrop)
    u32 fatherKey = 0;  // .obj hierarchy's father, 0x62ED80; 0 when this object has none
    Gear::Mat4 hierarchyLocal;  // the .obj transform in its father's space, before scene composition
    u32 controlFlags = 0;
    u8 sectoMask = 0;
    std::vector<u16> sectoExceptions;
    bool hasAnimation = false;  // placed ANI must initialize and run even without AI
    bool hasNavigationActor = false;  // NMOB must register before navigation Attach
    bool hasGroup = false;  // GRP members inherit its runtime apply/render state
    bool renderedAtLoad = true;  // non-AI children kept hidden must stay hidden when their father moves
};

// A level object the engine's world runs (wor::Objects::loadLevel; a door, which its gamecode
// turns), as the renderer takes it every frame (Renderer::setObjectPlacements): the scene's
// instances of that object (DrawInstance::objectKey) draw at its matrix, in its sectors, and
// without the visuals whose modifier doesn't render (MDF_ControlRenderSet: its item out of the
// visibility manager, 0x63F550). [I] The level's visuals are the scene's draws, not visual items
// of the run-time object (docs/deviations.md T26).
struct ObjectPlacement {
    u32 objectKey = 0;
    Gear::Mat4 transform;
    SectorList sectors;
    std::vector<u32> hiddenVisuals;  // the .vii keys of its visuals that don't render

    // Its visuals' viewport bits now (the render instance's +0x1C: the file's, then
    // OBJ_SetViewportVisibility's), by .vii key; a visual that isn't here keeps its file's
    std::vector<std::pair<u32, u32>> viewports;
    bool lightsVisible = true;  // OBJ_ControlRenderSet also unregisters placed light items (0x63F550)

    // Its light modifiers' multipliers now, by .lig key: MDF_Setf 1 queues the multiplier to the
    // light the renderer draws (0x7E8750 -> 0x505220), so a level light the gamecode drives (a
    // rabbids::SynchronizedBlink's) draws with it
    std::vector<std::pair<u32, f32>> lightMultipliers;

    // Its lens flare modifiers now, by .lns key (k3d::LensFlareModifier): whether the flare's render
    // instance is registered (0x63F550: the modifier renders and the object draws its visuals, so
    // OBJ_ControlRenderSet and MDF_ControlRenderSet switch it) and its intensity (MDF_Setf 1)
    struct LensFlareState {
        u32 lnsKey = 0;
        bool registered = true;
        f32 intensity = 1;
    };

    std::vector<LensFlareState> lensFlares;

    // Its render-parameter volume's precomputed-light group factors now (rdp::Modifier: the file's,
    // then what events set, 0x7AA910 params 0x6E..0x71); none without a volume
    std::optional<std::array<f32, kPrecompGroupCount>> precompGroups;
};

// A particle system (component class 10) placed by its object.
struct SceneParticles {
    u32 objectKey = 0;
    u32 fatherKey = 0;
    u32 parKey = 0;  // .par
    Gear::Mat4 transform;  // the object's world transform
    bool scripted = false;  // the object also has an .ai component: gamecode starts and drives it
    SectorList sectors;  // its object's sectors

    // The object pass's preparation hands the item its box (vt+0x3C, 0x7E9B60) for an object applied from load whose
    // .par has the apply bit that passes the sector gate (0x602FE0): `applied`, `activeAlways` (control flag 0x20000,
    // 0x40000 at run time: active whatever its sectors) and `boxAtLoad`, whether the box was in the item's volume
    // when the object was first placed (the first flush, 0x610AE0, follows that frame's preparation): the object's
    // sectors are then the box's, else its position's (BuildActivity, deviations.md T350)
    bool applied = false;
    bool activeAlways = false;
    bool boxAtLoad = false;
};

// Which sectors count as active (sector +0x244, 0x602FE0) when the objects of a world load, which decides whether
// an object's first frame prepares it (SceneParticles).
//  - Everywhere: every one, as the exe's own debug state (world +0x8B58) makes them, or as the synchronous init walk
//    (0x601CF0 with 0) leaves them: an object stays in sector 0 until its first flush, and sector 0 is active. The
//    developer views without a player (the map views, the tools) load so.
//  - AsLoaded: none but sector 0 and the objects with control flag 0x20000: the asynchronous init walk (0x60E240 ->
//    0x601CF0 with 1, 5 ms at a time) places each object by its position as it is initialised (0x601E90 -> 0x63E1E0),
//    before any player has raised a sector (ViD_SectoUpdateApply, from the player's landing in the object pass), so
//    the first preparation passes the objects in no sector alone. The game's loads (a play session) are these.
enum class BuildActivity { Everywhere, AsLoaded };

struct Scene {
    std::vector<DrawInstance> instances;

    // The visuals of the objects not rendered from load (control flag 0x10 clear), kept apart and
    // not drawn: the renderer adds them hidden, for the level objects the engine's world runs and
    // the gamecode shows (OBJ_ControlRenderSet, k3d::ObjectPlacement; a door's commode)
    std::vector<DrawInstance> hiddenInstances;

    // The visual instances of the objects the gamecode spawns that no world places (the zombie kit's
    // heads, outfits and accessories: k3d::worldVisuals), which the renderer prepares with the level so
    // that the first of each doesn't hitch a frame. Filled by whoever knows the level state's kit.
    std::vector<u32> kitVisuals;
    std::vector<SceneLight> lights;
    std::vector<SceneParticles> particles;
    std::vector<SceneLensFlare> lensFlares;
    std::vector<SceneOccluder> occluders;
    std::vector<SceneRenderParams> renderParams;
    std::vector<SceneLight> probeClouds;  // active PointCloud items, in world order (0x4D0570)
    std::optional<LyN::World::RenderSettings> settings;  // from the first world that has them

    // World modifiers: the .rdp files in the worlds' .mdf lists, global render settings that
    // compete by priority (only those applied at start count without scripts).
    std::vector<SceneRenderParams> worldModifiers;
    std::vector<SceneSoundObject> soundObjects;
    std::vector<ScenePlacement> placements;  // every object, in object order
    std::vector<SceneCollisionObject> collisionObjects;  // every COB component, in object order
    std::vector<SceneMotionObject> motionObjects;  // every MOTION component, in object order
    std::vector<SceneAiObject> aiObjects;  // every object with an AI component, in object order
    std::vector<SceneAiObject> autoEventObjects;  // EVE tracks with the play-on-load flag

    // Every object with a zone (a ZDE component) and no AI component, in object order: the zones
    // the gamecode's zone queries meet (the zombies' crawl zones, ID 14), which the engine's world
    // takes in with the level's objects (wor::Objects::loadLevelZones; [I] docs/deviations.md T22)
    std::vector<SceneAiObject> zoneObjects;

    // Every object the worlds placed, rendered or not, in object order: the level objects the
    // gamecode names by reference (a door lock's commode), which the engine's world takes in when
    // they're named (wor::Objects::levelObject; [I] docs/deviations.md T22)
    std::vector<SceneAiObject> placedObjects;

    // The loaded worlds' sectors and portals (the *_SECTO worlds), for the views' traversal.
    // Empty when no sector world is loaded: then nothing is culled by sectors.
    SectorSystem sectors;

    // The objects whose volume (or point) is in no sector (0x63E1E0's query found none), for
    // ZD_SECTORS: in sector 0, drawn from everywhere, unless their exceptions add sectors; then
    // only in those.
    struct SectorlessObject {
        u32 objectKey;
        Gear::Vec3 point;  // the volume's centre, or the point queried
        SectorList sectors;
    };

    std::vector<SectorlessObject> sectorless;
    Gear::Vec3 focus;  // median object position, a good place to start the camera
    size_t objectCount = 0;
    size_t objectsWithoutMesh = 0;
    size_t groups = 0;  // prefab groups followed
    size_t groupMembers = 0;  // their members
    size_t hierarchyChildren = 0;
    size_t fatherlessChildren = 0;
    size_t helperMeshes = 0;  // sector boxes and material-less meshes, not drawn

    // not rendered at load (control flag 0x10 clear, here or up the father chain)
    size_t hiddenObjects = 0;
    size_t objectsFailed = 0;
    size_t lightmapLists = 0;
    size_t instancesWithLightmap = 0;
    size_t bakeOnlyLights = 0;  // not live at runtime (Light::live)
    size_t unrenderedLights = 0;  // their modifier doesn't render (the .lig header's bit 2): not registered
};

Scene buildScene(Assets& assets, const std::vector<u32>& worldKeys, BuildActivity activity = BuildActivity::Everywhere);

// 0x4D0570: try each active point cloud whose oriented influence box contains p; the first
// cloud with a containing tetrahedron supplies PS_SHData, and its precomputed-light group `group`
// (the SH block's +0x40). A miss leaves both unchanged; the caller decides its USE_SH flag
// independently.
bool sampleProbeClouds(const std::vector<SceneLight>& clouds, Gear::Vec3 p, f32 out[kShCoefficientCount],
                       u8* group = nullptr);
}  // namespace LyN::K3D
