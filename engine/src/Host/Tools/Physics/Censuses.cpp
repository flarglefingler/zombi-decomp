// Censuses: the four counting passes of zd_physics (Censuses.h). Each walks the whole data set, or the loaded
// level, and prints totals so that a rule of the physics port can be checked against what the game ships:
//   motionCensus        --motion-census         every .mtn's shapes: the moving and CCD round shapes, the flagged
//                       bodies, the classes of round shapes whose groups let them meet, the zones against meshes
//                       (docs/formats/motion_library.md 8.4 and 8.5, deviations T53 and T54)
//   cobCensus           --cob-census            every .coi's modifier flags and types, and the collision meshes'
//                       tiny normal components (docs/formats/physics.md 2.4 and 8, OT-0002)
//   gmatCensus          --gmat-census           where the loaded level has collision of the given game materials,
//                       for the surface the player's actor reads under it (docs/gameplay/zombies.md 5.10)
//   motionIgnoreCensus  --motion-ignore-census  the bodies that ignore the bodies their box overlaps (0x726080) and
//                       the shapes their box query can find (docs/formats/motion.md 3)
// Was: motion_census.cpp, cob_census.cpp, gmat_census.cpp, motion_ignore_census.cpp.

#include "Tools/Physics/Censuses.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

#include "BigFile/Archive.h"
#include "CollisionObject/COB.h"
#include "CollisionObject/CollisionModifier.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "K3D/Visual/Visual.h"
#include "Motion/HitSurface.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Resource/ResourceContainer.h"

namespace Host::Tools {

namespace {

// The length of a file extension (".mtn", ".coi"), for matching the end of an entry's name
constexpr size_t kExtensionLength = 4;

// The number of body kinds and of shape types the name tables below spell out (Motion/MotionSetup/File.h)
constexpr u32 kBodyTypeCount = 6;
constexpr u32 kShapeTypeCount = 5;

// The body flags of the .mtn (docs/formats/motion.md 9, 2)
constexpr u32 kBodyFlagWrapper4 = 0x2;         // the wrapper's flag 4; its meaning is not decoded
constexpr u32 kBodyFlagLibrary6EBit6 = 0x1000;  // the library's +0x6E bit 6; its meaning is not decoded
constexpr u32 kBodyFlagIgnoresOverlaps = 0x800;  // a body that reaches 0x726080 (wrapper flag 0x2000)

// The documented body flags, plus 0x2 and 0x1000 (0x1, 0x2, 0x4, 0x8, 0x20, 0x40, 0x80, 0x400, 0x800, 0x1000, 0x2000)
constexpr u32 kBodyFlagsKnown = 0x3CEF;

// The shape flags of the .mtn: the CCD flag (which becomes the library's entry flag 0x10) and the "does not detect" bit
constexpr u32 kShapeFlagCcd = 4;
constexpr u32 kShapeFlagNoDetect = 1;

// The collision groups of a ragdoll's shapes, swapped when the body goes from keyframed to dynamic (0x7A0320)
constexpr u32 kGroupRagdollKeyframed = 5;
constexpr u32 kGroupRagdollDynamic = 4;

// The widths of the text buffers that build a class's key
constexpr size_t kZoneKeyLength = 160;
constexpr size_t kBodyKeyLength = 96;

// How many file names a census lists under one heading (the body flag 0x2 has the most)
constexpr size_t kShownFlagWrapper4Files = 40;
constexpr size_t kShownOtherFlagFiles = 12;
constexpr size_t kShownCcdFiles = 12;
constexpr size_t kShownIgnoreFiles = 8;

// The modifier header's flags of a .coi (mdf+0xC, as the loader leaves them: the file's flags | 2 | 8)
constexpr u32 kModifierFlagParentsGround = 0x20000;  // the character on its ground is parented
constexpr u32 kModifierFlagBit0 = 0x1;               // [I] meaning not traced
constexpr u32 kModifierFlagAppliedFromFile = 0x4;
constexpr u32 kModifierFlagBit10 = 0x400;            // [I] meaning not traced
constexpr u32 kModifierFlagBit16 = 0x10000;          // [I] meaning not traced
constexpr u32 kModifierFlagBit29 = 0x20000000;       // [I] meaning not traced

// A face normal's component under this is snapped to 0 by 0x7BA650 (OT-0002)
constexpr f32 kTinyNormalComponent = 1e-5f;

// The player's ground ray (0x102A8CF0: the query mask 0x801) answers for a shape whose query flags
// share a bit with it (Motion/HitSurface.h)
constexpr u64 kGroundRayMask = 0x801;

// The query masks of a body's box query (0x724BB0): 0x1000, and 0x20000 as well for a body with a shape in group 12
// or 1
constexpr u64 kBoxQueryMask = 0x1000;
constexpr u64 kBoxQueryMaskWithExtra = 0x21000;
constexpr u32 kExtraQueryGroupA = 12;
constexpr u32 kExtraQueryGroupB = 1;

const char* bodyName(u32 type) {
    static const char* names[] = {"static", "dynamic", "keyframed", "floating", "repulsive", "door"};

    return type < kBodyTypeCount ? names[type] : "?";
}

const char* shapeName(u32 type) {
    static const char* names[] = {"sphere", "box", "capsule", "mesh", "hull"};

    return type < kShapeTypeCount ? names[type] : "?";
}

// Whether the entry's name ends with the extension (".mtn", ".coi"), in either case
bool hasExtension(const LyN::BigFile::Entry& entry, const char* extension) {
    if (entry.name.size() < kExtensionLength) return false;

    return strcasecmp(entry.name.c_str() + entry.name.size() - kExtensionLength, extension) == 0;
}

// One shape of a body as the library's narrowphase sees it (0x88D0B0): its body's kind, its type,
// the group it collides as (a ragdoll's group 5 shapes are group 4 once their body is dynamic and
// the reverse, 0x7A0320) and its rules.
struct Seen {
    std::string file;
    u32 bodyType = 0;
    u32 shapeType = 0;
    u32 group = 0;
    u64 rules = 0;
    u32 localGroup = 0;
    u32 localRules = 0;
    bool ccd = false;
    bool detects = true;
};

bool moves(const Seen& shape) {
    return shape.bodyType == LyN::Motion::Body::kDynamic || shape.bodyType == LyN::Motion::Body::kKeyframed;
}

// 0x914970: neither of two static or keyframed bodies pairs, and a zone pairs with anything; here only
// the solid bodies (types 0..2) are compared. 0x88B750: the groups' rules.
bool mayPair(const Seen& first, const Seen& second) {
    if (first.bodyType > LyN::Motion::Body::kKeyframed || second.bodyType > LyN::Motion::Body::kKeyframed) return false;
    if (!first.detects || !second.detects) return false;

    const bool firstStaticLike = first.bodyType != LyN::Motion::Body::kDynamic;
    const bool secondStaticLike = second.bodyType != LyN::Motion::Body::kDynamic;
    if (firstStaticLike && secondStaticLike) return false;

    return (first.rules & (1ull << second.group)) || (second.rules & (1ull << first.group));
}

}  // namespace

int motionCensus(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> visitedKeys;
    std::vector<Seen> allShapes;
    std::map<std::string, size_t> counts;
    std::map<std::string, std::set<std::string>> ccdFiles;
    std::map<std::string, std::set<std::string>> flagFiles;  // body flags 0x2 and 0x1000: the files that set them
    std::set<std::string> extractFiles;  // the files with an effector that extracts after it applies

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (!hasExtension(entry, ".mtn")) continue;
            if (!visitedKeys.insert(entry.key).second) continue;

            LyN::Motion::File motionFile;
            try {
                motionFile = LyN::Motion::parseFile(LyN::Resource::Resource(archive->read(entry)));
            } catch (const Gear::LoadError&) {
                continue;
            }

            // The effectors that ask for the extraction after they apply (m_extractBonesAfterApply, entity vt+0x44:
            // the one run that casts the push's ray against a child body, docs/formats/motion.md 4.4)
            for (const LyN::Motion::Effector& effector : motionFile.effectors) {
                counts["effectors"]++;
                if (!effector.extractBonesAfterApply) continue;
                counts["effectors with m_extractBonesAfterApply"]++;
                extractFiles.insert(entry.name);
            }

            for (const LyN::Motion::Body& body : motionFile.bodies) {
                // The body flags whose meaning isn't decoded (docs/formats/motion.md 9, 2): 0x2, 0x1000, and
                // any bit beyond the documented ones (0x1, 0x4, 0x8, 0x20, 0x40, 0x80, 0x400, 0x800, 0x2000)
                if (body.flags & kBodyFlagWrapper4) counts["body flag 0x2 (wrapper flag 4)"]++;
                if (body.flags & kBodyFlagLibrary6EBit6) counts["body flag 0x1000 (library +0x6E bit 6)"]++;
                if (body.flags & ~kBodyFlagsKnown) counts["body flag outside the documented ones and 0x2, 0x1000"]++;
                if (body.flags & kBodyFlagWrapper4) flagFiles["0x2"].insert(entry.name);
                if (body.flags & kBodyFlagLibrary6EBit6) flagFiles["0x1000"].insert(entry.name);

                for (const LyN::Motion::Shape& shape : body.shapes) {
                    Seen seenShape;
                    seenShape.file = entry.name;
                    seenShape.bodyType = body.type;
                    seenShape.shapeType = shape.type;
                    seenShape.group = shape.collisionGroup;
                    seenShape.rules = LyN::Motion::collisionRules(shape);
                    seenShape.localGroup = shape.localGroup;
                    seenShape.localRules = shape.localRules;
                    seenShape.ccd = (shape.flags & kShapeFlagCcd) != 0;
                    seenShape.detects = !(shape.flags & kShapeFlagNoDetect);
                    allShapes.push_back(seenShape);

                    if (seenShape.ccd && body.type != LyN::Motion::Body::kStatic &&
                        shape.type <= LyN::Motion::Shape::kCapsule) {
                        counts[std::string("CCD shape (flag 0x4 -> entry 0x10): ") + bodyName(body.type) + " " +
                               shapeName(shape.type)]++;
                        ccdFiles[std::string(bodyName(body.type)) + " " + shapeName(shape.type)].insert(entry.name);
                    }

                    if (body.type == LyN::Motion::Body::kDynamic || body.type == LyN::Motion::Body::kKeyframed)
                        counts[std::string("moving ") + shapeName(shape.type) + " (" + bodyName(body.type) + ")"]++;

                    // the group swap 4 <-> 5 (0x7A0320) of a body that is keyframed at creation and
                    // dynamic later; the files' own group is the first
                    if (body.type == LyN::Motion::Body::kKeyframed && shape.collisionGroup == kGroupRagdollKeyframed) {
                        Seen swappedShape = seenShape;
                        swappedShape.bodyType = LyN::Motion::Body::kDynamic;
                        swappedShape.group = kGroupRagdollDynamic;
                        swappedShape.rules = LyN::Motion::groupRules(kGroupRagdollDynamic);
                        allShapes.push_back(swappedShape);
                    }
                }
            }
        }
    }

    std::printf("shapes: %zu\n", allShapes.size());

    // The shapes the extraction's push ray can meet: query bit 0x20000 comes with the collision groups 4 and 5
    // (0x200A8, docs/formats/motion.md 3), whose shapes are counted by type
    std::map<std::string, size_t> pushRayShapes;
    for (const Seen& shape : allShapes)
        if (shape.group == kGroupRagdollKeyframed || shape.group == kGroupRagdollDynamic)
            pushRayShapes[std::string("group ") + std::to_string(shape.group) + " " + shapeName(shape.shapeType)]++;
    for (const auto& [name, count] : pushRayShapes) std::printf("  push ray shapes: %-24s %zu\n", name.c_str(), count);
    for (const auto& [name, count] : counts) std::printf("  %-64s %zu\n", name.c_str(), count);

    std::printf("files with an extracting effector: %zu\n", extractFiles.size());
    for (const std::string& file : extractFiles) std::printf("    %s\n", file.c_str());

    for (const auto& [flag, files] : flagFiles) {
        std::printf("body flag %s files: %zu\n", flag.c_str(), files.size());

        size_t shown = 0;
        for (const std::string& file : files) {
            if (shown++ >= (flag == "0x2" ? kShownFlagWrapper4Files : kShownOtherFlagFiles)) break;
            std::printf("    %s\n", file.c_str());
        }
    }

    for (const auto& [kind, files] : ccdFiles) {
        std::printf("CCD files (%s): %zu\n", kind.c_str(), files.size());

        size_t shown = 0;
        for (const std::string& file : files) {
            if (shown++ >= kShownCcdFiles) break;
            std::printf("    %s\n", file.c_str());
        }
    }

    // The pairs of round shapes that can meet: by (body kind, shape type, group) classes, since only
    // the classes decide. A class pair lists how many shapes are in each and an example file each.
    struct Class {
        u32 bodyType;
        u32 shapeType;
        u32 group;
        u64 rules;

        bool operator<(const Class& other) const {
            return std::tie(bodyType, shapeType, group, rules) <
                   std::tie(other.bodyType, other.shapeType, other.group, other.rules);
        }
    };

    // each class: how many shapes it holds and the first file that has one
    std::map<Class, std::pair<size_t, std::string>> classes;
    for (const Seen& shape : allShapes) {
        if (shape.shapeType != LyN::Motion::Shape::kSphere && shape.shapeType != LyN::Motion::Shape::kCapsule) continue;

        auto& shapeClass = classes[{shape.bodyType, shape.shapeType, shape.group, shape.rules}];
        shapeClass.first++;
        if (shapeClass.second.empty()) shapeClass.second = shape.file;
    }

    std::printf("classes of round shapes: %zu\n", classes.size());
    for (const auto& [shapeClass, example] : classes)
        std::printf("  %-9s %-7s group %2u rules %#llx: %zu (%s)\n", bodyName(shapeClass.bodyType),
                    shapeName(shapeClass.shapeType), shapeClass.group, (unsigned long long)shapeClass.rules,
                    example.first, example.second.c_str());

    // Every other shape's class too (anything may stand against a round shape), for the pair test
    std::map<Class, std::pair<size_t, std::string>> others;
    for (const Seen& shape : allShapes) {
        auto& shapeClass = others[{shape.bodyType, shape.shapeType, shape.group, shape.rules}];
        shapeClass.first++;
        if (shapeClass.second.empty()) shapeClass.second = shape.file;
    }

    size_t reachable = 0;
    std::map<std::string, size_t> byPair;
    for (const auto& [firstClass, firstExample] : classes) {
        for (const auto& [secondClass, secondExample] : classes) {
            if (firstClass.shapeType > secondClass.shapeType) continue;
            if (firstClass.shapeType == secondClass.shapeType &&
                std::tie(firstClass.bodyType, firstClass.group) > std::tie(secondClass.bodyType, secondClass.group))
                continue;

            Seen firstShape;
            Seen secondShape;
            firstShape.bodyType = firstClass.bodyType;
            firstShape.group = firstClass.group;
            firstShape.rules = firstClass.rules;
            secondShape.bodyType = secondClass.bodyType;
            secondShape.group = secondClass.group;
            secondShape.rules = secondClass.rules;
            if (!mayPair(firstShape, secondShape)) continue;

            reachable++;
            std::printf("PAIR %s %s g%u (%s) x %s %s g%u (%s)\n", bodyName(firstClass.bodyType),
                        shapeName(firstClass.shapeType), firstClass.group, firstExample.second.c_str(),
                        bodyName(secondClass.bodyType), shapeName(secondClass.shapeType), secondClass.group,
                        secondExample.second.c_str());
        }
    }

    std::printf("round-shape class pairs that can meet: %zu\n", reachable);

    // The zones' overlaps against meshes (docs/formats/motion_library.md 8.5: a zone's detecting shape
    // against any detecting shape of another body, the pair's vt+4, whose mesh routines are the
    // sphere's 0x91C940, the box's 0x91E730, the capsule's 0x920770 and the hull's 0x924E20): by the
    // zone's kind and shape type, the mesh's body kind and group, when the groups' rules let them meet
    std::map<std::string, std::pair<size_t, std::string>> zoneMeshes;
    for (const Seen& zone : allShapes) {
        if (zone.bodyType < LyN::Motion::Body::kFloating || !zone.detects) continue;

        for (const Seen& mesh : allShapes) {
            if (mesh.shapeType != LyN::Motion::Shape::kMesh || !mesh.detects ||
                mesh.bodyType >= LyN::Motion::Body::kFloating)
                continue;
            if (!((zone.rules & (1ull << mesh.group)) || (mesh.rules & (1ull << zone.group)))) continue;

            char key[kZoneKeyLength];
            std::snprintf(key, sizeof key, "%s zone %s vs %s mesh g%u", bodyName(zone.bodyType),
                          shapeName(zone.shapeType), bodyName(mesh.bodyType), mesh.group);

            auto& zoneMesh = zoneMeshes[key];
            zoneMesh.first++;
            if (zoneMesh.second.empty()) zoneMesh.second = zone.file + " x " + mesh.file;
        }
    }

    std::printf("zone shapes against meshes that the groups let meet: %zu classes\n", zoneMeshes.size());
    for (const auto& [name, zoneMesh] : zoneMeshes)
        std::printf("  %-52s %zu (%s)\n", name.c_str(), zoneMesh.first, zoneMesh.second.c_str());

    return 0;
}

int cobCensus(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> visitedKeys;
    std::unordered_set<u32> meshes;
    size_t files = 0;
    std::map<std::string, size_t> counts;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (!hasExtension(entry, ".coi")) continue;
            if (!visitedKeys.insert(entry.key).second) continue;

            LyN::CollisionObject::CobFile cob;
            try {
                cob = LyN::CollisionObject::parseCob(LyN::Resource::Resource(archive->read(entry)));
            } catch (const Gear::LoadError& error) {
                counts["unreadable"]++;
                continue;
            }

            files++;

            // mdf+0xC as the loader leaves it: the file's flags | 2 | 8
            if (cob.mdfFlags & kModifierFlagParentsGround) {
                counts["flag 0x20000 (the character on its ground is parented)"]++;
                std::printf("0x20000: %08X %s (flags %#x, type %u)\n", entry.key, entry.name.c_str(), cob.mdfFlags,
                            cob.type);
            }

            if (cob.mdfFlags & kModifierFlagBit0) counts["flag 0x1"]++;
            if (cob.mdfFlags & kModifierFlagAppliedFromFile) counts["flag 0x4 (applied from the file)"]++;
            if (cob.mdfFlags & kModifierFlagBit10) counts["flag 0x400"]++;
            if (cob.mdfFlags & kModifierFlagBit16) counts["flag 0x10000"]++;
            if (cob.mdfFlags & kModifierFlagBit29) counts["flag 0x20000000"]++;
            counts["type " + std::to_string(cob.type)]++;

            // OT-0002: 0x7BA650 snaps a face normal's components under 1e-5 to 0 in place at its first
            // test; the mesh reaper reads a neighbour's normal, which may not have been tested yet. It
            // matters only for a normal with a component that is tiny and not zero.
            if (cob.geoKey && meshes.insert(cob.geoKey).second) {
                try {
                    auto geometryBytes = library.read(cob.geoKey);
                    if (!geometryBytes) continue;

                    const LyN::K3D::Visual visual =
                        LyN::K3D::parseVisual(LyN::Resource::Resource(std::move(*geometryBytes)));
                    if (visual.type != LyN::K3D::VisualType::Mesh) continue;

                    counts["collision meshes"]++;
                    bool tiny = false;
                    for (const LyN::K3D::Element& element : visual.mesh.elements) {
                        for (const Gear::Vec3& normal : element.faceNormals) {
                            counts["face normals"]++;

                            for (const f32 component : {normal.x, normal.y, normal.z}) {
                                if (component != 0.0f && std::fabs(component) < kTinyNormalComponent) {
                                    counts["normal components in (0, 1e-5)"]++;
                                    tiny = true;
                                }
                            }
                        }
                    }

                    if (tiny) counts["collision meshes with such a component"]++;
                } catch (const std::exception&) {
                    counts["unreadable collision meshes"]++;
                }
            }
        }
    }

    std::printf("%zu .coi\n", files);
    for (const auto& [name, count] : counts) std::printf("  %-60s %zu\n", name.c_str(), count);

    return 0;
}

namespace {

bool isWanted(const std::vector<u32>& ids, u32 id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

}  // namespace

void gmatCensus(const LyN::BigFile::Library& library, const LyN::CollisionObject::World& world,
                const std::vector<LyN::K3D::SceneMotionObject>& objects, const std::vector<u32>& ids) {
    // The collision meshes: a DYN contact's report carries the triangle's id only when its COB's .gml
    // holds it (0x737480: the list's search, else the default record, id −1)
    std::map<u32, size_t> cobTotal;
    size_t cobObjects = 0;
    for (const LyN::CollisionObject::Instance& instance : world.instances) {
        const LyN::CollisionObject::Geometry& geometry = *instance.geometry;
        std::map<u32, size_t> triangleCounts;
        for (u32 elementIndex = 0; elementIndex < geometry.elements.size(); elementIndex++) {
            for (u32 triangleIndex = 0; triangleIndex < geometry.elements[elementIndex].triangles.size();
                 triangleIndex++) {
                const u32 id = LyN::CollisionObject::findMaterial(instance.gml.get(),
                                                                  geometry.materialId(0, elementIndex, triangleIndex))
                                   .id;

                if (isWanted(ids, id)) triangleCounts[id]++;
            }
        }

        if (triangleCounts.empty()) continue;

        cobObjects++;
        std::string line;
        for (const auto& [id, count] : triangleCounts) {
            line += " gmat " + std::to_string(id) + " x" + std::to_string(count);
            cobTotal[id] += count;
        }

        std::printf("cob    %-52s %08X%s\n", instance.name.c_str(), instance.objectKey, line.c_str());
    }

    std::printf("cob    totals:");
    for (u32 id : ids) std::printf(" gmat %u: %zu triangles", id, cobTotal[id]);
    std::printf(" in %zu of %zu collision objects\n", cobObjects, world.instances.size());

    // The MOTION shapes: a ray's hit reads a mesh shape's triangle's id (the .geo's, 0x645280), another
    // shape's own (+0x10, 0xFFFFFFFF for none)
    std::map<u32, size_t> motionTotal;
    std::map<u32, size_t> motionRayHits;
    size_t motionObjects = 0;

    for (const LyN::K3D::SceneMotionObject& object : objects) {
        std::unique_ptr<LyN::Motion::Modifier> modifier;
        try {
            modifier = LyN::Motion::Modifier::load(library, object.mtnKey, object.objectKey);
        } catch (const Gear::LoadError& error) {
            LOG_WARN(Gear::Module::Motion, "motion: %08X of %s: %s", object.mtnKey,
                     library.nameOf(object.objectKey).c_str(), error.what());
            continue;
        }

        std::map<u32, size_t> shapeCounts;
        std::map<u32, size_t> rayHits;
        for (const LyN::Motion::Body& body : modifier->file().bodies) {
            for (const LyN::Motion::Shape& shape : body.shapes) {
                const bool meetsGroundRay = (LyN::Motion::queryFlags(shape) & kGroundRayMask) != 0;
                if (shape.type == LyN::Motion::Shape::kMesh) {
                    const std::shared_ptr<const LyN::Motion::MeshGeometry> meshGeometry =
                        modifier->meshGeometry(shape.geoKey);
                    if (!meshGeometry) continue;

                    for (const auto& element : meshGeometry->materialIds) {
                        for (u16 id : element) {
                            if (!isWanted(ids, id)) continue;

                            shapeCounts[id]++;
                            if (meetsGroundRay) rayHits[id]++;
                        }
                    }
                } else if (isWanted(ids, shape.gameMaterialId)) {
                    shapeCounts[shape.gameMaterialId]++;
                    if (meetsGroundRay) rayHits[shape.gameMaterialId]++;
                }
            }
        }

        if (shapeCounts.empty()) continue;

        motionObjects++;
        std::string line;
        for (const auto& [id, count] : shapeCounts) {
            line += " gmat " + std::to_string(id) + " x" + std::to_string(count) + " (ray " +
                    std::to_string(rayHits[id]) + ")";
            motionTotal[id] += count;
            motionRayHits[id] += rayHits[id];
        }

        std::printf("motion %-52s %08X%s\n", library.nameOf(object.objectKey).c_str(), object.objectKey, line.c_str());
    }

    std::printf("motion totals:");
    for (u32 id : ids)
        std::printf(" gmat %u: %zu triangles or shapes, %zu the ground ray meets", id, motionTotal[id],
                    motionRayHits[id]);
    std::printf(" in %zu of %zu MOTION components\n", motionObjects, objects.size());
}

namespace {

// The query mask 0x724BB0 gives a body's box query: 0x1000, and 0x20000 as well when one of its shapes is
// in group 12 or 1 (the shape wrapper's vt+0x38: the group's highest bit; the ragdoll swap 4 <-> 5 doesn't
// reach them)
u64 queryMaskOf(const LyN::Motion::Body& body) {
    for (const LyN::Motion::Shape& shape : body.shapes)
        if (shape.collisionGroup == kExtraQueryGroupA || shape.collisionGroup == kExtraQueryGroupB)
            return kBoxQueryMaskWithExtra;

    return kBoxQueryMask;
}

}  // namespace

int motionIgnoreCensus(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> visitedKeys;

    struct Reached {
        std::string file;
        u32 type = 0;
        u64 mask = 0;
        size_t shapes = 0;
    };

    std::vector<Reached> reached;
    std::map<std::string, size_t> asks;                       // by body type and mask
    std::map<std::string, std::set<std::string>> filesByKind;  // the files by their kind of body

    // The shapes a query can find: those whose query flags (as the loader gives them) share a bit with a
    // mask, by their body's type and group
    std::map<std::string, size_t> found1000;
    std::map<std::string, size_t> found21000;
    size_t filesWith = 0;
    size_t filesAll = 0;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (!hasExtension(entry, ".mtn")) continue;
            if (!visitedKeys.insert(entry.key).second) continue;

            LyN::Motion::File motionFile;
            try {
                motionFile = LyN::Motion::parseFile(LyN::Resource::Resource(archive->read(entry)));
            } catch (const Gear::LoadError&) {
                continue;
            }

            filesAll++;
            bool any = false;
            for (const LyN::Motion::Body& body : motionFile.bodies) {
                for (const LyN::Motion::Shape& shape : body.shapes) {
                    const u64 queryFlags = LyN::Motion::queryFlags(shape);

                    char shapeKey[kBodyKeyLength];
                    std::snprintf(shapeKey, sizeof shapeKey, "%-9s group %2u", bodyName(body.type),
                                  shape.collisionGroup);
                    if (queryFlags & kBoxQueryMask) found1000[shapeKey]++;
                    if (queryFlags & kBoxQueryMaskWithExtra) found21000[shapeKey]++;
                }

                if (!(body.flags & kBodyFlagIgnoresOverlaps)) continue;

                any = true;
                Reached reachedBody{entry.name, body.type, queryMaskOf(body), body.shapes.size()};
                reached.push_back(reachedBody);

                char bodyKey[kBodyKeyLength];
                std::snprintf(bodyKey, sizeof bodyKey, "%-9s asks %#llx", bodyName(body.type),
                              (unsigned long long)reachedBody.mask);
                asks[bodyKey]++;
                filesByKind[bodyName(body.type)].insert(entry.name);
            }

            if (any) filesWith++;
        }
    }

    std::printf("%zu .mtn files, %zu with a body of the .mtn flag 0x800 (wrapper flag 0x2000), %zu such bodies\n",
                filesAll, filesWith, reached.size());
    for (const auto& [name, count] : asks) std::printf("  %-28s %zu\n", name.c_str(), count);

    for (const auto& [kind, fileSet] : filesByKind) {
        std::printf("files with %s bodies of the flag: %zu\n", kind.c_str(), fileSet.size());

        size_t shown = 0;
        for (const std::string& file : fileSet) {
            if (shown++ >= kShownIgnoreFiles) break;
            std::printf("    %s\n", file.c_str());
        }
    }

    std::printf("shapes a 0x1000 query finds (query flags & 0x1000), by body and group:\n");
    for (const auto& [key, count] : found1000) std::printf("  %s: %zu\n", key.c_str(), count);

    std::printf("shapes a 0x21000 query finds (a shape in group 12 or 1 asks 0x20000 too):\n");
    for (const auto& [key, count] : found21000) std::printf("  %s: %zu\n", key.c_str(), count);

    return 0;
}

}  // namespace Host::Tools
