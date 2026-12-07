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
// The view's list sort (K3D/WorldVisuals.h) against the exe's own results (tools/render_sort_golden.py).
// zd_dump <Data dir> --check-sector-items <file>
// A sector's item array (K3D/SectorItems.h) against the exe's own results (tools/sector_items_golden.py).
// zd_dump <Data dir> --check-shadow-pool <file>
// The spot shadow maps' pool (K3D/ShadowMapPool.h) against the exe's own results (tools/shadow_pool_golden.py).
// zd_dump <Data dir> --check-frame-constants <file>
// The frame's constants block (Render/Constants/FrameConstants.h) against the packing it was moved from (the golden file
// tools/frame_constants_golden.txt, made by Host/Tools/Dump/FrameConstantsCheck.cpp's cases over the original code).
// zd_dump <Data dir> --check-occluders <file>
// The occluders (K3D/Occluder/) against the exe's own results (tools/occluder_golden.py).
// zd_dump <Data dir> --check-assert
// The assert layer (Gear/Logging/Assert.h, Sink.h, FatalBox.h) and the start-up box texts (Host/App/StartupError.h): the
// exe's assert text, the dispatcher's handler rules, the sink list, a failed assert's end in a child process, the
// windowed uncaught exception's box; the log layer's own check is --check-log-format.
// zd_dump <Data dir> --check-thread
// The render thread's primitives (Gear/Thread: Event, RecursiveMutex, Thread) and its hand-over protocol at 10,000 frames; needs
// no game data.
// zd_dump <Data dir> --check-exe-options
// The exe's option parser (Host/App/ExeOptions.h, 0x5FEA10) over the options of its table, the quirks of its prefix
// matching and the aliases (ZD_REGION, ZD_EXE_FLAGS, ZD_NO_SOUND); needs no game data.
// zd_dump <Data dir> --check-shader-manifest [<shaders folder>]
// The shader start-up check's manifest reader and the comparison of libraries with their hashes (Host/Render/ShaderManifest.h)
// over files it makes in a temporary folder; with an app's Contents/Resources/shaders also that folder's own manifest; needs no
// game data.
// zd_dump <Data dir> --check-display-start
// The display state the exe starts with (the global profile's saved window mode, 0x6D81B0, Host/App/DisplayStart.h) and the
// window's start state taken from it; needs no game data.
// zd_dump <Data dir> --check-functions-mapping
// AIFunctionsMapping.txt against the compiled AI function table (LyN/AiNative/Engine.h, verifyFunctionsMapping, 0x6DB3D0):
// the [AI]WAR9006 line, the reader's rules, and the install's own file when there is one beside the Data folder.
// zd_dump <Data dir> --check-log-sinks
// The log layer's sink list, the console sink's rule for the windowed game, ZD_LOG's levels and the file sink
// (Gear/Logging/LogSink.h, Module.h, LogFile.h), with the runs in a child process that ZD_LOG and ZD_LOG_FILE need.
// zd_dump <Data dir> --check-view-pointer
// A cursor on the game's viewport rows in letterboxed windows reads as that row through the IO pointer.
// zd_dump <Data dir> --check-view-rect
// A view's rectangle in a display's pixels (0x48CDA0) and the projection that puts it there (0x48C9F0); needs no game data.
// zd_dump <Data dir> --check-lights
// Parses every .lig in the game and prints totals.
// zd_dump <Data dir> --check-worlds
// Parses every .wor up to its sector block and lists the worlds with sectors.
// zd_dump <Data dir> --check-texts
// Parses every .txd (Texts/DialogSDK.h) and prints how many read to their last byte, their entries
// and those marked as messages (mu16_User0 1) with their English line.
// zd_dump <Data dir> --check-text-markup
// The markup in every language of every text line the .txd files list (the HTML the movies' text
// fields would parse: docs/formats/fire.md 8.10): the tags by name and attribute, the entities.
// zd_dump <Data dir> --check-text-lines
// Every text line (.oli) the .txd files list: how many parse, their versions, how many languages each holds, and
// that every variant an entry names is an entry of its own file (docs/open-traces OT-0016, OT-0018).
// zd_dump <Data dir> --reflx <file name or key> <class> <field>[/<field>|[i]]...
// Prints reflection fields (docs/formats/reflection.md), the instance's value over its class's
// defaults, e.g. --reflx PC_Actor.reflx rabbids::PlayableActor m_flashLight_ConsumeSpeed
// or m_MoveTweaks[0]/SpeedFactorFromPad.
// zd_dump <Data dir> --dyn <file name or key>...
// Prints character-controller shapes (.dyn, docs/formats/physics.md).
// zd_dump <Data dir> --skin <.vii, .lod or .geo> <.skn>
// Prints a skinned mesh's skin (docs/formats/visual.md, Skinned meshes) and checks it in the
// skeleton's bind pose: its vertices through the palette the draws take (K3D/Visual/Skin.h, with each
// bone's bind matrix as its owner) and the vertex shader's blend (shaders/include/OpGeom.hlsli), which
// must give the mesh's own positions back. Prints the largest difference.

// What is here: the checks and listings of zd_dump that read the game's files through the archives, and its main.
//   checkLights       every .lig parsed; the lights that keep their values, restored by the modifier's init
//   checkMaterials    every .mta parsed to its last layer: layer classes, shadow kinds, the OT-0144 census
//   checkWorlds       every .wor read up to its sector block
//   checkTexts        every .txd (Texts/DialogSDK.h): entries and the messages with their English line
//   checkTextMarkup   the HTML tags and entities of every language of every text line
//   checkTextLines    every text line parsed: versions, languages, and that the entries' variants resolve in their file
//   checkVfx          every .par and .pam read to its last byte
//   printReflection   --reflx: reflection field values; checkSkin: --skin, a skin against the bind pose
//   findNames, findRefs   --find and --refs: files by name, files that hold a key
// main also hashes and describes the files it is given by key or name. The checks that need no archive reads
// (render sort, occluders, particles, world natives ...) live in GeometryChecks.cpp, WorldChecks.cpp and
// LogFormatCheck.cpp. Specs: docs/formats/*.md as cited at each check.
// Was: dump.cpp.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "AiNative/UniverseConfig.h"
#include "BigFile/Archive.h"
#include "Dynamics/Dyn.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "AssertCheck.h"
#include "DisplayStartCheck.h"
#include "ExeOptionsCheck.h"
#include "ShaderManifestCheck.h"
#include "FunctionsMappingCheck.h"
#include "LogSinksCheck.h"
#include "ThreadCheck.h"
#include "K3D/LightModifier.h"
#include "K3D/Lights.h"
#include "K3D/Material.h"
#include "K3D/Visual/Skin.h"
#include "K3D/Visual/Visual.h"
#include "FrameConstantsCheck.h"
#include "LightSetfCheck.h"
#include "LogFormatCheck.h"
#include "Math/Matrices.h"
#include "Particles/ParticleDefinitions.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Skeleton/Skeleton.h"
#include "Texts/DialogSDK.h"
#include "Tools/Dump/GeometryChecks.h"
#include "Tools/Dump/ParticleCensus.h"
#include "Tools/Dump/PrefetchCheck.h"
#include "Tools/Dump/WorldChecks.h"
#include "World/World.h"

namespace {

// A file name's extension is its last kExtensionLength characters: a dot and three letters (".lig", ".mta" ...).
constexpr size_t kExtensionLength = 4;

// strtoul's number bases: keys are read in hex, the indexes in a reflection path in decimal.
constexpr int kHexBase = 16;
constexpr int kDecimalBase = 10;

// The command line: argv[0] the program, argv[1] the Data folder, argv[2] the option (or the first key).
constexpr int kOptionIndex = 2;
constexpr int kOperandIndex = 3;  // the option's first operand (--find text, --refs key, --reflx file ...)
constexpr int kSecondOperandIndex = 4;  // the second operand (--refs: the first extension; --skin: the .skn)
constexpr int kMinimumArgumentCount = 3;  // the program, the Data folder, one option or key
constexpr int kReflxMinimumArgumentCount = 5;  // --reflx <file> <class> <field>
constexpr int kSkinArgumentCount = 5;  // --skin <mesh> <.skn>
constexpr int kUsageExitCode = 2;
constexpr int kFirstFieldArgument = 2;  // printReflection's argv: the file, the class, then the field paths

// checkLights: the keys of the modifier calls the gamecode makes (MDF_Setf 1, MDF_Seti 3), see below.
constexpr u64 kModifierMultiplierKey = 1;  // MDF_Setf key 1: the multiplier
constexpr u64 kModifierEnabledKey = 3;  // MDF_Seti key 3: the enabled bit
constexpr i64 kModifierEnabledValue = 1;

// checkMaterials: the alpha test bit of a class's flags (K3D/Material.h, BasicRabbidsFlags and SplashFlags).
constexpr u32 kClassAlphaTest = LyN::K3D::BasicRabbidsFlags::kAlphaTest;
constexpr u32 kSplashAlphaTest = LyN::K3D::SplashFlags::kAlphaTest;

// checkMaterials: the SplashRabbids blend modes the census tells apart. [I] Named by their use here: mode 0 is the
// one the spot shadow census calls "G-buffer", modes 1 and 3 are the ones counted as refracting.
constexpr u32 kSplashBlendGBuffer = 0;
constexpr u32 kSplashBlendRefractingFirst = 1;
constexpr u32 kSplashBlendRefractingSecond = 3;
constexpr size_t kSplashRefractionSlot = 3;  // the texture slot (and its slotParams entry) of the refraction

// checkTextMarkup: the census of the text lines' HTML (docs/formats/fire.md 8.10).
constexpr size_t kSamplesPerTag = 3;  // samples printed per tag name
constexpr size_t kSampleContextBefore = 40;  // characters of a sample before the tag
constexpr size_t kSampleLength = 120;  // characters of a sample
constexpr size_t kMaxEntityLength = 10;  // an '&name;' longer than this is not an entity
constexpr size_t kSourceQuoteOffset = 4;  // in a tag's body 'src="..."': the quote follows 'src='
constexpr size_t kSourceValueOffset = 5;  // the first character of the value follows the opening quote

// checkSkin: the shapes of the skinning blend (shaders/include/OpGeom.hlsli).
constexpr int kBlendInfluences = 4;  // bone indices and weights per vertex
constexpr int kMatrixRows = 3;  // a palette matrix is 3 rows of 4 floats
constexpr int kMatrixColumns = 4;
constexpr size_t kPaletteFloatsPerBone = 12;  // 3 x 4
constexpr size_t kInfluenceCountSlots = 5;  // a vertex has 0 to 4 weights above zero
constexpr u8 kUnboundBone = 0xFF;  // boneMap's entry for a bone the skeleton lacks (0x52C8A0: -1 as a byte)
constexpr f64 kWeightSumSentinel = 1e9;  // the minimum sum starts here, the maximum at its negative

// main's per-file dump: the 64-bit FNV-1a hash of a file's bytes.
constexpr u64 kFnvOffsetBasis = 0xcbf29ce484222325ull;
constexpr u64 kFnvPrime = 0x100000001b3ull;

}  // namespace

static int checkLights(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seenKeys;
    size_t parsed = 0;
    size_t failed = 0;
    size_t live = 0;
    size_t probes = 0;

    // The lights with the flag 0x10000 (docs/player.md, Shadow): the modifier keeps their values
    // (0x506690) and its init gives them back (0x505910): the multiplier and the enabled bit
    // changed as the gamecode does (MDF_Setf 1, MDF_Seti 3), then init(), must read as the file's
    size_t keeps = 0;
    size_t restoreFailed = 0;
    std::map<unsigned, size_t> types;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kExtensionLength ||
                strcasecmp(entry.name.c_str() + entry.name.size() - kExtensionLength, ".lig") != 0)
                continue;
            if (!seenKeys.insert(entry.key).second) continue;

            try {
                LyN::K3D::Light light = LyN::K3D::parseLight(LyN::Resource::Resource(archive->read(entry)));
                parsed++;
                live += light.live();
                types[unsigned(light.type)]++;
                if (light.probeCloud) probes += light.probeCloud->probes.size();

                if (light.flags & LyN::K3D::LightFlags::kKeepsInitial) {
                    keeps++;
                    LyN::K3D::LightModifier modifier(entry.key, 0, std::make_shared<const LyN::K3D::Light>(light));
                    modifier.setf(kModifierMultiplierKey, light.multiplier + 1.0f);
                    modifier.seti(kModifierEnabledKey, kModifierEnabledValue);
                    const bool changed = modifier.multiplier() != light.multiplier || modifier.flags() != light.flags;
                    modifier.init();
                    const bool back = modifier.multiplier() == light.multiplier && modifier.flags() == light.flags &&
                                      modifier.light().multiplier == light.multiplier &&
                                      modifier.light().color == light.color;

                    if (!changed || !back) restoreFailed++;

                    std::printf("  keeps its values: %08X %s (type %u, flags %08X, multiplier %g): %s\n", entry.key,
                                entry.name.c_str(), unsigned(light.type), light.flags, light.multiplier,
                                changed && back ? "restored" : "NOT restored");
                }
            } catch (const Gear::LoadError& error) {
                failed++;
                std::printf("%08X %s: %s\n", entry.key, entry.name.c_str(), error.what());
            }
        }
    }

    std::printf("lights: %zu parsed, %zu failed, %zu live, %zu SH probes; by type:", parsed, failed, live, probes);
    for (auto [type, count] : types) std::printf(" %u:%zu", type, count);
    std::printf("\n");
    std::printf("lights with flag 0x10000: %zu, %zu not restored by the modifier's init\n", keeps, restoreFailed);

    return failed || restoreFailed || Host::Tools::lightSetfCheck(library) ? 1 : 0;
}

// Parses every .mta: how many are read to their last layer, and whether those end exactly.
// (Over 150 lines, kept whole: cutting the spot shadow classification of a layer into a helper of its own gave
// other register choices in this function, which the assembly comparison cannot prove harmless.)
static int checkMaterials(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seenKeys;
    size_t files = 0;
    size_t failed = 0;
    size_t full = 0;
    size_t exact = 0;
    std::map<std::string, size_t> layersByClass;
    std::map<std::string, size_t> stoppedAt;
    std::map<std::string, size_t> shadowKinds;
    std::map<std::string, size_t> maskModes;
    std::map<unsigned, size_t> splashBlend;
    std::map<unsigned, size_t> modifiers;
    size_t splashLayers = 0;
    size_t inactive = 0;
    std::map<std::string, size_t> basicOpaqueFields;  // BasicOpaque layers by the fields the audit asks about
    size_t refraction = 0;

    // The census of OT-0144: per class, the materials that hold it, as their base layer and after another
    // layer, and the layers that follow it (which an undecoded class used to hide)
    struct ClassCensus {
        size_t layers = 0;
        size_t materials = 0;
        size_t base = 0;
        size_t later = 0;
        size_t followed = 0;
    };

    std::map<std::string, ClassCensus> census;
    std::vector<std::string> unregistered;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kExtensionLength ||
                strcasecmp(entry.name.c_str() + entry.name.size() - kExtensionLength, ".mta") != 0)
                continue;
            if (!seenKeys.insert(entry.key).second) continue;

            files++;
            try {
                LyN::K3D::Material material = LyN::K3D::parseMaterial(LyN::Resource::Resource(archive->read(entry)));

                {
                    std::set<std::string> classesHere;
                    for (size_t i = 0; i < material.layers.size(); i++) {
                        ClassCensus& classCensus = census[material.layers[i].className];
                        classCensus.layers++;

                        // (an if/else here compiles to other instructions, so the ternary stays)
                        (i == 0 ? classCensus.base : classCensus.later)++;
                        if (i + 1 < material.layers.size()) classCensus.followed++;
                        if (classesHere.insert(material.layers[i].className).second) classCensus.materials++;
                    }
                }

                if (!material.unregisteredClass.empty()) {
                    unregistered.push_back(Gear::format("%08X %s: layer %zu is '%s', a class the exe doesn't register; "
                                                        "the load stops with %zu layer(s)",
                                                        entry.key, entry.name.c_str(), material.layers.size(),
                                                        material.unregisteredClass.c_str(), material.layers.size()));
                    layersByClass["(unregistered) " + material.unregisteredClass]++;
                }

                for (const LyN::K3D::MaterialLayer& layer : material.layers) {
                    layersByClass[layer.className]++;
                    inactive += layer.inactive;

                    // shader-rewrite.md, the audit of the libraries: which of material/basicOpaque.fx's defines a shipped layer sets
                    if (layer.isClass("BasicOpaque")) {
                        basicOpaqueFields["layers"]++;
                        basicOpaqueFields[layer.basicOpaque.color2Mod ? "+0x20C set (USE_COLOR2_MOD)"
                                                                      : "+0x20C clear"]++;
                        if (layer.basicOpaque.color2Mod)
                            basicOpaqueFields[Gear::format("+0x20C set in %08X %s", entry.key, entry.name.c_str())]++;
                        basicOpaqueFields[layer.basicOpaque.xyzMapping ? "+0x218 set (USE_XYZ_MAPPING)"
                                                                       : "+0x218 clear"]++;
                    }

                    // the channel modes (+0x178, +0x174, +0x17C) and the layer's activity
                    if (layer.className == "PostProcessMask")
                        maskModes[Gear::format("modes %u %u %u, version %u, group %u, %s",
                                               layer.postProcessMask.mode178, layer.postProcessMask.mode174,
                                               layer.postProcessMask.mode17C, layer.classVersion, layer.groupId,
                                               layer.inactive ? "inactive at load" : "active at load")]++;

                    // how each layer reaches the spot shadow maps (0x5A8A00)
                    if (material.castsSpotShadow() && layer.classDecoded) {
                        const bool alphaTest =
                            (layer.classFlags & kClassAlphaTest) ||
                            (layer.isClass("SplashRabbids") && (layer.splash.flags & kSplashAlphaTest));
                        std::string kind = layer.className;

                        if (layer.isClass("SplashRabbids")) {
                            const bool noise = layer.splash.noiseIntensity[0] != 0 ||
                                               layer.splash.noiseIntensity[1] != 0 ||
                                               layer.splash.noiseIntensity[2] != 0;

                            kind += layer.splash.blendMode == kSplashBlendGBuffer ? " G-buffer" : " forward";
                            if (noise) kind += " noise";
                        } else {
                            kind += layer.alpha == LyN::K3D::AlphaMode::Blend ? " forward" : " G-buffer";
                        }

                        if (alphaTest) kind += " alpha test";
                        shadowKinds[kind]++;

                        if (Gear::switchGet("ZD_LIST_SHADOW_LAYERS") &&
                            (kind.find("forward") != std::string::npos ||
                             kind.find("SplashRabbids") != std::string::npos) &&
                            !layer.isClass("CrackDirt"))
                            std::printf("  shadow-flagged %s layer: %08X %s\n", kind.c_str(), entry.key,
                                        entry.name.c_str());
                    }

                    if (!layer.isClass("SplashRabbids")) continue;

                    splashLayers++;
                    splashBlend[layer.splash.blendMode]++;
                    if (layer.textureSlots[kSplashRefractionSlot] && layer.slotParams[kSplashRefractionSlot].enabled &&
                        layer.splash.refractionIntensity > 0 &&
                        (layer.splash.blendMode == kSplashBlendRefractingFirst ||
                         layer.splash.blendMode == kSplashBlendRefractingSecond))
                        refraction++;
                    for (const LyN::K3D::UvMapper& mapper : layer.splash.uv)
                        for (const LyN::K3D::UvModifier& uvModifier : mapper.modifiers) modifiers[uvModifier.type]++;
                }

                if (material.allLayersRead) {
                    full++;
                    if (material.trailingBytes == 0) {
                        exact++;
                    } else {
                        std::printf("%08X %s: %zu bytes left after the last layer\n", entry.key, entry.name.c_str(),
                                    material.trailingBytes);
                    }
                } else if (!material.layers.empty() && material.unregisteredClass.empty()) {
                    stoppedAt[material.layers.back().className]++;
                }
            } catch (const Gear::LoadError& error) {
                failed++;
                std::printf("%08X %s: %s\n", entry.key, entry.name.c_str(), error.what());
            }
        }
    }

    std::printf("materials: %zu, %zu failed, %zu read to the last layer (%zu end exactly)\n", files, failed, full,
                exact);
    std::printf("layers read by class:");
    for (auto& [className, count] : layersByClass) std::printf(" %s %zu", className.c_str(), count);
    std::printf("\nstopped at an undecoded layer:");
    for (auto& [className, count] : stoppedAt) std::printf(" %s %zu", className.c_str(), count);
    std::printf("\nlayers whose class the exe doesn't register (the load stops before them): %zu\n",
                unregistered.size());
    for (const std::string& line : unregistered) std::printf("  %s\n", line.c_str());
    std::printf(
        "per class (OT-0144): layers, materials, as base layer, after another layer, followed by another layer\n");
    for (const char* className :
         {"LDRBloom", "PostProcessMask", "SimpleSprite", "CastShadowOnly", "PixelLitTransparency"}) {
        const ClassCensus& classCensus = census[className];
        std::printf("  %-22s %3zu layers, %3zu materials, %3zu base, %3zu later, %3zu followed\n", className,
                    classCensus.layers, classCensus.materials, classCensus.base, classCensus.later,
                    classCensus.followed);
    }

    std::printf("PostProcessMask layers by channel modes (x = +0x178, y = +0x174, z = +0x17C):\n");
    for (auto& [modes, count] : maskModes) std::printf("  %s: %zu\n", modes.c_str(), count);
    std::printf("\nSplashRabbids layers %zu (%zu refracting); blend modes:", splashLayers, refraction);
    for (auto [blendMode, count] : splashBlend) std::printf(" %u:%zu", blendMode, count);
    std::printf("; UV modifiers by type:");
    for (auto [type, count] : modifiers) std::printf(" %u:%zu", type, count);
    std::printf("; inactive layers (all classes) %zu\n", inactive);
    std::printf("layers of materials with the spot shadow flag (.mta +0x18 & 2):");
    for (auto& [kind, count] : shadowKinds) std::printf(" [%s] %zu", kind.c_str(), count);
    std::printf("\nBasicOpaque layers:");
    for (auto& [field, count] : basicOpaqueFields) std::printf(" [%s] %zu", field.c_str(), count);
    std::printf("\n");

    // Every material reads to its last layer and ends exactly, bar the one whose layer the exe cannot make
    return failed || !stoppedAt.empty() || full + unregistered.size() != files || exact != full ? 1 : 0;
}

// Every world's sector block (World/World.h): how many worlds read, and their sectors and portals.
static int checkWorlds(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seenKeys;
    size_t worlds = 0;
    size_t withBlock = 0;
    size_t withSectors = 0;
    size_t sectors = 0;
    size_t portals = 0;
    size_t failed = 0;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kExtensionLength ||
                strcasecmp(entry.name.c_str() + entry.name.size() - kExtensionLength, ".wor") != 0)
                continue;
            if (!seenKeys.insert(entry.key).second) continue;

            try {
                LyN::World::World world = LyN::World::parse(entry.key, LyN::Resource::Resource(archive->read(entry)));
                worlds++;
                if (!world.sectors) continue;

                withBlock++;
                if (world.sectors->sectors.empty() && world.sectors->portals.empty()) continue;

                withSectors++;
                sectors += world.sectors->sectors.size();
                portals += world.sectors->portals.size();
                std::printf("%08X %-44s %3zu sectors %3zu portals\n", entry.key, entry.name.c_str(),
                            world.sectors->sectors.size(), world.sectors->portals.size());
            } catch (const Gear::LoadError& error) {
                failed++;
                std::printf("%08X %s: %s\n", entry.key, entry.name.c_str(), error.what());
            }
        }
    }

    std::printf("worlds: %zu read (%zu failed), %zu with a sector block, %zu with sectors: %zu sectors, %zu portals\n",
                worlds, failed, withBlock, withSectors, sectors, portals);
    return failed ? 1 : 0;
}

// Every text file: how many read exactly, their entries, and the messages (mu16_User0 = 1)
static int checkTexts(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seenKeys;
    size_t files = 0;
    size_t exact = 0;
    size_t entries = 0;
    size_t messages = 0;
    size_t failed = 0;
    std::map<u32, size_t> user1;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kExtensionLength ||
                strcasecmp(entry.name.c_str() + entry.name.size() - kExtensionLength, ".txd") != 0)
                continue;
            if (!seenKeys.insert(entry.key).second) continue;

            try {
                const LyN::Texts::TextFile textFile =
                    LyN::Texts::parseTextFile(LyN::Resource::Resource(archive->read(entry)));
                files++;
                exact += textFile.trailingBytes == 0;
                if (textFile.trailingBytes)
                    std::printf("%08X %s: %zu bytes left\n", entry.key, entry.name.c_str(), textFile.trailingBytes);
                entries += textFile.entries.size();

                for (const LyN::Texts::TextFile::Entry& textEntry : textFile.entries) {
                    user1[textEntry.user1]++;
                    if (textEntry.user0 != 1) continue;

                    messages++;
                    std::string line = "?";
                    if (auto bytes = library.read(textEntry.lineKey)) {
                        try {
                            line = LyN::Texts::parseLine(LyN::Resource::Resource(std::move(*bytes)))
                                       .languages.front()
                                       .text;
                        } catch (const Gear::LoadError&) {}
                    }

                    std::printf("%08X %-28s rank %3u id %#06x message \"%s\"\n", entry.key, entry.name.c_str(),
                                textEntry.rank, textEntry.id, line.c_str());
                }
            } catch (const Gear::LoadError& error) {
                failed++;
                std::printf("%08X %s: %s\n", entry.key, entry.name.c_str(), error.what());
            }
        }
    }

    std::printf("text files: %zu read (%zu failed), %zu to their last byte; %zu entries, %zu messages; user1:", files,
                failed, exact, entries, messages);
    for (auto& [value, count] : user1) std::printf(" %u x%zu", value, count);
    std::printf("\n");

    return failed || exact != files ? 1 : 0;
}

// Every language of every text line: the '<name ...>' tags with their attributes and the '&name;'
// entities (the census behind docs/formats/fire.md 8.10's HTML subset)
static int checkTextMarkup(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seenKeys;
    std::unordered_set<u32> seenLines;
    std::map<std::string, size_t> tags;
    std::map<std::string, size_t> attributes;
    std::map<std::string, size_t> entities;
    std::map<std::string, std::vector<std::string>> samples;
    std::map<std::string, size_t> imgSources;
    std::map<std::string, size_t> imgFiles;
    size_t files = 0;
    size_t texts = 0;
    size_t withMarkup = 0;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kExtensionLength ||
                strcasecmp(entry.name.c_str() + entry.name.size() - kExtensionLength, ".txd") != 0)
                continue;
            if (!seenKeys.insert(entry.key).second) continue;

            try {
                const LyN::Texts::TextFile textFile =
                    LyN::Texts::parseTextFile(LyN::Resource::Resource(archive->read(entry)));
                files++;

                for (const LyN::Texts::TextFile::Entry& textEntry : textFile.entries) {
                    if (!seenLines.insert(textEntry.lineKey).second) continue;

                    auto bytes = library.read(textEntry.lineKey);
                    if (!bytes) continue;

                    const LyN::Texts::Line line = LyN::Texts::parseLine(LyN::Resource::Resource(std::move(*bytes)));
                    for (const auto& language : line.languages) {
                        texts++;
                        const std::string& text = language.text;
                        bool hasMarkup = false;

                        for (size_t i = 0; i < text.size(); i++) {
                            if (text[i] == '<') {
                                const size_t end = text.find('>', i);
                                if (end == std::string::npos) break;

                                std::string body = text.substr(i + 1, end - i - 1);
                                std::string name;
                                size_t nameEnd = 0;

                                if (nameEnd < body.size() && body[nameEnd] == '/') nameEnd++;
                                while (nameEnd < body.size() && std::isalpha(u8(body[nameEnd])))
                                    name += char(std::tolower(u8(body[nameEnd++])));
                                tags[name]++;

                                if (samples[name].size() < kSamplesPerTag)
                                    samples[name].push_back(text.substr(
                                        i > kSampleContextBefore ? i - kSampleContextBefore : 0, kSampleLength));

                                for (size_t equals = nameEnd; equals < body.size(); equals++)
                                    if (body[equals] == '=') {
                                        size_t attributeEnd = equals;
                                        while (attributeEnd > nameEnd && body[attributeEnd - 1] == ' ') attributeEnd--;

                                        size_t attributeStart = attributeEnd;
                                        while (attributeStart > nameEnd && std::isalpha(u8(body[attributeStart - 1])))
                                            attributeStart--;

                                        std::string attribute =
                                            body.substr(attributeStart, attributeEnd - attributeStart);
                                        for (char& letter : attribute) letter = char(std::tolower(u8(letter)));
                                        attributes[name + " " + attribute]++;
                                    }

                                if (name == "img") {
                                    const size_t source = body.find("src=");
                                    if (source != std::string::npos && source + kSourceValueOffset < body.size()) {
                                        const size_t closingQuote =
                                            body.find(body[source + kSourceQuoteOffset], source + kSourceValueOffset);
                                        imgFiles[entry.name]++;
                                        imgSources[body.substr(source + kSourceValueOffset,
                                                               closingQuote == std::string::npos
                                                                   ? std::string::npos
                                                                   : closingQuote - source - kSourceValueOffset)]++;
                                    }
                                }

                                hasMarkup = true;
                                i = end;
                            } else if (text[i] == '&') {
                                const size_t end = text.find(';', i);
                                if (end != std::string::npos && end - i < kMaxEntityLength) {
                                    entities[text.substr(i, end - i + 1)]++;
                                    hasMarkup = true;
                                }
                            }
                        }

                        withMarkup += hasMarkup;
                    }
                }
            } catch (const Gear::LoadError&) {}
        }
    }

    std::printf("text files: %zu; texts (every language): %zu, with markup: %zu\ntags:", files, texts, withMarkup);
    for (auto& [name, count] : tags) std::printf(" <%s> x%zu", name.c_str(), count);
    std::printf("\nattributes:");
    for (auto& [name, count] : attributes) std::printf(" %s x%zu", name.c_str(), count);
    std::printf("\nentities:");
    for (auto& [name, count] : entities) std::printf(" %s x%zu", name.c_str(), count);
    std::printf("\n");
    std::printf("img in:");
    for (auto& [name, count] : imgFiles) std::printf(" %s x%zu", name.c_str(), count);
    std::printf("\nimg sources:");
    for (auto& [name, count] : imgSources) std::printf(" %s x%zu", name.c_str(), count);
    std::printf("\n");
    for (auto& [name, tagSamples] : samples)
        for (const std::string& sample : tagSamples) std::printf("sample <%s>: %s\n", name.c_str(), sample.c_str());

    return 0;
}

// Every text line the .txd files list, as the engine reads them (Texts/DialogSDK.h parseLine), and every variant the
// entries name: the census behind OT-0016 (the .oli layout read off the data) and OT-0018 (a variant is the entry of
// its id in the same file)
static int checkTextLines(const LyN::BigFile::Library& library) {
    constexpr size_t kExpectedLanguages = 32;
    std::unordered_set<u32> seenKeys;
    std::unordered_set<u32> seenLines;
    std::map<u32, size_t> versions;
    std::map<size_t, size_t> languageCounts;
    size_t files = 0, entries = 0, lines = 0, unreadable = 0, missing = 0, empty = 0;
    size_t variantEntries = 0, variants = 0, variantsInFile = 0, variantsNotInFile = 0;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kExtensionLength ||
                strcasecmp(entry.name.c_str() + entry.name.size() - kExtensionLength, ".txd") != 0)
                continue;
            if (!seenKeys.insert(entry.key).second) continue;

            try {
                const LyN::Texts::TextFile textFile =
                    LyN::Texts::parseTextFile(LyN::Resource::Resource(archive->read(entry)));
                files++;

                for (const LyN::Texts::TextFile::Entry& textEntry : textFile.entries) {
                    entries++;
                    if (!textEntry.variants.empty()) variantEntries++;
                    for (u32 variant : textEntry.variants) {
                        variants++;
                        (textFile.byId(variant) ? variantsInFile : variantsNotInFile)++;
                    }

                    for (u32 lineKey : textEntry.lines) {
                        if (!lineKey) {
                            empty++;
                            continue;
                        }

                        if (!seenLines.insert(lineKey).second) continue;

                        auto bytes = library.read(lineKey);
                        if (!bytes) {
                            missing++;
                            continue;
                        }

                        try {
                            LyN::Resource::Resource resource(std::move(*bytes));
                            versions[resource.version()]++;
                            const LyN::Texts::Line line = LyN::Texts::parseLine(resource);
                            languageCounts[line.languages.size()]++;
                            lines++;
                        } catch (const Gear::LoadError&) {
                            unreadable++;
                        }
                    }
                }
            } catch (const Gear::LoadError&) {}
        }
    }

    std::printf(
        "text files: %zu; entries: %zu; lines listed (distinct): %zu parsed, %zu unreadable, %zu not in the archives, "
        "%zu empty slots\n",
        files, entries, lines, unreadable, missing, empty);
    std::printf("line versions:");
    for (auto& [version, count] : versions) std::printf(" %u x%zu", version, count);
    std::printf("\nlanguages per line:");
    for (auto& [count, lineCount] : languageCounts) std::printf(" %zu x%zu", count, lineCount);
    std::printf("\nvariants: %zu entries name %zu, %zu in their own file, %zu not\n", variantEntries, variants,
                variantsInFile, variantsNotInFile);

    return unreadable == 0 && variantsNotInFile == 0 && languageCounts.size() <= 1 &&
                   (languageCounts.empty() || languageCounts.begin()->first == kExpectedLanguages)
               ? 0
               : 1;
}

// Parses every .par and .pam: how many read exactly to their end.
static int checkVfx(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seenKeys;
    size_t particleSystems = 0;
    size_t particleSystemsExact = 0;
    size_t emitters = 0;
    size_t emittersExact = 0;
    size_t failed = 0;
    size_t elements = 0;
    std::map<unsigned, size_t> flags;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kExtensionLength || !seenKeys.insert(entry.key).second) continue;

            const char* extension = entry.name.c_str() + entry.name.size() - kExtensionLength;
            try {
                if (strcasecmp(extension, ".par") == 0) {
                    particleSystems++;
                    LyN::Particles::ParticleSystemDef definition =
                        LyN::Particles::parseParticleSystem(LyN::Resource::Resource(archive->read(entry)));
                    particleSystemsExact += definition.trailingBytes == 0;
                    elements += definition.elements.size();
                    for (const auto& element : definition.elements) flags[element.flags]++;
                    if (definition.trailingBytes)
                        std::printf("%08X %s: %zu bytes left\n", entry.key, entry.name.c_str(),
                                    definition.trailingBytes);
                } else if (strcasecmp(extension, ".pam") == 0) {
                    emitters++;
                    LyN::Particles::EmitterDef definition =
                        LyN::Particles::parseEmitter(LyN::Resource::Resource(archive->read(entry)));
                    emittersExact += definition.trailingBytes == 0;
                    if (definition.trailingBytes)
                        std::printf("%08X %s: %zu bytes left\n", entry.key, entry.name.c_str(),
                                    definition.trailingBytes);
                }
            } catch (const Gear::LoadError& error) {
                failed++;
                std::printf("%08X %s: %s\n", entry.key, entry.name.c_str(), error.what());
            }
        }
    }

    std::printf(
        "particle systems: %zu (%zu exact, %zu elements); emitters: %zu (%zu exact); %zu failed; element flags:",
        particleSystems, particleSystemsExact, elements, emitters, emittersExact, failed);
    for (auto [flag, count] : flags) std::printf(" %X:%zu", flag, count);
    std::printf("\n");

    return failed ? 1 : 0;
}

// --reflx: each field path's value, typed by what the node holds
int printReflection(const LyN::BigFile::Library& library, int argc, char** argv) {
    char* end = nullptr;
    u32 key = u32(std::strtoul(argv[0], &end, kHexBase));
    if (*end != 0) key = library.keyByName(argv[0]);
    if (!key) {
        std::fprintf(stderr, "no file %s\n", argv[0]);
        return 1;
    }

    const LyN::AiNative::ReflectionFiles files(library, key, argv[1]);
    const reflx::Reflected reflected(files.instance(), files.defaults());
    for (int i = kFirstFieldArgument; i < argc; i++) {
        std::string path = argv[i];
        reflx::View view = reflected.view();
        std::string field = path;

        for (size_t slash; (slash = field.find('/')) != std::string::npos;) {  // struct fields and array elements
            std::string part = field.substr(0, slash);
            field = field.substr(slash + 1);
            const size_t bracket = part.find('[');
            view = bracket == std::string::npos
                       ? view.structField(part)
                       : view.element(part.substr(0, bracket),
                                      std::strtoul(part.c_str() + bracket + 1, nullptr, kDecimalBase));
        }

        std::printf("%-50s", path.c_str());
        if (const size_t bracket = field.find('['); bracket != std::string::npos) {  // a packed value array's element
            const auto element = view.keyElement(field.substr(0, bracket),
                                                 std::strtoul(field.c_str() + bracket + 1, nullptr, kDecimalBase));
            if (element)
                std::printf(" %u (0x%X)\n", *element, *element);
            else
                std::printf(" (absent)\n");

            continue;
        }

        if (auto floatValue = view.f32Field(field))
            std::printf(" f32 %g  u32 %u (0x%08X)", *floatValue, *view.u32Field(field), *view.u32Field(field));
        else if (auto vector = view.vec3Field(field))
            std::printf(" vec3 (%g, %g, %g)", vector->x, vector->y, vector->z);
        else if (auto integerValue = view.u32Field(field))
            std::printf(" %u (0x%X)", *integerValue, *integerValue);
        else if (size_t elementCount = view.arraySize(field))
            std::printf(" array of %zu", elementCount);
        else
            std::printf(" (absent)");
        if (auto keyValue = view.keyField(field); keyValue && *keyValue && library.find(*keyValue))
            std::printf("  -> %s", library.nameOf(*keyValue).c_str());
        std::printf("\n");
    }

    return 0;
}

// --skin: the skin, then the bind pose's skinned vertices against the mesh's
int checkSkin(const LyN::BigFile::Library& library, const char* meshName, const char* sknName) {
    auto keyOf = [&](const char* text) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(text, &end, kHexBase));
        return *end != 0 ? library.keyByName(text) : key;
    };

    auto read = [&](u32 key) {
        auto bytes = key ? library.read(key) : std::nullopt;
        if (!bytes) throw Gear::LoadError(Gear::format("%08X: not found", key));
        return LyN::Resource::Resource(std::move(*bytes));
    };

    u32 key = keyOf(meshName);
    const std::string name = library.nameOf(key);
    if (name.size() > kExtensionLength && strcasecmp(name.c_str() + name.size() - kExtensionLength, ".vii") == 0)
        key = LyN::K3D::parseVisualInstance(read(key)).visualKey;
    LyN::K3D::Visual visual = LyN::K3D::parseVisual(read(key));
    if (visual.type == LyN::K3D::VisualType::Lod) visual = LyN::K3D::parseVisual(read(key = visual.lod.levels[0]));
    const LyN::K3D::GeometricMesh& mesh = visual.mesh;
    if (!mesh.skin) {
        std::printf("%08X %s: no skin\n", key, library.nameOf(key).c_str());
        return 1;
    }

    const LyN::K3D::Skin& skin = *mesh.skin;
    const LyN::Skeleton::Skeleton skeleton = LyN::Skeleton::Skeleton::load(read(keyOf(sknName)));
    std::vector<u32> hashes;

    for (const LyN::Skeleton::Bone& bone : skeleton.bones()) hashes.push_back(bone.hash);
    const std::vector<u8> skinToSkeleton = LyN::K3D::boneMap(skin, hashes);
    size_t unbound = 0;
    for (u8 skeletonBone : skinToSkeleton) unbound += skeletonBone == kUnboundBone;
    std::printf("%08X %s: skin v%u flags %08X, %u influences, %zu bones (%zu not in the skeleton's or its first), "
                "skeleton %zu bones\n",
                key, library.nameOf(key).c_str(), skin.version, skin.flags, unsigned(skin.maxInfluences),
                skin.bones.size(), unbound, skeleton.bones().size());

    // The owners in the bind pose: each bone's bind matrix, its local times its father's (as the
    // skeleton's inverse bind is made, Skeleton/Skeleton.cpp)
    std::vector<Gear::Mat4> owners(skeleton.bones().size());
    for (size_t i = 0; i < owners.size(); i++) {
        const i32 parent = skeleton.bones()[i].parent;
        owners[i] =
            parent < 0 ? skeleton.bones()[i].local : LyN::Math::mul(skeleton.bones()[i].local, owners[size_t(parent)]);
    }

    std::vector<f32> palette;
    LyN::K3D::paletteBuild(skinToSkeleton, skeleton.invBind(), owners, palette);

    const LyN::K3D::RenderMesh renderMesh = LyN::K3D::buildSkinnedRenderMesh(mesh);
    if (renderMesh.blend.size() != renderMesh.vertices.size() || renderMesh.vertices.empty()) {
        std::printf("  no skinned vertices (the GPU data isn't read)\n");
        return 1;
    }

    f64 maxPositionDifference = 0;
    f64 maxNormalDifference = 0;
    f64 minWeightSum = kWeightSumSentinel;
    f64 maxWeightSum = -kWeightSumSentinel;
    size_t worstVertex = 0;
    size_t outOfRange = 0;
    u32 influences[kInfluenceCountSlots] = {};

    for (size_t i = 0; i < renderMesh.vertices.size(); i++) {
        const LyN::K3D::Vertex& vertex = renderMesh.vertices[i];
        const LyN::K3D::BlendVertex& blend = renderMesh.blend[i];

        // OpGeom.hlsli: skinningMat then opGeomPos / opGeomDirection
        f32 skinning[kMatrixRows][kMatrixColumns] = {};
        f32 weightSum = 0;
        u32 influenceCount = 0;

        for (int j = 0; j < kBlendInfluences; j++) {
            if (size_t(blend.indices[j]) >= skin.bones.size()) outOfRange++;

            const f32* matrix = &palette[size_t(blend.indices[j]) * kPaletteFloatsPerBone % palette.size()];
            for (int row = 0; row < kMatrixRows; row++)
                for (int column = 0; column < kMatrixColumns; column++)
                    skinning[row][column] += blend.weights[j] * matrix[row * kMatrixColumns + column];

            weightSum += blend.weights[j];
            influenceCount += blend.weights[j] > 0;
        }

        influences[influenceCount]++;
        minWeightSum = std::min<f64>(minWeightSum, weightSum);
        maxWeightSum = std::max<f64>(maxWeightSum, weightSum);

        const f32* position = vertex.position;
        const f32* normal = vertex.normal;
        f64 positionDifference = 0;
        f64 normalDifference = 0;
        f64 skinnedNormalLength = 0;
        f64 skinnedPosition[kMatrixRows];
        f64 skinnedNormal[kMatrixRows];

        for (int row = 0; row < kMatrixRows; row++) {
            skinnedPosition[row] = position[0] * skinning[row][0] + position[1] * skinning[row][1] +
                                   position[2] * skinning[row][2] + skinning[row][3];
            skinnedNormal[row] =
                normal[0] * skinning[row][0] + normal[1] * skinning[row][1] + normal[2] * skinning[row][2];
            skinnedNormalLength += skinnedNormal[row] * skinnedNormal[row];
        }

        skinnedNormalLength = std::sqrt(skinnedNormalLength);

        // (the shader normalises the blended normal; the mesh's normals are near unit length)
        const f64 normalLength =
            std::sqrt(f64(normal[0]) * normal[0] + f64(normal[1]) * normal[1] + f64(normal[2]) * normal[2]);
        for (int row = 0; row < kMatrixRows; row++) {
            positionDifference = std::max(positionDifference, std::fabs(skinnedPosition[row] - position[row]));
            if (skinnedNormalLength > 0 && normalLength > 0)
                normalDifference = std::max(
                    normalDifference, std::fabs(skinnedNormal[row] / skinnedNormalLength - normal[row] / normalLength));
        }

        if (positionDifference > maxPositionDifference) {
            maxPositionDifference = positionDifference;
            worstVertex = i;
        }

        maxNormalDifference = std::max(maxNormalDifference, normalDifference);
    }

    std::printf("  %zu vertices; weights sum %.6f..%.6f; by influences: 1 %u, 2 %u, 3 %u, 4 %u (0 %u); "
                "%zu indices past the bones\n",
                renderMesh.vertices.size(), minWeightSum, maxWeightSum, influences[1], influences[2], influences[3],
                influences[4], influences[0], outOfRange);
    std::printf("  bind pose: largest position difference %.3g (vertex %zu), "
                "largest normal component difference %.3g (both normalised)\n",
                maxPositionDifference, worstVertex, maxNormalDifference);

    return 0;
}

// --find: the archives' entries whose name contains the text, once per key
static int findNames(const LyN::BigFile::Library& library, const char* text) {
    std::unordered_set<u32> seenKeys;
    std::vector<std::pair<std::string, u32>> found;
    std::string needle = text;

    for (char& letter : needle) letter = char(std::tolower(u8(letter)));

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            std::string name = entry.name;
            for (char& letter : name) letter = char(std::tolower(u8(letter)));
            if (name.find(needle) == std::string::npos || !seenKeys.insert(entry.key).second) continue;

            found.push_back({entry.name, entry.key});
        }
    }

    std::sort(found.begin(), found.end());
    for (const auto& [name, key] : found) std::printf("%08X  %s\n", key, name.c_str());
    return 0;
}

// --refs: the files that hold a key as a word
static int findRefs(const LyN::BigFile::Library& library, u32 key, std::vector<std::string> extensions) {
    if (extensions.empty()) extensions = {".wor", ".grp", ".tbl", ".obj", ".mdf", ".ai"};

    std::unordered_set<u32> seenKeys;
    const u8 pattern[4] = {u8(key), u8(key >> 8), u8(key >> 16), u8(key >> 24)};  // the key, little-endian
    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            const size_t dot = entry.name.rfind('.');
            if (dot == std::string::npos) continue;

            std::string extension = entry.name.substr(dot);
            for (char& letter : extension) letter = char(std::tolower(u8(letter)));
            if (std::find(extensions.begin(), extensions.end(), extension) == extensions.end() ||
                !seenKeys.insert(entry.key).second)
                continue;

            try {
                const auto bytes = archive->read(entry);
                if (std::search(bytes.begin(), bytes.end(), pattern, pattern + 4) != bytes.end())
                    std::printf("%08X  %s\n", entry.key, entry.name.c_str());
            } catch (const Gear::LoadError&) {}
        }
    }

    return 0;
}

// The option dispatch of zd_dump (the option list is the comment at the top of the file); without an option every
// argument is a key or a file name to describe.
int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < kMinimumArgumentCount) {
        std::fprintf(stderr, "usage: zd_dump <Data dir> <key hex>...\n");
        return kUsageExitCode;
    }

    // The child run of --check-log-sinks: it needs no Data folder, and opens none
    if (std::strcmp(argv[kOptionIndex], "--log-sinks-probe") == 0)
        return Host::Tools::logSinksProbe(argc - kOperandIndex, argv + kOperandIndex);

    LyN::BigFile::Library library(argv[1]);
    LOG_INFO("%zu archives, %zu keys", library.archiveCount(), library.keyCount());

    if (std::strcmp(argv[kOptionIndex], "--find") == 0 && argc > kOperandIndex)
        return findNames(library, argv[kOperandIndex]);
    if (std::strcmp(argv[kOptionIndex], "--refs") == 0 && argc > kOperandIndex)
        return findRefs(library, u32(std::strtoul(argv[kOperandIndex], nullptr, kHexBase)),
                        std::vector<std::string>(argv + kSecondOperandIndex, argv + argc));
    if (std::strcmp(argv[kOptionIndex], "--check-edge-weights") == 0) return Host::Tools::edgeWeightsCheck(library);
    if (std::strcmp(argv[kOptionIndex], "--check-world-natives") == 0) return Host::Tools::worldNativesCheck(library);
    if (std::strcmp(argv[kOptionIndex], "--check-item-spans") == 0) return Host::Tools::itemSpansCheck(library);
    if (std::strcmp(argv[kOptionIndex], "--check-prefetch") == 0 && argc > kOperandIndex)
        return Host::Tools::prefetchCheck(library, std::vector<std::string>(argv + kOperandIndex, argv + argc));
    if (std::strcmp(argv[kOptionIndex], "--check-log-format") == 0) return Host::Tools::logFormatCheck();
    if (std::strcmp(argv[kOptionIndex], "--check-assert") == 0) return Host::Tools::assertCheck();
    if (std::strcmp(argv[kOptionIndex], "--check-exe-options") == 0) return Host::Tools::exeOptionsCheck();
    if (std::strcmp(argv[kOptionIndex], "--check-display-start") == 0) return Host::Tools::displayStartCheck();
    if (std::strcmp(argv[kOptionIndex], "--check-shader-manifest") == 0)
        return Host::Tools::shaderManifestCheck(argc > kOperandIndex ? argv[kOperandIndex] : nullptr);
    if (std::strcmp(argv[kOptionIndex], "--check-functions-mapping") == 0)
        return Host::Tools::functionsMappingCheck(argv[1]);
    if (std::strcmp(argv[kOptionIndex], "--check-log-sinks") == 0) return Host::Tools::logSinksCheck(argv[0]);
    if (std::strcmp(argv[kOptionIndex], "--check-thread") == 0) return Host::Tools::threadCheck();
    if (std::strcmp(argv[kOptionIndex], "--check-save-stream") == 0) return Host::Tools::saveStreamCheck();
    if (std::strcmp(argv[kOptionIndex], "--check-view-pointer") == 0) return Host::Tools::viewPointerCheck();
    if (std::strcmp(argv[kOptionIndex], "--check-view-rect") == 0) return Host::Tools::viewRectCheck();
    if (std::strcmp(argv[kOptionIndex], "--check-render-sort") == 0 && argc > kOperandIndex)
        return Host::Tools::renderSortCheck(argv[kOperandIndex]);
    if (std::strcmp(argv[kOptionIndex], "--check-sector-items") == 0 && argc > kOperandIndex)
        return Host::Tools::sectorItemsCheck(argv[kOperandIndex]);
    if (std::strcmp(argv[kOptionIndex], "--check-shadow-pool") == 0 && argc > kOperandIndex)
        return Host::Tools::shadowPoolCheck(argv[kOperandIndex]);
    if (std::strcmp(argv[kOptionIndex], "--check-occluders") == 0 && argc > kOperandIndex)
        return Host::Tools::occluderCheck(argv[kOperandIndex]);
    if (std::strcmp(argv[kOptionIndex], "--check-particle-volume") == 0 && argc > kOperandIndex)
        return Host::Tools::particleVolumeCheck(argv[kOperandIndex]);
    if (std::strcmp(argv[kOptionIndex], "--check-frame-constants") == 0 && argc > kOperandIndex)
        return Host::Tools::frameConstantsCheck(argv[kOperandIndex]);
    if (std::strcmp(argv[kOptionIndex], "--check-lights") == 0) return checkLights(library);
    if (std::strcmp(argv[kOptionIndex], "--check-materials") == 0) return checkMaterials(library);

    if (std::strcmp(argv[kOptionIndex], "--check-particle-follow") == 0) return Host::Tools::particleFollowCheck();
    if (std::strcmp(argv[kOptionIndex], "--check-particle-spawn") == 0) return Host::Tools::particleSpawnCheck();
    if (std::strcmp(argv[kOptionIndex], "--check-str-timed") == 0) return Host::Tools::strTimedCheck();
    if (std::strcmp(argv[kOptionIndex], "--check-vfx") == 0) return checkVfx(library);
    if (std::strcmp(argv[kOptionIndex], "--census-particles") == 0) return Host::Tools::particleCensus(library);
    if (std::strcmp(argv[kOptionIndex], "--check-worlds") == 0) return checkWorlds(library);
    if (std::strcmp(argv[kOptionIndex], "--check-texts") == 0) return checkTexts(library);
    if (std::strcmp(argv[kOptionIndex], "--check-text-markup") == 0) return checkTextMarkup(library);
    if (std::strcmp(argv[kOptionIndex], "--check-text-lines") == 0) return checkTextLines(library);
    if (std::strcmp(argv[kOptionIndex], "--reflx") == 0 && argc >= kReflxMinimumArgumentCount)
        return printReflection(library, argc - kOperandIndex, argv + kOperandIndex);
    if (std::strcmp(argv[kOptionIndex], "--skin") == 0 && argc == kSkinArgumentCount) {
        try {
            return checkSkin(library, argv[kOperandIndex], argv[kSecondOperandIndex]);
        } catch (const Gear::LoadError& error) {
            std::printf("error: %s\n", error.what());
            return 1;
        }
    }

    if (std::strcmp(argv[kOptionIndex], "--dyn") == 0) {
        for (int i = kOperandIndex; i < argc; i++) {
            char* end = nullptr;
            u32 key = u32(std::strtoul(argv[i], &end, kHexBase));
            if (*end != 0) key = library.keyByName(argv[i]);

            auto bytes = key ? library.read(key) : std::nullopt;
            if (!bytes) {
                std::printf("%s: not found\n", argv[i]);
                continue;
            }

            const LyN::Dynamics::Dyn dyn = LyN::Dynamics::Dyn::load(LyN::Resource::Resource(std::move(*bytes)));
            std::printf("%08X %s: rec %u, wall cos %.4f, max step %.2f, control z %d\n", key,
                        library.nameOf(key).c_str(), dyn.maxRec(), dyn.wallCosAngle(), dyn.maxStep(),
                        int(dyn.controlZSpeedAfterWallCollision()));
            for (size_t zdmIndex = 0; zdmIndex < dyn.zdmCount(); zdmIndex++) {
                const LyN::Dynamics::Zdm& shape = dyn.zdm(zdmIndex);
                std::printf("  zdm %zu: type %u flags %u centre (%.2f, %.2f, %.2f) radius %.2f\n", zdmIndex,
                            unsigned(shape.type), unsigned(shape.flags), shape.center.x, shape.center.y, shape.center.z,
                            shape.radius);
            }
        }

        return 0;
    }

    for (int i = kOptionIndex; i < argc; i++) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(argv[i], &end, kHexBase));
        if (*end != 0) key = library.keyByName(argv[i]);  // a file name instead of a key
        try {
            auto data = library.read(key);
            if (!data) {
                std::printf("%08X  (not found)\n", key);
                continue;
            }

            u64 hash = kFnvOffsetBasis;
            for (u8 byte : *data) hash = (hash ^ byte) * kFnvPrime;
            std::printf("%08X  %-48s %9zu  fnv=%016llx\n", key, library.nameOf(key).c_str(), data->size(),
                        (unsigned long long)hash);

            const std::string name = library.nameOf(key);
            if (name.size() > kExtensionLength &&
                strcasecmp(name.c_str() + name.size() - kExtensionLength, ".mta") == 0) {
                LyN::K3D::Material material = LyN::K3D::parseMaterial(LyN::Resource::Resource(std::move(*data)));
                for (const LyN::K3D::MaterialLayer& layer : material.layers) {
                    std::printf("  layer %-14s v%-2u %s%s, group %u, header flags %08X, class flags %08X",
                                layer.className.c_str(), layer.classVersion,
                                layer.classDecoded ? "decoded" : "not decoded", layer.inactive ? ", inactive" : "",
                                layer.groupId, layer.headerFlags, layer.classFlags);
                    if (layer.subMaterialKey) std::printf(", sub-material %08X", layer.subMaterialKey);

                    if (layer.className == "BasicRabbids") {
                        std::printf(" textures");
                        for (u32 textureKey : layer.textureSlots) std::printf(" %08X", textureKey);
                    }

                    if (layer.className == "SplashRabbids") {
                        const auto& splash = layer.splash;
                        std::printf(", blend %u, textures", splash.blendMode);
                        for (u32 textureKey : layer.textureSlots) std::printf(" %08X", textureKey);
                        std::printf(", curves %08X/%.2f %08X/%.2f, selfIllum %.2f, period %.2f", splash.curves[0].key,
                                    splash.curves[0].value, splash.curves[1].key, splash.curves[1].value,
                                    splash.selfIllum, splash.period);
                    }

                    if (layer.className == "SkyMat") {
                        const auto& sky = layer.sky;
                        std::printf(": up %.2f %.2f %.2f, down %.2f %.2f %.2f, slope %.2f..%.2f, "
                                    "layer 0 %08X colour %.2f %.2f %.2f %.2f",
                                    sky.colorUp[0], sky.colorUp[1], sky.colorUp[2], sky.colorDown[0], sky.colorDown[1],
                                    sky.colorDown[2], sky.slope[0], sky.slope[1], sky.textures[0],
                                    sky.layers[0].color[0], sky.layers[0].color[1], sky.layers[0].color[2],
                                    sky.layers[0].color[3]);
                    }

                    if (layer.className == "LDRBloom") {
                        const auto& bloom = layer.ldrBloom;
                        std::printf(": texture %08X (used %u), colour %.3f %.3f %.3f %.3f x %.3f",
                                    layer.textureSlots[0], bloom.useTexture, bloom.color[0], bloom.color[1],
                                    bloom.color[2], bloom.color[3], bloom.intensity);
                    }

                    if (layer.className == "PostProcessMask")
                        std::printf(": texture %08X, modes %u %u %u", layer.textureSlots[0],
                                    layer.postProcessMask.mode178, layer.postProcessMask.mode174,
                                    layer.postProcessMask.mode17C);
                    if (layer.className == "SimpleSprite")
                        std::printf(": textures %08X %08X, colour %.3f %.3f %.3f %.3f x %.3f, blend state %u",
                                    layer.textureSlots[0], layer.textureSlots[1], layer.slotParams[0].color[0],
                                    layer.slotParams[0].color[1], layer.slotParams[0].color[2],
                                    layer.slotParams[0].color[3], layer.slotParams[0].intensity,
                                    layer.simpleSprite.blendState);
                    if (layer.className == "CastShadowOnly")
                        std::printf(": texture %08X (enabled %u), values %.3f %.3f %.3f %.3f %.3f, flags %08X",
                                    layer.textureSlots[0], layer.slotParams[0].enabled, layer.castShadowOnly.values[0],
                                    layer.castShadowOnly.values[1], layer.castShadowOnly.values[2],
                                    layer.castShadowOnly.values[3], layer.castShadowOnly.values[4],
                                    layer.castShadowOnly.flags);
                    std::printf("\n");
                }

                if (!material.unregisteredClass.empty())
                    std::printf("  layer '%s': not a class the exe registers, the load stops here\n",
                                material.unregisteredClass.c_str());
                continue;
            }

            if (name.size() > kExtensionLength &&
                strcasecmp(name.c_str() + name.size() - kExtensionLength, ".mat") == 0) {
                for (u32 entry : LyN::K3D::parseMaterialList(LyN::Resource::Resource(std::move(*data))))
                    std::printf("  entry %08X  %s\n", entry, entry ? library.nameOf(entry).c_str() : "(empty)");
                continue;
            }

            if (name.size() > kExtensionLength &&
                strcasecmp(name.c_str() + name.size() - kExtensionLength, ".lig") == 0) {
                LyN::K3D::Light light = LyN::K3D::parseLight(LyN::Resource::Resource(std::move(*data)));
                auto colour = light.rgb();
                std::printf("  light type %u flags %08X rgb %.2f %.2f %.2f x%.2f near %.2f far %.2f cone %.3f-%.3f rad "
                            "nAtt %.2f shadow %.2f %.2f textures %08X %08X\n",
                            unsigned(light.type), light.flags, colour.x, colour.y, colour.z, light.multiplier,
                            light.nearRadius, light.farRadius, light.littleAlpha, light.bigAlpha, light.normalAttFactor,
                            light.shadowParams[0], light.shadowParams[1], light.textures[0], light.textures[1]);
            }
        } catch (const Gear::LoadError& error) {
            std::printf("%08X  error: %s\n", key, error.what());
        }
    }

    return 0;
}
