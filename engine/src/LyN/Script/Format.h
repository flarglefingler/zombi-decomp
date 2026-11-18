#pragma once

#include <string>
#include <vector>

#include "Resource/ResourceContainer.h"

// Format (header): the shipped SCR resource graph, as the loaders read it from the archives. The record types, in the
// order of the file they come from:
//   Variable, Variables    a variable table (models, instances, rules, procedures and functions all carry one)
//   Rule, RuleList         an .eru file: the rules with their input, output and execution node streams
//   Model, Instance        an .mdl file and the SCR instance that points at it
//   Procedure, ProcedureList, ScriptFunction   the .efg/.efl libraries and the .efc functions
//   read...                one reader per file kind (Format.cpp)
// The loaders are ZOMBI.exe 0x6F0210 (.mdl), 0x6F10D0 (.eru), 0x6F0D20 (.efg/.efl) and 0x6EFC40 (.efc). The 32-bit
// compiled node streams are kept intact; the exe widens them in 0x6EDD90 before interpreting them.
// Specified by docs/gameplay/flow/scripts.md (the SCR resource graph).
namespace LyN::Script {

// A rule's group value that means "ungrouped" (0x639A40 schedules only ungrouped rules; every shipped rule has it).
constexpr u16 kRuleGroupNone = 0xFFFF;

// A rule's section-apply value that means "no section gate" (0x639690 consults the world only for the others).
constexpr u16 kSectionApplyNone = 0xFFFF;

// readVariables' forcedCount that means "read the entry count from the stream".
constexpr u32 kCountFromStream = 0xFFFFFFFFu;

struct Variable {
    u32 index = 0;
    u32 type = 0;
    u32 dynamicType = 0;
    u32 dynamicSize = 0;
    u32 position = 0;
    u32 size = 0;
    u32 dimensions[3] = {};
    u16 flags = 0;
    std::string name;
    std::vector<Variable> fields;
};

struct Variables {
    u32 firstPosition = 0;
    u32 version = 0;
    u32 bufferSize = 0;
    std::vector<Variable> entries;
    std::vector<u8> initial;
};

struct Rule {
    std::string name;
    u16 flags = 0;
    u16 group = kRuleGroupNone;
    u16 rank = 0;
    u16 sectionApply = 0;
    Variables variables;
    std::vector<u32> inputs;
    std::vector<u32> outputs;
    std::vector<u32> execution;
};

struct RuleList {
    u32 version = 0;
    u32 sourceKey = 0;
    std::vector<Rule> rules;
    std::vector<u32> groupFlags;
};

struct Model {
    Variables variables;
    std::vector<u32> initFunctions;
    std::vector<u32> ruleLists;
    std::vector<u32> libraries;
    std::vector<u32> functions;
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
    u32 flags = 0;
    u32 sourceKey = 0;
    Variables variables;
    std::vector<u32> nodes;
};

Variables readVariables(LyN::Resource::Reader& reader, u32 forcedCount = kCountFromStream);
RuleList readRuleList(const LyN::Resource::Resource& resource);
Model readModel(const LyN::Resource::Resource& resource);
Instance readInstance(const LyN::Resource::Resource& resource);
ProcedureList readProcedureList(const LyN::Resource::Resource& resource);
ScriptFunction readScriptFunction(const LyN::Resource::Resource& resource);

}  // namespace LyN::Script
