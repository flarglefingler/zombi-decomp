#include "Tools/Physics/Censuses.h"


#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>
#include <cmath>
#include <algorithm>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "Motion/HitSurface.h"
#include "Motion/MotionSetup/File.h"
#include "Resource/ResourceContainer.h"
#include "CollisionObject/COB.h"
#include "K3D/Visual/Visual.h"
#include "CollisionObject/CollisionModifier.h"
#include "K3D/Scene.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"

// Censuses (source): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   motion_census.cpp             (no class of its own)
//   cob_census.cpp                (no class of its own)
//   gmat_census.cpp               (no class of its own)
//   motion_ignore_census.cpp      (no class of its own)

namespace Host::Tools {

namespace {

const char* bodyName(u32 t) {
    static const char* names[] = {"static", "dynamic", "keyframed", "floating", "repulsive", "door"};
    return t < 6 ? names[t] : "?";
}

const char* shapeName(u32 t) {
    static const char* names[] = {"sphere", "box", "capsule", "mesh", "hull"};
    return t < 5 ? names[t] : "?";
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
    u32 localGroup = 0, localRules = 0;
    bool ccd = false;
    bool detects = true;
};

bool moves(const Seen& s) {
    return s.bodyType == LyN::Motion::Body::kDynamic || s.bodyType == LyN::Motion::Body::kKeyframed;
}

// 0x914970: neither of two static or keyframed bodies pairs, and a zone pairs with anything; here only
// the solid bodies (types 0..2) are compared. 0x88B750: the groups' rules.
bool mayPair(const Seen& a, const Seen& b) {
    if (a.bodyType > LyN::Motion::Body::kKeyframed || b.bodyType > LyN::Motion::Body::kKeyframed) return false;
    if (!a.detects || !b.detects) return false;
    const bool aStaticLike = a.bodyType != LyN::Motion::Body::kDynamic;
    const bool bStaticLike = b.bodyType != LyN::Motion::Body::kDynamic;
    if (aStaticLike && bStaticLike) return false;

    return (a.rules & (1ull << b.group)) || (b.rules & (1ull << a.group));
}

}  // namespace

int motionCensus(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    std::vector<Seen> all;
    std::map<std::string, size_t> counts;
    std::map<std::string, std::set<std::string>> ccdFiles;
    std::map<std::string, std::set<std::string>> flagFiles;  // body flags 0x2 and 0x1000: the files that set them

    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".mtn") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            LyN::Motion::File f;
            try {
                f = LyN::Motion::parseFile(LyN::Resource::Resource(archive->read(e)));
            } catch (const Gear::LoadError&) {
                continue;
            }

            for (const LyN::Motion::Body& b : f.bodies) {
                // The body flags whose meaning isn't decoded (docs/formats/motion.md 9, 2): 0x2, 0x1000, and
                // any bit beyond the documented ones (0x1, 0x4, 0x8, 0x20, 0x40, 0x80, 0x400, 0x800, 0x2000)
                if (b.flags & 0x2) counts["body flag 0x2 (wrapper flag 4)"]++;
                if (b.flags & 0x1000) counts["body flag 0x1000 (library +0x6E bit 6)"]++;
                if (b.flags & ~0x3CEFu) counts["body flag outside the documented ones and 0x2, 0x1000"]++;
                if (b.flags & 0x2) flagFiles["0x2"].insert(e.name);
                if (b.flags & 0x1000) flagFiles["0x1000"].insert(e.name);
                for (const LyN::Motion::Shape& s : b.shapes) {
                    Seen x;
                    x.file = e.name;
                    x.bodyType = b.type;
                    x.shapeType = s.type;
                    x.group = s.collisionGroup;
                    x.rules = LyN::Motion::collisionRules(s);
                    x.localGroup = s.localGroup;
                    x.localRules = s.localRules;
                    x.ccd = (s.flags & 4) != 0;
                    x.detects = !(s.flags & 1);
                    all.push_back(x);
                    if (x.ccd && b.type != LyN::Motion::Body::kStatic && s.type <= LyN::Motion::Shape::kCapsule) {
                        counts[std::string("CCD shape (flag 0x4 -> entry 0x10): ") + bodyName(b.type) + " " +
                               shapeName(s.type)]++;
                        ccdFiles[std::string(bodyName(b.type)) + " " + shapeName(s.type)].insert(e.name);
                    }

                    if (b.type == LyN::Motion::Body::kDynamic || b.type == LyN::Motion::Body::kKeyframed)
                        counts[std::string("moving ") + shapeName(s.type) + " (" + bodyName(b.type) + ")"]++;

                    // the group swap 4 <-> 5 (0x7A0320) of a body that is keyframed at creation and
                    // dynamic later; the files' own group is the first
                    if (b.type == LyN::Motion::Body::kKeyframed && s.collisionGroup == 5) {
                        Seen y = x;
                        y.bodyType = LyN::Motion::Body::kDynamic;
                        y.group = 4;
                        y.rules = LyN::Motion::groupRules(4);
                        all.push_back(y);
                    }
                }
            }
        }
    }

    std::printf("shapes: %zu\n", all.size());
    for (const auto& [name, n] : counts) std::printf("  %-64s %zu\n", name.c_str(), n);
    for (const auto& [flag, files] : flagFiles) {
        std::printf("body flag %s files: %zu\n", flag.c_str(), files.size());
        size_t shown = 0;
        for (const std::string& f : files) {
            if (shown++ >= (flag == "0x2" ? 40u : 12u)) break;
            std::printf("    %s\n", f.c_str());
        }
    }

    for (const auto& [kind, files] : ccdFiles) {
        std::printf("CCD files (%s): %zu\n", kind.c_str(), files.size());
        size_t shown = 0;
        for (const std::string& f : files) {
            if (shown++ >= 12) break;
            std::printf("    %s\n", f.c_str());
        }
    }

    // The pairs of round shapes that can meet: by (body kind, shape type, group) classes, since only
    // the classes decide. A class pair lists how many shapes are in each and an example file each.
    struct Class {
        u32 bodyType, shapeType, group;
        u64 rules;
        bool operator<(const Class& o) const {
            return std::tie(bodyType, shapeType, group, rules) < std::tie(o.bodyType, o.shapeType, o.group, o.rules);
        }
    };

    std::map<Class, std::pair<size_t, std::string>> classes;
    for (const Seen& s : all) {
        if (s.shapeType != LyN::Motion::Shape::kSphere && s.shapeType != LyN::Motion::Shape::kCapsule) continue;
        auto& c = classes[{s.bodyType, s.shapeType, s.group, s.rules}];
        c.first++;
        if (c.second.empty()) c.second = s.file;
    }

    std::printf("classes of round shapes: %zu\n", classes.size());
    for (const auto& [c, n] : classes)
        std::printf("  %-9s %-7s group %2u rules %#llx: %zu (%s)\n", bodyName(c.bodyType), shapeName(c.shapeType),
                    c.group, (unsigned long long)c.rules, n.first, n.second.c_str());

    // Every other shape's class too (anything may stand against a round shape), for the pair test
    std::map<Class, std::pair<size_t, std::string>> others;
    for (const Seen& s : all) {
        auto& c = others[{s.bodyType, s.shapeType, s.group, s.rules}];
        c.first++;
        if (c.second.empty()) c.second = s.file;
    }

    size_t reachable = 0;
    std::map<std::string, size_t> byPair;
    for (const auto& [a, an] : classes) {
        for (const auto& [b, bn] : classes) {
            if (a.shapeType > b.shapeType) continue;
            if (a.shapeType == b.shapeType && std::tie(a.bodyType, a.group) > std::tie(b.bodyType, b.group)) continue;
            Seen x, y;
            x.bodyType = a.bodyType, x.group = a.group, x.rules = a.rules;
            y.bodyType = b.bodyType, y.group = b.group, y.rules = b.rules;
            if (!mayPair(x, y)) continue;
            reachable++;
            std::printf("PAIR %s %s g%u (%s) x %s %s g%u (%s)\n", bodyName(a.bodyType), shapeName(a.shapeType), a.group,
                        an.second.c_str(), bodyName(b.bodyType), shapeName(b.shapeType), b.group, bn.second.c_str());
        }
    }

    std::printf("round-shape class pairs that can meet: %zu\n", reachable);

    // The zones' overlaps against meshes (docs/formats/motion_library.md 8.5: a zone's detecting shape
    // against any detecting shape of another body, the pair's vt+4, whose mesh routines are the
    // sphere's 0x91C940, the box's 0x91E730, the capsule's 0x920770 and the hull's 0x924E20): by the
    // zone's kind and shape type, the mesh's body kind and group, when the groups' rules let them meet
    std::map<std::string, std::pair<size_t, std::string>> zoneMeshes;
    for (const Seen& z : all) {
        if (z.bodyType < LyN::Motion::Body::kFloating || !z.detects) continue;
        for (const Seen& m : all) {
            if (m.shapeType != LyN::Motion::Shape::kMesh || !m.detects || m.bodyType >= LyN::Motion::Body::kFloating)
                continue;
            if (!((z.rules & (1ull << m.group)) || (m.rules & (1ull << z.group)))) continue;
            char key[160];
            std::snprintf(key, sizeof key, "%s zone %s vs %s mesh g%u", bodyName(z.bodyType), shapeName(z.shapeType),
                          bodyName(m.bodyType), m.group);
            auto& c = zoneMeshes[key];
            c.first++;
            if (c.second.empty()) c.second = z.file + " x " + m.file;
        }
    }

    std::printf("zone shapes against meshes that the groups let meet: %zu classes\n", zoneMeshes.size());
    for (const auto& [name, c] : zoneMeshes) std::printf("  %-52s %zu (%s)\n", name.c_str(), c.first, c.second.c_str());
    return 0;
}

int cobCensus(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    std::unordered_set<u32> meshes;
    size_t files = 0;
    std::map<std::string, size_t> counts;

    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".coi") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            LyN::CollisionObject::CobFile c;
            try {
                c = LyN::CollisionObject::parseCob(LyN::Resource::Resource(archive->read(e)));
            } catch (const Gear::LoadError& err) {
                counts["unreadable"]++;
                continue;
            }

            files++;

            // mdf+0xC as the loader leaves it: the file's flags | 2 | 8
            if (c.mdfFlags & 0x20000) {
                counts["flag 0x20000 (the character on its ground is parented)"]++;
                std::printf("0x20000: %08X %s (flags %#x, type %u)\n", e.key, e.name.c_str(), c.mdfFlags, c.type);
            }

            if (c.mdfFlags & 1) counts["flag 0x1"]++;
            if (c.mdfFlags & 4) counts["flag 0x4 (applied from the file)"]++;
            if (c.mdfFlags & 0x400) counts["flag 0x400"]++;
            if (c.mdfFlags & 0x10000) counts["flag 0x10000"]++;
            if (c.mdfFlags & 0x20000000) counts["flag 0x20000000"]++;
            counts["type " + std::to_string(c.type)]++;

            // OT-0002: 0x7BA650 snaps a face normal's components under 1e-5 to 0 in place at its first
            // test; the mesh reaper reads a neighbour's normal, which may not have been tested yet. It
            // matters only for a normal with a component that is tiny and not zero.
            if (c.geoKey && meshes.insert(c.geoKey).second) {
                try {
                    auto geo = lib.read(c.geoKey);
                    if (!geo) continue;
                    const LyN::K3D::Visual visual = LyN::K3D::parseVisual(LyN::Resource::Resource(std::move(*geo)));
                    if (visual.type != LyN::K3D::VisualType::Mesh) continue;
                    counts["collision meshes"]++;
                    bool tiny = false;
                    for (const LyN::K3D::Element& element : visual.mesh.elements)
                        for (const Gear::Vec3& n : element.faceNormals) {
                            counts["face normals"]++;
                            for (const f32 v : {n.x, n.y, n.z})
                                if (v != 0.0f && std::fabs(v) < 1e-5f) {
                                    counts["normal components in (0, 1e-5)"]++;
                                    tiny = true;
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
    for (const auto& [name, n] : counts) std::printf("  %-60s %zu\n", name.c_str(), n);
    return 0;
}

namespace {

bool wanted(const std::vector<u32>& ids, u32 id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

// The player's ground ray (0x102A8CF0: the query mask 0x801) answers for a shape whose query flags
// share a bit with it (Motion/HitSurface.h)
constexpr u64 kGroundRayMask = 0x801;

}  // namespace

void gmatCensus(const LyN::BigFile::Library& lib, const LyN::CollisionObject::World& world,
                const std::vector<LyN::K3D::SceneMotionObject>& objects, const std::vector<u32>& ids) {
    // The collision meshes: a DYN contact's report carries the triangle's id only when its COB's .gml
    // holds it (0x737480: the list's search, else the default record, id −1)
    std::map<u32, size_t> cobTotal;
    size_t cobObjects = 0;
    for (const LyN::CollisionObject::Instance& inst : world.instances) {
        const LyN::CollisionObject::Geometry& g = *inst.geometry;
        std::map<u32, size_t> n;
        for (u32 e = 0; e < g.elements.size(); e++) {
            for (u32 t = 0; t < g.elements[e].triangles.size(); t++) {
                const u32 id = LyN::CollisionObject::findMaterial(inst.gml.get(), g.materialId(0, e, t)).id;
                if (wanted(ids, id)) n[id]++;
            }
        }

        if (n.empty()) continue;
        cobObjects++;
        std::string line;
        for (const auto& [id, count] : n) {
            line += " gmat " + std::to_string(id) + " x" + std::to_string(count);
            cobTotal[id] += count;
        }

        std::printf("cob    %-52s %08X%s\n", inst.name.c_str(), inst.objectKey, line.c_str());
    }

    std::printf("cob    totals:");
    for (u32 id : ids) std::printf(" gmat %u: %zu triangles", id, cobTotal[id]);
    std::printf(" in %zu of %zu collision objects\n", cobObjects, world.instances.size());

    // The MOTION shapes: a ray's hit reads a mesh shape's triangle's id (the .geo's, 0x645280), another
    // shape's own (+0x10, 0xFFFFFFFF for none)
    std::map<u32, size_t> mtnTotal, mtnHit;
    size_t mtnObjects = 0;
    for (const LyN::K3D::SceneMotionObject& o : objects) {
        std::unique_ptr<LyN::Motion::Modifier> m;
        try {
            m = LyN::Motion::Modifier::load(lib, o.mtnKey, o.objectKey);
        } catch (const Gear::LoadError& e) {
            LOG_WARN("motion: %08X of %s: %s", o.mtnKey, lib.nameOf(o.objectKey).c_str(), e.what());
            continue;
        }

        std::map<u32, size_t> n, hit;
        for (const LyN::Motion::Body& b : m->file().bodies) {
            for (const LyN::Motion::Shape& s : b.shapes) {
                const bool meets = (LyN::Motion::queryFlags(s) & kGroundRayMask) != 0;
                if (s.type == LyN::Motion::Shape::kMesh) {
                    const std::shared_ptr<const LyN::Motion::MeshGeometry> g = m->meshGeometry(s.geoKey);
                    if (!g) continue;
                    for (const auto& element : g->materialIds) {
                        for (u16 id : element) {
                            if (!wanted(ids, id)) continue;
                            n[id]++;
                            if (meets) hit[id]++;
                        }
                    }
                } else if (wanted(ids, s.gameMaterialId)) {
                    n[s.gameMaterialId]++;
                    if (meets) hit[s.gameMaterialId]++;
                }
            }
        }

        if (n.empty()) continue;
        mtnObjects++;
        std::string line;
        for (const auto& [id, count] : n) {
            line +=
                " gmat " + std::to_string(id) + " x" + std::to_string(count) + " (ray " + std::to_string(hit[id]) + ")";
            mtnTotal[id] += count;
            mtnHit[id] += hit[id];
        }

        std::printf("motion %-52s %08X%s\n", lib.nameOf(o.objectKey).c_str(), o.objectKey, line.c_str());
    }

    std::printf("motion totals:");
    for (u32 id : ids)
        std::printf(" gmat %u: %zu triangles or shapes, %zu the ground ray meets", id, mtnTotal[id], mtnHit[id]);
    std::printf(" in %zu of %zu MOTION components\n", mtnObjects, objects.size());
}

namespace {


// The query mask 0x724BB0 gives a body's box query: 0x1000, and 0x20000 as well when one of its shapes is
// in group 12 or 1 (the shape wrapper's vt+0x38: the group's highest bit; the ragdoll swap 4 <-> 5 doesn't
// reach them)
u64 queryMaskOf(const LyN::Motion::Body& b) {
    for (const LyN::Motion::Shape& s : b.shapes)
        if (s.collisionGroup == 12 || s.collisionGroup == 1) return 0x21000;
    return 0x1000;
}

}  // namespace

int motionIgnoreCensus(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    struct Reached {
        std::string file;
        u32 type = 0;
        u64 mask = 0;
        size_t shapes = 0;
    };

    std::vector<Reached> reached;
    std::map<std::string, size_t> asks;               // by body type and mask
    std::map<std::string, std::set<std::string>> files;  // the files by their kind of body

    // The shapes a query can find: those whose query flags (as the loader gives them) share a bit with a
    // mask, by their body's type and group
    std::map<std::string, size_t> found1000, found21000;
    size_t filesWith = 0, filesAll = 0;
    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".mtn") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            LyN::Motion::File f;
            try {
                f = LyN::Motion::parseFile(LyN::Resource::Resource(archive->read(e)));
            } catch (const Gear::LoadError&) {
                continue;
            }

            filesAll++;
            bool any = false;
            for (const LyN::Motion::Body& b : f.bodies) {
                for (const LyN::Motion::Shape& s : b.shapes) {
                    const u64 q = LyN::Motion::queryFlags(s);
                    char key[96];
                    std::snprintf(key, sizeof key, "%-9s group %2u", bodyName(b.type), s.collisionGroup);
                    if (q & 0x1000) found1000[key]++;
                    if (q & 0x21000) found21000[key]++;
                }

                if (!(b.flags & 0x800)) continue;
                any = true;
                Reached r{e.name, b.type, queryMaskOf(b), b.shapes.size()};
                reached.push_back(r);
                char key[96];
                std::snprintf(key, sizeof key, "%-9s asks %#llx", bodyName(b.type), (unsigned long long)r.mask);
                asks[key]++;
                files[bodyName(b.type)].insert(e.name);
            }

            if (any) filesWith++;
        }
    }

    std::printf("%zu .mtn files, %zu with a body of the .mtn flag 0x800 (wrapper flag 0x2000), %zu such bodies\n",
                filesAll, filesWith, reached.size());
    for (const auto& [name, n] : asks) std::printf("  %-28s %zu\n", name.c_str(), n);
    for (const auto& [kind, set] : files) {
        std::printf("files with %s bodies of the flag: %zu\n", kind.c_str(), set.size());
        size_t shown = 0;
        for (const std::string& f : set) {
            if (shown++ >= 8) break;
            std::printf("    %s\n", f.c_str());
        }
    }

    std::printf("shapes a 0x1000 query finds (query flags & 0x1000), by body and group:\n");
    for (const auto& [k, n] : found1000) std::printf("  %s: %zu\n", k.c_str(), n);
    std::printf("shapes a 0x21000 query finds (a shape in group 12 or 1 asks 0x20000 too):\n");
    for (const auto& [k, n] : found21000) std::printf("  %s: %zu\n", k.c_str(), n);

    return 0;
}

}  // namespace Host::Tools
