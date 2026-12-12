// SPIR-V words read and made ready (SpirvModule.h).
#include "Render/Vulkan/Shader/SpirvModule.h"

#include <algorithm>
#include <cstdio>

namespace Host::Render::Vulkan {

namespace {

constexpr u32 kMagic = 0x07230203u;
constexpr u32 kHeaderWords = 5;
constexpr u32 kOpEntryPoint = 15;
constexpr u32 kOpDecorate = 71;
constexpr u32 kOpMemberDecorate = 72;
constexpr u32 kDecorationBuiltIn = 11;
constexpr u32 kDecorationInvariant = 18;
constexpr u32 kBuiltInPosition = 0;
constexpr u32 kModelVertex = 0;

}  // namespace

bool instructionAt(const std::vector<u32>& words, size_t offset, SpirvInstruction& instruction) {
    if (offset >= words.size()) return false;
    const u32 count = words[offset] >> 16;
    if (count == 0 || offset + count > words.size()) return false;
    instruction.opcode = words[offset] & 0xFFFFu;
    instruction.wordCount = count;
    instruction.offset = offset;
    instruction.words = &words[offset];
    return true;
}

bool writeSpirv(const std::filesystem::path& file, const std::vector<u32>& words) {
    FILE* out = std::fopen(file.string().c_str(), "wb");
    if (!out) return false;
    const bool written = std::fwrite(words.data(), 4, words.size(), out) == words.size();
    return std::fclose(out) == 0 && written;
}

std::vector<u32> readSpirv(const std::filesystem::path& file) {
    std::vector<u32> words;
    FILE* in = std::fopen(file.string().c_str(), "rb");
    if (!in) return words;
    std::fseek(in, 0, SEEK_END);
    const long size = std::ftell(in);
    std::fseek(in, 0, SEEK_SET);
    if (size > 0 && size % 4 == 0) {
        words.resize(size_t(size) / 4);
        if (std::fread(words.data(), 1, size_t(size), in) != size_t(size)) words.clear();
    }
    std::fclose(in);
    if (words.size() < kHeaderWords || words[0] != kMagic) words.clear();
    return words;
}

i32 executionModel(const std::vector<u32>& words) {
    for (size_t at = kHeaderWords; at < words.size();) {
        const u32 count = words[at] >> 16, opcode = words[at] & 0xFFFFu;
        if (count == 0) return -1;
        if (opcode == kOpEntryPoint && count >= 2) return i32(words[at + 1]);
        at += count;
    }
    return -1;
}

bool positionIsInvariant(const std::vector<u32>& words) {
    if (executionModel(words) != i32(kModelVertex)) return false;
    // The position output is a variable (OpDecorate %position BuiltIn Position) or a member of the output block
    std::vector<u32> positions;
    std::vector<std::pair<u32, u32>> memberPositions;
    SpirvInstruction instruction;
    for (size_t at = kHeaderWords; instructionAt(words, at, instruction); at += instruction.wordCount) {
        const u32* w = instruction.words;
        if (instruction.opcode == kOpDecorate && instruction.wordCount >= 4 && w[2] == kDecorationBuiltIn &&
            w[3] == kBuiltInPosition)
            positions.push_back(w[1]);
        if (instruction.opcode == kOpMemberDecorate && instruction.wordCount >= 5 && w[3] == kDecorationBuiltIn &&
            w[4] == kBuiltInPosition)
            memberPositions.push_back({w[1], w[2]});
    }
    for (size_t at = kHeaderWords; instructionAt(words, at, instruction); at += instruction.wordCount) {
        const u32* w = instruction.words;
        if (instruction.opcode == kOpDecorate && instruction.wordCount >= 3 && w[2] == kDecorationInvariant &&
            std::find(positions.begin(), positions.end(), w[1]) != positions.end())
            return true;
        if (instruction.opcode == kOpMemberDecorate && instruction.wordCount >= 4 && w[3] == kDecorationInvariant &&
            std::find(memberPositions.begin(), memberPositions.end(), std::make_pair(w[1], w[2])) !=
                memberPositions.end())
            return true;
    }
    return false;
}

bool markPositionInvariant(std::vector<u32>& words) {
    if (executionModel(words) != i32(kModelVertex) || positionIsInvariant(words)) return false;
    // The decoration of the position output: a variable (glslang's HLSL: OpDecorate %position BuiltIn Position) or a
    // member of the output block (OpMemberDecorate %block 0 BuiltIn Position)
    for (size_t at = kHeaderWords; at < words.size();) {
        const u32 count = words[at] >> 16, opcode = words[at] & 0xFFFFu;
        if (count == 0) return false;
        if (opcode == kOpDecorate && count >= 4 && words[at + 2] == kDecorationBuiltIn &&
            words[at + 3] == kBuiltInPosition) {
            const u32 target = words[at + 1];
            const u32 add[3] = {(3u << 16) | kOpDecorate, target, kDecorationInvariant};
            // an Invariant already there?
            for (size_t scan = kHeaderWords; scan < words.size();) {
                const u32 scanCount = words[scan] >> 16, scanOpcode = words[scan] & 0xFFFFu;
                if (scanCount == 0) break;
                if (scanOpcode == kOpDecorate && scanCount >= 3 && words[scan + 1] == target &&
                    words[scan + 2] == kDecorationInvariant)
                    return false;
                scan += scanCount;
            }
            words.insert(words.begin() + long(at + count), add, add + 3);
            return true;
        }
        if (opcode == kOpMemberDecorate && count >= 5 && words[at + 3] == kDecorationBuiltIn &&
            words[at + 4] == kBuiltInPosition) {
            const u32 add[4] = {(4u << 16) | kOpMemberDecorate, words[at + 1], words[at + 2], kDecorationInvariant};
            words.insert(words.begin() + long(at + count), add, add + 4);
            return true;
        }
        at += count;
    }
    return false;
}

}  // namespace Host::Render::Vulkan
