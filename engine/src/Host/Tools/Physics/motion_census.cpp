#include "Tools/Physics/motion_census.h"

#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "Motion/collision_group.h"
#include "Motion/MotionSetup/File.h"
#include "Resource/ResourceContainer.h"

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

}  // namespace Host::Tools
