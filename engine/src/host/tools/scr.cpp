// Inspect every shipped SCR resource with the engine's reader. The evaluator is checked separately.
#include <array>
#include <cstdio>
#include <filesystem>
#include <string>

#include "big/archive.h"
#include "scr/format.h"

int main(int argc, char** argv) {
    if (argc != 3 || std::string(argv[2]) != "--check") {
        std::fprintf(stderr, "usage: zd_scr <Data dir> --check\n");
        return 2;
    }
    try {
        const big::Library library{std::filesystem::path(argv[1])};
        std::array<unsigned, 6> counts{};
        for (const auto& archive : library.archives()) {
            for (const big::Entry& entry : archive->entries()) {
                if (library.find(entry.key)->entry != &entry) continue;
                const auto dot = entry.name.rfind('.');
                if (dot == std::string::npos) continue;
                const std::string suffix = entry.name.substr(dot);
                int kind = -1;
                if (suffix == ".eru") kind = 0;
                if (suffix == ".mdl") kind = 1;
                if (suffix == ".ins") kind = 2;
                if (suffix == ".efg") kind = 3;
                if (suffix == ".efl") kind = 4;
                if (suffix == ".efc") kind = 5;
                if (kind < 0) continue;
                const auto bytes = library.read(entry.key);
                if (!bytes) throw std::runtime_error("SCR resource not in an archive");
                const res::Resource resource(*bytes);
                try {
                    switch (kind) {
                        case 0: (void)scr::readRuleList(resource); break;
                        case 1: (void)scr::readModel(resource); break;
                        case 2: (void)scr::readInstance(resource); break;
                        case 3:
                        case 4: (void)scr::readProcedureList(resource); break;
                        case 5: (void)scr::readScriptFunction(resource); break;
                    }
                } catch (const std::exception& e) {
                    std::fprintf(stderr, "%08X %s: %s\n", entry.key, entry.name.c_str(), e.what());
                    return 1;
                }
                ++counts[kind];
            }
        }
        std::printf("SCR resources: ERU %u MDL %u INS %u EFG %u EFL %u EFC %u\n",
                    counts[0], counts[1], counts[2], counts[3], counts[4], counts[5]);
        return counts == std::array<unsigned, 6>{36, 23, 23, 15, 3, 6} ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "zd_scr: %s\n", e.what());
        return 1;
    }
}
