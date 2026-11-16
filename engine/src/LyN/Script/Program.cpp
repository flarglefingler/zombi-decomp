#include "Script/Program.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>

#include "BigFile/Archive.h"
#include "Gear/Core/Bytes.h"

namespace LyN::Script {
namespace {

bool sameRuleName(std::string_view a, std::string_view b) {
    // 0x6EF000 uses _stricmp on the name in a rule literal and the loaded rule name.
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;

    return true;
}

LyN::Resource::Resource resource(const LyN::BigFile::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError("SCR resource is absent from the archives");
    return LyN::Resource::Resource(std::move(*bytes));
}

}  // namespace

Program Program::load(const LyN::BigFile::Library& library, u32 key) {
    // 0x6F0210: the model follows the SCR instance's reference; role -3 is a rule list,
    // role -2 a procedure library and role -1 a function. The model also has five init slots.
    Program out;
    out.instanceKey = key;
    out.instance = readInstance(resource(library, key));
    out.model = readModel(resource(library, out.instance.modelKey));
    out.globals = out.model.variables;

    // 0x6ECEF0 builds the model's initial buffer, then 0x6EF080 resolves every instance
    // descriptor against model descriptors with 0x6EE340 (_stricmp) and copies its bytes.
    // All shipped instance fields have the same size and flat shape as their matched model
    // fields. Retain resource keys in those bytes until the world object resolver uses them.
    if (out.globals.initial.empty()) out.globals.initial.resize(out.globals.bufferSize, 0);
    for (const Variable& source : out.instance.variables.entries) {
        const auto target = std::find_if(out.globals.entries.begin(), out.globals.entries.end(),
                                         [&](const Variable& v) { return sameRuleName(v.name, source.name); });
        if (target == out.globals.entries.end()) continue;  // 0x6EE340 leaves link null
        if (!source.fields.empty() || !target->fields.empty())
            throw Gear::LoadError("SCR structured instance override needs 0x6EF680 conversion");
        const size_t bytes = std::min(source.size, target->size);
        if (source.position > out.instance.variables.initial.size() ||
            bytes > out.instance.variables.initial.size() - source.position ||
            target->position > out.globals.initial.size() || bytes > out.globals.initial.size() - target->position)
            throw Gear::LoadError("SCR instance override exceeds a variable buffer");
        std::memcpy(out.globals.initial.data() + target->position,
                    out.instance.variables.initial.data() + source.position, bytes);
    }

    for (u32 ruleKey : out.model.ruleLists) out.rules.emplace_back(ruleKey, readRuleList(resource(library, ruleKey)));
    for (u32 libraryKey : out.model.libraries)
        out.libraries.emplace_back(libraryKey, readProcedureList(resource(library, libraryKey)));
    std::vector<u32> functionKeys = out.model.functions;
    for (u32 functionKey : out.model.initFunctions)
        if (functionKey && std::find(functionKeys.begin(), functionKeys.end(), functionKey) == functionKeys.end())
            functionKeys.push_back(functionKey);
    for (u32 functionKey : functionKeys)
        out.functions.emplace_back(functionKey, readScriptFunction(resource(library, functionKey)));

    // 0x6F4020 / 0x6F46C0 / 0x6F3630: the loader resolves each compiled call site to a
    // procedure in this model. Keep the code immutable and reject an unresolved target.
    for (const auto& [_, list] : out.rules)
        for (const Rule& rule : list.rules) {
            out.linkCalls(rule.inputs);
            out.linkCalls(rule.outputs);
            out.linkCalls(rule.execution);
            out.linkRules(rule.inputs);
            out.linkRules(rule.outputs);
            out.linkRules(rule.execution);
        }
    for (const auto& [_, list] : out.libraries)
        for (const Procedure& proc : list.procedures) {
            out.linkCalls(proc.nodes);
            out.linkRules(proc.nodes);
        }
    for (const auto& [_, function] : out.functions) {
        out.linkCalls(function.nodes);
        out.linkRules(function.nodes);
    }

    return out;
}

const Procedure* Program::procedure(std::string_view name) const {
    for (const auto& [_, list] : libraries)
        for (const Procedure& proc : list.procedures)
            if (proc.name == name) return &proc;
    return nullptr;
}

const Rule* Program::rule(std::string_view name) const {
    for (const auto& [_, list] : rules)
        for (const Rule& candidate : list.rules)
            if (sameRuleName(candidate.name, name)) return &candidate;
    return nullptr;
}

void Program::linkRules(std::span<const u32> code) {
    // 0x700060 leaves a 0x88-byte rule reference in the widened stream. The first 0x40
    // bytes are its name; 0x6EF000 lazily replaces its +0x40 word with a 1-based index.
    for (size_t ip = 0; ip < code.size(); ++ip) {
        if (code[ip] != 0x00340000) continue;
        if (code.size() - ip < 18) throw Gear::LoadError("SCR rule literal exceeds stream");
        std::string name;
        for (size_t word = ip + 1; word < ip + 17 && name.size() < 64; ++word) {
            const u32 packed = code[word];
            for (int byte = 0; byte < 4 && name.size() < 64; ++byte) {
                const char c = char(packed >> (byte * 8));
                if (!c) break;
                name.push_back(c);
            }

            if (name.size() < (word - ip) * 4) break;
        }

        if (name.empty() || !rule(name)) throw Gear::LoadError("SCR rule has no target: " + name);
        ++linkedRules;
        ip += 17;
    }
}

void Program::linkCalls(std::span<const u32> code) {
    // A 0x08220000 call embeds two header words, then N four-byte little-endian string words.
    // 0x6F46C0 advances the widened PC by 0x18+8*N after the nested frame returns.
    for (size_t ip = 0; ip < code.size(); ++ip) {
        if (code[ip] != 0x08220000) continue;
        if (code.size() - ip < 3 || code[ip + 2] > code.size() - ip - 3)
            throw Gear::LoadError("SCR call name exceeds stream");
        const u32 count = code[ip + 2];
        std::string name;
        for (u32 word = 0; word < count; ++word) {
            const u32 packed = code[ip + 3 + word];
            for (int byte = 0; byte < 4; ++byte) {
                const char c = char(packed >> (byte * 8));
                if (c == '\0') break;
                name.push_back(c);
            }
        }

        if (!procedure(name)) throw Gear::LoadError("SCR call has no procedure: " + name);
        ++linkedCalls;
        ip += count + 2;
    }
}

}  // namespace LyN::Script
