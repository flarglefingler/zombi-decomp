// zd_spirv_finish, the finishing step of the Vulkan shader build (docs/after-finishing/vulkan-backend.md, 3.6): the SPIR-V
// glslang made in, the SPIR-V the backend loads out, and a `.finish` file beside it that says what was done. The Vulkan twin
// of zd_spirv_to_msl (Host/Tools/SpirvToMsl): a build tool, not shipped, and the same flags for the same things.
//
//   zd_spirv_finish in.spv out.spv [--no-invariant] [--subgroup N] [--samplers file.hlsl]...
//       out.spv is written, and out.finish beside it (Render/Vulkan/Shader/SpirvFinish.h says what each does)
//   zd_spirv_finish --reflect file.spv
//       prints the entry point's resources, one line each, for the headless check (tools/check_vulkan_spirv.py)
//
// Exit status 0 on success. Nothing here needs a Vulkan driver.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "Render/Vulkan/Shader/BakedSampler.h"
#include "Render/Vulkan/Shader/SpirvFinish.h"
#include "Render/Vulkan/Shader/SpirvModule.h"
#include "Render/Vulkan/Shader/SpirvReflection.h"

using namespace Host::Render::Vulkan;
namespace fs = std::filesystem;

namespace {

int fail(const std::string& what) {
    std::fprintf(stderr, "zd_spirv_finish: %s\n", what.c_str());
    return 1;
}

int reflectFile(const fs::path& file) {
    const std::vector<u32> words = readSpirv(file);
    if (words.empty()) return fail("cannot read " + file.string());
    ShaderReflection reflection;
    std::string error;
    if (!reflectSpirv(words, reflection, error)) return fail(file.string() + ": " + error);
    std::printf("entry %s model %d local %u %u %u float16 %d subgroup %d push %d invariant %d\n",
                reflection.entryPoint.c_str(), reflection.executionModel, reflection.localSize[0],
                reflection.localSize[1], reflection.localSize[2], reflection.usesFloat16,
                reflection.usesSubgroupOperations, reflection.usesPushConstants, positionIsInvariant(words));
    for (const ReflectedBinding& binding : reflection.bindings) {
        std::printf("binding set %u binding %u kind %s count %u size %u runtime %d input %u\n", binding.set,
                    binding.binding, describe(binding.kind), binding.count, binding.blockSize, binding.runtimeArray,
                    binding.inputAttachmentIndex);
    }
    for (const ReflectedSpecialization& specialization : reflection.specializations)
        std::printf("spec id %u bytes %u bool %d\n", specialization.specId, specialization.bytes,
                    specialization.isBool);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 3 && !std::strcmp(argv[1], "--reflect")) return reflectFile(argv[2]);
    if (argc < 3)
        return fail("usage: zd_spirv_finish in.spv out.spv [--no-invariant] [--subgroup N] [--samplers file.hlsl]...");
    FinishOptions options;
    for (int i = 3; i < argc; i++) {
        if (!std::strcmp(argv[i], "--no-invariant")) {
            options.invariantPosition = false;
        } else if (!std::strcmp(argv[i], "--subgroup") && i + 1 < argc) {
            options.requiredSubgroupSize = u32(std::atoi(argv[++i]));
        } else if (!std::strcmp(argv[i], "--samplers") && i + 1 < argc) {
            const std::vector<BakedSampler> lines = readSamplerLines(argv[++i]);
            options.samplerLines.insert(options.samplerLines.end(), lines.begin(), lines.end());
        } else {
            return fail(std::string("unknown option ") + argv[i]);
        }
    }
    std::vector<u32> words = readSpirv(argv[1]);
    if (words.empty()) return fail(std::string("cannot read ") + argv[1]);
    FinishReport report;
    std::string error;
    if (!finishSpirv(words, options, report, error)) return fail(std::string(argv[1]) + ": " + error);
    const fs::path out = argv[2];
    if (!writeSpirv(out, words)) return fail("cannot write " + out.string());
    fs::path sidecar = out;
    sidecar.replace_extension(".finish");
    FILE* file = std::fopen(sidecar.string().c_str(), "w");
    if (!file) return fail("cannot write " + sidecar.string());
    const std::string text = report.toText();
    std::fwrite(text.data(), 1, text.size(), file);
    std::fclose(file);
    return 0;
}
