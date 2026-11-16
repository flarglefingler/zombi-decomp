#include "Script/Format.h"

#include "Gear/Core/Bytes.h"

namespace LyN::Script {
namespace {

std::vector<u32> words(LyN::Resource::Reader& reader, u32 count) {
    if (count > reader.remaining() / 4) throw Gear::LoadError("SCR node stream exceeds the resource");
    std::vector<u32> out;
    out.reserve(count);
    for (u32 i = 0; i < count; ++i) out.push_back(reader.readU32());

    return out;
}

void debugWords(LyN::Resource::Reader& reader, u32 count) {
    if (count > reader.remaining() / 4) throw Gear::LoadError("SCR debug stream exceeds the resource");
    reader.skip(size_t(count) * 4);
}

}  // namespace

Variables readVariables(LyN::Resource::Reader& reader, u32 forcedCount) {
    // 0x6F1AE0: the same form occurs on models, instances, rules and procedures.
    u32 count = forcedCount == 0xFFFFFFFFu ? reader.readU32() : forcedCount;
    Variables result;
    if (count == 0xC0DEC0DEu || count == 0xC0DEC0DFu) {
        const u32 marker = count;
        result.firstPosition = reader.readU32();
        count = reader.readU32();
        if (marker == 0xC0DEC0DFu) result.version = reader.readU32();
    }

    if (count == 0xFFFFFFFFu) count = 0;
    if (count > 100000) throw Gear::LoadError("SCR variable count is unreasonable");
    result.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        Variable v;
        v.index = reader.readU32();
        v.type = reader.readU32();
        v.dynamicType = result.version ? reader.readU32() : 0x10000;
        if (result.version > 1) v.dynamicSize = reader.readU32();
        v.position = reader.readU32();
        v.size = reader.readU32();
        for (u32& dim : v.dimensions) dim = reader.readU32();
        u32 lengths[4];
        for (u32& length : lengths) length = reader.readU32();
        v.flags = reader.readU16();
        reader.skip(2);  // two byte fields of the 0x30-byte descriptor
        reader.readU32();  // serialized pt_Fields, replaced with the nested list below
        v.name = reader.readFixedString(lengths[0]);
        for (u32 j = 1; j < 4; ++j) reader.skip(lengths[j]);
        if (v.type == 0x2F0000 || (result.version > 1 && v.type == 0x4D0000)) {
            const u32 nested = reader.readU32();
            if (nested != 0xABCD6666u) v.fields = readVariables(reader, nested).entries;
        }

        result.entries.push_back(std::move(v));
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

    if (count == 0xC0DE) {
        out.version = reader.readU16();
        count = reader.readU16();
    } else if (count == 0 && reader.remaining() == 2) {
        // Two shipped pause lists contain four zero bytes and no rules.
        reader.readU16();
        return out;
    }

    out.rules.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        Rule rule;
        if (out.version > 2) {
            rule.flags = reader.readU16();
            rule.group = reader.readU16();
            rule.rank = reader.readU16();
        }

        rule.variables = readVariables(reader);
        rule.name = reader.readString();
        if (out.version < 3) {
            rule.flags = reader.readU16();
            if (out.version) {
                rule.group = reader.readU16();
                rule.rank = reader.readU16();
            }
        }

        const u32 ni = reader.readU32();
        rule.inputs = words(reader, ni);
        debugWords(reader, ni);
        const u32 no = reader.readU32();
        rule.outputs = words(reader, no);
        debugWords(reader, no);
        const u32 ne = reader.readU32();
        rule.execution = words(reader, ne);
        debugWords(reader, ne);
        if (out.version > 1) rule.sectionApply = reader.readU16();
        out.rules.push_back(std::move(rule));
    }

    if (out.version) {
        const u32 groups = reader.readU32();
        out.groupFlags = words(reader, groups);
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
    if (initCount > 16) throw Gear::LoadError("SCR model has too many init functions");
    for (u32 i = 0; i < initCount; ++i) {
        const size_t offset = reader.pos();
        const u32 stored = reader.readU32();
        out.initFunctions.push_back(resource.keyAt(offset, stored));
    }

    if (reader.remaining() != 0 && reader.remaining() != 0x200)
        throw Gear::LoadError("SCR model has an unexpected mask block");
    reader.skip(reader.remaining());  // four 0x80-byte masks, 0x6F0210
    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (ref.role == 0xFFFFFFFDu)
            out.ruleLists.push_back(ref.key);
        else if (ref.role == 0xFFFFFFFEu)
            out.libraries.push_back(ref.key);
        else if (ref.role == 0xFFFFFFFFu)
            out.functions.push_back(ref.key);
    }

    return out;
}

Instance readInstance(const LyN::Resource::Resource& resource) {
    resource.expectTag("SCR");
    LyN::Resource::Reader reader(resource.data());
    if (reader.readU32() != 0xC0DEC0DEu || reader.readU16() != 4)
        throw Gear::LoadError("unsupported SCR instance version");
    Instance out;
    out.flags = reader.readU16();
    reader.skip(10);
    const u32 storedModel = reader.readU32();
    out.modelKey = resource.keyAt(0x12, storedModel);
    out.variables = readVariables(reader);
    if (reader.remaining() != 4) throw Gear::LoadError("SCR instance has an unexpected tail");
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
        Procedure proc;
        proc.variables = readVariables(reader);
        proc.name = reader.readString();
        proc.flags = reader.readU16();
        proc.returnType = reader.readU32();
        const u32 n = reader.readU32();
        proc.nodes = words(reader, n);
        debugWords(reader, n);
        out.procedures.push_back(std::move(proc));
    }

    out.sourceKey = reader.readU32();
    if (reader.remaining()) throw Gear::LoadError("SCR procedure list has trailing data");
    return out;
}

ScriptFunction readScriptFunction(const LyN::Resource::Resource& resource) {
    resource.expectTag("EFC_");
    LyN::Resource::Reader reader(resource.data());
    if (reader.readU32() != 0xC0DEC0DEu || reader.readU32() != 1)
        throw Gear::LoadError("unsupported SCR function version");
    ScriptFunction out;
    out.flags = reader.readU32();
    out.name = reader.readString();
    reader.skip(8);
    out.variables = readVariables(reader);
    const u32 n = reader.readU32();
    out.nodes = words(reader, n);
    out.sourceKey = reader.readU32();
    debugWords(reader, n);
    if (reader.remaining()) throw Gear::LoadError("SCR function has trailing data");

    return out;
}

}  // namespace LyN::Script
