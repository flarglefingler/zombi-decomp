#include "Script/Format.h"

#include "Gear/Bytes.h"

// Format (source): the readers of the SCR resource graph (Format.h). First the shared variable table, then one reader
// per file kind: the .eru rule list, the .mdl model, the SCR instance, the .efg/.efl procedure list and the .efc
// function. Each reader checks the file's tag and rejects trailing data, as the loaders 0x6F0210, 0x6F10D0,
// 0x6F0D20 and 0x6EFC40 expect.
// Specified by docs/gameplay/flow/scripts.md (the SCR resource graph).

namespace LyN::Script {
namespace {

// The marker an entry count of a variable table can carry: the real count then follows the position of the first
// variable (0x6F1AE0). The second spelling also carries the table's version. The same magic opens an SCR instance
// and an .efc file (a version word follows).
constexpr u32 kCodeMagic = 0xC0DEC0DEu;
constexpr u32 kCodeMagicVersioned = 0xC0DEC0DFu;

// A rule list's 16-bit count word that means a version word follows (the magic's low half).
constexpr u16 kRuleListMagic = 0xC0DE;

// The most entries one variable table may hold before it is called corrupt: the host's own bound, the exe has none.
constexpr u32 kMaxVariableCount = 100000;

// [I] The dynamic type of a variable in an unversioned table (the file has no field for it); the value is what the
// shipped tables' type words hold, not traced to a named type.
constexpr u32 kDefaultDynamicType = 0x10000;

// A variable descriptor ends with four strings; only the first (the name) is kept, the other three are skipped
// (0x6F1AE0).
constexpr u32 kDescriptorStringCount = 4;

// [I] The variable types that carry a nested field list (named by use); the second only in tables of version 2 and
// later.
constexpr u32 kTypeWithFields = 0x2F0000;
constexpr u32 kTypeWithFieldsV2 = 0x4D0000;

// The table versions that add a dynamic type per variable (1 and later) and a dynamic size too (2 and later).
constexpr u32 kVariablesVersionDynamicSize = 2;

// A nested field list's count word that means "no fields" (0x6F1AE0).
constexpr u32 kNoNestedFields = 0xABCD6666u;

// Rule list versions. From 1 on a rule carries its group and rank after its flags; from 2 on it ends with a section
// gate word; from 3 on its flags, group and rank come before the variables instead of after the name.
constexpr u32 kRuleListVersionSectionApply = 2;
constexpr u32 kRuleListVersionFlagsFirst = 3;

// A rule list that has no rules and only a version word left is one of the two shipped pause lists (four zero
// bytes, no rules).
constexpr size_t kEmptyRuleListTailBytes = 2;

// A .mdl holds at most 16 init-function slots (the five tracks use the first five, 0x6178A0) and then either
// nothing or four 0x80-byte masks (0x6F0210).
constexpr u32 kMaxInitFunctions = 16;
constexpr size_t kModelMaskBlockBytes = 0x200;

// The role word of a .mdl's resource reference says what the referenced file is (0x6F0210).
constexpr u32 kRoleRuleList = 0xFFFFFFFDu;          // -3
constexpr u32 kRoleProcedureLibrary = 0xFFFFFFFEu;  // -2
constexpr u32 kRoleFunction = 0xFFFFFFFFu;          // -1

// The SCR instance: its version (after the magic), the bytes between its flags and the model reference, the offset
// of that reference in the file (4 magic + 2 version + 2 flags + 10 skipped) and the tail word after its variables.
constexpr u16 kInstanceVersion = 4;
constexpr size_t kInstanceSkippedBytes = 10;
constexpr size_t kInstanceModelRefOffset = 0x12;
constexpr size_t kInstanceTailBytes = 4;

// An .efc function: its version (after the magic) and the bytes between its name and its variables.
constexpr u32 kFunctionVersion = 1;
constexpr size_t kFunctionSkippedBytes = 8;

// The bytes of one 32-bit word of a node stream.
constexpr size_t kBytesPerWord = 4;

std::vector<u32> words(LyN::Resource::Reader& reader, u32 count) {
    if (count > reader.remaining() / kBytesPerWord) throw Gear::LoadError("SCR node stream exceeds the resource");

    std::vector<u32> out;
    out.reserve(count);
    for (u32 i = 0; i < count; ++i) out.push_back(reader.readU32());

    return out;
}

void debugWords(LyN::Resource::Reader& reader, u32 count) {
    if (count > reader.remaining() / kBytesPerWord) throw Gear::LoadError("SCR debug stream exceeds the resource");

    reader.skip(size_t(count) * kBytesPerWord);
}

}  // namespace

Variables readVariables(LyN::Resource::Reader& reader, u32 forcedCount) {
    // 0x6F1AE0: the same form occurs on models, instances, rules and procedures.
    u32 count = forcedCount == kCountFromStream ? reader.readU32() : forcedCount;
    Variables result;

    if (count == kCodeMagic || count == kCodeMagicVersioned) {
        const u32 marker = count;
        result.firstPosition = reader.readU32();
        count = reader.readU32();
        if (marker == kCodeMagicVersioned) result.version = reader.readU32();
    }

    if (count == kCountFromStream) count = 0;
    if (count > kMaxVariableCount) throw Gear::LoadError("SCR variable count is unreasonable");

    result.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        Variable variable;
        variable.index = reader.readU32();
        variable.type = reader.readU32();
        variable.dynamicType = result.version ? reader.readU32() : kDefaultDynamicType;
        if (result.version >= kVariablesVersionDynamicSize) variable.dynamicSize = reader.readU32();
        variable.position = reader.readU32();
        variable.size = reader.readU32();
        for (u32& dimension : variable.dimensions) dimension = reader.readU32();

        u32 stringLengths[kDescriptorStringCount];
        for (u32& length : stringLengths) length = reader.readU32();

        variable.flags = reader.readU16();
        reader.skip(2);    // two byte fields of the 0x30-byte descriptor
        reader.readU32();  // serialized pt_Fields, replaced with the nested list below

        variable.name = reader.readFixedString(stringLengths[0]);
        for (u32 j = 1; j < kDescriptorStringCount; ++j) reader.skip(stringLengths[j]);

        if (variable.type == kTypeWithFields ||
            (result.version >= kVariablesVersionDynamicSize && variable.type == kTypeWithFieldsV2)) {
            const u32 nestedCount = reader.readU32();
            if (nestedCount != kNoNestedFields) variable.fields = readVariables(reader, nestedCount).entries;
        }

        result.entries.push_back(std::move(variable));
    }

    result.bufferSize = reader.readU32();
    const u32 hasInitial = reader.readU32();
    if (hasInitial) {
        const u8* bytes = reader.take(result.bufferSize);
        result.initial.assign(bytes, bytes + result.bufferSize);
    }

    return result;
}

RuleList readRuleList(const LyN::Resource::Resource& resource) {
    resource.expectTag("ERU_");
    LyN::Resource::Reader reader(resource.data());
    RuleList out;
    u16 count = reader.readU16();

    if (count == kRuleListMagic) {
        out.version = reader.readU16();
        count = reader.readU16();
    } else if (count == 0 && reader.remaining() == kEmptyRuleListTailBytes) {
        // Two shipped pause lists contain four zero bytes and no rules.
        reader.readU16();
        return out;
    }

    out.rules.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        Rule rule;
        if (out.version >= kRuleListVersionFlagsFirst) {
            rule.flags = reader.readU16();
            rule.group = reader.readU16();
            rule.rank = reader.readU16();
        }

        rule.variables = readVariables(reader);
        rule.name = reader.readString();
        if (out.version < kRuleListVersionFlagsFirst) {
            rule.flags = reader.readU16();
            if (out.version) {
                rule.group = reader.readU16();
                rule.rank = reader.readU16();
            }
        }

        // Each of the three node streams is followed by its debug words, which are skipped.
        const u32 inputWordCount = reader.readU32();
        rule.inputs = words(reader, inputWordCount);
        debugWords(reader, inputWordCount);

        const u32 outputWordCount = reader.readU32();
        rule.outputs = words(reader, outputWordCount);
        debugWords(reader, outputWordCount);

        const u32 executionWordCount = reader.readU32();
        rule.execution = words(reader, executionWordCount);
        debugWords(reader, executionWordCount);

        if (out.version >= kRuleListVersionSectionApply) rule.sectionApply = reader.readU16();

        out.rules.push_back(std::move(rule));
    }

    if (out.version) {
        const u32 groupCount = reader.readU32();
        out.groupFlags = words(reader, groupCount);
    }

    out.sourceKey = reader.readU32();
    if (reader.remaining()) throw Gear::LoadError("SCR rule list has trailing data");

    return out;
}

Model readModel(const LyN::Resource::Resource& resource) {
    resource.expectTag("MDL_");
    LyN::Resource::Reader reader(resource.data());
    reader.readU32();  // parent model (zero in the shipped models)

    Model out;
    out.variables = readVariables(reader);

    const u32 initCount = reader.readU32();
    if (initCount > kMaxInitFunctions) throw Gear::LoadError("SCR model has too many init functions");

    for (u32 i = 0; i < initCount; ++i) {
        const size_t offset = reader.pos();
        const u32 stored = reader.readU32();
        out.initFunctions.push_back(resource.keyAt(offset, stored));
    }

    if (reader.remaining() != 0 && reader.remaining() != kModelMaskBlockBytes)
        throw Gear::LoadError("SCR model has an unexpected mask block");

    reader.skip(reader.remaining());  // four 0x80-byte masks, 0x6F0210
    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (ref.role == kRoleRuleList)
            out.ruleLists.push_back(ref.key);
        else if (ref.role == kRoleProcedureLibrary)
            out.libraries.push_back(ref.key);
        else if (ref.role == kRoleFunction)
            out.functions.push_back(ref.key);
    }

    return out;
}

Instance readInstance(const LyN::Resource::Resource& resource) {
    resource.expectTag("SCR");
    LyN::Resource::Reader reader(resource.data());
    if (reader.readU32() != kCodeMagic || reader.readU16() != kInstanceVersion)
        throw Gear::LoadError("unsupported SCR instance version");

    Instance out;
    out.flags = reader.readU16();
    reader.skip(kInstanceSkippedBytes);

    const u32 storedModel = reader.readU32();
    out.modelKey = resource.keyAt(kInstanceModelRefOffset, storedModel);
    out.variables = readVariables(reader);
    if (reader.remaining() != kInstanceTailBytes) throw Gear::LoadError("SCR instance has an unexpected tail");

    reader.readU32();

    return out;
}

ProcedureList readProcedureList(const LyN::Resource::Resource& resource) {
    if (resource.tag() != "EFG_" && resource.tag() != "EFL_") throw Gear::LoadError("expected SCR procedure list");

    LyN::Resource::Reader reader(resource.data());
    ProcedureList out;
    out.variables = readVariables(reader);

    const u16 count = reader.readU16();
    out.procedures.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        Procedure procedure;
        procedure.variables = readVariables(reader);
        procedure.name = reader.readString();
        procedure.flags = reader.readU16();
        procedure.returnType = reader.readU32();

        const u32 nodeWordCount = reader.readU32();
        procedure.nodes = words(reader, nodeWordCount);
        debugWords(reader, nodeWordCount);

        out.procedures.push_back(std::move(procedure));
    }

    out.sourceKey = reader.readU32();
    if (reader.remaining()) throw Gear::LoadError("SCR procedure list has trailing data");

    return out;
}

ScriptFunction readScriptFunction(const LyN::Resource::Resource& resource) {
    resource.expectTag("EFC_");
    LyN::Resource::Reader reader(resource.data());
    if (reader.readU32() != kCodeMagic || reader.readU32() != kFunctionVersion)
        throw Gear::LoadError("unsupported SCR function version");

    ScriptFunction out;
    out.flags = reader.readU32();
    out.name = reader.readString();
    reader.skip(kFunctionSkippedBytes);
    out.variables = readVariables(reader);

    const u32 nodeWordCount = reader.readU32();
    out.nodes = words(reader, nodeWordCount);
    out.sourceKey = reader.readU32();
    debugWords(reader, nodeWordCount);
    if (reader.remaining()) throw Gear::LoadError("SCR function has trailing data");

    return out;
}

}  // namespace LyN::Script
