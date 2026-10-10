#include "scr/program.h"

#include <algorithm>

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
    return out;
}

}  // namespace scr
