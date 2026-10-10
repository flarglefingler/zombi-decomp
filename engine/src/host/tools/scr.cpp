// Inspect every shipped SCR resource with the engine's reader. The evaluator is checked separately.
#include <array>
#include <bit>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include "big/archive.h"
#include "scr/format.h"
#include "scr/evaluator.h"
#include "scr/program.h"

namespace {

int vmCheck() {
    scr::Variables variables;
    variables.bufferSize = 4;
    scr::Variable value;
    value.position = 0;
    value.size = 4;
    variables.entries.push_back(value);
    scr::Evaluator evaluator(variables);
    const u32 stream[] = {
        0x0BBA0000, 0,                         // localvar0, destination
        0x0BBA0000, 0,                         // localvar0, input
        0x00150000, std::bit_cast<u32>(1.25f), // float literal
        0x0A8D0000,                            // floatplus
        0x09F60000,                            // affect4
        0x00150000, std::bit_cast<u32>(0.5f),  // wait duration
        0x081C0000,
        0,
    };
    const scr::EvalResult result = evaluator.run(stream);
    u32 bits = 0;
    std::memcpy(&bits, evaluator.locals().data(), sizeof(bits));
    if (result.status != scr::EvalResult::Waiting || result.nextWord != 11 ||
        result.waitSeconds != 0.5f || std::bit_cast<f32>(bits) != 1.25f) {
        std::fprintf(stderr, "SCR VM scalar/wait check failed: status %u ip %zu wait %g value %g (%s)\n",
                     result.status, result.nextWord, result.waitSeconds, std::bit_cast<f32>(bits),
                     result.reason.c_str());
        return 1;
    }
    const u32 branch[] = {
        0x0BBA0000, 0,            // destination
        0x00140000, 0,            // false
        0x08340000, 5,            // jump to word 10 when false
        0x00140000, 9,
        0x08350000, 3,            // otherwise jump to affect4
        0x00140000, 2,
        0x09F60000,
        0,
    };
    scr::Evaluator branchEvaluator(variables);
    const scr::EvalResult branchResult = branchEvaluator.run(branch);
    std::memcpy(&bits, branchEvaluator.locals().data(), sizeof(bits));
    if (branchResult.status != scr::EvalResult::Returned || bits != 2) {
        std::fprintf(stderr, "SCR VM branch check failed: status %u value %u (%s)\n",
                     branchResult.status, bits, branchResult.reason.c_str());
        return 1;
    }
    scr::Variables vectorVariables;
    vectorVariables.bufferSize = 12;
    vectorVariables.entries.push_back(scr::Variable{});
    vectorVariables.entries.back().size = 12;
    const std::array<f32, 3> start = {1.0f, 2.0f, 3.0f};
    vectorVariables.initial.resize(12);
    std::memcpy(vectorVariables.initial.data(), start.data(), 12);
    scr::Evaluator vectorEvaluator(vectorVariables);
    const u32 vectorStream[] = {
        0x0BBA0000, 0,                         // vector destination
        0x0BBA0000, 0,                         // vector value
        0x00150000, std::bit_cast<u32>(2.0f), // scalar
        0x0AF40000,                            // vecmul1
        0x0AF90000,                            // vecplusaffect
        0,
    };
    const scr::EvalResult vectorResult = vectorEvaluator.run(vectorStream);
    std::array<f32, 3> transformed{};
    std::memcpy(transformed.data(), vectorEvaluator.locals().data(), 12);
    if (vectorResult.status != scr::EvalResult::Returned ||
        transformed != std::array<f32, 3>{3.0f, 6.0f, 9.0f}) {
        std::fprintf(stderr, "SCR VM vector check failed: status %u components %g,%g,%g (%s)\n",
                     vectorResult.status, transformed[0], transformed[1], transformed[2],
                     vectorResult.reason.c_str());
        return 1;
    }
    scr::Variables globals;
    globals.bufferSize = 80;
    globals.initial.resize(80);
    const u32 itemValue = 7;
    std::memcpy(globals.initial.data() + 32 + 3 * 4, &itemValue, 4);
    scr::Evaluator globalEvaluator(variables, &globals);
    const u32 globalStream[] = {
        0x0BBA0000, 0, // local destination
        0x00140000, 3, // array index
        0x0C1F0000, 32, 48, 12, // 0x6F7970: 48 bytes / 12 entries = 4 bytes each
        0x09F60000,
        0,
    };
    const scr::EvalResult globalResult = globalEvaluator.run(globalStream);
    std::memcpy(&bits, globalEvaluator.locals().data(), sizeof(bits));
    if (globalResult.status != scr::EvalResult::Returned || bits != 7) {
        std::fprintf(stderr, "SCR VM global array check failed: status %u value %u (%s)\n",
                     globalResult.status, bits, globalResult.reason.c_str());
        return 1;
    }
    std::printf("SCR VM scalar/wait/branch/vector/global check: 1.25, 0.5 s, 2, 3/6/9, array[3]=7\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--vm-check") return vmCheck();
    if (argc != 3 || std::string(argv[2]) != "--check") {
        std::fprintf(stderr, "usage: zd_scr <Data dir> --check\n");
        return 2;
    }
    try {
        const big::Library library{std::filesystem::path(argv[1])};
        std::array<unsigned, 6> counts{};
        unsigned graphs = 0;
        size_t linkedCalls = 0;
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
                        case 2: {
                            const scr::Program program = scr::Program::load(library, entry.key);
                            linkedCalls += program.linkedCalls;
                            ++graphs;
                            break;
                        }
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
        std::printf("SCR resources: ERU %u MDL %u INS %u EFG %u EFL %u EFC %u; %u instance graphs, %zu linked calls\n",
                    counts[0], counts[1], counts[2], counts[3], counts[4], counts[5], graphs,
                    linkedCalls);
        return counts == std::array<unsigned, 6>{36, 23, 23, 15, 3, 6} && graphs == 23 &&
               linkedCalls == 518 ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "zd_scr: %s\n", e.what());
        return 1;
    }
}
