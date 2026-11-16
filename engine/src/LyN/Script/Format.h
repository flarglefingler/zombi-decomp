#pragma once

#include <string>
#include <vector>

#include "Resource/ResourceContainer.h"

// The shipped SCR resource graph.  The loaders are ZOMBI.exe 0x6F0210 (.mdl), 0x6F10D0
// (.eru), 0x6F0D20 (.efg/.efl) and 0x6EFC40 (.efc).  The 32-bit compiled node streams are
// kept intact; the exe widens them in 0x6EDD90 before interpreting them.
namespace LyN::Script {

struct Variable {
    u32 index = 0, type = 0, dynamicType = 0, dynamicSize = 0;
    u32 position = 0, size = 0;
    u32 dimensions[3] = {};
    u16 flags = 0;
    std::string name;
    std::vector<Variable> fields;
};

struct Variables {
    u32 firstPosition = 0, version = 0, bufferSize = 0;
    std::vector<Variable> entries;
    std::vector<u8> initial;
};

struct Rule {
    std::string name;
    u16 flags = 0, group = 0xFFFF, rank = 0, sectionApply = 0;
    Variables variables;
    std::vector<u32> inputs, outputs, execution;
};

struct RuleList {
    u32 version = 0, sourceKey = 0;
    std::vector<Rule> rules;
    std::vector<u32> groupFlags;
};

struct Model {
    Variables variables;
    std::vector<u32> initFunctions, ruleLists, libraries, functions;
};

struct Instance {
    u32 modelKey = 0;
    u16 flags = 0;
    Variables variables;
};

struct Procedure {
    Variables variables;
    std::string name;
    u16 flags = 0;
    u32 returnType = 0;
    std::vector<u32> nodes;
};

struct ProcedureList {
    Variables variables;
    std::vector<Procedure> procedures;
    u32 sourceKey = 0;
};

struct ScriptFunction {
    std::string name;
    u32 flags = 0, sourceKey = 0;
    Variables variables;
    std::vector<u32> nodes;
};

Variables readVariables(LyN::Resource::Reader& reader, u32 forcedCount = 0xFFFFFFFFu);
RuleList readRuleList(const LyN::Resource::Resource& resource);
Model readModel(const LyN::Resource::Resource& resource);
Instance readInstance(const LyN::Resource::Resource& resource);
ProcedureList readProcedureList(const LyN::Resource::Resource& resource);
ScriptFunction readScriptFunction(const LyN::Resource::Resource& resource);

}  // namespace LyN::Script
