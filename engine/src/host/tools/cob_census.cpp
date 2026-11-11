#include "tools/cob_census.h"

#include <cstdio>
#include <map>
#include <string>
#include <unordered_set>

#include "big/archive.h"
#include "cob/cob.h"
#include "core/log.h"
#include "res/resource.h"

namespace tools {

int cobCensus(const big::Library& lib) {
    std::unordered_set<u32> seen;
    size_t files = 0;
    std::map<std::string, size_t> counts;
    for (const auto& archive : lib.archives()) {
        for (const big::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".coi") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            cob::CobFile c;
            try {
                c = cob::parseCob(res::Resource(archive->read(e)));
            } catch (const core::LoadError& err) {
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
        }
    }
    std::printf("%zu .coi\n", files);
    for (const auto& [name, n] : counts) std::printf("  %-60s %zu\n", name.c_str(), n);
    return 0;
}

}  // namespace tools
