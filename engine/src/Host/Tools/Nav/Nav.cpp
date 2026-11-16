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

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "Gear/Logging/Fatal.h"
#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "NavigationModifier/NavModifier.h"
#include "NavigationModifier/Nmob/nmob.h"
#include "Navigation/EditorImplementation.h"
#include "Navigation/Implementation.h"
#include "Navigation/Path.h"
#include "Pilot/NavMeshManager.h"
#include "World/WorldGroup.h"
#include "Tools/Nav/nav_edge_check.h"
#include "Tools/Nav/nav_nmob_check.h"

namespace {

u32 findByName(const LyN::BigFile::Library& lib, std::string name, const std::string& ext) {
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(u8(c)));
        return s;
    };

    name = lower(name);
    for (const auto& a : lib.archives())
        for (const LyN::BigFile::Entry& e : a->entries()) {
            const std::string n = lower(e.name);
            if (n == name || n == name + ext) return e.key;
        }

    return 0;
}

bool parseVec3(const std::string& s, Gear::Vec3* v) {
    return std::sscanf(s.c_str(), "%f,%f,%f", &v->x, &v->y, &v->z) == 3;
}

int check(const LyN::BigFile::Library& lib) {
    size_t files = 0, failed = 0, meshes = 0, verts = 0, tris = 0, links = 0, master = 0, nmobs = 0;
    for (const auto& a : lib.archives()) {
        for (const LyN::BigFile::Entry& e : a->entries()) {
            const bool isNav = e.name.size() > 4 && e.name.compare(e.name.size() - 4, 4, ".nav") == 0;
            const bool isNmo = e.name.size() > 4 && e.name.compare(e.name.size() - 4, 4, ".nmo") == 0;
            if (!isNav && !isNmo) continue;
            if (lib.find(e.key)->entry != &e) continue;  // each key once
            try {
                auto bytes = lib.read(e.key);
                const LyN::Resource::Resource r(std::move(*bytes));
                if (isNmo) {
                    const LyN::NavigationModifier::Nmob n = LyN::NavigationModifier::parseNmob(r);
                    std::printf("nmo %08X %s: actor %u, delays %g %g %g, layers %#x\n", e.key, e.name.c_str(), n.id,
                                n.minimumDelayToCheck, n.maxAllowedError, n.minimumDelayToApply, n.affectedLayerMask);
                    nmobs++;

                    continue;
                }

                // each file into its own manager, as nav.py reads them one by one
                LyN::Navigation::Implementation nav;
                LyN::Navigation::EditorImplementation editor(nav);
                const LyN::NavigationModifier::NavFile f = LyN::NavigationModifier::parse(r);
                std::vector<u64> ids;

                if (f.available) {
                    LyN::Resource::Reader rd(r.data());
                    rd.skip(f.blobOffset);
                    editor.loadBlob(rd, &ids);
                    if (rd.remaining() != 0) throw Gear::LoadError(Gear::format("%zu bytes left", rd.remaining()));
                }

                files++;
                links += f.navlinks.size();
                master += f.master != 0;
                for (const LyN::Pilot::NavMesh* m : nav.meshes().meshes()) {
                    meshes++;
                    verts += m->vertexCount();
                    tris += m->triangleCount();
                }
            } catch (const std::exception& ex) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), ex.what());
            }
        }
    }

    std::printf("%zu .nav read (%zu failed): %zu meshes, %zu vertices, %zu triangles, %zu LyN navlinks, %zu master; "
                "%zu .nmo\n",
                files, failed, meshes, verts, tris, links, master, nmobs);
    return failed ? 1 : 0;
}

void printPoint(const LyN::Pilot::Vec4& p) { std::printf("(%.4f, %.4f, %.4f)", p.x, p.y, p.z); }

}  // namespace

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
    f32 radius = 0.5f;
    bool partial = true, listMeshes = false, doCheck = false, tris = false, listLinks = false;
    int sweep = 0;
    u32 linkTypes = 0xFFFFFFFFu;

    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs a value\n", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--wog") {
            wog = value();
        } else if (a == "--path") {
            const std::string v = value();
            const size_t colon = v.find(':');
            Gear::Vec3 from, to;

            if (colon == std::string::npos || !parseVec3(v.substr(0, colon), &from) ||
                !parseVec3(v.substr(colon + 1), &to)) {
                std::fprintf(stderr, "--path x,y,z:x,y,z\n");
                return 2;
            }

            paths.push_back({from, to});
        } else if (a == "--project") {
            Gear::Vec3 p;
            if (!parseVec3(value(), &p)) return 2;

            projections.push_back(p);
        } else if (a == "--layer") {
            layer = std::atoi(value().c_str());
        } else if (a == "--radius") {
            radius = std::strtof(value().c_str(), nullptr);
        } else if (a == "--no-partial") {
            partial = false;
        } else if (a == "--meshes") {
            listMeshes = true;
        } else if (a == "--check") {
            doCheck = true;
        } else if (a == "--link-types") {
            linkTypes = u32(std::strtoul(value().c_str(), nullptr, 16));
        } else if (a == "--links") {
            listLinks = true;
        } else if (a == "--tris") {
            tris = true;
        } else if (a == "--sweep") {
            sweep = std::atoi(value().c_str());
        } else {
            worlds.push_back(u32(std::strtoul(a.c_str(), nullptr, 16)));
        }
    }

    LyN::BigFile::Library lib(dataDir);
    if (doCheck) return check(lib);
    if (!wog.empty()) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(wog.c_str(), &end, 16));
        if (!(end && *end == 0 && lib.find(key))) key = findByName(lib, wog, ".wog");
        if (!key) {
            std::fprintf(stderr, "no world group %s\n", wog.c_str());
            return 1;
        }

        const std::vector<u32> w = LyN::World::worldsToLoad(lib, key);
        worlds.insert(worlds.end(), w.begin(), w.end());
    }

    LyN::Navigation::Implementation navigation;
    LyN::Navigation::EditorImplementation editor(navigation);
    std::vector<std::unique_ptr<LyN::NavigationModifier::Modifier>> modifiers;

    for (u32 w : worlds) {
        auto mods = LyN::NavigationModifier::Modifier::loadWorld(lib, w, editor);
        for (auto& m : mods) {
            size_t alive = 0;
            for (u64 id : m->meshIds()) alive += navigation.meshes().mesh(id) != nullptr;
            std::printf("nav %08X %s (world %s): master %u, %zu meshes (%zu registered), %zu navlinks\n", m->key(),
                        lib.nameOf(m->key()).c_str(), lib.nameOf(w).c_str(), m->file().master, m->meshIds().size(),
                        alive, m->file().navlinks.size());
            modifiers.push_back(std::move(m));
        }
    }

    const auto registered = navigation.meshes().meshes();
    std::printf("%zu worlds, %zu .nav, %zu meshes registered, %zu navlinks\n", worlds.size(), modifiers.size(),
                registered.size(), navigation.links().count());
    if (listMeshes) {
        for (const LyN::Pilot::NavMesh* m : registered) {
            std::printf("  mesh %016llX index %u layer %u: %u vertices, %u triangles, actor %d, box ",
                        (unsigned long long)m->id(), m->index(), m->layer(), m->vertexCount(), m->triangleCount(),
                        m->actorId());
            printPoint(m->boundsMin());
            std::printf(" .. ");
            printPoint(m->boundsMax());
            std::printf("\n");
        }
    }

    if (listLinks) {
        for (const auto& [id, link] : navigation.links().all()) {
            std::printf("link %016llX client %016llX layer %u kind %u type %u state %#x%s\n", (unsigned long long)id,
                        (unsigned long long)link->clientId, link->layer, link->kind, link->typeLo, link->state,
                        (link->flags & 1) ? " one-way" : "");
            for (int s = 0; s < 2; s++) {
                std::printf("  side %d tri %04X:%u ", s, link->side[s].tri >> 16, link->side[s].tri & 0xFFFF);
                printPoint(link->side[s].p0);
                if (link->kind == 1) {
                    std::printf(" .. ");
                    printPoint(link->side[s].p1);
                }

                std::printf("\n");
            }
        }
    }

    navigation::Path* path = navigation.pathNew();
    auto* impl = static_cast<LyN::Navigation::PathImplementation*>(path);
    for (const auto& [from, to] : paths) {
        navigation::PathRequest req;
        req.start = from;
        req.dest = to;
        req.radius = radius;
        req.layer = u8(layer);
        req.partial = partial ? 1 : 0;
        req.areaMask = 0xFF;
        req.linkTypeLow = linkTypes;
        const i32 code = path->compute(&req);
        const LyN::Pilot::PathResult& r = impl->result();
        std::printf("path (%.4f, %.4f, %.4f) -> (%.4f, %.4f, %.4f) layer %d radius %g%s: code %d, %s, length %.5f, "
                    "%u nodes\n",
                    from.x, from.y, from.z, to.x, to.y, to.z, layer, radius, partial ? " partial" : "", code,
                    path->hasPath() ? "path" : "no path", path->lengthGet(),
                    navigation.pathfinder().astar().nodes().inUse());
        if (r.startTri != LyN::Pilot::kNoTriangle) {
            std::printf("  start %04X:%u at ", r.startTri >> 16, r.startTri & 0xFFFF);
            printPoint(r.startPos);
            std::printf("\n");
        }

        if (r.endTri != LyN::Pilot::kNoTriangle) {
            std::printf("  end   %04X:%u at ", r.endTri >> 16, r.endTri & 0xFFFF);
            printPoint(r.endPos);
            std::printf("\n");
        }

        std::printf("  corridor %zu:", r.corridor.size());
        for (const LyN::Pilot::CorridorEntry& e : r.corridor) std::printf(" %u", e.tri & 0xFFFF);
        std::printf("\n");
        if (tris) {
            for (const LyN::Pilot::CorridorEntry& e : r.corridor) {
                const LyN::Pilot::NavMesh* m = navigation.meshes().meshOf(e.tri);
                const LyN::Pilot::Triangle* t = m ? m->triangle(u16(e.tri)) : nullptr;
                if (!t) continue;
                std::printf("    %u:", e.tri & 0xFFFF);
                for (u32 v : t->v) {
                    std::printf(" ");
                    printPoint(m->vertex(v));
                }

                std::printf("\n");
            }
        }

        navigation::PathPoint pt;
        for (bool ok = path->pointFirst(&pt); ok; ok = path->pointNext(&pt)) {
            const LyN::Pilot::PathPoint& pp = impl->points()[pt.index];
            std::printf("  point %u: (%.5f, %.5f, %.5f) tri %u%s\n", pt.index, pt.pos.x, pt.pos.y, pt.pos.z,
                        pp.tri & 0xFFFF, pt.isLink ? " link" : "");
        }
    }

    if (sweep > 0) {
        const LyN::Pilot::NavMesh* mesh = nullptr;
        for (const LyN::Pilot::NavMesh* m : registered)
            if (m->layer() == layer) {
                mesh = m;
                break;
            }
        u32 found = 0, partials = 0, none = 0, maxNodes = 0;
        f64 total = 0;
        for (int i = 0; mesh && i < sweep; i++) {
            const u32 a = u32(i) % mesh->triangleCount();
            const u32 b = u32((u64(i) * 7919) % mesh->triangleCount());
            navigation::PathRequest req;

            req.start = mesh->triangle(u16(a))->centre.xyz();
            req.dest = mesh->triangle(u16(b))->centre.xyz();
            req.radius = radius;
            req.layer = u8(layer);
            req.partial = partial ? 1 : 0;
            const i32 code = path->compute(&req);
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

            std::printf("sweep %d: %u -> %u code %d corridor %zu points %u length %.5f nodes %u\n", i, a, b, code,
                        impl->result().corridor.size(), path->pointCountGet(), path->lengthGet(), nodes);
        }

        std::printf("sweep: %u complete (%.3f m), %u partial, %u none; at most %u nodes\n", found, total, partials,
                    none, maxNodes);
    }

    for (const Gear::Vec3& p : projections) {
        navigation::ProjectionRequest req;
        req.pos = p;
        req.layer = u8(layer);
        req.surface = -1;
        Gear::Vec3 out;
        if (path->project(&req, &out))
            std::printf("project (%.4f, %.4f, %.4f): (%.5f, %.5f, %.5f)\n", p.x, p.y, p.z, out.x, out.y, out.z);
        else
            std::printf("project (%.4f, %.4f, %.4f): none\n", p.x, p.y, p.z);
    }

    path->release();
    return 0;
}
