// The finished shaders of the build (ShaderLibrary.h).
#include "Render/Vulkan/Shader/ShaderLibrary.h"

#include <fstream>
#include <sstream>

#include "Render/Vulkan/Shader/SpirvModule.h"

namespace Host::Render::Vulkan {

const BakedSampler* ShaderEntry::bakedSampler(u32 binding) const {
    for (const BakedSampler& sampler : finish.bakedSamplers) {
        if (sampler.binding == binding) return &sampler;
    }
    return nullptr;
}

void ShaderLibrary::create(Context& context, const std::filesystem::path& root,
                           const std::filesystem::path& overrides) {
    overrides_ = overrides;
    context_ = &context;
    root_ = root;
}

void ShaderLibrary::destroy() {
    if (context_) {
        for (auto& [key, entry] : entries_) {
            if (entry->module) context_->functions.vkDestroyShaderModule(context_->device, entry->module, nullptr);
        }
    }
    entries_.clear();
    context_ = nullptr;
}

const ShaderEntry* ShaderLibrary::load(const std::string& library, const std::string& entryName, std::string& error) {
    const std::string key = library + "/" + entryName;
    if (const auto found = entries_.find(key); found != entries_.end()) return found->second.get();

    auto entry = std::make_unique<ShaderEntry>();
    entry->library = library;
    entry->name = entryName;
    entry->file = root_ / library / (entryName + ".spv");
    if (!overrides_.empty()) {
        const auto alternative = overrides_ / library / (entryName + ".spv");
        if (std::filesystem::exists(alternative)) entry->file = alternative;
    }
    std::vector<u32> words = readSpirv(entry->file);
    if (words.empty()) {
        error = "cannot read the finished shader " + entry->file.string() +
                " (is the build's zd_vulkan_shaders target built?)";
        return nullptr;
    }
    std::filesystem::path sidecar = entry->file;
    sidecar.replace_extension(".finish");
    std::ifstream finishFile(sidecar);
    std::stringstream finishText;
    finishText << finishFile.rdbuf();
    if (!finishFile || !FinishReport::parse(finishText.str(), entry->finish)) {
        error = "no finishing report " + sidecar.string() + ": the module was not finished by zd_spirv_finish";
        return nullptr;
    }
    if (!reflectSpirv(words, entry->reflection, error)) {
        error = entry->file.string() + ": " + error;
        return nullptr;
    }
    if (entry->finish.executionModel != entry->reflection.executionModel) {
        error = sidecar.string() + " belongs to another module than " + entry->file.string();
        return nullptr;
    }
    // A vertex stage is Invariant unless the build flagged it noinvariant, which the report says: a vertex stage whose
    // report claims invariance must have it
    if (entry->finish.invariantMarked != positionIsInvariant(words)) {
        error = entry->file.string() + ": the report and the module disagree about the invariant position";
        return nullptr;
    }
    switch (entry->reflection.executionModel) {
        case 0:
            entry->stage = VK_SHADER_STAGE_VERTEX_BIT;
            break;
        case 4:
            entry->stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            break;
        case 5:
            entry->stage = VK_SHADER_STAGE_COMPUTE_BIT;
            break;
        default:
            error = entry->file.string() + ": an execution model the backend does not use";
            return nullptr;
    }
    if (entry->reflection.usesFloat16 && !context_->report.shaderFloat16) {
        error =
            entry->file.string() +
            " needs shaderFloat16, which the device lacks: its library has a 32-bit variant (vulkan-backend.md 3.6)";
        return nullptr;
    }
    if (entry->reflection.highestSet >= kDescriptorSetCount) {
        error = entry->file.string() + " uses a descriptor set above 3: the HLSL macros give four";
        return nullptr;
    }
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = words.size() * sizeof(u32);
    info.pCode = words.data();
    if (context_->functions.vkCreateShaderModule(context_->device, &info, nullptr, &entry->module) != VK_SUCCESS) {
        error = "vkCreateShaderModule failed for " + entry->file.string();
        return nullptr;
    }
    return (entries_[key] = std::move(entry)).get();
}

}  // namespace Host::Render::Vulkan
