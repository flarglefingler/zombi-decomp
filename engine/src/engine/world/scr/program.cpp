#include "scr/program.h"

#include <algorithm>
#include <string>

#include "big/archive.h"
#include "core/bytes.h"

namespace scr {
namespace {

res::Resource resource(const big::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw core::LoadError("SCR resource is absent from the archives");
    return res::Resource(std::move(*bytes));
}

}  // namespace

Program Program::load(const big::Library& library, u32 key) {
    // 0x6F0210: the model follows the SCR instance's reference; role -3 is a rule list,
    // role -2 a procedure library and role -1 a function. The model also has five init slots.
    Program out;
    out.instanceKey = key;
    out.instance = readInstance(resource(library, key));
    out.model = readModel(resource(library, out.instance.modelKey));
    for (u32 ruleKey : out.model.ruleLists)
        out.rules.emplace_back(ruleKey, readRuleList(resource(library, ruleKey)));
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
        }
    for (const auto& [_, list] : out.libraries)
        for (const Procedure& proc : list.procedures) out.linkCalls(proc.nodes);
    for (const auto& [_, function] : out.functions) out.linkCalls(function.nodes);
    return out;
}

const Procedure* Program::procedure(std::string_view name) const {
    for (const auto& [_, list] : libraries)
        for (const Procedure& proc : list.procedures)
            if (proc.name == name) return &proc;
    return nullptr;
}

void Program::linkCalls(std::span<const u32> code) {
    // A 0x08220000 call embeds two header words, then N four-byte little-endian string words.
    // 0x6F46C0 advances the widened PC by 0x18+8*N after the nested frame returns.
    for (size_t ip = 0; ip < code.size(); ++ip) {
        if (code[ip] != 0x08220000) continue;
        if (code.size() - ip < 3 || code[ip + 2] > code.size() - ip - 3)
            throw core::LoadError("SCR call name exceeds stream");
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
        if (!procedure(name)) throw core::LoadError("SCR call has no procedure: " + name);
        ++linkedCalls;
        ip += count + 2;
    }
}

}  // namespace scr
