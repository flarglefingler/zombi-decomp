// zd_dump <Data dir> <key hex>...
// Prints name, size and FNV-1a hash of each file, for comparing with the Python tools, and
// the main fields of lights (.lig).
// zd_dump <Data dir> --check-lights
// Parses every .lig in the game and prints totals.
// zd_dump <Data dir> --check-worlds
// Parses every .wor up to its sector block and lists the worlds with sectors.
// zd_dump <Data dir> --reflx <file name or key> <class> <field>[/<field>|[i]]...
// Prints reflection fields (docs/formats/reflection.md), the instance's value over its class's
// defaults, e.g. --reflx PC_Actor.reflx rabbids::PlayableActor m_flashLight_ConsumeSpeed
// or m_MoveTweaks[0]/SpeedFactorFromPad.
// zd_dump <Data dir> --dyn <file name or key>...
// Prints character-controller shapes (.dyn, docs/formats/physics.md).

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "ai/reflection_files.h"
#include "reflx/reflection.h"
#include "dyn/dyn.h"
#include <unordered_set>

#include "big/archive.h"
#include "core/log.h"
#include "k3d/light.h"
#include "k3d/material.h"
#include "vfx/pam.h"
#include "vfx/par.h"
#include "wor/world.h"

static int checkLights(const big::Library& lib) {
    std::unordered_set<u32> seen;
    size_t ok = 0, failed = 0, live = 0, probes = 0;
    std::map<unsigned, size_t> types;
    for (const auto& archive : lib.archives()) {
        for (const big::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".lig") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            try {
                k3d::Light l = k3d::parseLight(res::Resource(archive->read(e)));
                ok++;
                live += l.live();
                types[unsigned(l.type)]++;
                if (l.probeCloud) probes += l.probeCloud->probes.size();
            } catch (const core::LoadError& err) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), err.what());
            }
        }
    }
    std::printf("lights: %zu parsed, %zu failed, %zu live, %zu SH probes; by type:", ok, failed, live, probes);
    for (auto [t, n] : types) std::printf(" %u:%zu", t, n);
    std::printf("\n");
    return failed ? 1 : 0;
}

// Parses every .mta: how many are read to their last layer, and whether those end exactly.
static int checkMaterials(const big::Library& lib) {
    std::unordered_set<u32> seen;
    size_t files = 0, failed = 0, full = 0, exact = 0;
    std::map<std::string, size_t> layers, stoppedAt, shadowKinds;
    std::map<unsigned, size_t> splashBlend, modifiers;
    size_t splashLayers = 0, inactive = 0, refraction = 0;
    for (const auto& archive : lib.archives()) {
        for (const big::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".mta") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            files++;
            try {
                k3d::Material m = k3d::parseMaterial(res::Resource(archive->read(e)));
                for (const k3d::MaterialLayer& l : m.layers) {
                    layers[l.className]++;
                    inactive += l.inactive;
                    if (m.castsSpotShadow() && l.classDecoded) {  // how each layer reaches the spot shadow maps (0x5A8A00)
                        const bool test = (l.classFlags & 0x40) || (l.isClass("SplashRabbids") && (l.splash.flags & 0x40));
                        std::string kind = l.className;
                        if (l.isClass("SplashRabbids")) {
                            const bool noise = l.splash.noiseIntensity[0] != 0 || l.splash.noiseIntensity[1] != 0 ||
                                               l.splash.noiseIntensity[2] != 0;
                            kind += l.splash.blendMode == 0 ? " G-buffer" : " forward";
                            if (noise) kind += " noise";
                        } else {
                            kind += l.alpha == k3d::AlphaMode::Blend ? " forward" : " G-buffer";
                        }
                        if (test) kind += " alpha test";
                        shadowKinds[kind]++;
                        if (std::getenv("ZD_LIST_SHADOW_LAYERS") &&
                            (kind.find("forward") != std::string::npos || kind.find("SplashRabbids") != std::string::npos) &&
                            !l.isClass("CrackDirt"))
                            std::printf("  shadow-flagged %s layer: %08X %s\n", kind.c_str(), e.key, e.name.c_str());
                    }
                    if (!l.isClass("SplashRabbids")) continue;
                    splashLayers++;
                    splashBlend[l.splash.blendMode]++;
                    if (l.textureSlots[3] && l.slotParams[3].enabled && l.splash.refractionIntensity > 0 &&
                        (l.splash.blendMode == 1 || l.splash.blendMode == 3))
                        refraction++;
                    for (const k3d::UvMapper& mp : l.splash.uv)
                        for (const k3d::UvModifier& md : mp.modifiers) modifiers[md.type]++;
                }
                if (m.allLayersRead) {
                    full++;
                    if (m.trailingBytes == 0) {
                        exact++;
                    } else {
                        std::printf("%08X %s: %zu bytes left after the last layer\n", e.key, e.name.c_str(), m.trailingBytes);
                    }
                } else if (!m.layers.empty()) {
                    stoppedAt[m.layers.back().className]++;
                }
            } catch (const core::LoadError& err) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), err.what());
            }
        }
    }
    std::printf("materials: %zu, %zu failed, %zu read to the last layer (%zu end exactly)\n", files, failed, full, exact);
    std::printf("layers read by class:");
    for (auto& [c, n] : layers) std::printf(" %s %zu", c.c_str(), n);
    std::printf("\nstopped at an undecoded layer:");
    for (auto& [c, n] : stoppedAt) std::printf(" %s %zu", c.c_str(), n);
    std::printf("\nSplashRabbids layers %zu (%zu refracting); blend modes:", splashLayers, refraction);
    for (auto [b, n] : splashBlend) std::printf(" %u:%zu", b, n);
    std::printf("; UV modifiers by type:");
    for (auto [t, n] : modifiers) std::printf(" %u:%zu", t, n);
    std::printf("; inactive layers (all classes) %zu\n", inactive);
    std::printf("layers of materials with the spot shadow flag (.mta +0x18 & 2):");
    for (auto& [k, n] : shadowKinds) std::printf(" [%s] %zu", k.c_str(), n);
    std::printf("\n");
    return failed ? 1 : 0;
}

// Parses every .par and .pam: how many read exactly to their end.
// Every world's sector block (wor/sector.h): how many worlds read, and their sectors and portals.
static int checkWorlds(const big::Library& lib) {
    std::unordered_set<u32> seen;
    size_t worlds = 0, withBlock = 0, withSectors = 0, sectors = 0, portals = 0, failed = 0;
    for (const auto& archive : lib.archives()) {
        for (const big::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".wor") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            try {
                wor::World w = wor::parse(e.key, res::Resource(archive->read(e)));
                worlds++;
                if (!w.sectors) continue;
                withBlock++;
                if (w.sectors->sectors.empty() && w.sectors->portals.empty()) continue;
                withSectors++;
                sectors += w.sectors->sectors.size();
                portals += w.sectors->portals.size();
                std::printf("%08X %-44s %3zu sectors %3zu portals\n", e.key, e.name.c_str(), w.sectors->sectors.size(),
                            w.sectors->portals.size());
            } catch (const core::LoadError& err) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), err.what());
            }
        }
    }
    std::printf("worlds: %zu read (%zu failed), %zu with a sector block, %zu with sectors: %zu sectors, %zu portals\n", worlds,
                failed, withBlock, withSectors, sectors, portals);
    return failed ? 1 : 0;
}

static int checkVfx(const big::Library& lib) {
    std::unordered_set<u32> seen;
    size_t par = 0, parExact = 0, pam = 0, pamExact = 0, failed = 0, elements = 0;
    std::map<unsigned, size_t> flags;
    for (const auto& archive : lib.archives()) {
        for (const big::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || !seen.insert(e.key).second) continue;
            const char* ext = e.name.c_str() + e.name.size() - 4;
            try {
                if (strcasecmp(ext, ".par") == 0) {
                    par++;
                    vfx::ParticleSystemDef d = vfx::parseParticleSystem(res::Resource(archive->read(e)));
                    parExact += d.trailingBytes == 0;
                    elements += d.elements.size();
                    for (const auto& el : d.elements) flags[el.flags]++;
                    if (d.trailingBytes) std::printf("%08X %s: %zu bytes left\n", e.key, e.name.c_str(), d.trailingBytes);
                } else if (strcasecmp(ext, ".pam") == 0) {
                    pam++;
                    vfx::EmitterDef d = vfx::parseEmitter(res::Resource(archive->read(e)));
                    pamExact += d.trailingBytes == 0;
                    if (d.trailingBytes) std::printf("%08X %s: %zu bytes left\n", e.key, e.name.c_str(), d.trailingBytes);
                }
            } catch (const core::LoadError& err) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), err.what());
            }
        }
    }
    std::printf("particle systems: %zu (%zu exact, %zu elements); emitters: %zu (%zu exact); %zu failed; element flags:",
                par, parExact, elements, pam, pamExact, failed);
    for (auto [f, n] : flags) std::printf(" %X:%zu", f, n);
    std::printf("\n");
    return failed ? 1 : 0;
}

// --reflx: each field path's value, typed by what the node holds
int printReflection(const big::Library& lib, int argc, char** argv) {
    char* end = nullptr;
    u32 key = u32(std::strtoul(argv[0], &end, 16));
    if (*end != 0) key = lib.keyByName(argv[0]);
    if (!key) {
        std::fprintf(stderr, "no file %s\n", argv[0]);
        return 1;
    }
    const ai::ReflectionFiles files(lib, key, argv[1]);
    const reflx::Reflected r(files.instance(), files.defaults());
    for (int i = 2; i < argc; i++) {
        std::string path = argv[i];
        reflx::View v = r.view();
        std::string field = path;
        for (size_t slash; (slash = field.find('/')) != std::string::npos;) {  // struct fields and array elements
            std::string part = field.substr(0, slash);
            field = field.substr(slash + 1);
            const size_t br = part.find('[');
            v = br == std::string::npos ? v.structField(part)
                                        : v.element(part.substr(0, br), std::strtoul(part.c_str() + br + 1, nullptr, 10));
        }
        std::printf("%-50s", path.c_str());
        if (auto f = v.f32Field(field)) std::printf(" f32 %g  u32 %u (0x%08X)", *f, *v.u32Field(field), *v.u32Field(field));
        else if (auto k = v.vec3Field(field)) std::printf(" vec3 (%g, %g, %g)", k->x, k->y, k->z);
        else if (auto u = v.u32Field(field)) std::printf(" %u (0x%X)", *u, *u);
        else if (size_t n = v.arraySize(field)) std::printf(" array of %zu", n);
        else std::printf(" (absent)");
        if (auto k = v.keyField(field); k && *k && lib.find(*k)) std::printf("  -> %s", lib.nameOf(*k).c_str());
        std::printf("\n");
    }
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: zd_dump <Data dir> <key hex>...\n");
        return 2;
    }
    big::Library lib(argv[1]);
    LOG_INFO("%zu archives, %zu keys", lib.archiveCount(), lib.keyCount());
    if (std::strcmp(argv[2], "--check-lights") == 0) return checkLights(lib);
    if (std::strcmp(argv[2], "--check-materials") == 0) return checkMaterials(lib);
    if (std::strcmp(argv[2], "--check-vfx") == 0) return checkVfx(lib);
    if (std::strcmp(argv[2], "--check-worlds") == 0) return checkWorlds(lib);
    if (std::strcmp(argv[2], "--reflx") == 0 && argc >= 5) return printReflection(lib, argc - 3, argv + 3);
    if (std::strcmp(argv[2], "--dyn") == 0) {
        for (int i = 3; i < argc; i++) {
            char* end = nullptr;
            u32 key = u32(std::strtoul(argv[i], &end, 16));
            if (*end != 0) key = lib.keyByName(argv[i]);
            auto bytes = key ? lib.read(key) : std::nullopt;
            if (!bytes) {
                std::printf("%s: not found\n", argv[i]);
                continue;
            }
            const dyn::Dyn d = dyn::Dyn::load(res::Resource(std::move(*bytes)));
            std::printf("%08X %s: rec %u, wall cos %.4f, max step %.2f, control z %d\n", key, lib.nameOf(key).c_str(),
                        d.maxRec(), d.wallCosAngle(), d.maxStep(), int(d.controlZSpeedAfterWallCollision()));
            for (size_t z = 0; z < d.zdmCount(); z++) {
                const dyn::Zdm& s = d.zdm(z);
                std::printf("  zdm %zu: type %u flags %u centre (%.2f, %.2f, %.2f) radius %.2f\n", z, unsigned(s.type),
                            unsigned(s.flags), s.center.x, s.center.y, s.center.z, s.radius);
            }
        }
        return 0;
    }
    for (int i = 2; i < argc; i++) {
        u32 key = u32(std::strtoul(argv[i], nullptr, 16));
        try {
            auto data = lib.read(key);
            if (!data) {
                std::printf("%08X  (not found)\n", key);
                continue;
            }
            u64 h = 0xcbf29ce484222325ull;
            for (u8 b : *data) h = (h ^ b) * 0x100000001b3ull;
            std::printf("%08X  %-48s %9zu  fnv=%016llx\n", key, lib.nameOf(key).c_str(), data->size(),
                        (unsigned long long)h);
            const std::string name = lib.nameOf(key);
            if (name.size() > 4 && strcasecmp(name.c_str() + name.size() - 4, ".mta") == 0) {
                k3d::Material m = k3d::parseMaterial(res::Resource(std::move(*data)));
                for (const k3d::MaterialLayer& l : m.layers) {
                    std::printf("  layer %-14s v%-2u %s%s", l.className.c_str(), l.classVersion,
                                l.classDecoded ? "decoded" : "not decoded", l.inactive ? ", inactive" : "");
                    if (l.className == "SkyMat") {
                        const auto& k = l.sky;
                        std::printf(": up %.2f %.2f %.2f, down %.2f %.2f %.2f, slope %.2f..%.2f, layer 0 %08X colour %.2f %.2f %.2f %.2f",
                                    k.colorUp[0], k.colorUp[1], k.colorUp[2], k.colorDown[0], k.colorDown[1], k.colorDown[2],
                                    k.slope[0], k.slope[1], k.textures[0], k.layers[0].color[0], k.layers[0].color[1],
                                    k.layers[0].color[2], k.layers[0].color[3]);
                    }
                    std::printf("\n");
                }
                continue;
            }
            if (name.size() > 4 && strcasecmp(name.c_str() + name.size() - 4, ".lig") == 0) {
                k3d::Light l = k3d::parseLight(res::Resource(std::move(*data)));
                auto c = l.rgb();
                std::printf("  light type %u flags %08X rgb %.2f %.2f %.2f x%.2f near %.2f far %.2f cone %.3f-%.3f rad "
                            "nAtt %.2f shadow %.2f %.2f textures %08X %08X\n",
                            unsigned(l.type), l.flags, c.x, c.y, c.z, l.multiplier, l.nearRadius, l.farRadius,
                            l.littleAlpha, l.bigAlpha, l.normalAttFactor, l.shadowParams[0], l.shadowParams[1],
                            l.textures[0], l.textures[1]);
            }
        } catch (const core::LoadError& e) {
            std::printf("%08X  error: %s\n", key, e.what());
        }
    }
    return 0;
}
