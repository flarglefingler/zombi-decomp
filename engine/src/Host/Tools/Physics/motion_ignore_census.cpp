#include "Tools/Physics/motion_ignore_census.h"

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
