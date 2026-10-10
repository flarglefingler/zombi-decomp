#pragma once

#include <utility>
#include <vector>

#include "scr/format.h"

namespace big { class Library; }

// A model and every code resource the original 0x6F0210 loader attaches to it.
// This is immutable code and serialized instance data; execution state belongs to the modifier.
namespace scr {

struct Program {
    u32 instanceKey = 0;
    Instance instance;
    Model model;
    std::vector<std::pair<u32, RuleList>> rules;
    std::vector<std::pair<u32, ProcedureList>> libraries;
    std::vector<std::pair<u32, ScriptFunction>> functions;

    static Program load(const big::Library& archive, u32 instanceKey);
};

}  // namespace scr
