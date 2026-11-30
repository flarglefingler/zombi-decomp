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
//                           (Tools/Physics/MotionPairChecks.h; F = tools/motion_pairs_golden.txt)
//   --motion-ignore-check   the pairs a body ignores while it overlaps (0x726080, the post-frame's re-test
//                           0x72A600) in a MOTION world of the manager's classes (Tools/Physics/MotionPairChecks.h)
//   --motion-tribox-check F the library's triangle-against-box overlap test (0x8CD280) against the exe's
//                           own (Tools/Physics/MotionPairChecks.h; F = tools/motion_tribox_golden.txt)
//   --motion-mesh-check F   the triangle-mesh routines (the sphere-mesh overlap 0x91CF20, the tree's box
//                           query 0x886F40) against the exe's own (Tools/Physics/MotionPairChecks.h; F =
//                           tools/motion_mesh_golden.txt)
//   --geo-ray-check F       K3D_geometric's ray cast (the sound fields' area ray) against the exe's own
//                           (Tools/Physics/RayChecks.h; F = tools/geo_ray_golden.txt)
//   --motion-ccd-check F   the CCD's constraint rows, points and round-shape contact queries against the
//                           exe's own (Tools/Physics/MotionCcd.h; F = tools/motion_ccd_golden.txt)
//   --motion-ccd-world      a capsule or a sphere shot at a thin wall, held with the CCD flag and not without
//   --reaper-check F        the mesh reaper (the DYN's max-step walk) and the collision mesh's edge adjacency
//                           against the exe's own (Tools/Physics/RayChecks.h; F = tools/reaper_golden.txt)
//   --motion-ignore-census  the .mtn bodies with the flag 0x800 (0x726080) and the shapes their box query finds
//   --motion-census        the moving round shapes, the CCD shapes and the sphere/capsule pairs the
//                           groups let meet, over every .mtn (Tools/Physics/Censuses.h)
//   --cob-census            the modifier flags of every .coi (Tools/Physics/Censuses.h)
//   --motion <file or key>  one .mtn as read and as the engine makes it (its bodies, shapes,
//                           joints, effectors; the library's masses, groups and rules)
//   --motion-chain [powered] the zombie ragdoll's 11 bodies and 10 joints let fall limp from 1 m
//                           above --pos, or held by its hips and its motors (Tools/Physics/MotionChecks.h)
//   --motion-drop           the zombie ragdoll's hips and a thigh dropped from 1 m above --pos onto
//                           the level's MOTION meshes, a line per library step (Tools/Physics/MotionChecks.h)
//   --motion-level [text]   the level's MOTION components made as entities in world 0 (those whose
//                           object name contains the text; all with an empty text)
//   --gmat-census a,b,...   the collision triangles and MOTION shapes of the loaded level whose game
//                           material (layer 0) is one of the ids (Tools/Physics/Censuses.h)
//
// Every frame it does what rabbids::Steering (0x1027FB50) pushes into the player's DYN
// (docs/formats/physics.md 2.6, docs/player.md "Into the DYN"): friction (10, 10, 1), friction
// model 0.1 / 0.1 / 1, flags 0x40 then 0x200, max step 0.3, wall cos cos 47°, traction =
// friction × wanted, speed = (wanted.x, wanted.y, v.z + wanted.z), gravity (0, 0, −9.81); at start
// MaxRecSet(10) and the crossable mask 0x40000002. Then the apply pass (dyn::Dyn::apply).
//
// This file is the main of zd_physics: the checks that need no data are dispatched to the files of Tools/Physics/
// before the data is opened, then the options are parsed, the censuses and listings run over the library, and the
// player's DYN is stepped over the loaded level's collision objects, a line per frame.
// Was: physics.cpp.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "BigFile/Archive.h"
#include "CollisionObject/COB.h"
#include "Dynamics/Dyn.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "Tools/Physics/Censuses.h"
#include "Tools/Physics/MotionCcd.h"
#include "Tools/Physics/MotionChecks.h"
#include "Tools/Physics/MotionPairChecks.h"
#include "Tools/Physics/MotionTreeChecks.h"
#include "Tools/Physics/SnpChecks.h"
#include "Tools/Physics/RayChecks.h"
#include "Tools/Play/MotionListing.h"
#include "World/WorldGroup.h"

namespace {

// The player's crossable mask, which 0x10072500 sets (NPCs have 80000001): the default of --cross
constexpr u32 kPlayerCrossableMask = 0x40000002;

// The defaults of --frames and --dt
constexpr int kDefaultFrames = 60;
constexpr f32 kDefaultFrameTime = 1.0f / 60.0f;

// What rabbids::Steering (0x1027FB50) pushes into the player's DYN every frame (docs/formats/physics.md 2.6)
constexpr f32 kFrictionModelMinSpeed = 0.1f;
constexpr f32 kFrictionModelMinTraction = 0.1f;
constexpr f32 kFrictionModelTimeToStop = 1.0f;
constexpr f32 kMaxStep = 0.3f;
constexpr f32 kWallAngleDegrees = 47.0f;
constexpr f32 kGravityZ = -9.81f;
constexpr u32 kMaxRecursion = 10;  // MaxRecSet(10) at start (0x1007B780)

// The number of corners of a collision triangle
constexpr int kTriangleCorners = 3;

u32 findByName(const LyN::BigFile::Library& library, std::string name, const std::string& extension) {
    auto lower = [](std::string text) {
        for (char& character : text) character = char(std::tolower(u8(character)));
        return text;
    };

    name = lower(name);
    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            const std::string entryName = lower(entry.name);
            if (entryName == name || entryName == name + extension) return entry.key;
        }
    }

    return 0;
}

// "a/b" or a plain number, as the value of --dt
f32 parseFraction(const std::string& text) {
    const size_t slash = text.find('/');
    if (slash == std::string::npos) return std::strtof(text.c_str(), nullptr);

    return std::strtof(text.substr(0, slash).c_str(), nullptr) / std::strtof(text.substr(slash + 1).c_str(), nullptr);
}

std::string flagNames(u32 flags) {
    std::string names;
    auto add = [&](u32 bit, const char* name) {
        if (flags & bit) names += names.empty() ? name : std::string("|") + name;
    };

    add(LyN::Dynamics::flag::Resting, "resting");
    add(LyN::Dynamics::flag::OnGround, "ground");
    add(LyN::Dynamics::flag::AlwaysCollide, "0x40");
    add(LyN::Dynamics::flag::StopOnReverse, "0x200");
    add(LyN::Dynamics::flag::IterationsExhausted, "exhausted");

    return names.empty() ? "-" : names;
}

// What a DYN reads of the engine's objects, for the tool, which has none: nothing has a father, and a
// COB whose object's name contains `outOfRange` is out of the sectors' range (0x602FE0)
class ToolObjects final : public LyN::Dynamics::ObjectLayer {
public:
    explicit ToolObjects(std::string outOfRange) : outOfRange_(std::move(outOfRange)) {}
    bool hasFather() const override { return false; }
    bool isFather(const LyN::CollisionObject::Instance&) const override { return false; }
    bool isOwn(const LyN::CollisionObject::Instance&) const override { return false; }
    void groundOn(const LyN::CollisionObject::Instance&, bool) override {}
    bool inRange(const LyN::CollisionObject::Instance& cob) const override {
        return outOfRange_.empty() || cob.name.find(outOfRange_) == std::string::npos;
    }

private:
    std::string outOfRange_;
};

std::string reportText(const LyN::Dynamics::Dyn::Report& report) {
    const auto* instance = static_cast<const LyN::CollisionObject::Instance*>(report.cob);
    std::string contact;
    if (report.flags & LyN::Dynamics::contact::Embedded) contact += " embedded";
    if (report.flags & LyN::Dynamics::contact::Edge) contact += " edge";
    if (report.flags & LyN::Dynamics::contact::NoMove) contact += " no-move";

    return Gear::format("%s zdm %u %s tri %u/%u n %.4f %.4f %.4f at %.5f %.5f %.5f dist %.5f%s",
                        (report.flags & LyN::Dynamics::kGround) ? "ground" : "wall", report.zdm,
                        instance ? instance->name.c_str() : "?", report.element, report.triangle,
                        report.triangleNormal.x, report.triangleNormal.y, report.triangleNormal.z, report.point.x,
                        report.point.y, report.point.z, report.distance, contact.c_str());
}

}  // namespace

// The steps run in order: the checks without data, the option parse, the library-wide censuses, the .mtn listings, the
// loaded level (--list, --motion-level, --gmat-census, --motion-chain, --motion-drop, --dump), then the player's DYN.
// Kept as one function: the option list and the steps it feeds share about thirty locals, and the tool's printed
// lines are the contract (the check scripts read them), so the steps are not cut into functions.
int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < 2) {
        std::fprintf(stderr, "usage: zd_physics <Data dir> [--wog <state>] [world keys] [--list] [--pos x,y,z] "
                             "[--speed vx,vy[,vz]] [--frames N] [--dt a/b] [--dyn file] [--quiet]\n");
        return 2;
    }

    // The checks that need no data (the golden file of those that have one is the next argument)
    if (argc > 2 && std::string(argv[2]) == "--motion-overlap-check") return Host::Tools::motionOverlapCheck();
    if (argc > 2 && std::string(argv[2]) == "--motion-ray-exits-check") return Host::Tools::motionRayExitsCheck();
    if (argc > 2 && std::string(argv[2]) == "--motion-non-finite-check") return Host::Tools::motionNonFiniteCheck();
    if (argc > 2 && std::string(argv[2]) == "--motion-mpr-sweep") return Host::Tools::motionMprSweep();
    if (argc > 3 && std::string(argv[2]) == "--motion-pairs-check") return Host::Tools::motionPairsCheck(argv[3]);
    if (argc > 3 && std::string(argv[2]) == "--motion-tree-check") return Host::Tools::motionTreeCheck(argv[3]);
    if (argc > 3 && std::string(argv[2]) == "--snp-check") return Host::Tools::snpCheck(argv[3]);
    if (argc > 2 && std::string(argv[2]) == "--motion-ignore-check") return Host::Tools::motionIgnoreCheck();
    if (argc > 3 && std::string(argv[2]) == "--motion-tribox-check") return Host::Tools::motionTriboxCheck(argv[3]);
    if (argc > 3 && std::string(argv[2]) == "--motion-mesh-check") return Host::Tools::motionMeshCheck(argv[3]);
    if (argc > 3 && std::string(argv[2]) == "--geo-ray-check") return Host::Tools::geoRayCheck(argv[3]);
    if (argc > 3 && std::string(argv[2]) == "--motion-ccd-check") return Host::Tools::motionCcdCheck(argv[3]);
    if (argc > 2 && std::string(argv[2]) == "--motion-ccd-world") return Host::Tools::motionCcdWorld();
    if (argc > 2 && std::string(argv[2]) == "--motion-pairs-settle") return Host::Tools::motionPairsSettle();
    if (argc > 3 && std::string(argv[2]) == "--reaper-check") return Host::Tools::reaperCheck(argv[3]);

    const std::string dataDir = argv[1];
    std::string worldGroupName;
    std::string dynName = "Puppet_HM_First($38D)_0.dyn";
    std::string dumpName;
    std::string motionLevel;
    std::string outOfRange;
    bool listCollisionObjects = false;
    bool quiet = false;
    bool runDyn = false;
    bool runMotionCheck = false;
    bool runMotionHulls = false;
    bool listMotionLevel = false;
    bool runMotionDrop = false;

    bool runMotionChain = false;
    bool motionChainPowered = false;
    bool runMotionCensus = false;
    bool runCobCensus = false;
    bool runMotionIgnoreCensus = false;
    std::vector<std::string> motionFiles;
    std::vector<u32> censusIds;
    Gear::Vec3 startPosition{-83.720f, -5.064f, 57.913f};  // Player_Start_LD (docs/player.md, Spawn)
    Gear::Vec3 wantedVelocity{0, 0, 0};
    u32 crossMask = kPlayerCrossableMask;  // the player's (0x10072500)
    int frames = kDefaultFrames;
    f32 dt = kDefaultFrameTime;
    std::vector<u32> worlds;

    for (int i = 2; i < argc; i++) {
        std::string option = argv[i];
        auto nextValue = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (option == "--wog") {
            worldGroupName = nextValue();
        } else if (option == "--list") {
            listCollisionObjects = true;
        } else if (option == "--dump") {
            dumpName = nextValue();
        } else if (option == "--motion-check") {
            runMotionCheck = true;
        } else if (option == "--motion-ignore-census") {
            runMotionIgnoreCensus = true;
        } else if (option == "--motion-census") {
            runMotionCensus = true;
        } else if (option == "--cob-census") {
            runCobCensus = true;
        } else if (option == "--motion-hulls") {
            runMotionHulls = true;
        } else if (option == "--motion") {
            motionFiles.push_back(nextValue());
        } else if (option == "--motion-chain") {
            runMotionChain = true;
            if (i + 1 < argc && std::string(argv[i + 1]) == "powered") {
                motionChainPowered = true;
                i++;
            }
        } else if (option == "--motion-drop") {
            runMotionDrop = true;
        } else if (option == "--motion-level") {
            listMotionLevel = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') motionLevel = argv[++i];
        } else if (option == "--gmat-census") {
            const std::string idList = nextValue();
            for (size_t start = 0; start < idList.size();) {
                size_t comma = idList.find(',', start);
                if (comma == std::string::npos) comma = idList.size();
                censusIds.push_back(u32(std::strtoul(idList.substr(start, comma - start).c_str(), nullptr, 10)));
                start = comma + 1;
            }
        } else if (option == "--quiet") {
            quiet = true;
        } else if (option == "--pos") {
            std::sscanf(nextValue().c_str(), "%f,%f,%f", &startPosition.x, &startPosition.y, &startPosition.z);
            runDyn = true;
        } else if (option == "--speed") {
            std::sscanf(nextValue().c_str(), "%f,%f,%f", &wantedVelocity.x, &wantedVelocity.y, &wantedVelocity.z);
            runDyn = true;
        } else if (option == "--frames") {
            frames = std::atoi(nextValue().c_str());
            runDyn = true;
        } else if (option == "--cob-out-of-range") {
            outOfRange = nextValue();
        } else if (option == "--cross") {
            crossMask = u32(std::strtoul(nextValue().c_str(), nullptr, 16));
        } else if (option == "--dt") {
            dt = parseFraction(nextValue());
        } else if (option == "--dyn") {
            dynName = nextValue();
        } else {
            worlds.push_back(u32(std::strtoul(option.c_str(), nullptr, 16)));
        }
    }

    LyN::BigFile::Library library(dataDir);
    if (runMotionCheck) return Host::Tools::motionCheck(library);
    if (runMotionCensus) return Host::Tools::motionCensus(library);
    if (runMotionIgnoreCensus) return Host::Tools::motionIgnoreCensus(library);
    if (runCobCensus) return Host::Tools::cobCensus(library);
    if (runMotionHulls) return Host::Tools::motionHulls(library), 0;

    for (const std::string& name : motionFiles) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(name.c_str(), &end, 16));
        if (!(end && *end == 0 && library.find(key))) key = findByName(library, name, ".mtn");
        if (!key) {
            std::fprintf(stderr, "no .mtn %s\n", name.c_str());
            return 1;
        }

        Host::Tools::motionListFile(library, key);
    }

    if (!motionFiles.empty() && worlds.empty() && worldGroupName.empty()) return 0;

    if (!worldGroupName.empty()) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(worldGroupName.c_str(), &end, 16));
        if (!(end && *end == 0 && library.find(key))) key = findByName(library, worldGroupName, ".wog");
        if (!key) {
            std::fprintf(stderr, "no world group %s\n", worldGroupName.c_str());
            return 1;
        }

        const std::vector<u32> groupWorlds = LyN::World::worldsToLoad(library, key);
        worlds.insert(worlds.end(), groupWorlds.begin(), groupWorlds.end());
    }

    LyN::K3D::Assets assets(library);
    const LyN::K3D::Scene scene = LyN::K3D::buildScene(assets, worlds);
    const LyN::CollisionObject::World world = LyN::CollisionObject::buildWorld(library, scene.collisionObjects);
    size_t nodes = 0;

    for (const LyN::CollisionObject::Instance& instance : world.instances)
        nodes += instance.geometry->octree.nodes.size();
    std::printf("%zu worlds, %zu objects, %zu collision objects (%zu triangles, %zu octree nodes)\n", worlds.size(),
                scene.objectCount, world.instances.size(), world.triangleCount(), nodes);

    if (listCollisionObjects) {
        for (const LyN::CollisionObject::Instance& instance : world.instances) {
            const LyN::CollisionObject::Geometry& geometry = *instance.geometry;
            std::printf("  %-52s %08X geo %08X %5u tris %4zu nodes%s%s%s%s cross %#x type %u flags %08X ctl %08X%s "
                        "box %.2f %.2f %.2f .. %.2f %.2f %.2f\n",
                        instance.name.c_str(), instance.objectKey, instance.cob.geoKey, geometry.triangleCount,
                        geometry.octree.nodes.size(), geometry.materials.empty() ? "" : " gmat-ids",
                        instance.gml ? " gml" : "", instance.gml2 ? " gms" : "",
                        instance.matrix.scaled() ? " scaled" : "", instance.cob.crossable, instance.cob.type,
                        instance.cob.mdfFlags, instance.controlFlags, instance.active ? "" : " INACTIVE",
                        instance.boxMin.x, instance.boxMin.y, instance.boxMin.z, instance.boxMax.x, instance.boxMax.y,
                        instance.boxMax.z);
        }
    }

    if (listMotionLevel) Host::Tools::motionListLevel(library, scene.motionObjects, motionLevel);
    if (!censusIds.empty()) Host::Tools::gmatCensus(library, world, scene.motionObjects, censusIds);

    if (runMotionChain) {
        const u32 ragdoll = findByName(library, "Fixed_Part_skeleton", ".mtn");
        if (!ragdoll) {
            std::fprintf(stderr, "no Fixed_Part_skeleton.mtn\n");
            return 1;
        }

        Host::Tools::motionChain(library, scene.motionObjects, ragdoll, startPosition, frames, dt, motionChainPowered);
        return 0;
    }

    if (runMotionDrop) {
        const u32 ragdoll = findByName(library, "Fixed_Part_skeleton", ".mtn");
        if (!ragdoll) {
            std::fprintf(stderr, "no Fixed_Part_skeleton.mtn\n");
            return 1;
        }

        Host::Tools::motionDrop(library, scene.motionObjects, ragdoll, startPosition, frames, dt);
        return 0;
    }

    if (!dumpName.empty()) {  // --dump text: the world triangles of the COBs whose object name contains it
        for (const LyN::CollisionObject::Instance& instance : world.instances) {
            if (instance.name.find(dumpName) == std::string::npos) continue;

            const LyN::CollisionObject::Geometry& geometry = *instance.geometry;
            std::printf("%s\n", instance.name.c_str());
            for (u32 elementIndex = 0; elementIndex < geometry.elements.size(); elementIndex++) {
                for (u32 triangleIndex = 0; triangleIndex < geometry.elements[elementIndex].triangles.size();
                     triangleIndex++) {
                    const auto& triangle = geometry.elements[elementIndex].triangles[triangleIndex];
                    Gear::Vec3 corners[kTriangleCorners];
                    for (int k = 0; k < kTriangleCorners; k++)
                        corners[k] = LyN::Math::mulPoint(instance.matrix, geometry.points[triangle[k]]);

                    const Gear::Vec3 normal =
                        geometry.elements[elementIndex].normals.empty()
                            ? Gear::Vec3{}
                            : LyN::Math::mulVector(instance.matrix,
                                                   geometry.elements[elementIndex].normals[triangleIndex]);
                    std::printf(
                        "  %u/%u n %6.3f %6.3f %6.3f  %.3f %.3f %.3f | %.3f %.3f %.3f | %.3f %.3f %.3f  gmat %u/%u\n",
                        elementIndex, triangleIndex, normal.x, normal.y, normal.z, corners[0].x, corners[0].y,
                        corners[0].z, corners[1].x, corners[1].y, corners[1].z, corners[2].x, corners[2].y,
                        corners[2].z, geometry.materialId(0, elementIndex, triangleIndex),
                        geometry.materialId(1, elementIndex, triangleIndex));
                }
            }
        }
    }

    if (!runDyn) return 0;

    // The player's DYN
    LyN::Dynamics::Dyn dyn;
    {
        char* end = nullptr;
        u32 key = u32(std::strtoul(dynName.c_str(), &end, 16));
        if (!(end && *end == 0 && library.find(key))) key = findByName(library, dynName, ".dyn");

        auto bytes = key ? library.read(key) : std::nullopt;
        if (!bytes) {
            std::fprintf(stderr, "no .dyn %s\n", dynName.c_str());
            return 1;
        }

        dyn = LyN::Dynamics::Dyn::load(LyN::Resource::Resource(std::move(*bytes)));
        std::printf("DYN %s: %zu shapes, RecCount %u, WallCos %.4f, MaxStep %.2f\n", library.nameOf(key).c_str(),
                    dyn.zdmCount(), dyn.maxRec(), dyn.wallCosAngle(), dyn.maxStep());
    }

    dyn.maxRecSet(kMaxRecursion);    // 0x1007B780
    dyn.crossableSet(crossMask, 0);  // 0x10072500 sets 0x40000002 for the player (NPCs: 0x80000001)
    ToolObjects toolObjects(outOfRange);
    const Gear::Vec3 friction{10, 10, 1};
    const f32 minSpeed = kFrictionModelMinSpeed;
    const f32 minTraction = kFrictionModelMinTraction;
    const Gear::Vec3 gravity{0, 0, kGravityZ};
    Gear::Mat4 owner;  // facing +Y like Player_Start_LD (the heading doesn't change a sphere's collision)

    owner.at(0, 3) = startPosition.x;
    owner.at(1, 3) = startPosition.y;
    owner.at(2, 3) = startPosition.z;
    std::printf("start %.4f %.4f %.4f, wanted %.3f %.3f %.3f, dt %.6f\n", startPosition.x, startPosition.y,
                startPosition.z, wantedVelocity.x, wantedVelocity.y, wantedVelocity.z, dt);

    for (int frame = 0; frame < frames; frame++) {
        // rabbids::Steering's DYN step (0x1027FB50)
        dyn.frictionSet(friction);
        dyn.frictionModelMinSpeedSet(minSpeed);
        dyn.frictionModelMinTractionSet(minTraction);
        dyn.frictionModelTimeToStopSet(kFrictionModelTimeToStop);
        dyn.flagsSet(LyN::Dynamics::flag::AlwaysCollide, 0);
        dyn.maxStepSet(kMaxStep);
        dyn.wallCosAngleSet(std::cos(kWallAngleDegrees * 3.14159265f / 180.0f));
        dyn.tractionSet({friction.x * wantedVelocity.x, friction.y * wantedVelocity.y, friction.z * wantedVelocity.z});

        Gear::Vec3 velocity = dyn.speed();
        if (std::fabs(wantedVelocity.x) <= minSpeed && std::fabs(wantedVelocity.y) <= minSpeed &&
            std::fabs(wantedVelocity.z) <= minSpeed) {
            if (dyn.hasGroundReport() && velocity.z < 0) velocity.z = 0;
            dyn.frictionModelMinSpeedSet(2.0f * dt * std::fabs(gravity.z));
        }

        dyn.flagsSet(LyN::Dynamics::flag::StopOnReverse, 0);
        dyn.speedSet({wantedVelocity.x, wantedVelocity.y, velocity.z + wantedVelocity.z});
        dyn.gravitySet(gravity);
        dyn.zdmFlagsSet(0, 0, 2);

        dyn.apply(dt, owner, &world, &toolObjects);
        dyn.frameEnd(owner);  // the world's old := current (0x610BE0)

        const Gear::Vec3 position{owner.at(0, 3), owner.at(1, 3), owner.at(2, 3)};
        const bool showFrame = !quiet || frame == 0 || frame == frames - 1;
        if (!showFrame) continue;

        const Gear::Vec3 speed = dyn.speed();
        std::printf("%4d pos %.5f %.5f %.5f  v %.4f %.4f %.4f  %s  passes %u%s%s\n", frame, position.x, position.y,
                    position.z, speed.x, speed.y, speed.z, flagNames(dyn.flags()).c_str(), dyn.lastIterations(),
                    dyn.hasGroundReport() ? "  G" : "", dyn.hasWallReport() ? "  W" : "");
        for (const LyN::Dynamics::Dyn::Report* report : dyn.keptReports())
            std::printf("       %s\n", reportText(*report).c_str());
    }

    return 0;
}
