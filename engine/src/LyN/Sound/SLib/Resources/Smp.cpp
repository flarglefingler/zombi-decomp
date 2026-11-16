#include "Sound/SLib/Resources/Smp.h"

#include <cstring>

namespace LyN::Sound {

MultiPlayer parseMultiPlayer(const LyN::Resource::Resource& resource) {
    resource.expectTag("SMP_");
    LyN::Resource::Reader r(resource.data());
    MultiPlayer m;
    m.version = r.readU32();
    m.fileCount = r.readU32();
    if (m.version >= 1) m.flags = r.readU16();
    if (m.version >= 2) {
        m.mode = r.readU32();
        if (m.mode == MultiPlayer::kRandom) {
            for (u32 i = 0; i < m.fileCount; i++) m.chances.push_back(r.readU16());
            if (m.version > 2) m.history = r.readU8();
        } else if (m.mode == MultiPlayer::kSwitch) {
            m.variable = r.readU16();
            if (m.version > 5) m.follow = r.readU32();
            for (u32 i = 0; i < m.fileCount; i++) m.switchValues.push_back(r.readU8());
        }
    }

    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (ref.flags == 1) m.children.push_back({ref.key, ref.role});
    }

    return m;
}

int MultiPlayer::switchChild(u8 value) const {
    for (size_t i = 0; i < switchValues.size() && i < fileCount; i++) {
        if (switchValues[i] == value) return int(i);
    }

    return -1;
}

Bank parseBank(const LyN::Resource::Resource& resource) {
    resource.expectTag("SNK_");
    Bank b;
    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (ref.resolvedByLoader()) b.items.push_back({ref.key, ref.role});
    }

    return b;
}

SwitchVariables parseSwitchVariables(const LyN::Resource::Resource& resource) {
    resource.expectTag("SVA_");
    LyN::Resource::Reader r(resource.data());
    const u32 version = r.readU32();
    if (version > 1) throw Gear::LoadError(Gear::format("switch variables version %u not supported", version));
    auto name = [&] {
        const char* s = reinterpret_cast<const char*>(r.take(0x40));
        return std::string(s, strnlen(s, 0x40));
    };

    SwitchVariables vars;
    const u16 count = r.readU16();
    for (u16 i = 0; i < count; i++) {
        const u32 v = r.readU32();
        if (v >= 4) throw Gear::LoadError(Gear::format("switch variable version %u not supported", v));
        SwitchVariables::Variable var;
        var.id = r.readU16();
        var.global = r.readU32() != 0;  // 0x5CADB0 tests the whole word
        const u8 n = r.readU8();
        var.name = name();
        r.skip(4);
        for (u8 k = 0; k < n; k++) {
            var.values.push_back(r.readU8());
            var.valueNames.push_back(name());
        }

        if (v == 2) r.skip(4);
        vars.variables.push_back(std::move(var));
    }

    return vars;
}

const SwitchVariables::Variable* SwitchVariables::find(u32 id) const {
    for (const Variable& v : variables) {
        if (v.id == id) return &v;
    }

    return nullptr;
}

}  // namespace LyN::Sound
