// The `//zd:sampler` lines (BakedSampler.h).
#include "Render/Vulkan/Shader/BakedSampler.h"

#include <cstdio>
#include <cstring>

namespace Host::Render::Vulkan {

namespace {

const char* wordAfter(const std::string& line, const char* key) {
    const size_t at = line.find(key);
    return at == std::string::npos ? nullptr : line.c_str() + at + std::strlen(key);
}

bool startsWith(const char* text, const char* word) { return text && !std::strncmp(text, word, std::strlen(word)); }

}  // namespace

std::string BakedSampler::toText() const {
    const char* filterWord = filter == SamplerFilter::Linear ? "linear" : "nearest";
    const char* mipWord = mip == SamplerMip::Linear ? "linear" : (mip == SamplerMip::Nearest ? "nearest" : "none");
    const char* addressWord = "clamp_to_edge";
    if (address == SamplerAddress::ClampToZero) addressWord = "clamp_to_zero";
    if (address == SamplerAddress::Repeat) addressWord = "repeat";
    if (address == SamplerAddress::MirroredRepeat) addressWord = "mirrored_repeat";
    char text[160];
    std::snprintf(text, sizeof text, "sampler s%u filter=%s mip=%s address=%s", binding, filterWord, mipWord,
                  addressWord);
    return text;
}

bool BakedSampler::operator==(const BakedSampler& other) const {
    return binding == other.binding && filter == other.filter && mip == other.mip && address == other.address;
}

bool parseSamplerLine(const std::string& line, BakedSampler& sampler) {
    unsigned binding = 0;
    const bool fromHlsl = line.rfind("//zd:sampler", 0) == 0;
    if (fromHlsl) {
        if (std::sscanf(line.c_str(), "//zd:sampler s%u", &binding) != 1) return false;
    } else if (std::sscanf(line.c_str(), "sampler s%u", &binding) != 1) {
        return false;
    }
    sampler = BakedSampler();
    sampler.binding = binding;
    // The words are read the way zd_spirv_to_msl reads them: by their prefix, in any order
    if (const char* filter = wordAfter(line, "filter=")) {
        if (startsWith(filter, "linear")) sampler.filter = SamplerFilter::Linear;
        if (startsWith(filter, "nearest")) sampler.filter = SamplerFilter::Nearest;
    }
    if (const char* mip = wordAfter(line, "mip=")) {
        if (startsWith(mip, "nearest")) sampler.mip = SamplerMip::Nearest;
        if (startsWith(mip, "linear")) sampler.mip = SamplerMip::Linear;
        if (startsWith(mip, "none")) sampler.mip = SamplerMip::None;
    }
    if (const char* address = wordAfter(line, "address=")) {
        if (startsWith(address, "clamp_to_zero"))
            sampler.address = SamplerAddress::ClampToZero;
        else if (startsWith(address, "repeat"))
            sampler.address = SamplerAddress::Repeat;
        else if (startsWith(address, "mirrored_repeat"))
            sampler.address = SamplerAddress::MirroredRepeat;
    }
    return true;
}

std::vector<BakedSampler> readSamplerLines(const std::filesystem::path& hlsl) {
    std::vector<BakedSampler> samplers;
    FILE* in = std::fopen(hlsl.string().c_str(), "r");
    if (!in) return samplers;
    char line[512];
    while (std::fgets(line, sizeof line, in)) {
        std::string text = line;
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
        BakedSampler sampler;
        if (text.rfind("//zd:sampler", 0) == 0 && parseSamplerLine(text, sampler)) samplers.push_back(sampler);
    }
    std::fclose(in);
    return samplers;
}

}  // namespace Host::Render::Vulkan
