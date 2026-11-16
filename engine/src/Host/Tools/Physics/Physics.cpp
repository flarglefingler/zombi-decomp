// zd_physics <Data dir> [--wog <level state>] [world key hex...] [options]
// Checks the collision objects (COB) and the character controller (DYN) without a window.
//
//   --list                  every COB: object, mesh, triangles, octree nodes, crossable, materials
//   --pos x,y,z             run the player's DYN from these feet (default Player_Start_LD's)
//   --speed vx,vy[,vz]      the wanted velocity, set every frame like rabbids::Steering (default 0)
//   --frames N              frames to run (default 60)
//   --dt a[/b]              frame time (default 1/60)
//   --cob-out-of-range text the COBs whose object name contains the text are out of the sectors' range
//                           for the DYN (0x602FE0): the player falls through them
//   --cross <hex>           the crossable mask (default 40000002, the player's; NPCs have 80000001)
//   --dyn <file or key>     the .dyn (default Puppet_HM_First($38D)_0.dyn, the live player's)
//   --quiet                 only the first and last frames
//   --dump text             the world triangles of the COBs whose object name contains the text
//   --motion-check          every .mtn read to its last byte (Motion/MotionSetup/File.h), with the counts
//   --motion-pairs-check F  the narrowphase's sphere/capsule pair routines against the exe's own
//                           (Tools/Physics/motion_pairs.h; F = tools/motion_pairs_golden.txt)
//   --motion-ignore-check   the pairs a body ignores while it overlaps (0x726080, the post-frame's re-test
//                           0x72A600) in a MOTION world of the manager's classes (Tools/Physics/motion_ignore.h)
//   --motion-tribox-check F the library's triangle-against-box overlap test (0x8CD280) against the exe's
//                           own (Tools/Physics/motion_tribox.h; F = tools/motion_tribox_golden.txt)
//   --motion-mesh-check F   the triangle-mesh routines (the sphere-mesh overlap 0x91CF20, the tree's box
//                           query 0x886F40) against the exe's own (Tools/Physics/motion_mesh.h; F =
//                           tools/motion_mesh_golden.txt)
//   --geo-ray-check F       K3D_geometric's ray cast (the sound fields' area ray) against the exe's own
//                           (Tools/Physics/geo_ray_check.h; F = tools/geo_ray_golden.txt)
//   --motion-ccd-check F   the CCD's constraint rows, points and round-shape contact queries against the
//                           exe's own (Tools/Physics/MotionCcd.h; F = tools/motion_ccd_golden.txt)
//   --motion-ccd-world      a capsule or a sphere shot at a thin wall, held with the CCD flag and not without
//   --reaper-check F        the mesh reaper (the DYN's max-step walk) and the collision mesh's edge adjacency
//                           against the exe's own (Tools/Physics/reaper_check.h; F = tools/reaper_golden.txt)
//   --motion-ignore-census  the .mtn bodies with the flag 0x800 (0x726080) and the shapes their box query finds
//   --motion-census        the moving round shapes, the CCD shapes and the sphere/capsule pairs the
//                           groups let meet, over every .mtn (Tools/Physics/motion_census.h)
//   --cob-census            the modifier flags of every .coi (Tools/Physics/cob_census.h)
//   --motion <file or key>  one .mtn as read and as the engine makes it (its bodies, shapes,
//                           joints, effectors; the library's masses, groups and rules)
//   --motion-chain [powered] the zombie ragdoll's 11 bodies and 10 joints let fall limp from 1 m
//                           above --pos, or held by its hips and its motors (Tools/Physics/motion_chain.h)
//   --motion-drop           the zombie ragdoll's hips and a thigh dropped from 1 m above --pos onto
//                           the level's MOTION meshes, a line per library step (Tools/Physics/motion_drop.h)
//   --motion-level [text]   the level's MOTION components made as entities in world 0 (those whose
//                           object name contains the text; all with an empty text)
//   --gmat-census a,b,...   the collision triangles and MOTION shapes of the loaded level whose game
//                           material (layer 0) is one of the ids (Tools/Physics/gmat_census.h)
//
// Every frame it does what rabbids::Steering (0x1027FB50) pushes into the player's DYN
// (docs/formats/physics.md 2.6, docs/player.md "Into the DYN"): friction (10, 10, 1), friction
// model 0.1 / 0.1 / 1, flags 0x40 then 0x200, max step 0.3, wall cos cos 47°, traction =
// friction × wanted, speed = (wanted.x, wanted.y, v.z + wanted.z), gravity (0, 0, −9.81); at start
// MaxRecSet(10) and the crossable mask 0x40000002. Then the apply pass (dyn::Dyn::apply).

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "Gear/Logging/Fatal.h"
#include "CollisionObject/COB.h"
#include "Gear/Logging/Log.h"
#include "Dynamics/Dyn.h"
#include "K3D/Scene.h"
#include "Tools/Physics/cob_census.h"
#include "Tools/Physics/gmat_census.h"
#include "Tools/Physics/motion_census.h"
#include "Tools/Physics/motion_ignore_census.h"
#include "Tools/Physics/motion_chain.h"
#include "Tools/Physics/motion_drop.h"
#include "Tools/Physics/motion_overlap.h"
#include "Tools/Physics/MotionCcd.h"
#include "Tools/Physics/geo_ray_check.h"
#include "Tools/Physics/motion_pairs.h"
#include "Tools/Physics/motion_tribox.h"
#include "Tools/Physics/motion_mesh.h"
#include "Tools/Physics/motion_ignore.h"
#include "Tools/Physics/reaper_check.h"
#include "Tools/Play/motion_listing.h"
#include "World/WorldGroup.h"

namespace {

u32 findByName(const LyN::BigFile::Library& lib, std::string name, const std::string& ext) {
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(u8(c)));
        return s;
    };

    name = lower(name);
    for (const auto& a : lib.archives()) {
        for (const LyN::BigFile::Entry& e : a->entries()) {
            const std::string n = lower(e.name);
            if (n == name || n == name + ext) return e.key;
        }
    }

    return 0;
}

f32 parseFraction(const std::string& s) {
    const size_t slash = s.find('/');
    if (slash == std::string::npos) return std::strtof(s.c_str(), nullptr);
    return std::strtof(s.substr(0, slash).c_str(), nullptr) / std::strtof(s.substr(slash + 1).c_str(), nullptr);
}

std::string flagNames(u32 f) {
    std::string s;
    auto add = [&](u32 bit, const char* n) {
        if (f & bit) s += s.empty() ? n : std::string("|") + n;
    };

    add(LyN::Dynamics::flag::Resting, "resting");
    add(LyN::Dynamics::flag::OnGround, "ground");
    add(LyN::Dynamics::flag::AlwaysCollide, "0x40");
    add(LyN::Dynamics::flag::StopOnReverse, "0x200");
    add(LyN::Dynamics::flag::IterationsExhausted, "exhausted");

    return s.empty() ? "-" : s;
}

// What a DYN reads of the engine's objects, for the tool, which has none: nothing has a father, and a
// COB whose object's name contains `outOfRange` is out of the sectors' range (0x602FE0)
class ToolObjects final : public LyN::Dynamics::ObjectLayer {
public:
    explicit ToolObjects(std::string outOfRange) : outOfRange_(std::move(outOfRange)) {}
    bool hasFather() const override { return false; }
    bool isFather(const LyN::CollisionObject::Instance&) const override { return false; }
    void groundOn(const LyN::CollisionObject::Instance&, bool) override {}
    bool inRange(const LyN::CollisionObject::Instance& cob) const override {
        return outOfRange_.empty() || cob.name.find(outOfRange_) == std::string::npos;
    }

private:
    std::string outOfRange_;
};

std::string reportText(const LyN::Dynamics::Dyn::Report& r) {
    const auto* inst = static_cast<const LyN::CollisionObject::Instance*>(r.cob);
    std::string contact;
    if (r.flags & LyN::Dynamics::contact::Embedded) contact += " embedded";
    if (r.flags & LyN::Dynamics::contact::Edge) contact += " edge";
    if (r.flags & LyN::Dynamics::contact::NoMove) contact += " no-move";

    return Gear::format("%s zdm %u %s tri %u/%u n %.4f %.4f %.4f at %.5f %.5f %.5f dist %.5f%s",
                        (r.flags & LyN::Dynamics::kGround) ? "ground" : "wall", r.zdm, inst ? inst->name.c_str() : "?",
                        r.element, r.triangle, r.triangleNormal.x, r.triangleNormal.y, r.triangleNormal.z, r.point.x,
                        r.point.y, r.point.z, r.distance, contact.c_str());
}

}  // namespace

int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < 2) {
        std::fprintf(stderr, "usage: zd_physics <Data dir> [--wog <state>] [world keys] [--list] [--pos x,y,z] "
                             "[--speed vx,vy[,vz]] [--frames N] [--dt a/b] [--dyn file] [--quiet]\n");
        return 2;
    }

    if (argc > 2 && std::string(argv[2]) == "--motion-overlap-check") return Host::Tools::motionOverlapCheck();
    if (argc > 2 && std::string(argv[2]) == "--motion-non-finite-check") return Host::Tools::motionNonFiniteCheck();
    if (argc > 2 && std::string(argv[2]) == "--motion-mpr-sweep") return Host::Tools::motionMprSweep();
    if (argc > 3 && std::string(argv[2]) == "--motion-pairs-check") return Host::Tools::motionPairsCheck(argv[3]);
    if (argc > 2 && std::string(argv[2]) == "--motion-ignore-check") return Host::Tools::motionIgnoreCheck();
    if (argc > 3 && std::string(argv[2]) == "--motion-tribox-check") return Host::Tools::motionTriboxCheck(argv[3]);
    if (argc > 3 && std::string(argv[2]) == "--motion-mesh-check") return Host::Tools::motionMeshCheck(argv[3]);
    if (argc > 3 && std::string(argv[2]) == "--geo-ray-check") return Host::Tools::geoRayCheck(argv[3]);
    if (argc > 3 && std::string(argv[2]) == "--motion-ccd-check") return Host::Tools::motionCcdCheck(argv[3]);
    if (argc > 2 && std::string(argv[2]) == "--motion-ccd-world") return Host::Tools::motionCcdWorld();
    if (argc > 2 && std::string(argv[2]) == "--motion-pairs-settle") return Host::Tools::motionPairsSettle();
    if (argc > 3 && std::string(argv[2]) == "--reaper-check") return Host::Tools::reaperCheck(argv[3]);
    const std::string dataDir = argv[1];
    std::string wog, dynArg = "Puppet_HM_First($38D)_0.dyn", dumpName, motionLevel, outOfRange;
    bool list = false, quiet = false, run = false, motionCheck = false, motionHulls = false, listMotionLevel = false,
         motionDrop = false, motionChain = false, motionChainPowered = false, motionCensus = false, cobCensus = false,
         motionIgnoreCensus = false;
    std::vector<std::string> motionFiles;
    std::vector<u32> censusIds;
    Gear::Vec3 pos{-83.720f, -5.064f, 57.913f};  // Player_Start_LD (docs/player.md, Spawn)
    Gear::Vec3 wanted{0, 0, 0};
    u32 crossMask = 0x40000002;  // the player's (0x10072500)
    int frames = 60;
    f32 dt = 1.0f / 60.0f;
    std::vector<u32> worlds;

    for (int i = 2; i < argc; i++) {
        std::string a = argv[i];
        auto value = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--wog") {
            wog = value();
        } else if (a == "--list") {
            list = true;
        } else if (a == "--dump") {
            dumpName = value();
        } else if (a == "--motion-check") {
            motionCheck = true;
        } else if (a == "--motion-ignore-census") {
            motionIgnoreCensus = true;
        } else if (a == "--motion-census") {
            motionCensus = true;
        } else if (a == "--cob-census") {
            cobCensus = true;
        } else if (a == "--motion-hulls") {
            motionHulls = true;
        } else if (a == "--motion") {
            motionFiles.push_back(value());
        } else if (a == "--motion-chain") {
            motionChain = true;
            if (i + 1 < argc && std::string(argv[i + 1]) == "powered") motionChainPowered = true, i++;
        } else if (a == "--motion-drop") {
            motionDrop = true;
        } else if (a == "--motion-level") {
            listMotionLevel = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') motionLevel = argv[++i];
        } else if (a == "--gmat-census") {
            const std::string ids = value();
            for (size_t at = 0; at < ids.size();) {
                size_t end = ids.find(',', at);
                if (end == std::string::npos) end = ids.size();
                censusIds.push_back(u32(std::strtoul(ids.substr(at, end - at).c_str(), nullptr, 10)));
                at = end + 1;
            }
        } else if (a == "--quiet") {
            quiet = true;
        } else if (a == "--pos") {
            std::sscanf(value().c_str(), "%f,%f,%f", &pos.x, &pos.y, &pos.z);
            run = true;
        } else if (a == "--speed") {
            std::sscanf(value().c_str(), "%f,%f,%f", &wanted.x, &wanted.y, &wanted.z);
            run = true;
        } else if (a == "--frames") {
            frames = std::atoi(value().c_str());
            run = true;
        } else if (a == "--cob-out-of-range") {
            outOfRange = value();
        } else if (a == "--cross") {
            crossMask = u32(std::strtoul(value().c_str(), nullptr, 16));
        } else if (a == "--dt") {
            dt = parseFraction(value());
        } else if (a == "--dyn") {
            dynArg = value();
        } else {
            worlds.push_back(u32(std::strtoul(a.c_str(), nullptr, 16)));
        }
    }

    LyN::BigFile::Library lib(dataDir);
    if (motionCheck) return Host::Tools::motionCheck(lib);
    if (motionCensus) return Host::Tools::motionCensus(lib);
    if (motionIgnoreCensus) return Host::Tools::motionIgnoreCensus(lib);
    if (cobCensus) return Host::Tools::cobCensus(lib);
    if (motionHulls) return Host::Tools::motionHulls(lib), 0;
    for (const std::string& name : motionFiles) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(name.c_str(), &end, 16));
        if (!(end && *end == 0 && lib.find(key))) key = findByName(lib, name, ".mtn");
        if (!key) {
            std::fprintf(stderr, "no .mtn %s\n", name.c_str());
            return 1;
        }

        Host::Tools::motionListFile(lib, key);
    }

    if (!motionFiles.empty() && worlds.empty() && wog.empty()) return 0;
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

    LyN::K3D::Assets assets(lib);
    const LyN::K3D::Scene scene = LyN::K3D::buildScene(assets, worlds);
    const LyN::CollisionObject::World world = LyN::CollisionObject::buildWorld(lib, scene.collisionObjects);
    size_t nodes = 0;

    for (const LyN::CollisionObject::Instance& i : world.instances) nodes += i.geometry->octree.nodes.size();
    std::printf("%zu worlds, %zu objects, %zu collision objects (%zu triangles, %zu octree nodes)\n", worlds.size(),
                scene.objectCount, world.instances.size(), world.triangleCount(), nodes);
    if (list) {
        for (const LyN::CollisionObject::Instance& i : world.instances) {
            const LyN::CollisionObject::Geometry& g = *i.geometry;
            std::printf(
                "  %-52s %08X geo %08X %5u tris %4zu nodes%s%s%s%s cross %#x type %u flags %08X ctl %08X%s box %.2f %.2f %.2f .. %.2f %.2f %.2f\n",
                i.name.c_str(), i.objectKey, i.cob.geoKey, g.triangleCount, g.octree.nodes.size(),
                g.materials.empty() ? "" : " gmat-ids", i.gml ? " gml" : "", i.gml2 ? " gms" : "",
                i.matrix.scaled() ? " scaled" : "", i.cob.crossable, i.cob.type, i.cob.mdfFlags, i.controlFlags,
                i.active ? "" : " INACTIVE", i.boxMin.x, i.boxMin.y, i.boxMin.z, i.boxMax.x, i.boxMax.y, i.boxMax.z);
        }
    }

    if (listMotionLevel) Host::Tools::motionListLevel(lib, scene.motionObjects, motionLevel);
    if (!censusIds.empty()) Host::Tools::gmatCensus(lib, world, scene.motionObjects, censusIds);
    if (motionChain) {
        const u32 ragdoll = findByName(lib, "Fixed_Part_skeleton", ".mtn");
        if (!ragdoll) {
            std::fprintf(stderr, "no Fixed_Part_skeleton.mtn\n");
            return 1;
        }

        Host::Tools::motionChain(lib, scene.motionObjects, ragdoll, pos, frames, dt, motionChainPowered);
        return 0;
    }

    if (motionDrop) {
        const u32 ragdoll = findByName(lib, "Fixed_Part_skeleton", ".mtn");
        if (!ragdoll) {
            std::fprintf(stderr, "no Fixed_Part_skeleton.mtn\n");
            return 1;
        }

        Host::Tools::motionDrop(lib, scene.motionObjects, ragdoll, pos, frames, dt);
        return 0;
    }

    if (!dumpName.empty()) {  // --dump text: the world triangles of the COBs whose object name contains it
        for (const LyN::CollisionObject::Instance& i : world.instances) {
            if (i.name.find(dumpName) == std::string::npos) continue;
            const LyN::CollisionObject::Geometry& g = *i.geometry;
            std::printf("%s\n", i.name.c_str());
            for (u32 e = 0; e < g.elements.size(); e++) {
                for (u32 t = 0; t < g.elements[e].triangles.size(); t++) {
                    const auto& tri = g.elements[e].triangles[t];
                    Gear::Vec3 p[3];
                    for (int k = 0; k < 3; k++) p[k] = LyN::Math::mulPoint(i.matrix, g.points[tri[k]]);
                    const Gear::Vec3 n = g.elements[e].normals.empty()
                                             ? Gear::Vec3{}
                                             : LyN::Math::mulVector(i.matrix, g.elements[e].normals[t]);
                    std::printf(
                        "  %u/%u n %6.3f %6.3f %6.3f  %.3f %.3f %.3f | %.3f %.3f %.3f | %.3f %.3f %.3f  gmat %u/%u\n",
                        e, t, n.x, n.y, n.z, p[0].x, p[0].y, p[0].z, p[1].x, p[1].y, p[1].z, p[2].x, p[2].y, p[2].z,
                        g.materialId(0, e, t), g.materialId(1, e, t));
                }
            }
        }
    }

    if (!run) return 0;

    // The player's DYN
    LyN::Dynamics::Dyn d;
    {
        char* end = nullptr;
        u32 key = u32(std::strtoul(dynArg.c_str(), &end, 16));
        if (!(end && *end == 0 && lib.find(key))) key = findByName(lib, dynArg, ".dyn");
        auto bytes = key ? lib.read(key) : std::nullopt;
        if (!bytes) {
            std::fprintf(stderr, "no .dyn %s\n", dynArg.c_str());
            return 1;
        }

        d = LyN::Dynamics::Dyn::load(LyN::Resource::Resource(std::move(*bytes)));
        std::printf("DYN %s: %zu shapes, RecCount %u, WallCos %.4f, MaxStep %.2f\n", lib.nameOf(key).c_str(),
                    d.zdmCount(), d.maxRec(), d.wallCosAngle(), d.maxStep());
    }

    d.maxRecSet(10);                  // 0x1007B780
    d.crossableSet(crossMask, 0);     // 0x10072500 sets 0x40000002 for the player (NPCs: 0x80000001)
    ToolObjects toolObjects(outOfRange);
    const Gear::Vec3 friction{10, 10, 1};
    const f32 minSpeed = 0.1f, minTraction = 0.1f;
    const Gear::Vec3 gravity{0, 0, -9.81f};
    Gear::Mat4 owner;  // facing +Y like Player_Start_LD (the heading doesn't change a sphere's collision)

    owner.at(0, 3) = pos.x;
    owner.at(1, 3) = pos.y;
    owner.at(2, 3) = pos.z;
    std::printf("start %.4f %.4f %.4f, wanted %.3f %.3f %.3f, dt %.6f\n", pos.x, pos.y, pos.z, wanted.x, wanted.y,
                wanted.z, dt);
    for (int f = 0; f < frames; f++) {
        // rabbids::Steering's DYN step (0x1027FB50)
        d.frictionSet(friction);
        d.frictionModelMinSpeedSet(minSpeed);
        d.frictionModelMinTractionSet(minTraction);
        d.frictionModelTimeToStopSet(1.0f);
        d.flagsSet(LyN::Dynamics::flag::AlwaysCollide, 0);
        d.maxStepSet(0.3f);
        d.wallCosAngleSet(std::cos(47.0f * 3.14159265f / 180.0f));
        d.tractionSet({friction.x * wanted.x, friction.y * wanted.y, friction.z * wanted.z});
        Gear::Vec3 v = d.speed();
        if (std::fabs(wanted.x) <= minSpeed && std::fabs(wanted.y) <= minSpeed && std::fabs(wanted.z) <= minSpeed) {
            if (d.hasGroundReport() && v.z < 0) v.z = 0;
            d.frictionModelMinSpeedSet(2.0f * dt * std::fabs(gravity.z));
        }

        d.flagsSet(LyN::Dynamics::flag::StopOnReverse, 0);
        d.speedSet({wanted.x, wanted.y, v.z + wanted.z});
        d.gravitySet(gravity);
        d.zdmFlagsSet(0, 0, 2);

        d.apply(dt, owner, &world, &toolObjects);
        d.frameEnd(owner);  // the world's old := current (0x610BE0)

        const Gear::Vec3 p{owner.at(0, 3), owner.at(1, 3), owner.at(2, 3)};
        const bool show = !quiet || f == 0 || f == frames - 1;
        if (!show) continue;
        const Gear::Vec3 s = d.speed();
        std::printf("%4d pos %.5f %.5f %.5f  v %.4f %.4f %.4f  %s  passes %u%s%s\n", f, p.x, p.y, p.z, s.x, s.y, s.z,
                    flagNames(d.flags()).c_str(), d.lastIterations(), d.hasGroundReport() ? "  G" : "",
                    d.hasWallReport() ? "  W" : "");
        for (const LyN::Dynamics::Dyn::Report* r : d.keptReports()) std::printf("       %s\n", reportText(*r).c_str());
    }

    return 0;
}
