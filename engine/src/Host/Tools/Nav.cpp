// zd_nav <Data dir> [--wog <level state>] [world key hex...] [options]
// Checks the navigation without a window: the level state's .nav world modifiers registered with
// Pilot as the game's world load does (NavigationModifier/NavModifier.h), then paths asked of navigation::Interface
// as the gamecode asks them (Abi/Navigation.h: one path object, compute with the request the
// zombies' path behaviour builds). docs/formats/nav.md.
//
//   --path x,y,z:x,y,z      a path from the first point to the second (repeatable: the same path
//                           object computes each in turn, so each request carries the last path's
//                           triangles as hints, as the gamecode's recomputes do)
//   --layer L               the request's layer (default 0, "ZombieBasic")
//   --radius R              the request's radius (default 0.5, the path behaviour's)
//   --link-types HEX        the request's link types (default FFFFFFFF, every type; 0 keeps the paths off
//                           the navlinks)
//   --no-partial            the request's partial flag off (the behaviour's first try; default on,
//                           its retry's)
//   --project x,y,z         a position put on the navmesh (the path object's +0x30)
//   --meshes                every registered mesh with its triangles' and vertices' counts
//   --nmob-delay-check      NMOB delayed-frame thresholds and reset
//   --edge-golden-check F   the segment links' geometry against the exe's own numbers (tools/pilot_edge_golden.py)
//   --check                 every .nav and .nmo in the archives read (the totals tools/zombi/nav.py
//                           prints)
//   --links                 every navlink: its client id, kind and type, and for a segment link
//                           (kind 1) each sub-link's two sides (points and triangles)
//   --tris                  with --path, the corridor's triangles' vertices
//   --sweep N               N paths between triangle centres of the layer's first mesh (triangle i
//                           to triangle i·7919 mod count), a line each: the code, the corridor's
//                           and the points' counts, the length, the nodes
//
// Every line this tool prints is parsed by the check scripts under tools/ (tools/zombi/nav.py among them), so none
// of them may change. The file also holds the tool's own helpers (findByName, parseVec3, check, printPoint); the
// other checks (--nmob-delay-check, --edge-golden-check) are in NavChecks.cpp.
//
// Was: nav.cpp.

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Gear/Logging/Fatal.h"
#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "NavigationModifier/NavModifier.h"
#include "Navigation/Implementation.h"
#include "Navigation/Path.h"
#include "Pilot/NavMeshManager.h"
#include "World/WorldGroup.h"
#include "Tools/NavChecks.h"

namespace {

// ".nav" and ".nmo" are four characters long.
constexpr size_t kExtensionLength = 4;

// The base of the hexadecimal numbers on the command line (world keys, --link-types).
constexpr int kHexBase = 16;

// A navigation triangle id is (mesh index << 16) | triangle index (Pilot/NavLinks.h, kNoTriangle).
constexpr u32 kTriangleMeshShift = 16;
constexpr u32 kTriangleIndexMask = 0xFFFF;

// A navlink of kind 1 is a segment link (four points); kind 0 is a point link (two points). Its flags bit 0
// means one-way: side 0 to side 1 only (Pilot/NavLinks.h).
constexpr u32 kLinkKindSegment = 1;
constexpr u32 kLinkFlagOneWay = 1;

// The defaults of a path request: the radius the zombies' path behaviour asks with, every navlink type
// (Abi/Navigation.h +0x44) and every area (+0x3C).
constexpr f32 kDefaultRadius = 0.5f;
constexpr u32 kAllLinkTypes = 0xFFFFFFFFu;
constexpr u8 kAllAreas = 0xFF;

// A projection request's surface: -1, as the callers of the gamecode set it (Abi/Navigation.h +0x18).
constexpr i32 kAnySurface = -1;

// --sweep's destination triangle of triangle i is i * 7919 modulo the mesh's triangle count (7919 is prime).
constexpr u64 kSweepStride = 7919;

u32 findByName(const LyN::BigFile::Library& library, std::string name, const std::string& extension) {
    auto lower = [](std::string text) {
        for (char& character : text) character = char(std::tolower(u8(character)));
        return text;
    };

    name = lower(name);
    for (const auto& archive : library.archives())
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            const std::string entryName = lower(entry.name);
            if (entryName == name || entryName == name + extension) return entry.key;
        }

    return 0;
}

bool parseVec3(const std::string& text, Gear::Vec3* vector) {
    return std::sscanf(text.c_str(), "%f,%f,%f", &vector->x, &vector->y, &vector->z) == 3;
}

// --check: every .nav and .nmo of the archives read (each key once), with the totals of tools/zombi/nav.py.
int check(const LyN::BigFile::Library& library) {
    size_t files = 0;
    size_t failed = 0;
    size_t meshes = 0;
    size_t vertices = 0;
    size_t triangles = 0;
    size_t links = 0;
    size_t master = 0;
    size_t nmobs = 0;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            const bool isNav = entry.name.size() > kExtensionLength &&
                               entry.name.compare(entry.name.size() - kExtensionLength, kExtensionLength, ".nav") == 0;
            const bool isNmo = entry.name.size() > kExtensionLength &&
                               entry.name.compare(entry.name.size() - kExtensionLength, kExtensionLength, ".nmo") == 0;

            if (!isNav && !isNmo) continue;
            if (library.find(entry.key)->entry != &entry) continue;  // each key once
            try {
                auto bytes = library.read(entry.key);
                const LyN::Resource::Resource resource(std::move(*bytes));
                if (isNmo) {
                    const LyN::NavigationModifier::Nmob nmob = LyN::NavigationModifier::parseNmob(resource);
                    std::printf("nmo %08X %s: actor %u, delays %g %g %g, layers %#x\n", entry.key, entry.name.c_str(),
                                nmob.id, nmob.minimumDelayToCheck, nmob.maxAllowedError, nmob.minimumDelayToApply,
                                nmob.affectedLayerMask);
                    nmobs++;

                    continue;
                }

                // each file into its own manager, as nav.py reads them one by one
                LyN::Navigation::Implementation navigation;
                LyN::Navigation::EditorImplementation editor(navigation);
                const LyN::NavigationModifier::NavFile navFile = LyN::NavigationModifier::parse(resource);
                std::vector<u64> ids;

                if (navFile.available) {
                    LyN::Resource::Reader reader(resource.data());
                    reader.skip(navFile.blobOffset);
                    editor.loadBlob(reader, &ids);
                    if (reader.remaining() != 0)
                        throw Gear::LoadError(Gear::format("%zu bytes left", reader.remaining()));
                }

                files++;
                links += navFile.navlinks.size();
                master += navFile.master != 0;
                for (const LyN::Pilot::NavMesh* mesh : navigation.meshes().meshes()) {
                    meshes++;
                    vertices += mesh->vertexCount();
                    triangles += mesh->triangleCount();
                }
            } catch (const std::exception& exception) {
                failed++;
                std::printf("%08X %s: %s\n", entry.key, entry.name.c_str(), exception.what());
            }
        }
    }

    std::printf("%zu .nav read (%zu failed): %zu meshes, %zu vertices, %zu triangles, %zu LyN navlinks, %zu master; "
                "%zu .nmo\n",
                files, failed, meshes, vertices, triangles, links, master, nmobs);
    return failed ? 1 : 0;
}

void printPoint(const LyN::Pilot::Vec4& point) { std::printf("(%.4f, %.4f, %.4f)", point.x, point.y, point.z); }

}  // namespace

// main is one function on purpose: the steps after the option loop (--meshes, --links, the --path requests, --sweep,
// --project) were tried as functions of their own, and the compiler then allocated registers and the stack frame of
// main differently (2774 differing lines), which the assembly comparison cannot prove harmless. The steps are
// marked by blank lines and comments below.
int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < 2) {
        std::fprintf(
            stderr,
            "usage: zd_nav <Data dir> [--wog <state>] [world keys] [--path x,y,z:x,y,z]... [--layer L] "
            "[--radius R] [--no-partial] [--project x,y,z]... [--meshes] [--check] [--tris] [--nmob-delay-check]\n");

        return 2;
    }

    if (argc == 3 && std::string(argv[2]) == "--nmob-delay-check") return Host::Tools::nmobCheck();
    if (argc == 4 && std::string(argv[2]) == "--edge-golden-check") return Host::Tools::edgeGoldenCheck(argv[3]);
    const std::string dataDir = argv[1];
    std::string wog;
    std::vector<u32> worlds;
    std::vector<std::pair<Gear::Vec3, Gear::Vec3>> paths;
    std::vector<Gear::Vec3> projections;
    int layer = 0;
    f32 radius = kDefaultRadius;
    bool partial = true;
    bool listMeshes = false;
    bool doCheck = false;
    bool listTriangles = false;
    bool listLinks = false;
    int sweep = 0;
    u32 linkTypes = kAllLinkTypes;

    for (int i = 2; i < argc; i++) {
        const std::string argument = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs a value\n", argument.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (argument == "--wog") {
            wog = value();
        } else if (argument == "--path") {
            const std::string pathText = value();
            const size_t colon = pathText.find(':');
            Gear::Vec3 from, to;

            if (colon == std::string::npos || !parseVec3(pathText.substr(0, colon), &from) ||
                !parseVec3(pathText.substr(colon + 1), &to)) {
                std::fprintf(stderr, "--path x,y,z:x,y,z\n");
                return 2;
            }

            paths.push_back({from, to});
        } else if (argument == "--project") {
            Gear::Vec3 position;
            if (!parseVec3(value(), &position)) return 2;

            projections.push_back(position);
        } else if (argument == "--layer") {
            layer = std::atoi(value().c_str());
        } else if (argument == "--radius") {
            radius = std::strtof(value().c_str(), nullptr);
        } else if (argument == "--no-partial") {
            partial = false;
        } else if (argument == "--meshes") {
            listMeshes = true;
        } else if (argument == "--check") {
            doCheck = true;
        } else if (argument == "--link-types") {
            linkTypes = u32(std::strtoul(value().c_str(), nullptr, kHexBase));
        } else if (argument == "--links") {
            listLinks = true;
        } else if (argument == "--tris") {
            listTriangles = true;
        } else if (argument == "--sweep") {
            sweep = std::atoi(value().c_str());
        } else {
            worlds.push_back(u32(std::strtoul(argument.c_str(), nullptr, kHexBase)));
        }
    }

    LyN::BigFile::Library library(dataDir);
    if (doCheck) return check(library);
    if (!wog.empty()) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(wog.c_str(), &end, kHexBase));
        if (!(end && *end == 0 && library.find(key))) key = findByName(library, wog, ".wog");
        if (!key) {
            std::fprintf(stderr, "no world group %s\n", wog.c_str());
            return 1;
        }

        const std::vector<u32> groupWorlds = LyN::World::worldsToLoad(library, key);
        worlds.insert(worlds.end(), groupWorlds.begin(), groupWorlds.end());
    }

    LyN::Navigation::Implementation navigation;
    LyN::Navigation::EditorImplementation editor(navigation);
    std::vector<std::unique_ptr<LyN::NavigationModifier::Modifier>> modifiers;

    // Register every world's navigation modifiers, as the game's world load does.
    for (u32 world : worlds) {
        auto worldModifiers = LyN::NavigationModifier::Modifier::loadWorld(library, world, editor);
        for (auto& modifier : worldModifiers) {
            size_t alive = 0;
            for (u64 id : modifier->meshIds()) alive += navigation.meshes().mesh(id) != nullptr;
            std::printf("nav %08X %s (world %s): master %u, %zu meshes (%zu registered), %zu navlinks\n",
                        modifier->key(), library.nameOf(modifier->key()).c_str(), library.nameOf(world).c_str(),
                        modifier->file().master, modifier->meshIds().size(), alive, modifier->file().navlinks.size());
            modifiers.push_back(std::move(modifier));
        }
    }

    const auto registered = navigation.meshes().meshes();
    std::printf("%zu worlds, %zu .nav, %zu meshes registered, %zu navlinks\n", worlds.size(), modifiers.size(),
                registered.size(), navigation.links().count());

    // --meshes: every registered mesh with its counts and bounding box.
    if (listMeshes) {
        for (const LyN::Pilot::NavMesh* mesh : registered) {
            std::printf("  mesh %016llX index %u layer %u: %u vertices, %u triangles, actor %d, box ",
                        (unsigned long long)mesh->id(), mesh->index(), mesh->layer(), mesh->vertexCount(),
                        mesh->triangleCount(), mesh->actorId());
            printPoint(mesh->boundsMin());
            std::printf(" .. ");
            printPoint(mesh->boundsMax());
            std::printf("\n");
        }
    }

    // --links: every navlink with its sides' triangles and points.
    if (listLinks) {
        for (const auto& [id, link] : navigation.links().all()) {
            std::printf("link %016llX client %016llX layer %u kind %u type %u state %#x%s\n", (unsigned long long)id,
                        (unsigned long long)link->clientId, link->layer, link->kind, link->typeLo, link->state,
                        (link->flags & kLinkFlagOneWay) ? " one-way" : "");
            for (int side = 0; side < 2; side++) {
                std::printf("  side %d tri %04X:%u ", side, link->side[side].tri >> kTriangleMeshShift,
                            link->side[side].tri & kTriangleIndexMask);
                printPoint(link->side[side].p0);
                if (link->kind == kLinkKindSegment) {
                    std::printf(" .. ");
                    printPoint(link->side[side].p1);
                }

                std::printf("\n");
            }
        }
    }

    // --path: the one path object computes each requested path in turn.
    navigation::Path* path = navigation.pathNew();
    auto* pathImplementation = static_cast<LyN::Navigation::PathImplementation*>(path);
    for (const auto& [from, to] : paths) {
        navigation::PathRequest request;
        request.start = from;
        request.dest = to;
        request.radius = radius;
        request.layer = u8(layer);
        request.partial = partial ? 1 : 0;
        request.areaMask = kAllAreas;
        request.linkTypeLow = linkTypes;
        const i32 code = path->compute(&request);
        const LyN::Pilot::PathResult& result = pathImplementation->result();
        std::printf("path (%.4f, %.4f, %.4f) -> (%.4f, %.4f, %.4f) layer %d radius %g%s: code %d, %s, length %.5f, "
                    "%u nodes\n",
                    from.x, from.y, from.z, to.x, to.y, to.z, layer, radius, partial ? " partial" : "", code,
                    path->hasPath() ? "path" : "no path", path->lengthGet(),
                    navigation.pathfinder().astar().nodes().inUse());
        if (result.startTri != LyN::Pilot::kNoTriangle) {
            std::printf("  start %04X:%u at ", result.startTri >> kTriangleMeshShift,
                        result.startTri & kTriangleIndexMask);
            printPoint(result.startPos);
            std::printf("\n");
        }

        if (result.endTri != LyN::Pilot::kNoTriangle) {
            std::printf("  end   %04X:%u at ", result.endTri >> kTriangleMeshShift, result.endTri & kTriangleIndexMask);
            printPoint(result.endPos);
            std::printf("\n");
        }

        std::printf("  corridor %zu:", result.corridor.size());
        for (const LyN::Pilot::CorridorEntry& entry : result.corridor)
            std::printf(" %u", entry.tri & kTriangleIndexMask);
        std::printf("\n");
        if (listTriangles) {
            for (const LyN::Pilot::CorridorEntry& entry : result.corridor) {
                const LyN::Pilot::NavMesh* mesh = navigation.meshes().meshOf(entry.tri);
                const LyN::Pilot::Triangle* triangle = mesh ? mesh->triangle(u16(entry.tri)) : nullptr;
                if (!triangle) continue;
                std::printf("    %u:", entry.tri & kTriangleIndexMask);
                for (u32 vertex : triangle->v) {
                    std::printf(" ");
                    printPoint(mesh->vertex(vertex));
                }

                std::printf("\n");
            }
        }

        navigation::PathPoint point;
        for (bool ok = path->pointFirst(&point); ok; ok = path->pointNext(&point)) {
            const LyN::Pilot::PathPoint& pilotPoint = pathImplementation->points()[point.index];
            std::printf("  point %u: (%.5f, %.5f, %.5f) tri %u%s\n", point.index, point.pos.x, point.pos.y, point.pos.z,
                        pilotPoint.tri & kTriangleIndexMask, point.isLink ? " link" : "");
        }
    }

    // --sweep N: paths between triangle centres of the layer's first mesh.
    if (sweep > 0) {
        const LyN::Pilot::NavMesh* sweepMesh = nullptr;
        for (const LyN::Pilot::NavMesh* mesh : registered)
            if (mesh->layer() == layer) {
                sweepMesh = mesh;
                break;
            }
        u32 found = 0;
        u32 partials = 0;
        u32 none = 0;
        u32 maxNodes = 0;
        f64 total = 0;

        for (int i = 0; sweepMesh && i < sweep; i++) {
            const u32 fromTriangle = u32(i) % sweepMesh->triangleCount();
            const u32 toTriangle = u32((u64(i) * kSweepStride) % sweepMesh->triangleCount());
            navigation::PathRequest request;

            request.start = sweepMesh->triangle(u16(fromTriangle))->centre.xyz();
            request.dest = sweepMesh->triangle(u16(toTriangle))->centre.xyz();
            request.radius = radius;
            request.layer = u8(layer);
            request.partial = partial ? 1 : 0;
            const i32 code = path->compute(&request);
            const u32 nodes = navigation.pathfinder().astar().nodes().inUse();
            maxNodes = std::max(maxNodes, nodes);
            if (code == 0) {
                found++;
                total += path->lengthGet();
            } else if (path->hasPath()) {
                partials++;
            } else {
                none++;
            }

            std::printf("sweep %d: %u -> %u code %d corridor %zu points %u length %.5f nodes %u\n", i, fromTriangle,
                        toTriangle, code, pathImplementation->result().corridor.size(), path->pointCountGet(),
                        path->lengthGet(), nodes);
        }

        std::printf("sweep: %u complete (%.3f m), %u partial, %u none; at most %u nodes\n", found, total, partials,
                    none, maxNodes);
    }

    // --project: each position put on the navmesh.
    for (const Gear::Vec3& position : projections) {
        navigation::ProjectionRequest request;
        request.pos = position;
        request.layer = u8(layer);
        request.surface = kAnySurface;
        Gear::Vec3 projected;
        if (path->project(&request, &projected))
            std::printf("project (%.4f, %.4f, %.4f): (%.5f, %.5f, %.5f)\n", position.x, position.y, position.z,
                        projected.x, projected.y, projected.z);
        else
            std::printf("project (%.4f, %.4f, %.4f): none\n", position.x, position.y, position.z);
    }

    path->release();
    return 0;
}
