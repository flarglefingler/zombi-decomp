#include "K3D/Scene.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <unordered_map>
#include <functional>
#include <cstring>

#include "Gear/Logging/Log.h"
#include "K3D/ObjectVolume.h"
#include "Events/EventModifier.h"
#include "Objects/group.h"
#include "Objects/Object.h"
#include "World/WorldGroup.h"
#include "World/World.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::K3D {

bool sampleProbeClouds(const std::vector<SceneLight>& clouds, Gear::Vec3 p, f32 out[16], u8* group) {
    // 0x4D0570 walks the active clouds in list order. 0xB72310 first tests the point against
    // each cloud's box in the light object's space; 0x4CF790 then looks for a tetrahedron.
    for (const SceneLight& sl : clouds) {
        if (!sl.light || !sl.light->probeCloud) continue;
        const Gear::Vec3 q = sl.transform.inverse().transformPoint(p);
        const Gear::Vec3 h = sl.light->boxHalfSize;
        if (std::fabs(q.x) > h.x || std::fabs(q.y) > h.y || std::fabs(q.z) > h.z) continue;
        if (sl.light->probeCloud->sample(p, out)) {
            if (group) *group = sl.light->shGroup;  // 0x4D0570: the block's +0x40
            return true;
        }
    }

    return false;
}

std::optional<LyN::Resource::Resource> Assets::load(u32 key) {
    auto bytes = lib_.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("key %08X not in any archive", key));
    return LyN::Resource::Resource(std::move(*bytes));
}

bool Assets::failedBefore(u32 key) { return failed_.count(key) != 0; }

void Assets::markFailed(u32 key, const char* what, const std::exception& e) {
    if (failed_.insert(key).second) {
        Gear::logCoded("K3D", Gear::Severity::Warning, 9001, "%s $k%08X (%s): %s", what, key, lib_.nameOf(key).c_str(),
                       e.what());
    }
}

std::shared_ptr<const VisualInstance> Assets::visualInstance(u32 viiKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = visualInstances_.find(viiKey, generation_)) return *hit;
    if (failedBefore(viiKey)) return nullptr;
    try {
        auto vi = std::make_shared<const VisualInstance>(parseVisualInstance(*load(viiKey)));
        visualInstances_.put(viiKey, vi, generation_);
        return vi;
    } catch (const std::exception& e) {
        markFailed(viiKey, "visual instance", e);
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

        if (visual.type == VisualType::Lod) {
            lod = std::make_shared<LodSet>(visual.lod);
            key = visual.lod.levels[0];
            resource = load(key);
            visual = parseVisual(*resource);
            if (visual.type != VisualType::Mesh) throw Gear::LoadError("LOD level isn't a mesh");
        }

        auto m = std::make_shared<Mesh>();
        m->lod = std::move(lod);
        m->render = buildRenderMesh(visual.mesh);
        if (visual.mesh.skin) {
            m->skin = visual.mesh.skin;
            m->skinned = buildSkinnedRenderMesh(visual.mesh);
        }

        for (const LyN::Resource::Ref& ref : resource->refs()) {
            auto bytes = lib_.read(ref.key);
            if (bytes && bytes->size() >= 0x18 && std::memcmp(bytes->data() + 0x14, "MAT_", 4) == 0) {
                m->materialListKey = ref.key;
                break;
            }
        }

        meshes_.put(visualKey, m, generation_);
        return m;
    } catch (const std::exception& e) {
        markFailed(visualKey, "mesh", e);
        return nullptr;
    }
}

std::shared_ptr<const LodSet> Assets::lodSet(u32 visualKey) {
    const auto m = mesh(visualKey);  // which reads the set
    return m ? m->lod : nullptr;
}

std::shared_ptr<const std::vector<u32>> Assets::materialList(u32 key) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = materialLists_.find(key, generation_)) return *hit;
    if (failedBefore(key)) return nullptr;
    try {
        auto list = std::make_shared<std::vector<u32>>(parseMaterialList(*load(key)));
        materialLists_.put(key, list, generation_);
        return list;
    } catch (const std::exception& e) {
        markFailed(key, "material list", e);
        return nullptr;
    }
}

std::shared_ptr<const Material> Assets::material(u32 key) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = materials_.find(key, generation_)) return *hit;
    if (failedBefore(key)) return nullptr;
    try {
        auto m = std::make_shared<Material>(parseMaterial(*load(key)));
        materials_.put(key, m, generation_);
        return m;
    } catch (const std::exception& e) {
        markFailed(key, "material", e);
        return nullptr;
    }
}

std::shared_ptr<const Assets::Texture> Assets::texture(u32 texKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = textures_.find(texKey, generation_)) return *hit;
    if (failedBefore(texKey)) return nullptr;
    try {
        auto t = std::make_shared<Texture>();
        t->desc = parseTex(*load(texKey));
        if (!t->desc.videoKey) t->data = parseTdt(*load(t->desc.tdtKey));
        textures_.put(texKey, t, generation_);

        return t;
    } catch (const std::exception& e) {
        markFailed(texKey, "texture", e);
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
        auto t = std::make_shared<Texture>();
        t->desc = parseTex(*load(texKey));
        if (!t->desc.videoKey) t->data = parseTdt(*load(t->desc.tdtKey));
        return t;
    } catch (const std::exception& e) {
        markFailed(texKey, "texture", e);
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
        auto l = std::make_shared<Light>(parseLight(*load(ligKey)));
        lights_.put(ligKey, l, generation_);
        return l;
    } catch (const std::exception& e) {
        markFailed(ligKey, "light", e);
        return nullptr;
    }
}

std::shared_ptr<const LensFlare> Assets::lensFlare(u32 lnsKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = lensFlares_.find(lnsKey, generation_)) return *hit;
    if (failedBefore(lnsKey)) return nullptr;
    try {
        auto f = std::make_shared<const LensFlare>(parseLensFlare(*load(lnsKey)));
        lensFlares_.put(lnsKey, f, generation_);
        return f;
    } catch (const std::exception& e) {
        markFailed(lnsKey, "lens flare", e);
        return nullptr;
    }
}

std::shared_ptr<const OccluderFile> Assets::occluder(u32 occKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = occluders_.find(occKey, generation_)) return *hit;
    if (failedBefore(occKey)) return nullptr;
    try {
        auto f = std::make_shared<const OccluderFile>(parseOccluder(*load(occKey)));
        occluders_.put(occKey, f, generation_);
        return f;
    } catch (const std::exception& e) {
        markFailed(occKey, "occluder", e);
        return nullptr;
    }
}

std::shared_ptr<const LyN::Particles::ParticleVolumeData> Assets::particleVolume(u32 parKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = particleVolumes_.find(parKey, generation_)) return *hit;
    if (failedBefore(parKey)) return nullptr;
    try {
        auto d = std::make_shared<const LyN::Particles::ParticleVolumeData>(
            LyN::Particles::particleVolumeData(lib_, parKey));
        particleVolumes_.put(parKey, d, generation_);
        return d;
    } catch (const std::exception& e) {
        markFailed(parKey, "particle system", e);
        return nullptr;
    }
}

std::shared_ptr<const Curve> Assets::curve(u32 crvKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* hit = curves_.find(crvKey, generation_)) return *hit;
    if (failedBefore(crvKey)) return nullptr;
    try {
        auto c = std::make_shared<Curve>(parseCurve(*load(crvKey)));
        curves_.put(crvKey, c, generation_);
        return c;
    } catch (const std::exception& e) {
        markFailed(crvKey, "curve", e);
        return nullptr;
    }
}

namespace {

bool hasTag(const std::vector<u8>& bytes, const char* tag) {
    return bytes.size() >= 0x18 && std::memcmp(bytes.data() + 0x14, tag, std::strlen(tag)) == 0 &&
           (std::strlen(tag) == 4 || bytes[0x14 + std::strlen(tag)] == 0);
}

// world -> its .mdf (modifier list) -> .lml (lightmap list) and .rdp (world-wide render
// parameters, reference role 0x10028: component class 40 with flag 0x10000)
void collectWorldModifiers(const LyN::BigFile::Library& lib, const LyN::World::World& world, LightmapList& out,
                           size_t& lists, std::vector<SceneRenderParams>& renderParams) {
    for (const LyN::Resource::Ref& ref : world.refs) {
        auto mdf = lib.read(ref.key);
        if (!mdf || !hasTag(*mdf, "MDF_")) continue;
        const LyN::Resource::Resource mdfResource(std::move(*mdf));  // keep alive: the loop borrows its refs
        for (const LyN::Resource::Ref& mref : mdfResource.refs()) {
            auto bytes = lib.read(mref.key);
            if (!bytes) continue;
            try {
                if (hasTag(*bytes, "LML")) {
                    LightmapList list = parseLightmapList(LyN::Resource::Resource(std::move(*bytes)));
                    out.insert(list.begin(), list.end());
                    lists++;
                } else if (hasTag(*bytes, "RDP")) {
                    SceneRenderParams sp;
                    sp.objectKey = mref.key;
                    sp.params = LyN::World::parseRenderParams(LyN::Resource::Resource(std::move(*bytes)));
                    renderParams.push_back(std::move(sp));
                }
            } catch (const std::exception& e) {
                Gear::logCoded("K3D", Gear::Severity::Warning, 9002, "modifier $k%08X (%s): %s", mref.key,
                               lib.nameOf(mref.key).c_str(), e.what());
            }
        }
    }
}

}  // namespace

Scene buildScene(Assets& assets, const std::vector<u32>& worldKeys, BuildActivity activity) {
    Scene scene;
    std::vector<Gear::Vec3> positions;
    const LyN::BigFile::Library& lib = assets.library();

    // Lightmap lists first: the lighting layer can come after the geometry layer.
    LightmapList lightmaps;
    std::vector<LyN::World::World> worlds;

    // The kit worlds (MAP_kit.wog, which the mission states pull in through their Common group):
    // most contain templates the game clones; some also contain live camera effects. Their world
    // modifiers are global render settings like any other's; _kit_RDP's Culling.rdp sets the
    // camera's clip planes. They load first, like the Common group.
    for (u32 worldKey : LyN::World::kitWorlds(lib)) {
        if (std::find(worldKeys.begin(), worldKeys.end(), worldKey) != worldKeys.end()) continue;
        try {
            auto bytes = lib.read(worldKey);
            if (!bytes) continue;
            const LyN::World::World kit = LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));
            size_t lists = 0;
            LightmapList unused;

            collectWorldModifiers(lib, kit, unused, lists, scene.worldModifiers);

            // MAP_kit loads this world before any area (0x45B830 -> 0x610FA0).
            // These are live camera effects, not templates to duplicate. Some
            // Front Gates states also name the world directly; shelter/Swamp
            // starts do not. WeatherManager must resolve the same live objects
            // in either case, before its init takes their references.
            // [I, T10] The host still selects the required kit worlds here.
            // _kit_VFX_objects also contains placed objects that scripts apply
            // in place (e.g. the glyph doors' dust). Respect their authored
            // load flags and transforms, just as for the camera effects.
            const std::string name = lib.nameOf(worldKey);
            if (name == "_kit_VFX_camera_rain.wor" || name == "_kit_VFX_objects.wor") worlds.push_back(kit);
        } catch (const std::exception& e) {
            Gear::logCoded("K3D", Gear::Severity::Warning, 9003, "kit world $k%08X: %s", worldKey, e.what());
        }
    }

    for (u32 worldKey : worldKeys) {
        try {
            auto bytes = lib.read(worldKey);
            if (!bytes) throw Gear::LoadError("not in any archive");
            worlds.push_back(LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes))));
            if (!scene.settings && worlds.back().settings) scene.settings = worlds.back().settings;
            collectWorldModifiers(lib, worlds.back(), lightmaps, scene.lightmapLists, scene.worldModifiers);
        } catch (const std::exception& e) {
            Gear::logCoded("K3D", Gear::Severity::Error, 9001, "world $k%08X: %s", worldKey, e.what());
        }
    }

    // The sectors and portals (0x6EB110, 0x6028F0), before the objects are placed in them
    scene.sectors.build(worlds);

    // Every object: the ones the worlds list, and the members of the prefab groups they carry
    // (component class 4). Members are in world space and no world lists them; groups nest.
    struct Loaded {
        u32 key;
        LyN::Objects::Object object;
        Gear::Mat4 world;  // the object's transform composed with its father's
        bool placed = false;
        int rendered = -1;  // -1 not worked out yet
        u32 worldKey = 0;   // the world that listed it (or the group's that carried it)
        int applied = -1;   // -1 not worked out yet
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
    for (const LyN::World::KitGroup& g : LyN::World::kitGroups(lib))
        if (std::find(worldKeys.begin(), worldKeys.end(), g.worldKey) == worldKeys.end())
            walks.push_back({g.worldKey, {g.objectKey}});
    for (const LyN::World::World& world : worlds) {
        LOG_INFO("world %08X %s: %zu objects", world.key, lib.nameOf(world.key).c_str(), world.objectKeys.size());
        walks.push_back({world.key, world.objectKeys});
    }

    for (const Walk& walk : walks) {
        std::vector<u32> queue(walk.keys.rbegin(), walk.keys.rend());
        while (!queue.empty()) {
            const u32 objectKey = queue.back();
            queue.pop_back();
            if (!queued.insert(objectKey).second) continue;
            scene.objectCount++;
            try {
                auto bytes = lib.read(objectKey);
                if (!bytes) throw Gear::LoadError("not in any archive");
                LyN::Objects::Object o = LyN::Objects::parse(LyN::Resource::Resource(std::move(*bytes)));
                if (const LyN::Resource::Ref* grp = o.component(LyN::Objects::kComponentGroup)) {
                    try {
                        auto gbytes = lib.read(grp->key);
                        if (!gbytes) throw Gear::LoadError("not in any archive");
                        LyN::Objects::Group group =
                            LyN::Objects::parseGroup(LyN::Resource::Resource(std::move(*gbytes)));
                        scene.groups++;
                        for (auto it = group.members.rbegin(); it != group.members.rend(); ++it) {
                            if (!it->key) continue;
                            groups[it->key] = {objectKey, group.flags};
                            queue.push_back(it->key);
                            scene.groupMembers++;
                        }
                    } catch (const std::exception& e) {
                        Gear::logCoded("K3D", Gear::Severity::Warning, 9004, "group $k%08X (%s): %s", grp->key,
                                       lib.nameOf(grp->key).c_str(), e.what());
                    }
                }

                byKey[objectKey] = objects.size();
                objects.push_back({objectKey, std::move(o), {}, false, -1, walk.worldKey});
            } catch (const std::exception& e) {
                scene.objectsFailed++;
                Gear::logCoded("K3D", Gear::Severity::Warning, 9005, "object $k%08X (%s): %s", objectKey,
                               lib.nameOf(objectKey).c_str(), e.what());
            }
        }
    }

    // A child in a hierarchy stores its transform relative to its father (zd_OBJ_CreateHierarchy,
    // 0x62ED80). The composition rule isn't traced; the usual world = father * local fits.
    std::function<const Gear::Mat4&(size_t)> place = [&](size_t i) -> const Gear::Mat4& {
        Loaded& l = objects[i];
        if (l.placed) return l.world;
        l.placed = true;  // set first: a cycle ends at the local transform
        l.world = l.object.transform.matrix();
        if (l.object.fatherKey) {
            auto it = byKey.find(l.object.fatherKey);
            if (it != byKey.end() && it->second != i) {
                l.world = place(it->second) * l.world;
                scene.hierarchyChildren++;
            } else {
                scene.fatherlessChildren++;
            }
        }
        return l.world;
    };
    for (size_t i = 0; i < objects.size(); i++) place(i);

    // Control flag 0x10: the object renders from load (0x6322AC sets 0x20 from it; scripts toggle
    // it with OBJ_ControlRenderSet). A child renders only if its father does (0x632D10). Hidden
    // objects are level-design helpers, templates, collision overlays, cinematic props and
    // lights that scripts show. ZD_SHOW_HIDDEN=1 draws them anyway; ZD_HIDE=text[,text...] hides
    // the objects whose name contains one of the texts, and their children (a debugging aid, e.g.
    // to look through a closed door).
    const bool showHidden = Gear::switchGet("ZD_SHOW_HIDDEN") != nullptr;
    std::vector<std::string> hideNames;
    if (const char* h = Gear::switchGet("ZD_HIDE")) {
        std::string list = h;
        for (size_t pos = 0; pos <= list.size();) {
            size_t end = list.find(',', pos);
            if (end == std::string::npos) end = list.size();
            if (end > pos) hideNames.push_back(list.substr(pos, end - pos));
            pos = end + 1;
        }
    }

    std::function<bool(size_t)> rendered = [&](size_t i) -> bool {
        Loaded& l = objects[i];
        if (l.rendered >= 0) return l.rendered != 0;
        l.rendered =
            (l.object.controlFlags & LyN::Objects::kControlRenderInit) ? 1 : 0;  // set first: a cycle ends here
        if (!hideNames.empty()) {
            const std::string name = lib.nameOf(l.key);
            for (const std::string& h : hideNames)
                if (name.find(h) != std::string::npos) l.rendered = 0;
        }
        if (l.rendered && l.object.fatherKey) {
            auto it = byKey.find(l.object.fatherKey);
            if (it != byKey.end() && it->second != i && !rendered(it->second)) l.rendered = 0;
        }
        // 0x7E0B40 assigns the containing modifier (+0x60); 0x632D10
        // requires both its render flag and its owner's rendered state.
        if (l.rendered) {
            if (auto g = groups.find(l.key); g != groups.end()) {
                const auto parent = byKey.find(g->second.first);
                if (!(g->second.second & 4) || (parent != byKey.end() && !rendered(parent->second))) l.rendered = 0;
            }
        }
        return l.rendered != 0;
    };

    // The run-time applied bit 0x400 an object's initialisation gives it: 0x632250 sets 0x8 from
    // the file's 0x4 (clears it without), then 0x632BA0 sets 0x400 from 0x8 and every father's
    // 0x400 up its hierarchy (+0x60) and clears it otherwise, whatever the file's own 0x400 says
    // (22 objects with a COB have 0x400 in their file without 0x4: the subway's fake shutter
    // GPE_MetalShutterDoor_SafeHouse_FAKE LEF, the second Safe House shutter, the commodes' free
    // shelves, COL_M15_Bloqueur...). [I] The hierarchy link's own apply flag (+0xC & 2) is taken
    // as set; the table-shape chain (+0x18 & 0x200) is for run-time objects only
    std::function<bool(size_t)> applied = [&](size_t i) -> bool {
        Loaded& l = objects[i];
        if (l.applied >= 0) return l.applied != 0;
        l.applied = (l.object.controlFlags & LyN::Objects::kControlApplyInit) ? 1 : 0;  // set first: a cycle ends here
        if (l.applied && l.object.fatherKey) {
            auto it = byKey.find(l.object.fatherKey);
            if (it != byKey.end() && it->second != i && !applied(it->second)) l.applied = 0;
        }
        // The corresponding activity chain (0x632BA0).
        if (l.applied) {
            if (auto g = groups.find(l.key); g != groups.end()) {
                const auto parent = byKey.find(g->second.first);
                if (!(g->second.second & 1) || (parent != byKey.end() && !applied(parent->second))) l.applied = 0;
            }
        }
        return l.applied != 0;
    };

    for (size_t li = 0; li < objects.size(); li++) {
        const Loaded& l = objects[li];
        const u32 objectKey = l.key;
        const LyN::Objects::Object& o = l.object;
        const Gear::Mat4& world = l.world;
        const Gear::Vec3 position{world.m[12], world.m[13], world.m[14]};

        positions.push_back(position);
        scene.placements.push_back({objectKey, position, (o.controlFlags & LyN::Objects::kControlApplyInit) != 0});
        try {
            if (const LyN::Resource::Ref* rdp = o.component(LyN::Objects::kComponentRenderParams)) {
                try {
                    auto rbytes = lib.read(rdp->key);
                    if (!rbytes) throw Gear::LoadError("not in any archive");
                    SceneRenderParams sp;
                    sp.objectKey = objectKey;
                    sp.params = LyN::World::parseRenderParams(LyN::Resource::Resource(std::move(*rbytes)));
                    sp.transform = world;
                    scene.renderParams.push_back(std::move(sp));
                } catch (const std::exception& e) {
                    Gear::logCoded("K3D", Gear::Severity::Warning, 9006, "render parameters $k%08X (%s): %s", rdp->key,
                                   lib.nameOf(rdp->key).c_str(), e.what());
                }
            }

            // Sound components are only collected here; snd::SoundWorld reads them.
            size_t soundAt = size_t(-1);  // its sectors are placed below, with the others'
            if (o.component(19) || o.component(22) || o.component(23)) {
                soundAt = scene.soundObjects.size();
                scene.soundObjects.push_back({objectKey, o.controlFlags, world, o.refs});
            }

            // Collision objects (role 20) likewise, for cob::World: before the render filter, since
            // collision-only objects don't render
            const size_t firstCollision = scene.collisionObjects.size();
            for (const LyN::Resource::Ref* coi : o.components(LyN::Objects::kComponentCollision)) {
                SceneCollisionObject sc;
                sc.objectKey = objectKey;
                sc.coiKey = coi->key;
                sc.controlFlags = o.controlFlags;
                sc.hasFather = l.object.fatherKey && byKey.count(l.object.fatherKey);
                sc.applied = applied(li);
                if (sc.hasFather) {
                    sc.transform = LyN::Math::TrMatrix::fromMat4(world);
                } else {
                    const LyN::Objects::Transform& t = o.transform;
                    std::copy(t.transform, t.transform + 16, sc.transform.m);
                    std::copy(t.rotation, t.rotation + 16, sc.transform.r);
                    sc.transform.t = t.translation;
                    sc.transform.flags = t.flags;
                }

                scene.collisionObjects.push_back(sc);
            }

            // MOTION components (role 68) likewise, for the rays' surface stand-in (motion/world.h)
            for (const LyN::Resource::Ref* mtn : o.components(LyN::Objects::kComponentMotion))
                scene.motionObjects.push_back({objectKey, mtn->key, world, l.worldKey, applied(li)});

            // AI components (role 69) likewise, for the objects the engine's world runs
            // and every one, for the objects the gamecode names (wor::Objects::levelObject)
            // A particle system's item has its box when the object is first placed if the object pass prepared it
            // before its first flush (0x63B9C0 -> 0x63D8B0 -> vt+0x3C): it is applied from load, its .par applies (in
            // objectVolume) and its sectors pass the gate (0x602FE0), which with the loads' activity (BuildActivity)
            // is every object, or those the init walk left in sector 0 (it placed each by its position, as made)
            // or that are active whatever their sectors (control flag 0x20000)
            bool boxAtLoad = false;
            if (applied(li) && !o.components(LyN::Objects::kComponentParticles).empty()) {
                boxAtLoad =
                    activity == BuildActivity::Everywhere || (o.controlFlags & LyN::Objects::kControlActiveInit) != 0;
                if (!boxAtLoad) {
                    const SectorPlacement byPosition =
                        placeObject(scene.sectors, objectVolume(assets, o, false), o.controlFlags, o.sectoMask,
                                    o.sectoExceptions, world);

                    boxAtLoad = byPosition.sectors.count == 0 || byPosition.sectors.sector[0] == 0;
                }
            }

            const ObjectVolume volume = objectVolume(assets, o, boxAtLoad);

            // Keep the file's parent and local matrix as well as the initially composed
            // matrix. 0x62ED80 links the child to its father; 0x62F250 / 0x62F340
            // recompute it whenever that father turns (door tags and indicator lights).
            SceneAiObject placedObject;
            placedObject.objectKey = objectKey;
            placedObject.listFlagInit = o.listFlagInit;
            placedObject.transform = world;
            placedObject.volume = volume;
            placedObject.worldKey = l.worldKey;
            placedObject.fatherKey = o.fatherKey;
            placedObject.hierarchyLocal = o.transform.matrix();
            placedObject.controlFlags = o.controlFlags;
            placedObject.hasAnimation = o.component(14) != nullptr;
            placedObject.hasNavigationActor = o.component(0x51) != nullptr;
            placedObject.hasGroup = o.component(LyN::Objects::kComponentGroup) != nullptr;
            placedObject.sectoMask = o.sectoMask;
            placedObject.sectoExceptions = o.sectoExceptions;
            placedObject.renderedAtLoad = !((!showHidden || !hideNames.empty()) && !rendered(li));

            if (o.component(LyN::Objects::kComponentAi))
                scene.aiObjects.push_back(placedObject);
            else if (o.component(LyN::Objects::kComponentZone))
                scene.zoneObjects.push_back(placedObject);
            else if (const LyN::Resource::Ref* eve = o.component(LyN::Objects::kComponentEvents)) {
                // 0x6FF6B0 copies track bit 0x100 into its running state at
                // reset. An EVE needs no AI component to run: the menu's
                // CineEVT_CamsSnap is one such placed object.
                try {
                    auto event = LyN::Events::EventModifier::load(lib, eve->key, objectKey);
                    const auto& tracks = event->component().timeline.tracks;
                    if (std::any_of(tracks.begin(), tracks.end(),
                                    [](const LyN::Events::EventTrackRef& t) { return (t.flags & 0x100) != 0; }))
                        scene.autoEventObjects.push_back(placedObject);
                } catch (const std::exception& e) {
                    Gear::logCoded("K3D", Gear::Severity::Warning, 9007, "event object $k%08X: %s", objectKey,
                                   e.what());
                }
            }

            scene.placedObjects.push_back(std::move(placedObject));

            // Not rendered from load (control flag 0x10 clear, here or up the father chain): its
            // visuals, particles, flares and lights don't show. Its visuals are kept apart, not
            // registered (Scene::hiddenInstances), for a level object the engine's world runs and
            // the gamecode shows (OBJ_ControlRenderSet: a door's commode, docs/gpe/commodes.md);
            // with ZD_HIDE nothing is kept.
            bool hiddenAtLoad = false;
            if ((!showHidden || !hideNames.empty()) && !rendered(li)) {
                if (!o.components(LyN::Objects::kComponentVisual).empty() || o.component(LyN::Objects::kComponentLight))
                    scene.hiddenObjects++;
                if (!hideNames.empty()) continue;
                hiddenAtLoad = true;
            }

            // Its sectors (0x63E1E0, after 0x63C700 once the sectors are registered): with its
            // secto mask, from its components' volume, or its position when they give none
            // (K3D/ObjectVolume.h)
            SectorList sectors;

            if (!scene.sectors.empty() || !o.sectoExceptions.empty()) {
                const SectorPlacement placed =
                    placeObject(scene.sectors, volume, o.controlFlags, o.sectoMask, o.sectoExceptions, world);
                sectors = placed.sectors;
                if (soundAt != size_t(-1)) scene.soundObjects[soundAt].sectors = sectors;
                for (size_t c = firstCollision; c < scene.collisionObjects.size(); c++)
                    scene.collisionObjects[c].sectors = sectors;
                const bool byBox = placed.hasVolume && !placed.byCenter;
                if (placed.outside && !hiddenAtLoad)
                    scene.sectorless.push_back({objectKey, byBox ? placed.box.center : placed.point, sectors});
                static const char* findText = Gear::switchGet("ZD_FIND");  // how the object was placed
                if (!hiddenAtLoad && findText && lib.nameOf(objectKey).find(findText) != std::string::npos) {
                    std::string ex, list;
                    for (u16 e : o.sectoExceptions) ex += Gear::format("%s%+d", ex.empty() ? "" : ",", int(i16(e)));
                    for (u8 i = 0; i < sectors.count; i++)
                        list += Gear::format("%s%u", i ? "," : "", sectors.sector[i]);
                    const Gear::Vec3 at = byBox ? placed.box.center : placed.point;
                    LOG_INFO("placed %s: control flags %08X, secto mask %02X, exceptions [%s], by %s at %.2f %.2f %.2f "
                             "(half %.2f %.2f %.2f) -> sectors [%s]%s",
                             lib.nameOf(objectKey).c_str(), o.controlFlags, o.sectoMask, ex.c_str(),
                             placed.infinite   ? "nothing (infinite)"
                             : byBox           ? "its volume's box"
                             : placed.byCenter ? "its volume's centre"
                                               : "its position",
                             at.x, at.y, at.z, byBox ? placed.box.half.x : 0.0f, byBox ? placed.box.half.y : 0.0f,
                             byBox ? placed.box.half.z : 0.0f, list.empty() ? "0" : list.c_str(),
                             placed.outside ? " (outside every sector)" : "");
                }
            }

            for (const LyN::Resource::Ref* par : o.components(LyN::Objects::kComponentParticles)) {
                if (hiddenAtLoad) break;
                SceneParticles sp;
                sp.objectKey = objectKey;
                sp.fatherKey = o.fatherKey;
                sp.parKey = par->key;
                sp.transform = world;
                sp.scripted = o.component(LyN::Objects::kComponentAi) != nullptr || (o.listFlagInit & 0x20) != 0;
                sp.sectors = sectors;
                sp.applied = applied(li);
                sp.activeAlways = (o.controlFlags & LyN::Objects::kControlActiveInit) != 0;
                sp.boxAtLoad = boxAtLoad;
                scene.particles.push_back(sp);
            }

            // A flare is kept unregistered when its object isn't rendered from load or its file's
            // header lacks bit 2: a level object the engine's world runs registers it later
            // (OBJ_ControlRenderSet / MDF_ControlRenderSet, k3d::LensFlareModifier)
            if (const LyN::Resource::Ref* lns = o.component(LyN::Objects::kComponentLensFlare)) {
                if (auto flare = assets.lensFlare(lns->key)) {
                    SceneLensFlare sf;
                    sf.objectKey = objectKey;
                    sf.lnsKey = lns->key;
                    sf.registered = !hiddenAtLoad && (flare->modifierFlags & 4) != 0;
                    sf.flare = flare;
                    sf.transform = world;
                    sf.position = position;
                    sf.sectors = sectors;
                    scene.lensFlares.push_back(std::move(sf));
                }
            }

            // Its occluders (0x7606C0): a quad or more of a rendered object is entered in the sectors
            // of the object (SectorSystem::addOccluder)
            for (const LyN::Resource::Ref* occRef : o.components(kComponentOccluder)) {
                auto file = assets.occluder(occRef->key);
                if (!file) continue;
                SceneOccluder so;
                so.objectKey = objectKey;
                so.occKey = occRef->key;
                so.polygon = file->worldPolygon(world);
                so.sectors = sectors;
                so.registered = file->registers(!hiddenAtLoad);
                if (so.registered) scene.sectors.addOccluder(Occluder::make(so.polygon), sectors);
                scene.occluders.push_back(std::move(so));
            }

            // Every light component (0x63DB30 hands each component the object's state, and each
            // light registers its own item): some objects carry two. A light registers only while
            // its modifier renders (0x63F550: +0xC & 8), which the object's init takes from its
            // .lig header's bit 2 (vt+0x1C, 0x7592F0 -> 0x63EBC0): the Safe House's objective
            // placeholders (a green and a red spot each) don't, nor 10 more live lights; the
            // engine's world registers them when MDF_ControlRenderSet renders them
            // (K3D/light_modifier.h)
            for (const LyN::Resource::Ref* lig : o.components(LyN::Objects::kComponentLight)) {
                if (hiddenAtLoad) break;
                auto light = assets.light(lig->key);
                if (light && !(light->header.flags & 4)) {
                    scene.unrenderedLights++;
                    continue;
                }

                if (light && !light->live()) scene.bakeOnlyLights++;
                if (light && light->live()) {
                    SceneLight sl;
                    sl.objectKey = objectKey;
                    sl.ligKey = lig->key;
                    sl.light = light;
                    sl.transform = world;
                    sl.position = position;
                    sl.direction = Gear::normalize({world.m[4], world.m[5], world.m[6]});  // the Y axis
                    sl.sectors = sectors;

                    // The object's event tracks (.eve -> .tre): only a spin is understood
                    if (const LyN::Resource::Ref* eve = o.component(LyN::Objects::kComponentEvents)) {
                        try {
                            if (auto ebytes = lib.read(eve->key)) {
                                LyN::Resource::Resource eres(std::move(*ebytes));
                                for (const LyN::Resource::Ref& ref : eres.refs()) {
                                    auto tbytes = lib.read(ref.key);
                                    if (!tbytes) continue;
                                    LyN::Resource::Resource tres(std::move(*tbytes));
                                    if (tres.tag() == "TRE_") sl.spin = LyN::Events::parseEventSpin(tres);
                                }
                            }
                        } catch (const std::exception& e) {
                            Gear::logCoded("K3D", Gear::Severity::Warning, 9008, "event tracks $k%08X (%s): %s",
                                           eve->key, lib.nameOf(eve->key).c_str(), e.what());
                        }
                    }

                    if (light->type == LightType::PointCloud) {
                        if (light->probeCloud) scene.probeClouds.push_back(std::move(sl));
                    } else {
                        scene.lights.push_back(std::move(sl));
                    }
                }
            }

            // An object can carry several visuals (617 in the game: water surfaces with foam and
            // depth layers, for one); each is drawn.
            const auto visuals = o.components(LyN::Objects::kComponentVisual);
            if (visuals.empty() && !hiddenAtLoad) scene.objectsWithoutMesh++;
            for (const LyN::Resource::Ref* visual : visuals) {
                auto vi = assets.visualInstance(visual->key);
                u32 visualKey = vi ? vi->visualKey : 0;
                auto mesh = visualKey ? assets.mesh(visualKey) : nullptr;

                if (!mesh) {
                    if (!hiddenAtLoad) scene.objectsWithoutMesh++;
                    continue;
                }

                // Helper geometry: sector boxes (mu8_SpecialObject 30) and meshes with no material
                // at all (collision proxies, spawner shapes). None shows in retail; how the game
                // skips a material-less mesh isn't traced.
                if (o.specialObject == 30 || (!mesh->materialListKey && !vi->materialListKey)) {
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
                if (!(vi->modifierFlags & 4) && !showHidden) {
                    if (!hiddenAtLoad) scene.hiddenObjects++;
                    if (!hideNames.empty()) continue;
                    visualHidden = true;
                }

                DrawInstance inst;
                inst.objectKey = objectKey;
                inst.viiKey = visual->key;
                inst.hiddenAtLoad = hiddenAtLoad || visualHidden;

                // Its lightmap (vi +0xC0), which the render instance takes only when the visual
                // instance isn't dynamic (0x5297C0: +0x70 < 3); a dynamic one takes SH (below)
                if (auto lm = lightmaps.find(visual->key); lm != lightmaps.end() && o.dynamicState < 3) {
                    inst.lightmapKey = lm->second.textureKey;
                    if (lm->second.rnm())
                        std::copy(lm->second.rnmKeys + 1, lm->second.rnmKeys + 3, inst.lightmapRnmKeys);
                    inst.precompGroup = vi->lightmapGroup;  // 0x529FF0: the .vii's +0x10D
                    if (!hiddenAtLoad) scene.instancesWithLightmap++;
                }

                inst.meshKey = visualKey;
                inst.zList = vi->zList;
                inst.lightMask = vi->lightMask;
                inst.dynamicState = o.dynamicState;
                inst.drawMask = vi->drawMask;
                inst.viewportVisibility = vi->viewportVisibility;
                inst.farCullFactor = vi->farCullFactor;
                inst.instanceFlags = vi->instanceFlags;
                vi->instanceColorRgba(inst.instanceColor);
                std::copy(vi->extra, vi->extra + 3, inst.extraParam);
                inst.transform = visualTransform(world, vi->instanceFlags);
                inst.sectors = sectors;

                // The .vii's own material list replaces the mesh's (zd_VIS_LoadCallback 0x7DCEB0).
                // zd_MAT_Load (0x54B2B0) keeps a null in an empty slot; with no material there are
                // no layers to draw the part through (19 of the game's 17,963 groups: gore zones,
                // test tags, a collision mesh).
                auto partMaterials = [&](const Assets::Mesh& m, std::vector<u32>& mtas, std::vector<u8>& none) {
                    const u32 key = vi->materialListKey ? vi->materialListKey : m.materialListKey;
                    auto list = key ? assets.materialList(key) : nullptr;
                    for (const MeshPart& part : m.render.parts) {
                        // 0x4EAAA0: past the list's end its last entry (0xFFFF, the default material:
                        // [I] not drawn)
                        u32 mta = (list && !list->empty() && part.materialId != 0xFFFF)
                                      ? (*list)[std::min<size_t>(part.materialId, list->size() - 1)]
                                      : 0;

                        mtas.push_back(mta);
                        none.push_back(list && !mta ? 1 : 0);
                    }
                };

                partMaterials(*mesh, inst.partMaterials, inst.partNoMaterial);

                // A LOD set's other levels (0x5379E0), each its own mesh with its own material list
                if (auto lod = assets.lodSet(visualKey)) {
                    if (std::count_if(std::begin(lod->levels), std::end(lod->levels), [](u32 k) { return k != 0; }) >
                        1) {
                        inst.lod = lod;
                        inst.lodLevels.resize(6);
                        inst.lodLevels[0] = {visualKey, inst.partMaterials, inst.partNoMaterial};
                        for (int i = 1; i < 6; i++) {
                            auto levelMesh = lod->levels[i] ? assets.mesh(lod->levels[i]) : nullptr;
                            if (!levelMesh) continue;  // no level: the pick stops before it
                            DrawInstance::LodLevel& level = inst.lodLevels[i];
                            level.meshKey = lod->levels[i];
                            partMaterials(*levelMesh, level.partMaterials, level.partNoMaterial);
                        }
                    }
                }

                (inst.hiddenAtLoad ? scene.hiddenInstances : scene.instances).push_back(std::move(inst));
            }
        } catch (const std::exception& e) {
            scene.objectsFailed++;
            Gear::logCoded("K3D", Gear::Severity::Warning, 9005, "object $k%08X (%s): %s", objectKey,
                           lib.nameOf(objectKey).c_str(), e.what());
        }
    }

    // Dynamic objects without a lightmap take spherical harmonics from the probe cloud, sampled
    // at their bounds centre. The visual instance update (0x529FF0) only samples the cloud
    // (0x4D04E0, which also adds USE_SH to the instance) when the visual instance's +0x70 is 3 or
    // more; that byte is the object's mu8_DynamicState (obj+0x4D, copied by 0x63F550). Static
    // objects (state 0, 22,388 of the 26,431 objects with a visual; every water surface) without
    // a lightmap get the ambient term only.
    for (auto* list : {&scene.instances, &scene.hiddenInstances})
        for (DrawInstance& inst : *list) {
            if (inst.lightmapKey || inst.dynamicState < 3) continue;

            // 0x529FF0 -> 0x4D04E0 adds USE_SH even on a miss. 0x5AE200 initially zeros
            // PS_SHData, and 0x4D0570 leaves it unchanged if no cloud contains this position.
            inst.hasSh = true;
            auto mesh = assets.mesh(inst.meshKey);
            Gear::Vec3 c = inst.transform.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);
            sampleProbeClouds(scene.probeClouds, c, inst.sh, &inst.precompGroup);
        }

    if (!positions.empty()) {
        auto median = [&](f32 Gear::Vec3::* axis) {
            std::vector<f32> v;
            for (auto& p : positions) v.push_back(p.*axis);
            std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
            return v[v.size() / 2];
        };

        scene.focus = {median(&Gear::Vec3::x), median(&Gear::Vec3::y), median(&Gear::Vec3::z)};
    }

    return scene;
}

}  // namespace LyN::K3D
