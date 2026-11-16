#pragma once

#include <utility>
#include <span>
#include <string_view>
#include <vector>

#include "Script/Format.h"

namespace LyN::BigFile {
class Library;
}

// A model and every code resource the original 0x6F0210 loader attaches to it.
// This is immutable code and serialized instance data; execution state belongs to the modifier.
namespace LyN::Script {

struct Program {
    u32 instanceKey = 0;
    Instance instance;
    Model model;
    Variables globals;  // 0x6ECEF0/0x6EF080: model initial buffer with .ins overrides
    std::vector<std::pair<u32, RuleList>> rules;
    std::vector<std::pair<u32, ProcedureList>> libraries;
    std::vector<std::pair<u32, ScriptFunction>> functions;
    size_t linkedCalls = 0;
    size_t linkedRules = 0;

    static Program load(const LyN::BigFile::Library& archive, u32 instanceKey);
    const Procedure* procedure(std::string_view name) const;
    const Rule* rule(std::string_view name) const;

private:
    void linkCalls(std::span<const u32> code);
    void linkRules(std::span<const u32> code);
};

}  // namespace LyN::Script
