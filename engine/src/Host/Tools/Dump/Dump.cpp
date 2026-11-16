// zd_dump <Data dir> <key hex>...
// Prints name, size and FNV-1a hash of each file, for comparing with the Python tools, and
// the main fields of lights (.lig).
// zd_dump <Data dir> --find <text>
// Lists the files whose name contains the text (any case): key, name.
// zd_dump <Data dir> --refs <key hex> [extension...]
// Lists the files (of the given extensions, default .wor .grp .tbl .obj .mdf .ai) whose bytes hold the key (as a
// little-endian word): what refers to a resource, by name
// zd_dump <Data dir> --check-edge-weights
// zd_dump <Data dir> --check-item-spans
// The per-joint weights of the first-person take-in animations through the animation job
// (docs/formats/census.md 3): a joint weighed 0 is the bind pose, 0xFF the pose, between the pose
// towards the bind pose; a blend rescales alpha by the weights.
// zd_dump <Data dir> --check-render-sort <file>
// The view's list sort (K3D/render_list.h) against the exe's own results (tools/render_sort_golden.py).
// zd_dump <Data dir> --check-occluders <file>
// The occluders (K3D/Occluder/) against the exe's own results (tools/occluder_golden.py).
// zd_dump <Data dir> --check-view-pointer
// A cursor on the game's viewport rows in letterboxed windows reads as that row through the IO pointer.
// zd_dump <Data dir> --check-lights
// Parses every .lig in the game and prints totals.
// zd_dump <Data dir> --check-worlds
// Parses every .wor up to its sector block and lists the worlds with sectors.
// zd_dump <Data dir> --check-texts
// Parses every .txd (Texts/DialogTexts.h) and prints how many read to their last byte, their entries
// and those marked as messages (mu16_User0 1) with their English line.
// zd_dump <Data dir> --check-text-markup
// The markup in every language of every text line the .txd files list (the HTML the movies' text
// fields would parse: docs/formats/fire.md 8.10): the tags by name and attribute, the entities.
// zd_dump <Data dir> --reflx <file name or key> <class> <field>[/<field>|[i]]...
// Prints reflection fields (docs/formats/reflection.md), the instance's value over its class's
// defaults, e.g. --reflx PC_Actor.reflx rabbids::PlayableActor m_flashLight_ConsumeSpeed
// or m_MoveTweaks[0]/SpeedFactorFromPad.
// zd_dump <Data dir> --dyn <file name or key>...
// Prints character-controller shapes (.dyn, docs/formats/physics.md).
// zd_dump <Data dir> --skin <.vii, .lod or .geo> <.skn>
// Prints a skinned mesh's skin (docs/formats/visual.md, Skinned meshes) and checks it in the
// skeleton's bind pose: its vertices through the palette the draws take (K3D/Visual/skin.h, with each
// bone's bind matrix as its owner) and the vertex shader's blend (shaders/include/OpGeom.h), which
// must give the mesh's own positions back. Prints the largest difference.

#include <algorithm>
#include "Gear/Logging/Fatal.h"
#include "edge_weights_check.h"
#include "world_natives_check.h"
#include "item_spans_check.h"
#include "save_stream_check.h"
#include "particle_follow_check.h"
#include "occluder_check.h"
#include "particle_volume_check.h"
#include "render_sort_check.h"
#include "view_pointer_check.h"
#include "str_timed_check.h"
#include "log_format_check.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "AiNative/reflection_files.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Dynamics/Dyn.h"
#include <unordered_set>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "K3D/light.h"
#include "K3D/light_modifier.h"
#include "K3D/Material.h"
#include "K3D/Visual/skin.h"
#include "K3D/Visual/visual.h"
#include "Math/matrix.h"
#include "Skeleton/Skeleton.h"
#include "Texts/DialogTexts.h"
#include "Particles/ParticleEmitterDefinition.h"
#include "Particles/ParticleSystemDefinition.h"
#include "World/World.h"
#include "Gear/Logging/DebugSwitches.h"

static int checkLights(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    size_t ok = 0, failed = 0, live = 0, probes = 0;

    // The lights with the flag 0x10000 (docs/player.md, Shadow): the modifier keeps their values
    // (0x506690) and its init gives them back (0x505910): the multiplier and the enabled bit
    // changed as the gamecode does (MDF_Setf 1, MDF_Seti 3), then init(), must read as the file's
    size_t keeps = 0, restoreFailed = 0;
    std::map<unsigned, size_t> types;

    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".lig") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            try {
                LyN::K3D::Light l = LyN::K3D::parseLight(LyN::Resource::Resource(archive->read(e)));
                ok++;
                live += l.live();
                types[unsigned(l.type)]++;
                if (l.probeCloud) probes += l.probeCloud->probes.size();
                if (l.flags & LyN::K3D::LightFlags::kKeepsInitial) {
                    keeps++;
                    LyN::K3D::LightModifier m(e.key, 0, std::make_shared<const LyN::K3D::Light>(l));
                    m.setf(1, l.multiplier + 1.0f);
                    m.seti(3, 1);
                    const bool changed = m.multiplier() != l.multiplier || m.flags() != l.flags;
                    m.init();
                    const bool back = m.multiplier() == l.multiplier && m.flags() == l.flags &&
                                      m.light().multiplier == l.multiplier && m.light().color == l.color;
                    if (!changed || !back) restoreFailed++;
                    std::printf("  keeps its values: %08X %s (type %u, flags %08X, multiplier %g): %s\n", e.key,
                                e.name.c_str(), unsigned(l.type), l.flags, l.multiplier,
                                changed && back ? "restored" : "NOT restored");
                }
            } catch (const Gear::LoadError& err) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), err.what());
            }
        }
    }

    std::printf("lights: %zu parsed, %zu failed, %zu live, %zu SH probes; by type:", ok, failed, live, probes);
    for (auto [t, n] : types) std::printf(" %u:%zu", t, n);
    std::printf("\n");
    std::printf("lights with flag 0x10000: %zu, %zu not restored by the modifier's init\n", keeps, restoreFailed);

    return failed || restoreFailed ? 1 : 0;
}

// Parses every .mta: how many are read to their last layer, and whether those end exactly.
static int checkMaterials(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    size_t files = 0, failed = 0, full = 0, exact = 0;
    std::map<std::string, size_t> layers, stoppedAt, shadowKinds, maskModes;
    std::map<unsigned, size_t> splashBlend, modifiers;
    size_t splashLayers = 0, inactive = 0, refraction = 0;

    // The census of OT-0144: per class, the materials that hold it, as their base layer and after another
    // layer, and the layers that follow it (which an undecoded class used to hide)
    struct ClassCensus {
        size_t layers = 0, materials = 0, base = 0, later = 0, followed = 0;
    };

    std::map<std::string, ClassCensus> census;
    std::vector<std::string> unregistered;
    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".mta") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            files++;
            try {
                LyN::K3D::Material m = LyN::K3D::parseMaterial(LyN::Resource::Resource(archive->read(e)));
                {
                    std::set<std::string> here;
                    for (size_t i = 0; i < m.layers.size(); i++) {
                        ClassCensus& c = census[m.layers[i].className];
                        c.layers++;
                        (i == 0 ? c.base : c.later)++;
                        if (i + 1 < m.layers.size()) c.followed++;
                        if (here.insert(m.layers[i].className).second) c.materials++;
                    }
                }

                if (!m.unregisteredClass.empty()) {
                    unregistered.push_back(Gear::format(
                        "%08X %s: layer %zu is '%s', a class the exe doesn't register; the load stops with %zu layer(s)",
                        e.key, e.name.c_str(), m.layers.size(), m.unregisteredClass.c_str(), m.layers.size()));
                    layers["(unregistered) " + m.unregisteredClass]++;
                }

                for (const LyN::K3D::MaterialLayer& l : m.layers) {
                    layers[l.className]++;
                    inactive += l.inactive;
                    if (l.className ==
                        "PostProcessMask")  // the channel modes (+0x178, +0x174, +0x17C) and the layer's activity
                        maskModes[Gear::format("modes %u %u %u, version %u, group %u, %s", l.postProcessMask.mode178,
                                               l.postProcessMask.mode174, l.postProcessMask.mode17C, l.classVersion,
                                               l.groupId, l.inactive ? "inactive at load" : "active at load")]++;

                    // how each layer reaches the spot shadow maps (0x5A8A00)
                    if (m.castsSpotShadow() && l.classDecoded) {
                        const bool test =
                            (l.classFlags & 0x40) || (l.isClass("SplashRabbids") && (l.splash.flags & 0x40));
                        std::string kind = l.className;

                        if (l.isClass("SplashRabbids")) {
                            const bool noise = l.splash.noiseIntensity[0] != 0 || l.splash.noiseIntensity[1] != 0 ||
                                               l.splash.noiseIntensity[2] != 0;
                            kind += l.splash.blendMode == 0 ? " G-buffer" : " forward";
                            if (noise) kind += " noise";
                        } else {
                            kind += l.alpha == LyN::K3D::AlphaMode::Blend ? " forward" : " G-buffer";
                        }

                        if (test) kind += " alpha test";
                        shadowKinds[kind]++;
                        if (Gear::switchGet("ZD_LIST_SHADOW_LAYERS") &&
                            (kind.find("forward") != std::string::npos ||
                             kind.find("SplashRabbids") != std::string::npos) &&
                            !l.isClass("CrackDirt"))
                            std::printf("  shadow-flagged %s layer: %08X %s\n", kind.c_str(), e.key, e.name.c_str());
                    }

                    if (!l.isClass("SplashRabbids")) continue;
                    splashLayers++;
                    splashBlend[l.splash.blendMode]++;
                    if (l.textureSlots[3] && l.slotParams[3].enabled && l.splash.refractionIntensity > 0 &&
                        (l.splash.blendMode == 1 || l.splash.blendMode == 3))
                        refraction++;
                    for (const LyN::K3D::UvMapper& mp : l.splash.uv)
                        for (const LyN::K3D::UvModifier& md : mp.modifiers) modifiers[md.type]++;
                }

                if (m.allLayersRead) {
                    full++;
                    if (m.trailingBytes == 0) {
                        exact++;
                    } else {
                        std::printf("%08X %s: %zu bytes left after the last layer\n", e.key, e.name.c_str(),
                                    m.trailingBytes);
                    }
                } else if (!m.layers.empty() && m.unregisteredClass.empty()) {
                    stoppedAt[m.layers.back().className]++;
                }
            } catch (const Gear::LoadError& err) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), err.what());
            }
        }
    }

    std::printf("materials: %zu, %zu failed, %zu read to the last layer (%zu end exactly)\n", files, failed, full,
                exact);
    std::printf("layers read by class:");
    for (auto& [c, n] : layers) std::printf(" %s %zu", c.c_str(), n);
    std::printf("\nstopped at an undecoded layer:");
    for (auto& [c, n] : stoppedAt) std::printf(" %s %zu", c.c_str(), n);
    std::printf("\nlayers whose class the exe doesn't register (the load stops before them): %zu\n",
                unregistered.size());
    for (const std::string& u : unregistered) std::printf("  %s\n", u.c_str());
    std::printf(
        "per class (OT-0144): layers, materials, as base layer, after another layer, followed by another layer\n");
    for (const char* cls : {"LDRBloom", "PostProcessMask", "SimpleSprite", "CastShadowOnly", "PixelLitTransparency"}) {
        const ClassCensus& c = census[cls];
        std::printf("  %-22s %3zu layers, %3zu materials, %3zu base, %3zu later, %3zu followed\n", cls, c.layers,
                    c.materials, c.base, c.later, c.followed);
    }

    std::printf("PostProcessMask layers by channel modes (x = +0x178, y = +0x174, z = +0x17C):\n");
    for (auto& [k, n] : maskModes) std::printf("  %s: %zu\n", k.c_str(), n);
    std::printf("\nSplashRabbids layers %zu (%zu refracting); blend modes:", splashLayers, refraction);
    for (auto [b, n] : splashBlend) std::printf(" %u:%zu", b, n);
    std::printf("; UV modifiers by type:");
    for (auto [t, n] : modifiers) std::printf(" %u:%zu", t, n);
    std::printf("; inactive layers (all classes) %zu\n", inactive);
    std::printf("layers of materials with the spot shadow flag (.mta +0x18 & 2):");
    for (auto& [k, n] : shadowKinds) std::printf(" [%s] %zu", k.c_str(), n);
    std::printf("\n");

    // Every material reads to its last layer and ends exactly, bar the one whose layer the exe cannot make
    return failed || !stoppedAt.empty() || full + unregistered.size() != files || exact != full ? 1 : 0;
}

// Parses every .par and .pam: how many read exactly to their end.
// Every world's sector block (World/Sector.h): how many worlds read, and their sectors and portals.
static int checkWorlds(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    size_t worlds = 0, withBlock = 0, withSectors = 0, sectors = 0, portals = 0, failed = 0;

    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".wor") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            try {
                LyN::World::World w = LyN::World::parse(e.key, LyN::Resource::Resource(archive->read(e)));
                worlds++;
                if (!w.sectors) continue;
                withBlock++;
                if (w.sectors->sectors.empty() && w.sectors->portals.empty()) continue;
                withSectors++;
                sectors += w.sectors->sectors.size();
                portals += w.sectors->portals.size();
                std::printf("%08X %-44s %3zu sectors %3zu portals\n", e.key, e.name.c_str(), w.sectors->sectors.size(),
                            w.sectors->portals.size());
            } catch (const Gear::LoadError& err) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), err.what());
            }
        }
    }

    std::printf("worlds: %zu read (%zu failed), %zu with a sector block, %zu with sectors: %zu sectors, %zu portals\n",
                worlds, failed, withBlock, withSectors, sectors, portals);
    return failed ? 1 : 0;
}

// Every text file: how many read exactly, their entries, and the messages (mu16_User0 = 1)
static int checkTexts(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    size_t files = 0, exact = 0, entries = 0, messages = 0, failed = 0;
    std::map<u32, size_t> user1;

    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".txd") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            try {
                const LyN::Texts::TextFile f = LyN::Texts::parseTextFile(LyN::Resource::Resource(archive->read(e)));
                files++;
                exact += f.trailingBytes == 0;
                if (f.trailingBytes) std::printf("%08X %s: %zu bytes left\n", e.key, e.name.c_str(), f.trailingBytes);
                entries += f.entries.size();
                for (const LyN::Texts::TextFile::Entry& t : f.entries) {
                    user1[t.user1]++;
                    if (t.user0 != 1) continue;
                    messages++;
                    std::string line = "?";
                    if (auto bytes = lib.read(t.lineKey)) {
                        try {
                            line = LyN::Texts::parseLine(LyN::Resource::Resource(std::move(*bytes)))
                                       .languages.front()
                                       .text;
                        } catch (const Gear::LoadError&) {}
                    }

                    std::printf("%08X %-28s rank %3u id %#06x message \"%s\"\n", e.key, e.name.c_str(), t.rank, t.id,
                                line.c_str());
                }
            } catch (const Gear::LoadError& err) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), err.what());
            }
        }
    }

    std::printf("text files: %zu read (%zu failed), %zu to their last byte; %zu entries, %zu messages; user1:", files,
                failed, exact, entries, messages);
    for (auto& [v, n] : user1) std::printf(" %u x%zu", v, n);
    std::printf("\n");

    return failed || exact != files ? 1 : 0;
}

// Every language of every text line: the '<name ...>' tags with their attributes and the '&name;'
// entities (the census behind docs/formats/fire.md 8.10's HTML subset)
static int checkTextMarkup(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen, lines;
    std::map<std::string, size_t> tags, attributes, entities;
    std::map<std::string, std::vector<std::string>> samples;
    std::map<std::string, size_t> imgSources, imgFiles;
    size_t files = 0, texts = 0, withMarkup = 0;

    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".txd") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            try {
                const LyN::Texts::TextFile f = LyN::Texts::parseTextFile(LyN::Resource::Resource(archive->read(e)));
                files++;
                for (const LyN::Texts::TextFile::Entry& t : f.entries) {
                    if (!lines.insert(t.lineKey).second) continue;
                    auto bytes = lib.read(t.lineKey);
                    if (!bytes) continue;
                    const LyN::Texts::Line line = LyN::Texts::parseLine(LyN::Resource::Resource(std::move(*bytes)));
                    for (const auto& language : line.languages) {
                        texts++;
                        const std::string& text = language.text;
                        bool any = false;
                        for (size_t i = 0; i < text.size(); i++) {
                            if (text[i] == '<') {
                                const size_t end = text.find('>', i);
                                if (end == std::string::npos) break;
                                std::string body = text.substr(i + 1, end - i - 1), name;
                                size_t k = 0;
                                if (k < body.size() && body[k] == '/') k++;
                                while (k < body.size() && std::isalpha(u8(body[k])))
                                    name += char(std::tolower(u8(body[k++])));
                                tags[name]++;
                                if (samples[name].size() < 3)
                                    samples[name].push_back(text.substr(i > 40 ? i - 40 : 0, 120));
                                for (size_t a = k; a < body.size(); a++)
                                    if (body[a] == '=') {
                                        size_t b = a;
                                        while (b > k && body[b - 1] == ' ') b--;
                                        size_t c = b;
                                        while (c > k && std::isalpha(u8(body[c - 1]))) c--;
                                        std::string attr = body.substr(c, b - c);
                                        for (char& ch : attr) ch = char(std::tolower(u8(ch)));
                                        attributes[name + " " + attr]++;
                                    }
                                if (name == "img") {
                                    const size_t q = body.find("src=");
                                    if (q != std::string::npos && q + 5 < body.size()) {
                                        const size_t r = body.find(body[q + 4], q + 5);
                                        imgFiles[e.name]++;
                                        imgSources[body.substr(q + 5, r == std::string::npos ? std::string::npos
                                                                                             : r - q - 5)]++;
                                    }
                                }

                                any = true;
                                i = end;
                            } else if (text[i] == '&') {
                                const size_t end = text.find(';', i);
                                if (end != std::string::npos && end - i < 10) {
                                    entities[text.substr(i, end - i + 1)]++;
                                    any = true;
                                }
                            }
                        }

                        withMarkup += any;
                    }
                }
            } catch (const Gear::LoadError&) {}
        }
    }

    std::printf("text files: %zu; texts (every language): %zu, with markup: %zu\ntags:", files, texts, withMarkup);
    for (auto& [n, c] : tags) std::printf(" <%s> x%zu", n.c_str(), c);
    std::printf("\nattributes:");
    for (auto& [n, c] : attributes) std::printf(" %s x%zu", n.c_str(), c);
    std::printf("\nentities:");
    for (auto& [n, c] : entities) std::printf(" %s x%zu", n.c_str(), c);
    std::printf("\n");
    std::printf("img in:");
    for (auto& [n, c] : imgFiles) std::printf(" %s x%zu", n.c_str(), c);
    std::printf("\nimg sources:");
    for (auto& [n, c] : imgSources) std::printf(" %s x%zu", n.c_str(), c);
    std::printf("\n");
    for (auto& [n, v] : samples)
        for (const std::string& t : v) std::printf("sample <%s>: %s\n", n.c_str(), t.c_str());

    return 0;
}

static int checkVfx(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    size_t par = 0, parExact = 0, pam = 0, pamExact = 0, failed = 0, elements = 0;
    std::map<unsigned, size_t> flags;

    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || !seen.insert(e.key).second) continue;
            const char* ext = e.name.c_str() + e.name.size() - 4;
            try {
                if (strcasecmp(ext, ".par") == 0) {
                    par++;
                    LyN::Particles::ParticleSystemDef d =
                        LyN::Particles::parseParticleSystem(LyN::Resource::Resource(archive->read(e)));
                    parExact += d.trailingBytes == 0;
                    elements += d.elements.size();
                    for (const auto& el : d.elements) flags[el.flags]++;
                    if (d.trailingBytes)
                        std::printf("%08X %s: %zu bytes left\n", e.key, e.name.c_str(), d.trailingBytes);
                } else if (strcasecmp(ext, ".pam") == 0) {
                    pam++;
                    LyN::Particles::EmitterDef d =
                        LyN::Particles::parseEmitter(LyN::Resource::Resource(archive->read(e)));
                    pamExact += d.trailingBytes == 0;
                    if (d.trailingBytes)
                        std::printf("%08X %s: %zu bytes left\n", e.key, e.name.c_str(), d.trailingBytes);
                }
            } catch (const Gear::LoadError& err) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), err.what());
            }
        }
    }

    std::printf(
        "particle systems: %zu (%zu exact, %zu elements); emitters: %zu (%zu exact); %zu failed; element flags:", par,
        parExact, elements, pam, pamExact, failed);
    for (auto [f, n] : flags) std::printf(" %X:%zu", f, n);
    std::printf("\n");

    return failed ? 1 : 0;
}

// --reflx: each field path's value, typed by what the node holds
int printReflection(const LyN::BigFile::Library& lib, int argc, char** argv) {
    char* end = nullptr;
    u32 key = u32(std::strtoul(argv[0], &end, 16));
    if (*end != 0) key = lib.keyByName(argv[0]);
    if (!key) {
        std::fprintf(stderr, "no file %s\n", argv[0]);
        return 1;
    }

    const LyN::AiNative::ReflectionFiles files(lib, key, argv[1]);
    const reflx::Reflected r(files.instance(), files.defaults());
    for (int i = 2; i < argc; i++) {
        std::string path = argv[i];
        reflx::View v = r.view();
        std::string field = path;

        for (size_t slash; (slash = field.find('/')) != std::string::npos;) {  // struct fields and array elements
            std::string part = field.substr(0, slash);
            field = field.substr(slash + 1);
            const size_t br = part.find('[');
            v = br == std::string::npos
                    ? v.structField(part)
                    : v.element(part.substr(0, br), std::strtoul(part.c_str() + br + 1, nullptr, 10));
        }

        std::printf("%-50s", path.c_str());
        if (const size_t br = field.find('['); br != std::string::npos) {  // a packed value array's element
            const auto e = v.keyElement(field.substr(0, br), std::strtoul(field.c_str() + br + 1, nullptr, 10));
            if (e)
                std::printf(" %u (0x%X)\n", *e, *e);
            else
                std::printf(" (absent)\n");

            continue;
        }

        if (auto f = v.f32Field(field))
            std::printf(" f32 %g  u32 %u (0x%08X)", *f, *v.u32Field(field), *v.u32Field(field));
        else if (auto k = v.vec3Field(field))
            std::printf(" vec3 (%g, %g, %g)", k->x, k->y, k->z);
        else if (auto u = v.u32Field(field))
            std::printf(" %u (0x%X)", *u, *u);
        else if (size_t n = v.arraySize(field))
            std::printf(" array of %zu", n);
        else
            std::printf(" (absent)");
        if (auto k = v.keyField(field); k && *k && lib.find(*k)) std::printf("  -> %s", lib.nameOf(*k).c_str());
        std::printf("\n");
    }

    return 0;
}

// --skin: the skin, then the bind pose's skinned vertices against the mesh's
int checkSkin(const LyN::BigFile::Library& lib, const char* meshName, const char* sknName) {
    auto keyOf = [&](const char* s) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(s, &end, 16));
        return *end != 0 ? lib.keyByName(s) : key;
    };

    auto read = [&](u32 key) {
        auto bytes = key ? lib.read(key) : std::nullopt;
        if (!bytes) throw Gear::LoadError(Gear::format("%08X: not found", key));
        return LyN::Resource::Resource(std::move(*bytes));
    };

    u32 key = keyOf(meshName);
    const std::string name = lib.nameOf(key);
    if (name.size() > 4 && strcasecmp(name.c_str() + name.size() - 4, ".vii") == 0)
        key = LyN::K3D::parseVisualInstance(read(key)).visualKey;
    LyN::K3D::Visual v = LyN::K3D::parseVisual(read(key));
    if (v.type == LyN::K3D::VisualType::Lod) v = LyN::K3D::parseVisual(read(key = v.lod.levels[0]));
    const LyN::K3D::GeometricMesh& mesh = v.mesh;
    if (!mesh.skin) {
        std::printf("%08X %s: no skin\n", key, lib.nameOf(key).c_str());
        return 1;
    }

    const LyN::K3D::Skin& skin = *mesh.skin;
    const LyN::Skeleton::Skeleton skeleton = LyN::Skeleton::Skeleton::load(read(keyOf(sknName)));
    std::vector<u32> hashes;

    for (const LyN::Skeleton::Bone& b : skeleton.bones()) hashes.push_back(b.hash);
    const std::vector<u8> map = LyN::K3D::boneMap(skin, hashes);
    size_t unbound = 0;
    for (u8 m : map) unbound += m == 0xFF;
    std::printf(
        "%08X %s: skin v%u flags %08X, %u influences, %zu bones (%zu not in the skeleton's or its first), skeleton %zu bones\n",
        key, lib.nameOf(key).c_str(), skin.version, skin.flags, unsigned(skin.maxInfluences), skin.bones.size(),
        unbound, skeleton.bones().size());

    // The owners in the bind pose: each bone's bind matrix, its local times its father's (as the
    // skeleton's inverse bind is made, Skeleton/Skeleton.cpp)
    std::vector<Gear::Mat4> owners(skeleton.bones().size());
    for (size_t i = 0; i < owners.size(); i++) {
        const i32 p = skeleton.bones()[i].parent;
        owners[i] = p < 0 ? skeleton.bones()[i].local : LyN::Math::mul(skeleton.bones()[i].local, owners[size_t(p)]);
    }

    std::vector<f32> palette;
    LyN::K3D::paletteBuild(map, skeleton.invBind(), owners, palette);

    const LyN::K3D::RenderMesh rm = LyN::K3D::buildSkinnedRenderMesh(mesh);
    if (rm.blend.size() != rm.vertices.size() || rm.vertices.empty()) {
        std::printf("  no skinned vertices (the GPU data isn't read)\n");
        return 1;
    }

    f64 maxPos = 0, maxNrm = 0, minSum = 1e9, maxSum = -1e9;
    size_t worst = 0, outOfRange = 0;
    u32 influences[5] = {};

    for (size_t i = 0; i < rm.vertices.size(); i++) {
        const LyN::K3D::Vertex& vx = rm.vertices[i];
        const LyN::K3D::BlendVertex& b = rm.blend[i];

        // OpGeom.h: skinningMat then opGeomPos / opGeomDirection
        f32 s[3][4] = {};
        f32 sum = 0;
        u32 n = 0;

        for (int j = 0; j < 4; j++) {
            if (size_t(b.indices[j]) >= skin.bones.size()) outOfRange++;
            const f32* m = &palette[size_t(b.indices[j]) * 12 % palette.size()];
            for (int r = 0; r < 3; r++)
                for (int c = 0; c < 4; c++) s[r][c] += b.weights[j] * m[r * 4 + c];
            sum += b.weights[j];
            n += b.weights[j] > 0;
        }

        influences[n]++;
        minSum = std::min<f64>(minSum, sum);
        maxSum = std::max<f64>(maxSum, sum);
        const f32* p = vx.position;
        const f32* nr = vx.normal;
        f64 dp = 0, dn = 0, len = 0;
        f64 q[3], t[3];

        for (int r = 0; r < 3; r++) {
            q[r] = p[0] * s[r][0] + p[1] * s[r][1] + p[2] * s[r][2] + s[r][3];
            t[r] = nr[0] * s[r][0] + nr[1] * s[r][1] + nr[2] * s[r][2];
            len += t[r] * t[r];
        }

        len = std::sqrt(len);

        // (the shader normalises the blended normal; the mesh's normals are near unit length)
        const f64 nlen = std::sqrt(f64(nr[0]) * nr[0] + f64(nr[1]) * nr[1] + f64(nr[2]) * nr[2]);
        for (int r = 0; r < 3; r++) {
            dp = std::max(dp, std::fabs(q[r] - p[r]));
            if (len > 0 && nlen > 0) dn = std::max(dn, std::fabs(t[r] / len - nr[r] / nlen));
        }

        if (dp > maxPos) maxPos = dp, worst = i;
        maxNrm = std::max(maxNrm, dn);
    }

    std::printf(
        "  %zu vertices; weights sum %.6f..%.6f; by influences: 1 %u, 2 %u, 3 %u, 4 %u (0 %u); %zu indices past the bones\n",
        rm.vertices.size(), minSum, maxSum, influences[1], influences[2], influences[3], influences[4], influences[0],
        outOfRange);
    std::printf(
        "  bind pose: largest position difference %.3g (vertex %zu), largest normal component difference %.3g (both normalised)\n",
        maxPos, worst, maxNrm);

    return 0;
}

// --find: the archives' entries whose name contains the text, once per key
static int findNames(const LyN::BigFile::Library& lib, const char* text) {
    std::unordered_set<u32> seen;
    std::vector<std::pair<std::string, u32>> found;
    std::string needle = text;

    for (char& c : needle) c = char(std::tolower(u8(c)));
    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            std::string name = e.name;
            for (char& c : name) c = char(std::tolower(u8(c)));
            if (name.find(needle) == std::string::npos || !seen.insert(e.key).second) continue;
            found.push_back({e.name, e.key});
        }
    }

    std::sort(found.begin(), found.end());
    for (const auto& [name, key] : found) std::printf("%08X  %s\n", key, name.c_str());
    return 0;
}

// --refs: the files that hold a key as a word
static int findRefs(const LyN::BigFile::Library& lib, u32 key, std::vector<std::string> extensions) {
    if (extensions.empty()) extensions = {".wor", ".grp", ".tbl", ".obj", ".mdf", ".ai"};
    std::unordered_set<u32> seen;
    const u8 pattern[4] = {u8(key), u8(key >> 8), u8(key >> 16), u8(key >> 24)};
    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            const size_t dot = e.name.rfind('.');
            if (dot == std::string::npos) continue;
            std::string ext = e.name.substr(dot);
            for (char& c : ext) c = char(std::tolower(u8(c)));
            if (std::find(extensions.begin(), extensions.end(), ext) == extensions.end() || !seen.insert(e.key).second)
                continue;
            try {
                const auto bytes = archive->read(e);
                if (std::search(bytes.begin(), bytes.end(), pattern, pattern + 4) != bytes.end())
                    std::printf("%08X  %s\n", e.key, e.name.c_str());
            } catch (const Gear::LoadError&) {}
        }
    }

    return 0;
}

int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < 3) {
        std::fprintf(stderr, "usage: zd_dump <Data dir> <key hex>...\n");
        return 2;
    }

    LyN::BigFile::Library lib(argv[1]);
    LOG_INFO("%zu archives, %zu keys", lib.archiveCount(), lib.keyCount());
    if (std::strcmp(argv[2], "--find") == 0 && argc > 3) return findNames(lib, argv[3]);
    if (std::strcmp(argv[2], "--refs") == 0 && argc > 3)
        return findRefs(lib, u32(std::strtoul(argv[3], nullptr, 16)), std::vector<std::string>(argv + 4, argv + argc));
    if (std::strcmp(argv[2], "--check-edge-weights") == 0) return Host::Tools::edgeWeightsCheck(lib);
    if (std::strcmp(argv[2], "--check-world-natives") == 0) return Host::Tools::worldNativesCheck(lib);
    if (std::strcmp(argv[2], "--check-item-spans") == 0) return Host::Tools::itemSpansCheck(lib);
    if (std::strcmp(argv[2], "--check-log-format") == 0) return Host::Tools::logFormatCheck();
    if (std::strcmp(argv[2], "--check-save-stream") == 0) return Host::Tools::saveStreamCheck();
    if (std::strcmp(argv[2], "--check-view-pointer") == 0) return Host::Tools::viewPointerCheck();
    if (std::strcmp(argv[2], "--check-render-sort") == 0 && argc > 3) return Host::Tools::renderSortCheck(argv[3]);
    if (std::strcmp(argv[2], "--check-occluders") == 0 && argc > 3) return Host::Tools::occluderCheck(argv[3]);
    if (std::strcmp(argv[2], "--check-particle-volume") == 0 && argc > 3)
        return Host::Tools::particleVolumeCheck(argv[3]);
    if (std::strcmp(argv[2], "--check-lights") == 0) return checkLights(lib);
    if (std::strcmp(argv[2], "--check-materials") == 0) return checkMaterials(lib);

    if (std::strcmp(argv[2], "--check-particle-follow") == 0) return Host::Tools::particleFollowCheck();
    if (std::strcmp(argv[2], "--check-str-timed") == 0) return Host::Tools::strTimedCheck();
    if (std::strcmp(argv[2], "--check-vfx") == 0) return checkVfx(lib);
    if (std::strcmp(argv[2], "--check-worlds") == 0) return checkWorlds(lib);
    if (std::strcmp(argv[2], "--check-texts") == 0) return checkTexts(lib);
    if (std::strcmp(argv[2], "--check-text-markup") == 0) return checkTextMarkup(lib);
    if (std::strcmp(argv[2], "--reflx") == 0 && argc >= 5) return printReflection(lib, argc - 3, argv + 3);
    if (std::strcmp(argv[2], "--skin") == 0 && argc == 5) {
        try {
            return checkSkin(lib, argv[3], argv[4]);
        } catch (const Gear::LoadError& e) {
            std::printf("error: %s\n", e.what());
            return 1;
        }
    }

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

            const LyN::Dynamics::Dyn d = LyN::Dynamics::Dyn::load(LyN::Resource::Resource(std::move(*bytes)));
            std::printf("%08X %s: rec %u, wall cos %.4f, max step %.2f, control z %d\n", key, lib.nameOf(key).c_str(),
                        d.maxRec(), d.wallCosAngle(), d.maxStep(), int(d.controlZSpeedAfterWallCollision()));
            for (size_t z = 0; z < d.zdmCount(); z++) {
                const LyN::Dynamics::Zdm& s = d.zdm(z);
                std::printf("  zdm %zu: type %u flags %u centre (%.2f, %.2f, %.2f) radius %.2f\n", z, unsigned(s.type),
                            unsigned(s.flags), s.center.x, s.center.y, s.center.z, s.radius);
            }
        }

        return 0;
    }

    for (int i = 2; i < argc; i++) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(argv[i], &end, 16));
        if (*end != 0) key = lib.keyByName(argv[i]);  // a file name instead of a key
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
                LyN::K3D::Material m = LyN::K3D::parseMaterial(LyN::Resource::Resource(std::move(*data)));
                for (const LyN::K3D::MaterialLayer& l : m.layers) {
                    std::printf("  layer %-14s v%-2u %s%s, group %u, header flags %08X, class flags %08X",
                                l.className.c_str(), l.classVersion, l.classDecoded ? "decoded" : "not decoded",
                                l.inactive ? ", inactive" : "", l.groupId, l.headerFlags, l.classFlags);
                    if (l.subMaterialKey) std::printf(", sub-material %08X", l.subMaterialKey);
                    if (l.className == "BasicRabbids") {
                        std::printf(" textures");
                        for (u32 key : l.textureSlots) std::printf(" %08X", key);
                    }

                    if (l.className == "SplashRabbids") {
                        const auto& sp = l.splash;
                        std::printf(", blend %u, textures", sp.blendMode);
                        for (u32 key : l.textureSlots) std::printf(" %08X", key);
                        std::printf(", curves %08X/%.2f %08X/%.2f, selfIllum %.2f, period %.2f", sp.curves[0].key,
                                    sp.curves[0].value, sp.curves[1].key, sp.curves[1].value, sp.selfIllum, sp.period);
                    }

                    if (l.className == "SkyMat") {
                        const auto& k = l.sky;
                        std::printf(
                            ": up %.2f %.2f %.2f, down %.2f %.2f %.2f, slope %.2f..%.2f, layer 0 %08X colour %.2f %.2f %.2f %.2f",
                            k.colorUp[0], k.colorUp[1], k.colorUp[2], k.colorDown[0], k.colorDown[1], k.colorDown[2],
                            k.slope[0], k.slope[1], k.textures[0], k.layers[0].color[0], k.layers[0].color[1],
                            k.layers[0].color[2], k.layers[0].color[3]);
                    }

                    if (l.className == "LDRBloom") {
                        const auto& b = l.ldrBloom;
                        std::printf(": texture %08X (used %u), colour %.3f %.3f %.3f %.3f x %.3f", l.textureSlots[0],
                                    b.useTexture, b.color[0], b.color[1], b.color[2], b.color[3], b.intensity);
                    }

                    if (l.className == "PostProcessMask")
                        std::printf(": texture %08X, modes %u %u %u", l.textureSlots[0], l.postProcessMask.mode178,
                                    l.postProcessMask.mode174, l.postProcessMask.mode17C);
                    if (l.className == "SimpleSprite")
                        std::printf(": textures %08X %08X, colour %.3f %.3f %.3f %.3f x %.3f, blend state %u",
                                    l.textureSlots[0], l.textureSlots[1], l.slotParams[0].color[0],
                                    l.slotParams[0].color[1], l.slotParams[0].color[2], l.slotParams[0].color[3],
                                    l.slotParams[0].intensity, l.simpleSprite.blendState);
                    if (l.className == "CastShadowOnly")
                        std::printf(": texture %08X (enabled %u), values %.3f %.3f %.3f %.3f %.3f, flags %08X",
                                    l.textureSlots[0], l.slotParams[0].enabled, l.castShadowOnly.values[0],
                                    l.castShadowOnly.values[1], l.castShadowOnly.values[2], l.castShadowOnly.values[3],
                                    l.castShadowOnly.values[4], l.castShadowOnly.flags);
                    std::printf("\n");
                }

                if (!m.unregisteredClass.empty())
                    std::printf("  layer '%s': not a class the exe registers, the load stops here\n",
                                m.unregisteredClass.c_str());
                continue;
            }

            if (name.size() > 4 && strcasecmp(name.c_str() + name.size() - 4, ".mat") == 0) {
                for (u32 entry : LyN::K3D::parseMaterialList(LyN::Resource::Resource(std::move(*data))))
                    std::printf("  entry %08X  %s\n", entry, entry ? lib.nameOf(entry).c_str() : "(empty)");
                continue;
            }

            if (name.size() > 4 && strcasecmp(name.c_str() + name.size() - 4, ".lig") == 0) {
                LyN::K3D::Light l = LyN::K3D::parseLight(LyN::Resource::Resource(std::move(*data)));
                auto c = l.rgb();
                std::printf("  light type %u flags %08X rgb %.2f %.2f %.2f x%.2f near %.2f far %.2f cone %.3f-%.3f rad "
                            "nAtt %.2f shadow %.2f %.2f textures %08X %08X\n",
                            unsigned(l.type), l.flags, c.x, c.y, c.z, l.multiplier, l.nearRadius, l.farRadius,
                            l.littleAlpha, l.bigAlpha, l.normalAttFactor, l.shadowParams[0], l.shadowParams[1],
                            l.textures[0], l.textures[1]);
            }
        } catch (const Gear::LoadError& e) {
            std::printf("%08X  error: %s\n", key, e.what());
        }
    }

    return 0;
}
