// zd_dump <Data dir> <key hex>...
// Prints name, size and FNV-1a hash of each file, for comparing with the Python tools.

#include <cstdio>
#include <cstdlib>

#include "big/archive.h"
#include "core/log.h"

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: zd_dump <Data dir> <key hex>...\n");
        return 2;
    }
    big::Library lib(argv[1]);
    LOG_INFO("%zu archives, %zu keys", lib.archiveCount(), lib.keyCount());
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
