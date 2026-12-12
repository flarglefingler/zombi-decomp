// The reflection of a SPIR-V entry point's resources (SpirvReflection.h).
#include "Render/Vulkan/Shader/SpirvReflection.h"

#include <algorithm>
#include <map>
#include <tuple>
#include <unordered_map>

#include "Render/Vulkan/Shader/SpirvModule.h"

namespace Host::Render::Vulkan {

namespace {

// The opcodes, decorations and enumerants of the SPIR-V specification this reader needs
constexpr u32 kOpEntryPoint = 15;
constexpr u32 kOpExecutionMode = 16;
constexpr u32 kOpCapability = 17;
constexpr u32 kOpTypeBool = 20;
constexpr u32 kOpTypeInt = 21;
constexpr u32 kOpTypeFloat = 22;
constexpr u32 kOpTypeVector = 23;
constexpr u32 kOpTypeMatrix = 24;
constexpr u32 kOpTypeImage = 25;
constexpr u32 kOpTypeSampler = 26;
constexpr u32 kOpTypeSampledImage = 27;
constexpr u32 kOpTypeArray = 28;
constexpr u32 kOpTypeRuntimeArray = 29;
constexpr u32 kOpTypeStruct = 30;
constexpr u32 kOpTypePointer = 32;
constexpr u32 kOpConstant = 43;
constexpr u32 kOpSpecConstantTrue = 48;
constexpr u32 kOpSpecConstantFalse = 49;
constexpr u32 kOpSpecConstant = 50;
constexpr u32 kOpVariable = 59;
constexpr u32 kOpDecorate = 71;
constexpr u32 kOpMemberDecorate = 72;

constexpr u32 kDecorationSpecId = 1;
constexpr u32 kDecorationBufferBlock = 3;
constexpr u32 kDecorationRowMajor = 4;
constexpr u32 kDecorationArrayStride = 6;
constexpr u32 kDecorationMatrixStride = 7;
constexpr u32 kDecorationNonWritable = 24;
constexpr u32 kDecorationBinding = 33;
constexpr u32 kDecorationDescriptorSet = 34;
constexpr u32 kDecorationOffset = 35;
constexpr u32 kDecorationInputAttachmentIndex = 43;

constexpr u32 kStorageUniformConstant = 0;
constexpr u32 kStorageUniform = 2;
constexpr u32 kStoragePushConstant = 9;
constexpr u32 kStorageStorageBuffer = 12;

constexpr u32 kCapabilityFloat16 = 9;
constexpr u32 kCapabilityGroupNonUniformFirst = 61;
constexpr u32 kCapabilityGroupNonUniformLast = 68;
constexpr u32 kDimSubpassData = 6;
constexpr u32 kModeLocalSize = 17;

struct TypeDeclaration {
    u32 opcode = 0;
    std::vector<u32> operands;  // after the result id
};

struct Module {
    std::unordered_map<u32, TypeDeclaration> types;
    std::unordered_map<u32, u32> constants;  // an integer constant's first word
    std::map<std::pair<u32, u32>, std::vector<u32>> decorations;  // (id, decoration) -> literals
    std::map<std::tuple<u32, u32, u32>, std::vector<u32>> memberDecorations;  // (struct, member, decoration)

    bool decorated(u32 id, u32 decoration) const { return decorations.count({id, decoration}) != 0; }

    u32 decorationLiteral(u32 id, u32 decoration, u32 fallback = 0) const {
        const auto found = decorations.find({id, decoration});
        return found == decorations.end() || found->second.empty() ? fallback : found->second[0];
    }

    bool memberDecorated(u32 id, u32 member, u32 decoration) const {
        return memberDecorations.count({id, member, decoration}) != 0;
    }

    u32 memberLiteral(u32 id, u32 member, u32 decoration, u32 fallback = 0) const {
        const auto found = memberDecorations.find({id, member, decoration});
        return found == memberDecorations.end() || found->second.empty() ? fallback : found->second[0];
    }
};

// The size in bytes of a type laid out in a buffer, by the decorations the SPIR-V gives it: a member's Offset, a matrix's
// MatrixStride, an array's ArrayStride. `runtimeArray` is set when an array of unknown length ends the type.
u32 declaredSize(const Module& module, u32 typeId, bool& runtimeArray) {
    const auto found = module.types.find(typeId);
    if (found == module.types.end()) return 0;
    const TypeDeclaration& type = found->second;
    switch (type.opcode) {
        case kOpTypeBool:
            return 4;
        case kOpTypeInt:
        case kOpTypeFloat:
            return type.operands[0] / 8;
        case kOpTypeVector:
            return type.operands[1] * declaredSize(module, type.operands[0], runtimeArray);
        case kOpTypeMatrix:
            // Outside a block member (which sizes it by its MatrixStride, below): one 16-byte column per column
            return type.operands[1] * 16;
        case kOpTypeArray: {
            const auto length = module.constants.find(type.operands[1]);
            const u32 count = length == module.constants.end() ? 1 : length->second;
            const u32 stride = module.decorationLiteral(typeId, kDecorationArrayStride);
            return count * (stride ? stride : declaredSize(module, type.operands[0], runtimeArray));
        }
        case kOpTypeRuntimeArray:
            runtimeArray = true;
            return 0;
        case kOpTypeStruct: {
            u32 size = 0;
            for (u32 member = 0; member < type.operands.size(); member++) {
                const u32 offset = module.memberLiteral(typeId, member, kDecorationOffset);
                u32 memberSize = 0;
                const auto memberType = module.types.find(type.operands[member]);
                if (memberType != module.types.end() && memberType->second.opcode == kOpTypeMatrix) {
                    // The matrix of a block: MatrixStride per column (column-major) or per row (row-major)
                    const TypeDeclaration& matrix = memberType->second;
                    const u32 stride = module.memberLiteral(typeId, member, kDecorationMatrixStride, 16);
                    const bool rowMajor = module.memberDecorated(typeId, member, kDecorationRowMajor);
                    u32 rows = 4;
                    if (const auto column = module.types.find(matrix.operands[0]); column != module.types.end())
                        rows = column->second.operands[1];
                    memberSize = (rowMajor ? rows : matrix.operands[1]) * stride;
                } else {
                    memberSize = declaredSize(module, type.operands[member], runtimeArray);
                }
                size = std::max(size, offset + memberSize);
            }
            return size;
        }
        default:
            return 0;
    }
}

}  // namespace

const char* describe(DescriptorKind kind) {
    switch (kind) {
        case DescriptorKind::UniformBuffer:
            return "uniform buffer";
        case DescriptorKind::StorageBuffer:
            return "storage buffer";
        case DescriptorKind::SampledImage:
            return "sampled image";
        case DescriptorKind::StorageImage:
            return "storage image";
        case DescriptorKind::Sampler:
            return "sampler";
        case DescriptorKind::CombinedImageSampler:
            return "combined image sampler";
        case DescriptorKind::InputAttachment:
            return "input attachment";
    }
    return "?";
}

bool reflectSpirv(const std::vector<u32>& words, ShaderReflection& reflection, std::string& error) {
    reflection = ShaderReflection();
    if (words.size() < kSpirvHeaderWords || words[0] != 0x07230203u) {
        error = "not a SPIR-V module";
        return false;
    }
    Module module;
    struct Variable {
        u32 id, type, storage;
    };
    std::vector<Variable> variables;
    u32 entryId = 0;
    std::unordered_map<u32, u32> specIds;  // spec constant id -> SpecId
    std::vector<std::pair<u32, ReflectedSpecialization>> specConstants;

    SpirvInstruction instruction;
    for (size_t at = kSpirvHeaderWords; instructionAt(words, at, instruction); at += instruction.wordCount) {
        const u32* w = instruction.words;
        const u32 count = instruction.wordCount;
        switch (instruction.opcode) {
            case kOpEntryPoint:
                if (reflection.executionModel < 0 && count >= 4) {
                    reflection.executionModel = i32(w[1]);
                    entryId = w[2];
                    for (u32 i = 3; i < count; i++) {
                        for (int byte = 0; byte < 4; byte++) {
                            const char letter = char((w[i] >> (8 * byte)) & 0xFF);
                            if (!letter) goto nameDone;
                            reflection.entryPoint.push_back(letter);
                        }
                    }
                nameDone:;
                }
                break;
            case kOpExecutionMode:
                if (count >= 6 && w[1] == entryId && w[2] == kModeLocalSize)
                    for (int i = 0; i < 3; i++) reflection.localSize[i] = w[3 + i];
                break;
            case kOpCapability:
                if (w[1] == kCapabilityFloat16) reflection.usesFloat16 = true;
                if (w[1] >= kCapabilityGroupNonUniformFirst && w[1] <= kCapabilityGroupNonUniformLast)
                    reflection.usesSubgroupOperations = true;
                break;
            case kOpDecorate:
                module.decorations[{w[1], w[2]}].assign(w + 3, w + count);
                break;
            case kOpMemberDecorate:
                module.memberDecorations[{w[1], w[2], w[3]}].assign(w + 4, w + count);
                break;
            case kOpTypeBool:
            case kOpTypeInt:
            case kOpTypeFloat:
            case kOpTypeVector:
            case kOpTypeMatrix:
            case kOpTypeImage:
            case kOpTypeSampler:
            case kOpTypeSampledImage:
            case kOpTypeArray:
            case kOpTypeRuntimeArray:
            case kOpTypeStruct:
            case kOpTypePointer:
                module.types[w[1]] = {instruction.opcode, std::vector<u32>(w + 2, w + count)};
                break;
            case kOpConstant:
                module.constants[w[2]] = w[3];
                break;
            case kOpSpecConstantTrue:
            case kOpSpecConstantFalse:
            case kOpSpecConstant:
                specConstants.push_back({w[2], {0, 4, instruction.opcode != kOpSpecConstant}});
                break;
            case kOpVariable:
                variables.push_back({w[2], w[1], w[3]});
                break;
            default:
                break;
        }
    }
    if (reflection.executionModel < 0) {
        error = "the module has no entry point";
        return false;
    }
    for (auto& [id, specialization] : specConstants) {
        if (!module.decorated(id, kDecorationSpecId)) continue;
        specialization.specId = module.decorationLiteral(id, kDecorationSpecId);
        reflection.specializations.push_back(specialization);
    }
    std::sort(reflection.specializations.begin(), reflection.specializations.end(),
              [](const ReflectedSpecialization& a, const ReflectedSpecialization& b) { return a.specId < b.specId; });

    for (const Variable& variable : variables) {
        if (variable.storage == kStoragePushConstant) reflection.usesPushConstants = true;
        if (!module.decorated(variable.id, kDecorationDescriptorSet) ||
            !module.decorated(variable.id, kDecorationBinding))
            continue;
        const auto pointer = module.types.find(variable.type);
        if (pointer == module.types.end() || pointer->second.opcode != kOpTypePointer) continue;
        u32 pointee = pointer->second.operands[1];
        ReflectedBinding binding;
        binding.set = module.decorationLiteral(variable.id, kDecorationDescriptorSet);
        binding.binding = module.decorationLiteral(variable.id, kDecorationBinding);
        binding.inputAttachmentIndex = module.decorationLiteral(variable.id, kDecorationInputAttachmentIndex);
        // An array of descriptors: its length is the count, its element the thing bound
        while (true) {
            const auto type = module.types.find(pointee);
            if (type == module.types.end()) break;
            if (type->second.opcode == kOpTypeArray) {
                const auto length = module.constants.find(type->second.operands[1]);
                binding.count *= length == module.constants.end() ? 1 : length->second;
                pointee = type->second.operands[0];
            } else if (type->second.opcode == kOpTypeRuntimeArray) {
                pointee = type->second.operands[0];
            } else {
                break;
            }
        }
        const auto type = module.types.find(pointee);
        if (type == module.types.end()) continue;
        const TypeDeclaration& declaration = type->second;
        if (variable.storage == kStorageUniformConstant) {
            if (declaration.opcode == kOpTypeImage) {
                const u32 dimension = declaration.operands[1], sampled = declaration.operands[5];
                if (dimension == kDimSubpassData)
                    binding.kind = DescriptorKind::InputAttachment;
                else
                    binding.kind = sampled == 2 ? DescriptorKind::StorageImage : DescriptorKind::SampledImage;
            } else if (declaration.opcode == kOpTypeSampler) {
                binding.kind = DescriptorKind::Sampler;
            } else if (declaration.opcode == kOpTypeSampledImage) {
                binding.kind = DescriptorKind::CombinedImageSampler;
            } else {
                continue;
            }
        } else if (variable.storage == kStorageUniform || variable.storage == kStorageStorageBuffer) {
            if (declaration.opcode != kOpTypeStruct) continue;
            // glslang's older form puts a storage buffer in Uniform with a BufferBlock decoration; the newer in StorageBuffer
            const bool storage =
                variable.storage == kStorageStorageBuffer || module.decorated(pointee, kDecorationBufferBlock);
            binding.kind = storage ? DescriptorKind::StorageBuffer : DescriptorKind::UniformBuffer;
            if (storage) {
                // A read-only structured buffer can be marked on the variable or on every block member.
                bool allReadOnly = !declaration.operands.empty();
                for (u32 i = 0; i < declaration.operands.size(); ++i)
                    allReadOnly &= module.memberDecorated(pointee, i, kDecorationNonWritable);
                binding.readOnly = allReadOnly || module.decorated(variable.id, kDecorationNonWritable);
            }
            binding.blockSize = declaredSize(module, pointee, binding.runtimeArray);
        } else {
            continue;
        }
        reflection.bindings.push_back(binding);
        reflection.highestSet = std::max(reflection.highestSet, binding.set);
    }
    std::sort(reflection.bindings.begin(), reflection.bindings.end(),
              [](const ReflectedBinding& a, const ReflectedBinding& b) {
                  return a.set != b.set ? a.set < b.set : a.binding < b.binding;
              });
    return true;
}

}  // namespace Host::Render::Vulkan
