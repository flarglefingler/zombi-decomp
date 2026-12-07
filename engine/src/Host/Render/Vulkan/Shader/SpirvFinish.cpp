// The finishing of the build's SPIR-V for Vulkan (SpirvFinish.h).
#include "Render/Vulkan/Shader/SpirvFinish.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

#include "Render/Vulkan/Shader/SpirvModule.h"
#include "Render/Vulkan/Shader/SpirvReflection.h"

namespace Host::Render::Vulkan {

namespace {

constexpr u32 kOpExtInstImport = 11;
constexpr u32 kOpExtInst = 12;
constexpr u32 kOpDecorate = 71;
constexpr u32 kOpTypeBool = 20;
constexpr u32 kOpTypeFloat = 22;
constexpr u32 kOpTypeVector = 23;
constexpr u32 kOpConstant = 43;
constexpr u32 kOpConstantComposite = 44;
constexpr u32 kOpFunction = 54;
constexpr u32 kOpVariable = 59;
constexpr u32 kOpSelect = 169;
constexpr u32 kOpFOrdEqual = 180;
constexpr u32 kGlslPow = 26;  // GLSL.std.450's Pow
constexpr u32 kDecorationRelaxedPrecision = 0;
constexpr u32 kModelVertex = 0;

// The bits of 0.0 and 1.0 in the float widths a shader has
constexpr u32 kHalfZero = 0x0000u, kHalfOne = 0x3C00u;
constexpr u32 kFloatZero = 0x00000000u, kFloatOne = 0x3F800000u;

// An instruction to write: its words
using Words = std::vector<u32>;

u32 header(u32 opcode, u32 count) { return (count << 16) | opcode; }

// Where an instruction opens the types, constants and variables of the module (annotations end before it)
bool isGlobalDeclaration(u32 opcode) {
    return (opcode >= 19 && opcode <= 39) || (opcode >= 41 && opcode <= 52) || opcode == kOpVariable;
}

// What the guard needs of a result type: the scalar it is made of, how many components, the ids of what it needs
struct PowType {
    u32 type = 0;  // the Pow's result type
    u32 scalar = 0;  // its float type
    u32 components = 1;
    u32 width = 32;
    u32 boolType = 0;  // the bool or bvec type of the comparison
    u32 zero = 0, one = 0;  // constants of `type`
};

struct PowSite {
    size_t offset = 0;  // the instruction
    u32 powId = 0;  // the new id that holds the unguarded Pow's result
    u32 conditionId = 0;
    PowType* type = nullptr;
};

}  // namespace

u32 guardPow(std::vector<u32>& words, std::string& error) {
    // Pass 1: what is in the module
    u32 glsl = 0;  // the id of the GLSL.std.450 import
    u32 bound = words.size() > 3 ? words[3] : 0;
    struct TypeInfo {
        u32 opcode = 0;
        u32 a = 0, b = 0;  // OpTypeFloat: width; OpTypeVector: component type, count
    };
    std::unordered_map<u32, TypeInfo> types;
    std::map<std::pair<u32, u32>, u32> scalarConstants;  // (float type, bits) -> id
    struct Composite {
        u32 type;
        std::vector<u32> parts;
        u32 id;
    };
    std::vector<Composite> composites;
    std::set<u32> relaxed;
    u32 boolScalar = 0;
    std::map<u32, u32> boolVectors;  // count -> id
    size_t firstFunction = words.size(), firstDeclaration = words.size();
    std::vector<size_t> sites;

    SpirvInstruction instruction;
    for (size_t at = kSpirvHeaderWords; instructionAt(words, at, instruction); at += instruction.wordCount) {
        const u32* w = instruction.words;
        const u32 count = instruction.wordCount;
        if (instruction.opcode == kOpFunction && firstFunction == words.size()) firstFunction = at;
        if (isGlobalDeclaration(instruction.opcode) && firstDeclaration == words.size()) firstDeclaration = at;
        switch (instruction.opcode) {
            case kOpExtInstImport:
                if (!std::strcmp(reinterpret_cast<const char*>(w + 2), "GLSL.std.450")) glsl = w[1];
                break;
            case kOpTypeBool:
                boolScalar = w[1];
                types[w[1]] = {instruction.opcode, 0, 0};
                break;
            case kOpTypeFloat:
                types[w[1]] = {instruction.opcode, w[2], 0};
                break;
            case kOpTypeVector:
                types[w[1]] = {instruction.opcode, w[2], w[3]};
                break;
            case kOpConstant:
                if (count == 4) scalarConstants[{w[1], w[3]}] = w[2];
                break;
            case kOpConstantComposite:
                composites.push_back({w[1], std::vector<u32>(w + 3, w + count), w[2]});
                break;
            case kOpDecorate:
                if (w[2] == kDecorationRelaxedPrecision) relaxed.insert(w[1]);
                break;
            default:
                break;
        }
    }
    for (const auto& [id, info] : types) {
        const auto component = types.find(info.a);
        if (info.opcode == kOpTypeVector && component != types.end() && component->second.opcode == kOpTypeBool)
            boolVectors[info.b] = id;
    }
    // The Pow instructions that are not yet guarded: a guarded one is followed by `FOrdEqual %y %z` and `Select %c %one %pow`
    for (size_t at = kSpirvHeaderWords; instructionAt(words, at, instruction); at += instruction.wordCount) {
        if (instruction.opcode != kOpExtInst || instruction.wordCount != 7) continue;
        const u32* w = instruction.words;
        if (w[3] != glsl || w[4] != kGlslPow) continue;
        SpirvInstruction compare, select;
        const size_t next = at + instruction.wordCount;
        const bool guarded = instructionAt(words, next, compare) && compare.opcode == kOpFOrdEqual &&
                             compare.words[3] == w[6] && instructionAt(words, next + compare.wordCount, select) &&
                             select.opcode == kOpSelect && select.words[3] == compare.words[2] &&
                             select.words[5] == w[2];
        if (!guarded) sites.push_back(at);
    }
    if (sites.empty()) return 0;

    // The types the guards need: one per distinct result type; what is not in the module is written before the first function
    std::map<u32, PowType> powTypes;
    Words globals;  // the new types and constants, in the order they depend on one another
    auto newId = [&]() { return bound++; };
    for (size_t at : sites) {
        const u32 resultType = words[at + 1];
        if (powTypes.count(resultType)) continue;
        PowType pow;
        pow.type = resultType;
        const auto type = types.find(resultType);
        if (type == types.end()) {
            error = "a Pow whose result type is not a float scalar or vector";
            return 0;
        }
        if (type->second.opcode == kOpTypeVector) {
            pow.scalar = type->second.a;
            pow.components = type->second.b;
        } else {
            pow.scalar = resultType;
        }
        const auto scalar = types.find(pow.scalar);
        if (scalar == types.end() || scalar->second.opcode != kOpTypeFloat ||
            (scalar->second.a != 16 && scalar->second.a != 32)) {
            error = "a Pow on a type other than 16- or 32-bit floats";
            return 0;
        }
        pow.width = scalar->second.a;
        const u32 zeroBits = pow.width == 16 ? kHalfZero : kFloatZero, oneBits = pow.width == 16 ? kHalfOne : kFloatOne;
        // bool or bvecN
        if (pow.components == 1) {
            if (!boolScalar) {
                boolScalar = newId();
                globals.push_back(header(kOpTypeBool, 2));
                globals.push_back(boolScalar);
                types[boolScalar] = {kOpTypeBool, 0, 0};
            }
            pow.boolType = boolScalar;
        } else {
            if (!boolScalar) {
                boolScalar = newId();
                globals.push_back(header(kOpTypeBool, 2));
                globals.push_back(boolScalar);
                types[boolScalar] = {kOpTypeBool, 0, 0};
            }
            if (!boolVectors.count(pow.components)) {
                const u32 id = newId();
                globals.insert(globals.end(), {header(kOpTypeVector, 4), id, boolScalar, pow.components});
                boolVectors[pow.components] = id;
            }
            pow.boolType = boolVectors[pow.components];
        }
        // the scalar constants, then the vectors made of them
        u32 scalarZero = 0, scalarOne = 0;
        for (const u32 bits : {zeroBits, oneBits}) {
            u32& slot = bits == zeroBits ? scalarZero : scalarOne;
            const auto found = scalarConstants.find({pow.scalar, bits});
            if (found != scalarConstants.end()) {
                slot = found->second;
            } else {
                slot = newId();
                globals.insert(globals.end(), {header(kOpConstant, 4), pow.scalar, slot, bits});
                scalarConstants[{pow.scalar, bits}] = slot;
            }
        }
        if (pow.components == 1) {
            pow.zero = scalarZero;
            pow.one = scalarOne;
        } else {
            for (u32 value : {scalarZero, scalarOne}) {
                u32 found = 0;
                for (const Composite& composite : composites) {
                    if (composite.type == resultType && std::all_of(composite.parts.begin(), composite.parts.end(),
                                                                    [&](u32 id) { return id == value; }))
                        found = composite.id;
                }
                if (!found) {
                    found = newId();
                    globals.insert(globals.end(),
                                   {header(kOpConstantComposite, 3 + pow.components), resultType, found});
                    for (u32 i = 0; i < pow.components; i++) globals.push_back(value);
                    composites.push_back({resultType, std::vector<u32>(pow.components, value), found});
                }
                (value == scalarZero ? pow.zero : pow.one) = found;
            }
        }
        powTypes[resultType] = pow;
    }

    // The new ids of each site, and the relaxed-precision decorations they inherit
    std::vector<PowSite> plan;
    Words decorations;
    for (size_t at : sites) {
        PowSite site;
        site.offset = at;
        site.powId = newId();
        site.conditionId = newId();
        site.type = &powTypes[words[at + 1]];
        if (relaxed.count(words[at + 2]))
            decorations.insert(decorations.end(), {header(kOpDecorate, 3), site.powId, 0});
        plan.push_back(site);
    }

    // Pass 2: the module again, with the new declarations and the three instructions in place of each Pow
    Words out;
    out.reserve(words.size() + globals.size() + decorations.size() + plan.size() * 9);
    out.insert(out.end(), words.begin(), words.begin() + kSpirvHeaderWords);
    size_t site = 0;
    for (size_t at = kSpirvHeaderWords; instructionAt(words, at, instruction); at += instruction.wordCount) {
        if (at == firstDeclaration) out.insert(out.end(), decorations.begin(), decorations.end());
        if (at == firstFunction) out.insert(out.end(), globals.begin(), globals.end());
        if (site < plan.size() && plan[site].offset == at) {
            const PowSite& s = plan[site++];
            const u32* w = instruction.words;
            // %pow = Pow x y
            out.insert(out.end(), {header(kOpExtInst, 7), w[1], s.powId, w[3], w[4], w[5], w[6]});
            // %c = FOrdEqual y 0
            out.insert(out.end(), {header(kOpFOrdEqual, 5), s.type->boolType, s.conditionId, w[6], s.type->zero});
            // %r = Select %c 1 %pow
            out.insert(out.end(), {header(kOpSelect, 6), w[1], w[2], s.conditionId, s.type->one, s.powId});
        } else {
            out.insert(out.end(), instruction.words, instruction.words + instruction.wordCount);
        }
    }
    out[3] = bound;
    words.swap(out);
    return u32(plan.size());
}

bool finishSpirv(std::vector<u32>& words, const FinishOptions& options, FinishReport& report, std::string& error) {
    report = FinishReport();
    ShaderReflection before;
    if (!reflectSpirv(words, before, error)) return false;
    report.executionModel = before.executionModel;

    if (options.invariantPosition && before.executionModel == i32(kModelVertex)) markPositionInvariant(words);
    report.invariantMarked = positionIsInvariant(words);

    if (options.guardPow) {
        report.powGuarded = guardPow(words, error);
        if (!error.empty()) return false;
    }
    report.requiredSubgroupSize = options.requiredSubgroupSize;

    // The samplers the entry declares in set 2, the last line for a register winning as it does in the Metal chain
    for (const ReflectedBinding& binding : before.bindings) {
        if (binding.set != kSamplerSet || binding.kind != DescriptorKind::Sampler) continue;
        const BakedSampler* last = nullptr;
        for (const BakedSampler& line : options.samplerLines) {
            if (line.binding == binding.binding) last = &line;
        }
        if (last) report.bakedSamplers.push_back(*last);
    }
    return true;
}

std::string FinishReport::toText() const {
    std::ostringstream text;
    text << "zd-finish 1\n";
    text << "model " << executionModel << "\n";
    text << "invariant " << (invariantMarked ? 1 : 0) << "\n";
    text << "pow " << powGuarded << "\n";
    text << "subgroup " << requiredSubgroupSize << "\n";
    for (const BakedSampler& sampler : bakedSamplers) text << sampler.toText() << "\n";
    return text.str();
}

bool FinishReport::parse(const std::string& text, FinishReport& report) {
    report = FinishReport();
    std::istringstream lines(text);
    std::string line;
    bool versioned = false;
    while (std::getline(lines, line)) {
        unsigned value = 0;
        int model = 0;
        BakedSampler sampler;
        if (line == "zd-finish 1")
            versioned = true;
        else if (std::sscanf(line.c_str(), "model %d", &model) == 1)
            report.executionModel = model;
        else if (std::sscanf(line.c_str(), "invariant %u", &value) == 1)
            report.invariantMarked = value != 0;
        else if (std::sscanf(line.c_str(), "pow %u", &value) == 1)
            report.powGuarded = value;
        else if (std::sscanf(line.c_str(), "subgroup %u", &value) == 1)
            report.requiredSubgroupSize = value;
        else if (parseSamplerLine(line, sampler))
            report.bakedSamplers.push_back(sampler);
    }
    return versioned;
}

}  // namespace Host::Render::Vulkan
