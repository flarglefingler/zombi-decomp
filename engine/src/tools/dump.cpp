// zd_dump <Data dir> <key hex>...
// Prints name, size and FNV-1a hash of each file, for comparing with the Python tools.
// zd_dump <Data dir> --check-lights
// Parses every .lig in the game and prints totals.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <unordered_set>

#include "big/archive.h"
#include "core/log.h"
#include "k3d/light.h"

static int checkLights(const big::Library& lib) {
    std::unordered_set<u32> seen;
    size_t ok = 0, failed = 0, live = 0, probes = 0;
    std::map<unsigned, size_t> types;
    for (const auto& archive : lib.archives()) {
        for (const big::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".lig") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            try {
                k3d::Light l = k3d::parseLight(res::Resource(archive->read(e)));
                ok++;
                live += l.live();
                types[unsigned(l.type)]++;
                if (l.probeCloud) probes += l.probeCloud->probes.size();
            } catch (const core::LoadError& err) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), err.what());
            }
        }
    }
    std::printf("lights: %zu parsed, %zu failed, %zu live, %zu SH probes; by type:", ok, failed, live, probes);
    for (auto [t, n] : types) std::printf(" %u:%zu", t, n);
    std::printf("\n");
    return failed ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: zd_dump <Data dir> <key hex>...\n");
        return 2;
    }
    big::Library lib(argv[1]);
    LOG_INFO("%zu archives, %zu keys", lib.archiveCount(), lib.keyCount());
    if (std::strcmp(argv[2], "--check-lights") == 0) return checkLights(lib);
    for (int i = 2; i < argc; i++) {
        u32 key = u32(std::strtoul(argv[i], nullptr, 16));
        try {
            auto data = lib.read(key);
            if (!data) {
                std::printf("%08X  (not found)\n", key);
                continue;
            }
            u64 h = 0xcbf29ce484222325ull;
            for (u8 b : *data) h = (h ^ b) * 0x100000001b3ull;
            std::printf("%08X  %-48s %9zu  fnv=%016llx\n", key, lib.nameOf(key).c_str(), data->size(),
                        (unsigned long long)h);
        } catch (const core::LoadError& e) {
            std::printf("%08X  error: %s\n", key, e.what());
        }
    }
    return 0;
}
