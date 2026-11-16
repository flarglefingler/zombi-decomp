// zd_scene <Data dir> <world key hex | wog:LevelState>...
// Builds a scene and loads every mesh, material and texture it uses, then prints totals.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <unordered_map>

#include "Gear/Logging/Fatal.h"
#include "Gear/Logging/Log.h"
#include "K3D/ObjectVolume.h"
#include "K3D/Scene.h"
#include "Objects/Object.h"
#include "World/WorldGroup.h"
#include "Gear/Logging/DebugSwitches.h"

int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < 3) {
        std::fprintf(stderr, "usage: zd_scene <Data dir> <world key hex>...\n");
        return 2;
    }

    auto t0 = std::chrono::steady_clock::now();
    LyN::BigFile::Library lib(argv[1]);
    auto t1 = std::chrono::steady_clock::now();
    LyN::K3D::Assets assets(lib);
    std::vector<u32> worlds;

    for (int i = 2; i < argc; i++) {
        // "wog:Name": a level state's worlds, as the game loads it (wor::worldsToLoad)
        if (std::strncmp(argv[i], "wog:", 4) == 0) {
            const u32 group = lib.keyByName(std::string(argv[i] + 4) + ".wog");
            if (!group) {
                std::fprintf(stderr, "no level state %s\n", argv[i] + 4);
                return 2;
            }

            const auto w = LyN::World::worldsToLoad(lib, group);
            worlds.insert(worlds.end(), w.begin(), w.end());
        } else {
            worlds.push_back(u32(std::strtoul(argv[i], nullptr, 16)));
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
        std::unordered_map<u32, const LyN::K3D::SceneAiObject*> placed;
        for (const auto& po : scene.placedObjects) placed[po.objectKey] = &po;
        size_t total = 0, applied = 0, boxed = 0, differ = 0, positionDiffer = 0, outside = 0;
        for (const auto& po : scene.placedObjects) {
            if (!po.sectoMask) continue;
            auto bytes = lib.read(po.objectKey);
            if (!bytes) continue;
            const LyN::Objects::Object o = LyN::Objects::parse(LyN::Resource::Resource(std::move(*bytes)));
            const auto parts = o.components(LyN::Objects::kComponentParticles);
            if (parts.empty()) continue;
            total++;
            const bool isApplied = po.controlFlags & LyN::Objects::kControlApplyInit;
            for (const LyN::Resource::Ref* par : parts) {
                auto data = assets.particleVolume(par->key);
                if (!data) continue;
                const bool prepared = isApplied && (data->modifierFlags & 1);
                const LyN::K3D::ObjectVolume asMade = LyN::K3D::objectVolume(assets, o, false),
                                             asBox = LyN::K3D::objectVolume(assets, o, true);

                auto list = [&](const LyN::K3D::ObjectVolume& v) {
                    const LyN::K3D::SectorPlacement p = LyN::K3D::placeObject(
                        scene.sectors, v, po.controlFlags, po.sectoMask, po.sectoExceptions, po.transform);
                    std::string s;

                    for (u8 i = 0; i < p.sectors.count; i++)
                        s += Gear::format("%s%u", i ? "," : "", p.sectors.sector[i]);
                    return std::make_pair(s.empty() ? std::string("0") : s, p.outside);
                };

                const auto [byMade, outMade] = list(asMade);
                const auto [byBox, outBox] = list(asBox);
                const auto [byPosition, outPosition] = list(LyN::K3D::ObjectVolume{});
                const auto [byScene, outScene] = list(po.volume);

                applied += prepared;
                boxed += byBox != byMade;
                differ += byBox != byPosition;
                positionDiffer += byMade != byPosition;
                outside += outPosition;
                std::printf(
                    "particles %-44s par %-36s flags %02X ctrl %08X applied %d slots %zu emitters %zu box %.3f %.3f %.3f .. %.3f %.3f %.3f "
                    "sectors by position [%s]%s as made [%s] by box [%s] scene [%s]%s\n",
                    lib.nameOf(po.objectKey).c_str(), lib.nameOf(par->key).c_str(), data->modifierFlags,
                    po.controlFlags, int(prepared), data->slots, data->emitters, data->box.lo.x, data->box.lo.y,
                    data->box.lo.z, data->box.hi.x, data->box.hi.y, data->box.hi.z, byPosition.c_str(),
                    outPosition ? " (outside)" : "", byMade.c_str(), byBox.c_str(), byScene.c_str(),
                    byBox != byPosition ? " DIFFERS-BY-BOX" : "");
            }
        }

        size_t boxAtLoad = 0, particleObjects = 0;
        for (const LyN::K3D::SceneParticles& sp : scene.particles) {
            particleObjects++;
            boxAtLoad += sp.boxAtLoad;
        }

        std::printf("scene particle objects (any mask): %zu, with the item's box at the first placement (%s): %zu\n",
                    particleObjects, asLoaded ? "as loaded" : "everywhere", boxAtLoad);
        std::printf(
            "particle objects with a mask: %zu, prepared (applied, the .par applies): %zu, box differs from position: %zu, "
            "as made differs from position: %zu, outside every sector by position: %zu\n",
            total, applied, differ, positionDiffer, outside);

        return 0;
    }

    // ZD_RNM_CENSUS=1 (and nothing else is done): the instances that take an RNM lightmap set (a type 3 .lml entry,
    // docs/formats/lighting.md Lightmaps: USE_RNM, OT-0132) with the three textures and, per part, each active
    // layer's class and for BasicRabbids the pixel shader's define bits as the key builder 0x4FFDC0 sets them
    // (basic.fx's list, bit i of the file's mask) against the ten USE_RNM variants the PC cache has for basic.fx
    // (file 45: G-buffer masks 0x20, 0x4480, 0x4080, 0, 0x44A4, 0xA0, 0x4000, 0x480, 0x4024; forward 0x4493 with
    // the RGB10A2 and box environment bits). One line per instance part, then the totals.
    if (Gear::switchGet("ZD_RNM_CENSUS")) {
        constexpr u32 kCachedG[] = {0x20, 0x4480, 0x4080, 0x0, 0x44A4, 0xA0, 0x4000, 0x480, 0x4024};
        constexpr u32 kCachedForward = 0x4493;
        size_t instances = 0, parts = 0, basicLayers = 0, otherLayers = 0, withVariant = 0, withoutVariant = 0;
        std::map<std::string, size_t> classes;

        const auto census = [&](const LyN::K3D::DrawInstance& inst, const char* where) {
            if (!inst.lightmapRnmKeys[0]) return;
            instances++;
            const Gear::Vec3 at = inst.transform.transformPoint({});
            std::printf("rnm %-6s %-44s vii %-32s at %.1f %.1f %.1f  RNM %s %s %s\n", where,
                        lib.nameOf(inst.objectKey).c_str(), lib.nameOf(inst.viiKey).c_str(), at.x, at.y, at.z,
                        lib.nameOf(inst.lightmapKey).c_str(), lib.nameOf(inst.lightmapRnmKeys[0]).c_str(),
                        lib.nameOf(inst.lightmapRnmKeys[1]).c_str());
            if (auto t = assets.texture(inst.lightmapKey)) {  // PS_LMScale / PS_LMOffset: the first map's
                const auto& d = t->desc;
                std::printf("      lmScale %.3f %.3f %.3f lmOffset %.3f %.3f %.3f\n", d.colorScale[0], d.colorScale[1],
                            d.colorScale[2], d.colorOffset[0], d.colorOffset[1], d.colorOffset[2]);
            }

            for (size_t p = 0; p < inst.partMaterials.size(); p++) {
                if (p < inst.partNoMaterial.size() && inst.partNoMaterial[p]) continue;
                auto mta = inst.partMaterials[p] ? assets.material(inst.partMaterials[p]) : nullptr;
                if (!mta) continue;
                parts++;
                for (size_t l = 0; l < mta->layers.size(); l++) {
                    const LyN::K3D::MaterialLayer& layer = mta->layers[l];
                    if (layer.inactive) continue;
                    classes[layer.className]++;
                    if (!layer.isClass("BasicRabbids")) {
                        otherLayers++;
                        std::printf("      part %zu %s layer %zu class %s\n", p,
                                    lib.nameOf(inst.partMaterials[p]).c_str(), l, layer.className.c_str());
                        continue;
                    }

                    basicLayers++;
                    namespace F = LyN::K3D::BasicRabbidsFlags;
                    u32 mask = 0;
                    const bool forward = layer.blendMode >= 1 && layer.blendMode <= 4;
                    if (forward) {
                        mask |= 1u << 4;
                        if (layer.classFlags & F::kDiffuseLighting) mask |= 1u << 0;
                        if (layer.classFlags & F::kSpecularLighting) mask |= 1u << 1;
                    }

                    if (layer.classFlags & F::kAlphaTest) {
                        mask |= 1u << 5;
                        auto t = assets.texture(layer.slotKey(0));
                        if (t && t->data.format == LyN::K3D::PixelFormat::DXT1) mask |= 1u << 2;
                    }

                    if (layer.rgbaoKey()) {
                        if (layer.rgbaoMode & 1) mask |= 1u << 6;
                        if (layer.rgbaoMode & 2) mask |= 1u << 13;
                        if (layer.classFlags & F::kUv2Details) mask |= 1u << 15;
                    }

                    if (layer.normalMapKey()) {
                        mask |= 1u << 7;
                        auto t = assets.texture(layer.normalMapKey());
                        if (t && t->data.format == LyN::K3D::PixelFormat::BC5) mask |= 1u << 10;
                    }

                    // (USE_INSTANCECOLOR and USE_INSTANCECOLOR2, bits 8 and 9, are vertex shader defines only:
                    // 0x4FFDC0 sets them in the key's +0x38/+0x3c words, not the pixel shader's +0x40/+0x44)
                    if (layer.classFlags & F::kRim) mask |= 1u << 11;
                    if (layer.classFlags & F::kRimVertexNormal) mask |= 1u << 12;
                    if (layer.uv1ParamsKey()) mask |= 1u << 14;
                    bool cached = false;
                    if (forward) {
                        cached = (mask & ~0x3u) == (kCachedForward & ~0x3u) && (mask & 3) == 3;  // lit forward draws
                    } else {
                        for (u32 c : kCachedG) cached |= c == mask;
                    }

                    (cached ? withVariant : withoutVariant)++;
                    std::printf("      part %zu %s layer %zu BasicRabbids mask %04X %s%s\n", p,
                                lib.nameOf(inst.partMaterials[p]).c_str(), l, mask, forward ? "forward " : "",
                                cached ? "cached" : "NO CACHED USE_RNM VARIANT");
                }
            }
        };

        for (const auto& inst : scene.instances) census(inst, "scene");
        for (const auto& inst : scene.hiddenInstances) census(inst, "hidden");
        std::printf(
            "RNM instances %zu, their parts %zu, BasicRabbids layers %zu (%zu with a cached USE_RNM variant, %zu without), "
            "other active layers %zu\n",
            instances, parts, basicLayers, withVariant, withoutVariant, otherLayers);
        for (const auto& [name, n] : classes) std::printf("  class %-24s %zu\n", name.c_str(), n);

        return 0;
    }

    if (const char* name = Gear::switchGet("ZD_FIND_DIFFUSE")) {
        const u32 key = lib.keyByName(name);
        std::set<u32> checked;
        for (const auto& archive : lib.archives()) {
            for (const auto& entry : archive->entries()) {
                if (entry.name.size() < 4 || entry.name.substr(entry.name.size() - 4) != ".mta" ||
                    !checked.insert(entry.key).second)
                    continue;
                auto material = assets.material(entry.key);
                if (!material) continue;
                bool found = false;
                for (const auto& layer : material->layers)
                    for (u32 slot : layer.textureSlots) found |= slot == key;
                if (found) std::printf("material video texture %s (%08X)\n", entry.name.c_str(), entry.key);
            }
        }

        const auto inspect = [&](const auto& inst) {
            for (u32 materialKey : inst.partMaterials) {
                auto material = materialKey ? assets.material(materialKey) : nullptr;
                if (!material) continue;
                bool found = false;
                for (const auto& layer : material->layers)
                    for (u32 slot : layer.textureSlots) found |= slot == key;
                if (!found) continue;
                auto mesh = assets.mesh(inst.meshKey);
                const auto center =
                    inst.transform.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);

                std::printf("diffuse %-32s %-32s at %.3f %.3f %.3f\n", lib.nameOf(inst.objectKey).c_str(),
                            lib.nameOf(materialKey).c_str(), center.x, center.y, center.z);
            }
        };

        for (const auto& inst : scene.instances) inspect(inst);
        for (const auto& inst : scene.hiddenInstances) inspect(inst);
    }

    std::set<u32> meshes, materials;
    size_t triangles = 0, textured = 0, untextured = 0, alpha[3] = {};
    for (const auto& inst : scene.instances) {
        if (meshes.insert(inst.meshKey).second) triangles += assets.mesh(inst.meshKey)->render.indices.size() / 3;
        for (u32 mta : inst.partMaterials) {
            if (!mta || !materials.insert(mta).second) continue;
            auto m = assets.material(mta);
            if (!m) continue;
            alpha[int(m->alpha())]++;
            (m->diffuseKey() && assets.texture(m->diffuseKey()) ? textured : untextured)++;
        }
    }

    auto t2 = std::chrono::steady_clock::now();
    auto ms = [](auto a, auto b) { return (long)std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count(); };
    std::printf("objects %zu, instances %zu, without mesh %zu, failed %zu; prefab groups %zu with %zu members, "
                "hierarchy children %zu (%zu without their father), helper meshes %zu, hidden %zu\n",
                scene.objectCount, scene.instances.size(), scene.objectsWithoutMesh, scene.objectsFailed, scene.groups,
                scene.groupMembers, scene.hierarchyChildren, scene.fatherlessChildren, scene.helperMeshes,
                scene.hiddenObjects);
    std::printf("unique meshes %zu (%zu triangles), materials %zu: textured %zu, untextured %zu; "
                "opaque %zu, mask %zu, blend %zu\n",
                meshes.size(), triangles, materials.size(), textured, untextured, alpha[0], alpha[1], alpha[2]);
    size_t dynamicLightmapped = 0;  // dynamic (state 3 or more) with a lightmap: the exe takes SH (0x5297C0)
    for (const auto& inst : scene.instances) dynamicLightmapped += inst.lightmapKey && inst.dynamicState >= 3;
    std::printf("lightmap lists %zu, instances with a lightmap %zu of %zu (%zu of them dynamic)\n", scene.lightmapLists,
                scene.instancesWithLightmap, scene.instances.size(), dynamicLightmapped);
    size_t byType[16] = {}, shadowed = 0, withSh = 0;
    for (const auto& l : scene.lights) {
        byType[u8(l.light->type) & 15]++;
        if (l.light->flags & LyN::K3D::LightFlags::kCastShadows) shadowed++;
    }

    for (const auto& inst : scene.instances) withSh += inst.hasSh;

    // the probe clouds with their precomputed-light groups (the influence's +0x39)
    std::string clouds = scene.probeClouds.empty() ? "no" : "yes, groups";
    for (const auto& c : scene.probeClouds) clouds += Gear::format(" %u", unsigned(c.light->shGroup));
    std::printf("lights %zu (omni %zu, spot %zu, box %zu, env %zu, area %zu), casting shadows %zu, bake-only %zu; "
                "probe cloud %s, instances with SH %zu\n",
                scene.lights.size(), byType[0], byType[4], byType[5], byType[6] + byType[7] + byType[8], byType[14],
                shadowed, scene.bakeOnlyLights, clouds.c_str(), withSh);
    if (Gear::switchGet("ZD_LIST_LIGHTS")) {
        for (const auto& l : scene.lights) {
            const LyN::K3D::Light& L = *l.light;
            auto c = L.rgb();
            std::string sectors;

            for (u8 i = 0; i < l.sectors.count; i++) sectors += Gear::format("%s%u", i ? "," : "", l.sectors.sector[i]);
            std::printf(
                "  %-28s type %2u flags %08X pos %7.2f %7.2f %6.2f dir %5.2f %5.2f %5.2f rgb %.2f %.2f %.2f x%.2f "
                "near %.2f far %.2f cone %.2f-%.2f nAtt %.2f shadow lod %.2f shaft %.2f %.2f %.2f sectors %s "
                "render mask %08X viewports %08X light mask %02X\n",
                assets.library().nameOf(l.objectKey).c_str(), unsigned(L.type), L.flags, l.position.x, l.position.y,
                l.position.z, l.direction.x, l.direction.y, l.direction.z, c.x, c.y, c.z, L.multiplier, L.nearRadius,
                L.farRadius, L.littleAlpha, L.bigAlpha, L.normalAttFactor, L.shadowLodDist, L.shaft[0], L.shaft[1],
                L.shaft[2], sectors.c_str(), L.editableRenderMask, L.viewportVisibility, unsigned(L.lightMask));
            if (L.type >= LyN::K3D::LightType::BoxEnv && L.type <= LyN::K3D::LightType::InfiniteEnv) {
                const LyN::K3D::EnvData& e = L.env;
                std::printf(
                    "      environment: cubemap %08X (%s), twist %.2f, capture offset %.2f %.2f %.2f distance %.1f "
                    "background %08X, filter %.3f contrast %.3f pivot %.3f saturation %.3f, render mask %04X\n",
                    e.cubemap, e.cubemap ? assets.library().nameOf(e.cubemap).c_str() : "captured at run time", e.twist,
                    e.offset.x, e.offset.y, e.offset.z, e.cullDistance, e.background, e.filter, e.contrast,
                    e.contrastPivot, e.saturation, L.editableRenderMask);
            }
        }
    }

    if (scene.settings) {
        const auto& st = *scene.settings;
        std::printf(
            "render settings v%u: priority %u, groups %08X, effects %05X, ambient %06X, light factor %.2f, HDR v%u "
            "luminance control %.2f %.2f\n",
            st.version, st.priority, st.groups, st.post.effects, st.ambient & 0xFFFFFF, st.lightFactor, st.hdr.version,
            st.hdr.luminanceControl[0], st.hdr.luminanceControl[1]);
    }

    for (const auto& wm : scene.worldModifiers) {
        const auto& st = wm.params.settings;
        std::printf("world modifier %s (%s): priority %u, layer %u, viewports %02X, fades %.2f / %.2f s, groups %08X, "
                    "effects %05X, ambient %06X, saturation %.2f, noise %.2f, vignette %s (strength %.2f, centre %.2f, "
                    "width %.2f)\n",
                    assets.library().nameOf(wm.objectKey).c_str(), wm.params.applied ? "applied" : "script-driven",
                    st.priority, st.layer, st.viewports, st.fadeIn, st.fadeOut, st.groups, st.post.effects,
                    st.ambient & 0xFFFFFF, st.post.saturation, st.post.noise,
                    assets.library().nameOf(st.post.vignetteTexture).c_str(), st.post.vignetteStrength,
                    st.post.vignetteCenter, st.post.vignetteWidth);
    }

    for (const auto& rp : scene.renderParams) {
        const auto& post = rp.params.settings.post;
        std::printf("render parameters %s (%s, priority %u, layer %u, groups %08X): ambient %06X, light factor %.2f, "
                    "remap %s (%s), saturation %.2f, noise %.2f, box near %.1f %.1f %.1f far %.1f %.1f %.1f\n",
                    assets.library().nameOf(rp.objectKey).c_str(), rp.params.applied ? "applied" : "script-driven",
                    rp.params.settings.priority, rp.params.settings.layer, rp.params.settings.groups,
                    rp.params.settings.ambient & 0xFFFFFF, rp.params.settings.lightFactor,
                    post.remapEnabled ? "on" : "off", assets.library().nameOf(post.remapCurves[3]).c_str(),
                    post.saturation, post.noise, rp.params.boxNear[0], rp.params.boxNear[1], rp.params.boxNear[2],
                    rp.params.boxFar[0], rp.params.boxFar[1], rp.params.boxFar[2]);
        const Gear::Mat4& t = rp.transform;
        std::printf(
            "  transform: x axis %.2f %.2f %.2f, y axis %.2f %.2f %.2f, z axis %.2f %.2f %.2f, origin %.2f %.2f %.2f\n",
            t.m[0], t.m[1], t.m[2], t.m[4], t.m[5], t.m[6], t.m[8], t.m[9], t.m[10], t.m[12], t.m[13], t.m[14]);
    }

    // ZD_PROBE="x,y,z": the instances whose world bounds contain the point, with their materials.
    if (const char* probe = Gear::switchGet("ZD_PROBE")) {
        Gear::Vec3 p{};
        std::sscanf(probe, "%f,%f,%f", &p.x, &p.y, &p.z);
        const auto& lib = assets.library();
        for (const auto& inst : scene.instances) {
            auto mesh = assets.mesh(inst.meshKey);
            Gear::Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
            for (int i = 0; i < 8; i++) {
                Gear::Vec3 c{(i & 1) ? mesh->render.boundsMax.x : mesh->render.boundsMin.x,
                             (i & 2) ? mesh->render.boundsMax.y : mesh->render.boundsMin.y,
                             (i & 4) ? mesh->render.boundsMax.z : mesh->render.boundsMin.z};
                Gear::Vec3 w = inst.transform.transformPoint(c);

                lo = {std::min(lo.x, w.x), std::min(lo.y, w.y), std::min(lo.z, w.z)};
                hi = {std::max(hi.x, w.x), std::max(hi.y, w.y), std::max(hi.z, w.z)};
            }

            const f32 e = 0.05f;  // flat meshes
            if (p.x < lo.x - e || p.y < lo.y - e || p.z < lo.z - e || p.x > hi.x + e || p.y > hi.y + e ||
                p.z > hi.z + e)
                continue;
            std::printf("%s (%s), lightmap %s, dynamic state %u, bounds %.1f %.1f %.1f .. %.1f %.1f %.1f\n",
                        lib.nameOf(inst.objectKey).c_str(), lib.nameOf(inst.meshKey).c_str(),
                        lib.nameOf(inst.lightmapKey).c_str(), inst.dynamicState, lo.x, lo.y, lo.z, hi.x, hi.y, hi.z);
            if (inst.lightmapKey) {
                if (auto t = assets.texture(inst.lightmapKey)) {
                    const auto& d = t->desc;
                    std::printf("  lightmap scale %.3f %.3f %.3f, offset %.3f %.3f %.3f\n", d.colorScale[0],
                                d.colorScale[1], d.colorScale[2], d.colorOffset[0], d.colorOffset[1], d.colorOffset[2]);
                }
            }

            if (mesh->render.hasColor) {
                f32 mn[4] = {1, 1, 1, 1}, mx[4] = {}, avg[4] = {};
                for (const auto& v : mesh->render.vertices) {
                    for (int c = 0; c < 4; c++) {
                        mn[c] = std::min(mn[c], v.color[c]);
                        mx[c] = std::max(mx[c], v.color[c]);
                        avg[c] += v.color[c] / f32(mesh->render.vertices.size());
                    }
                }

                std::printf(
                    "  colour 0 over %zu vertices: min %.2f %.2f %.2f %.2f, max %.2f %.2f %.2f %.2f, mean %.2f %.2f %.2f %.2f\n",
                    mesh->render.vertices.size(), mn[0], mn[1], mn[2], mn[3], mx[0], mx[1], mx[2], mx[3], avg[0],
                    avg[1], avg[2], avg[3]);
            }

            for (u32 mta : inst.partMaterials) {
                auto m = mta ? assets.material(mta) : nullptr;
                if (!m) continue;
                std::printf("  %s\n", lib.nameOf(mta).c_str());
                for (const auto& layer : m->layers) {
                    f32 mul[4];
                    layer.diffuseMultiplier(mul);
                    std::printf("    %s v%u flags %08X mul %.2f %.2f %.2f:", layer.className.c_str(),
                                layer.classVersion, layer.classFlags, mul[0], mul[1], mul[2]);
                    for (size_t s = 0; s < layer.textureSlots.size(); s++) {
                        bool on = s >= layer.slotParams.size() || layer.slotParams[s].enabled;
                        if (layer.textureSlots[s])
                            std::printf(" [%zu]%s%s", s, lib.nameOf(layer.textureSlots[s]).c_str(), on ? "" : " (off)");
                    }

                    std::printf("\n");
                    if (layer.className == "CrackDirt") {
                        const auto& cd = layer.crackDirt;
                        std::printf(
                            "    alpha %.2f, blend %u, fade %.0f-%.0f, hardness %.2f +/- %.2f, uv scale %.2f %.2f\n",
                            cd.alpha, cd.blendMode, cd.fadeNear, cd.fadeFar, cd.hardnessCenter, cd.hardnessWidth,
                            cd.uvScale[0], cd.uvScale[1]);
                    }
                }
            }
        }
    }

    if (Gear::switchGet("ZD_LIST_FLARES")) {
        for (const auto& f : scene.lensFlares) {
            std::printf("flare %-40s at %7.1f %7.1f %6.1f, %zu elements, box %.1f %.1f %.1f .. %.1f %.1f %.1f\n",
                        assets.library().nameOf(f.objectKey).c_str(), f.position.x, f.position.y, f.position.z,
                        f.flare->elements.size(), f.flare->boxMin[0], f.flare->boxMin[1], f.flare->boxMin[2],
                        f.flare->boxMax[0], f.flare->boxMax[1], f.flare->boxMax[2]);
            {
                const Gear::Mat4& t = f.transform;
                auto len = [&](int c) {
                    return std::sqrt(t.m[c * 4] * t.m[c * 4] + t.m[c * 4 + 1] * t.m[c * 4 + 1] +
                                     t.m[c * 4 + 2] * t.m[c * 4 + 2]);
                };

                std::printf("  object scale %.3f %.3f %.3f: box size in the world %.2f x %.2f x %.2f m\n", len(0),
                            len(1), len(2), (f.flare->boxMax[0] - f.flare->boxMin[0]) * len(0),
                            (f.flare->boxMax[1] - f.flare->boxMin[1]) * len(1),
                            (f.flare->boxMax[2] - f.flare->boxMin[2]) * len(2));
            }

            std::printf("  flags %X, intensity %.2f, fade in %.1f..%.1f, out %.1f..%.1f\n", f.flare->flags,
                        f.flare->intensity, f.flare->fadeIn[0], f.flare->fadeIn[1], f.flare->fadeOut[0],
                        f.flare->fadeOut[1]);
            for (const auto& e : f.flare->elements) {
                std::printf("  %-20s dirt %-18s flags %2X blend %2u size %5.2f %5.2f pos %5.2f edge %4.1f "
                            "intensity %5.2f colour %06X alpha %4.2f %4.2f aspect %5.2f %5.2f rot %.0f\n",
                            assets.library().nameOf(e.texture).c_str(),
                            e.dirt ? assets.library().nameOf(e.dirt).c_str() : "-", e.flags, e.blend, e.size[0],
                            e.size[1], e.position, e.edgeFade, e.intensity, e.color & 0xFFFFFF, e.alpha[0], e.alpha[1],
                            e.aspect[0], e.aspect[1], e.rotation);
            }
        }
    }

    // ZD_LIST_SFX=1 (or =text to filter by object or material name): every draw whose material
    // has a SplashRabbids or Refraction layer or more than one layer, with each layer's parameters.
    if (const char* filter = Gear::switchGet("ZD_LIST_SFX")) {
        const auto& lib = assets.library();
        const bool all = std::strcmp(filter, "1") == 0;
        for (const auto& inst : scene.instances) {
            auto mesh = assets.mesh(inst.meshKey);
            for (size_t p = 0; p < mesh->render.parts.size() && p < inst.partMaterials.size(); p++) {
                auto m = inst.partMaterials[p] ? assets.material(inst.partMaterials[p]) : nullptr;
                if (!m) continue;
                bool splash = false;
                for (const auto& l : m->layers) splash |= l.className == "SplashRabbids" || l.className == "Refraction";
                if (!splash && m->layers.size() < 2) continue;
                const std::string obj = lib.nameOf(inst.objectKey), mat = lib.nameOf(inst.partMaterials[p]);
                if (!all && obj.find(filter) == std::string::npos && mat.find(filter) == std::string::npos) continue;
                Gear::Vec3 c = inst.transform.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);
                std::printf("%-40s %-36s at %7.1f %7.1f %6.1f%s%s\n", obj.c_str(), mat.c_str(), c.x, c.y, c.z,
                            mesh->render.hasColor ? "" : " (no vertex colours)", inst.lightmapKey ? " (lightmap)" : "");
                for (const auto& l : m->layers) {
                    std::printf("    %-13s %-30s%s group %u", l.className.c_str(), l.name.c_str(),
                                l.inactive ? " INACTIVE" : "", l.groupId);
                    if (l.isClass("BasicRabbids")) {
                        std::printf(
                            " v%u flags %06X blend %u colour %.2f %.2f %.2f %.2f x %.2f rim %.2f %.2f %.2f cube %.2f rgbao %u",
                            l.classVersion, l.classFlags, l.blendMode, l.slotParams[0].color[0],
                            l.slotParams[0].color[1], l.slotParams[0].color[2], l.slotParams[0].color[3],
                            l.slotParams[0].intensity, l.rim[0], l.rim[1], l.rim[2], l.rim[3], l.rgbaoMode);
                    }

                    if (l.isClass("SplashRabbids")) {
                        const auto& s = l.splash;
                        std::printf(
                            " blend %u flags %06X colour %.2f %.2f %.2f %.2f self-illum %.2f depth %.2f spec %.2f/%.0f "
                            "cube %.2f/%.2f anim %.0fx%.0f @%.2f near %.2f ang %.2f refract %.3f%s",
                            s.blendMode, s.flags, l.slotParams[0].color[0], l.slotParams[0].color[1],
                            l.slotParams[0].color[2], l.slotParams[0].color[3], s.selfIllum, s.depthFactor,
                            s.specIntensity, s.specPower, s.cubeIntensity, s.cubeBlur, s.animColumns, s.animLines,
                            s.animSpeed, s.nearFade, s.angularFade, s.refractionIntensity,
                            s.onlyRefract ? " only" : "");
                        for (int k = 0; k < 4; k++)
                            if (s.curves[k].key) std::printf(" curve%d %s", k, lib.nameOf(s.curves[k].key).c_str());
                        std::printf(" U %.3f V %.3f", s.curves[2].value, s.curves[3].value);
                        for (int u = 0; u < 3; u++)
                            for (const auto& md : s.uv[u].modifiers)
                                std::printf(" uv%d:mod%u(%.2f %.2f)", u, md.type, md.value[0], md.value[1]);
                    }

                    if (l.isClass("Refraction")) {
                        const auto& f = l.refraction;
                        std::printf(" v%u intensity %.3f alpha mask %u anim %u (%.1f columns @%.2f)", l.classVersion,
                                    f.intensity, f.alphaMask, f.animFlags, f.animColumns, f.animSpeed);
                        for (int u = 0; u < 2; u++)
                            for (const auto& md : f.uv[u].modifiers)
                                std::printf(" uv%d:mod%u(%.3f %.3f)", u, md.type, md.value[0], md.value[1]);
                    }

                    for (size_t s = 0; s < l.textureSlots.size(); s++) {
                        bool on = s >= l.slotParams.size() || l.slotParams[s].enabled;
                        if (l.textureSlots[s])
                            std::printf(" [%zu]%s%s", s, lib.nameOf(l.textureSlots[s]).c_str(), on ? "" : " (off)");
                    }

                    std::printf("\n");
                }
            }
        }
    }

    // ZD_FIND=text: instances whose object or mesh name contains the text, with their centres.
    if (const char* find = Gear::switchGet("ZD_FIND")) {
        const auto& lib = assets.library();
        for (const auto& inst : scene.instances) {
            std::string obj = lib.nameOf(inst.objectKey), mesh = lib.nameOf(inst.meshKey);
            if (obj.find(find) == std::string::npos && mesh.find(find) == std::string::npos) continue;
            auto m = assets.mesh(inst.meshKey);
            Gear::Vec3 c = inst.transform.transformPoint((m->render.boundsMin + m->render.boundsMax) * 0.5f);
            const Gear::Mat4& t = inst.transform;
            const f32 sx = std::sqrt(t.m[0] * t.m[0] + t.m[1] * t.m[1] + t.m[2] * t.m[2]);
            const f32 sy = std::sqrt(t.m[4] * t.m[4] + t.m[5] * t.m[5] + t.m[6] * t.m[6]);
            const f32 sz = std::sqrt(t.m[8] * t.m[8] + t.m[9] * t.m[9] + t.m[10] * t.m[10]);
            std::string sectors;

            for (u8 i = 0; i < inst.sectors.count; i++)
                sectors += Gear::format("%s%u", i ? "," : "", inst.sectors.sector[i]);
            std::printf(
                "found %-44s %-40s at %7.1f %7.1f %6.1f scale %.2f %.2f %.2f draw mask %08X flags %X zList %u viewports %08X sectors %s\n",
                obj.c_str(), mesh.c_str(), c.x, c.y, c.z, sx, sy, sz, inst.drawMask, inst.instanceFlags, inst.zList,
                inst.viewportVisibility, sectors.c_str());
        }
    }

    // ZD_SECTORS=1: the loaded sectors, their boxes, visible lists and portals, and how many
    // instances each holds. ZD_SECTOR_CAMERA=x,y,z,yawDeg,pitchDeg[,fovDeg[,aspect]]: the
    // sectors a view from there reaches (K3D/Visibility.h) and the instances it keeps.
    if (Gear::switchGet("ZD_SECTORS")) {
        scene.sectors.print();
        std::map<u16, size_t> perSector;
        for (const auto& inst : scene.instances)
            for (u8 i = 0; i < inst.sectors.count; i++) perSector[inst.sectors.sector[i]]++;
        for (auto [s, n] : perSector) std::printf("  %4zu instances in %s (%u)\n", n, scene.sectors.name(s).c_str(), s);

        // The objects placed outside every sector: in sector 0 (drawn from everywhere), or only
        // in the sectors their exceptions add
        size_t inZero = 0;
        for (const auto& o : scene.sectorless) inZero += o.sectors.count == 1 && o.sectors.sector[0] == 0;
        std::printf("objects in no sector: %zu, %zu of them in sector 0, %zu only in their exceptions' sectors\n",
                    scene.sectorless.size(), inZero, scene.sectorless.size() - inZero);
        for (const auto& o : scene.sectorless) {
            if (o.sectors.count == 1 && o.sectors.sector[0] == 0) continue;
            std::string names;
            for (u8 i = 0; i < o.sectors.count; i++) names += (i ? ", " : "") + scene.sectors.name(o.sectors.sector[i]);
            std::printf("  %-48s at %8.1f %8.1f %7.1f only in %s\n", assets.library().nameOf(o.objectKey).c_str(),
                        o.point.x, o.point.y, o.point.z, names.c_str());
        }
    }

    // ZD_OCCLUDERS=1: the occluders the worlds place (component class 35): polygon in the world, sectors, whether
    // registered with the visibility manager (K3D/Occluder/)
    if (Gear::switchGet("ZD_OCCLUDERS")) {
        size_t registered = 0;
        for (const auto& o : scene.occluders) {
            registered += o.registered;
            std::string names;
            for (u8 i = 0; i < o.sectors.count; i++) names += (i ? ", " : "") + scene.sectors.name(o.sectors.sector[i]);
            std::printf("occluder %-44s %zu points%s in %s\n", assets.library().nameOf(o.objectKey).c_str(),
                        o.polygon.size(), o.registered ? ", registered" : ", not registered", names.c_str());
            for (const auto& p : o.polygon) std::printf("    %9.2f %9.2f %9.2f\n", p.x, p.y, p.z);
        }

        std::printf("occluders: %zu placed, %zu registered\n", scene.occluders.size(), registered);
    }

    if (const char* sc = Gear::switchGet("ZD_SECTOR_CAMERA")) {
        f32 x = 0, y = 0, z = 0, yaw = 0, pitch = 0, fov = 60, aspect = 16.0f / 9.0f;
        std::sscanf(sc, "%f,%f,%f,%f,%f,%f,%f", &x, &y, &z, &yaw, &pitch, &fov, &aspect);
        const f32 k = 3.14159265f / 180.0f;
        const Gear::Vec3 eye{x, y, z};
        const Gear::Vec3 fwd{std::cos(pitch * k) * std::cos(yaw * k), std::cos(pitch * k) * std::sin(yaw * k),
                             std::sin(pitch * k)};
        const Gear::Mat4 vp =
            Gear::Mat4::perspective(fov * k, aspect, 0.05f, 3000.0f) * Gear::Mat4::lookAt(eye, eye + fwd, {0, 0, 1});
        LyN::K3D::SectorView view;
        LyN::K3D::SectorCamera cam = LyN::K3D::SectorCamera::fromViewProj(vp, eye, 0.05f, 3000.0f);
        LyN::K3D::OcclusionView occlusion;

        if (scene.sectors.occluderCount() > 0 && !Gear::switchGet("ZD_NO_OCCLUDERS")) {
            const Gear::Vec3 rt = Gear::normalize(Gear::cross(fwd, {0, 0, 1})), up = Gear::cross(rt, fwd);
            const f32 e[3] = {eye.x, eye.y, eye.z}, r[3] = {rt.x, rt.y, rt.z}, u[3] = {up.x, up.y, up.z},
                      f[3] = {fwd.x, fwd.y, fwd.z};

            occlusion = LyN::K3D::occlusionViewForCamera(e, r, u, f, fov * k, aspect, 0.05f, 3000.0f,
                                                         cam.frustum.planes[0].data(), cam.farDistance);
            cam.occlusion = &occlusion;
        }

        scene.sectors.traverse(cam, view);
        size_t withGroups = 0;
        for (const auto& pr : view.pairs) withGroups += !pr.groups.empty();
        std::printf("sector view: %s; %zu pairs (%zu with occluder groups), %zu volumes\n",
                    scene.sectors.describe(view).c_str(), view.pairs.size(), withGroups, view.volumes.size());
        for (size_t s = 0; s < view.first.size(); s++) {
            if (view.first[s] < 0) continue;
            size_t pairs = 0;
            for (i32 p = view.first[s]; p >= 0; p = view.pairs[size_t(p)].next) pairs++;
            size_t in = 0, kept = 0;
            for (const auto& inst : scene.instances) {
                if (!inst.sectors.contains(u16(s))) continue;
                in++;
                auto m = assets.mesh(inst.meshKey);
                const Gear::Vec3 c = inst.transform.transformPoint((m->render.boundsMin + m->render.boundsMax) * 0.5f);
                f32 r2 = 0;

                for (const auto& v : m->render.vertices) {
                    const Gear::Vec3 d = Gear::Vec3{v.position[0], v.position[1], v.position[2]} -
                                         (m->render.boundsMin + m->render.boundsMax) * 0.5f;
                    r2 = std::max(r2, Gear::dot(d, d));
                }

                LyN::K3D::SectorList only;
                only.sector[0] = u16(s);
                kept += view.accepts(only, c, std::sqrt(r2));
            }

            std::printf("  %-32s (%3zu) through %zu volume(s): %zu of its %zu instances in view\n",
                        scene.sectors.name(u16(s)).c_str(), s, pairs, kept, in);
        }

        size_t drawn = 0;
        for (const auto& inst : scene.instances) {
            auto m = assets.mesh(inst.meshKey);
            const Gear::Vec3 lc = (m->render.boundsMin + m->render.boundsMax) * 0.5f;
            f32 r2 = 0;

            for (const auto& v : m->render.vertices) {
                const Gear::Vec3 d = Gear::Vec3{v.position[0], v.position[1], v.position[2]} - lc;
                r2 = std::max(r2, Gear::dot(d, d));
            }

            drawn += view.accepts(inst.sectors, inst.transform.transformPoint(lc), std::sqrt(r2));
        }

        std::printf("instances kept: %zu of %zu\n", drawn, scene.instances.size());

        // The lights whose sectors weren't reached, with their sectors
        for (const auto& l : scene.lights) {
            if (view.sees(l.sectors)) continue;
            std::string sectors;
            for (u8 i = 0; i < l.sectors.count; i++) sectors += Gear::format("%s%u", i ? "," : "", l.sectors.sector[i]);
            std::printf("  light left out: %-36s type %2u at %7.2f %7.2f %6.2f far %.2f, sectors %s\n",
                        assets.library().nameOf(l.objectKey).c_str(), unsigned(l.light->type), l.position.x,
                        l.position.y, l.position.z, l.light->farRadius, sectors.c_str());
        }
    }

    // ZD_DUMP_VERTS=text: the world-space triangles of the instances whose object name contains
    // the text, as "o <name>" then "t x y z x y z x y z" lines (for measuring decals against walls).
    if (const char* dump = Gear::switchGet("ZD_DUMP_VERTS")) {
        const auto& lib = assets.library();
        for (const auto& inst : scene.instances) {
            const std::string obj = lib.nameOf(inst.objectKey);
            if (obj.find(dump) == std::string::npos) continue;
            auto m = assets.mesh(inst.meshKey);
            std::printf("o %s\n", obj.c_str());
            const auto& v = m->render.vertices;
            for (size_t i = 0; i + 2 < m->render.indices.size(); i += 3) {
                std::printf("t");
                for (int k = 0; k < 3; k++) {
                    const auto& p = v[m->render.indices[i + k]].position;
                    const Gear::Vec3 w = inst.transform.transformPoint({p[0], p[1], p[2]});
                    std::printf(" %.5f %.5f %.5f", w.x, w.y, w.z);
                }

                std::printf("\n");
            }
        }
    }

    // ZD_LIST_DECALS: every CrackDirt draw, with its vertex alpha range.
    if (Gear::switchGet("ZD_LIST_DECALS")) {
        const auto& lib = assets.library();
        for (const auto& inst : scene.instances) {
            auto mesh = assets.mesh(inst.meshKey);
            for (size_t p = 0; p < mesh->render.parts.size() && p < inst.partMaterials.size(); p++) {
                auto m = inst.partMaterials[p] ? assets.material(inst.partMaterials[p]) : nullptr;
                const char* filter = Gear::switchGet("ZD_LIST_DECALS");
                bool byName = filter[0] != '1' && lib.nameOf(inst.partMaterials[p]).find(filter) != std::string::npos;

                if (!m || (!m->crackDirt() && !byName)) continue;
                const auto& part = mesh->render.parts[p];
                f32 lo = 1, hi = 0;
                for (u32 i = 0; i < part.indexCount; i++) {
                    f32 a = mesh->render.vertices[mesh->render.indices[part.firstIndex + i]].color[3];
                    lo = std::min(lo, a);
                    hi = std::max(hi, a);
                }

                Gear::Vec3 c = inst.transform.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);
                std::printf("decal %-40s %-36s at %7.1f %7.1f %6.1f, vertex alpha %.2f-%.2f%s\n",
                            lib.nameOf(inst.objectKey).c_str(), lib.nameOf(inst.partMaterials[p]).c_str(), c.x, c.y,
                            c.z, lo, hi, mesh->render.hasColor ? "" : " (no colours)");
            }
        }
    }

    std::printf("focus %.1f %.1f %.1f; library %ld ms, scene + assets %ld ms\n", scene.focus.x, scene.focus.y,
                scene.focus.z, ms(t0, t1), ms(t1, t2));
    return 0;
}
