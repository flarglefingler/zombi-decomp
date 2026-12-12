#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <string>

#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/Shader/SpirvFinish.h"
#include "Render/Vulkan/Shader/SpirvReflection.h"

// ShaderLibrary: the finished SPIR-V of the build, loaded entry point by entry point on first use.
//
// Each HLSL library of the game (`shaders/<dir>/<name>.hlsl`) is a folder here, and each of its entry points two files:
// `<root>/<library>/<entry>.spv`, the module `zd_spirv_finish` wrote (SpirvFinish.h), and `<entry>.finish`, what it did and
// what the backend must know (the baked samplers, the subgroup size to ask for). `<root>` is `shaders/vulkan` in the build
// folder (Vulkan.cmake writes them), the Vulkan twin of the Metal chain's `shaders/<library>.metallib`.
//
// An entry is read and reflected once and kept for the life of the library: the pipelines and the descriptor layouts hold
// pointers to it. Nothing is finished at load time: the invariant position, the Pow guard and the baked samplers belong to
// the build, not to the loader (vulkan-backend.md 3.6), so a module that was not finished is refused.

namespace Host::Render::Vulkan {

struct ShaderEntry {
    std::string library;  // "zd/core/gamma"
    std::string name;  // "ps_DisplayGamma"
    VkShaderStageFlagBits stage = VK_SHADER_STAGE_VERTEX_BIT;
    VkShaderModule module = VK_NULL_HANDLE;
    ShaderReflection reflection;
    FinishReport finish;
    std::filesystem::path file;  // the .spv, for a message

    // The baked sampler of a set-2 register, or null: the sampler the entry's layout makes immutable
    const BakedSampler* bakedSampler(u32 binding) const;
};

class ShaderLibrary {
public:
    void create(Context& context, const std::filesystem::path& root, const std::filesystem::path& overrides = {});
    void destroy();

    // The entry point, loaded on first use; null with `error` set when a file is missing or invalid, the module was not
    // finished, or the device cannot run it (Float16 without shaderFloat16)
    const ShaderEntry* load(const std::string& library, const std::string& entry, std::string& error);

    size_t loaded() const { return entries_.size(); }
    const std::filesystem::path& root() const { return root_; }

private:
    Context* context_ = nullptr;
    std::filesystem::path root_, overrides_;
    std::map<std::string, std::unique_ptr<ShaderEntry>> entries_;  // by "library/entry"
};

}  // namespace Host::Render::Vulkan
