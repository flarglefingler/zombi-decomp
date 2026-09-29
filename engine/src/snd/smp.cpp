#include "snd/smp.h"

namespace snd {

MultiPlayer parseMultiPlayer(const res::Resource& resource) {
    resource.expectTag("SMP_");
    res::Reader r(resource.data());
    MultiPlayer m;
    m.version = r.readU32();
    m.fileCount = r.readU32();
    if (m.version >= 1) m.flags = r.readU16();
    if (m.version >= 2) {
        m.mode = r.readU32();
        if (m.mode == MultiPlayer::Random) {
            for (u32 i = 0; i < m.fileCount; i++) m.chances.push_back(r.readU16());
            if (m.version > 2) m.history = r.readU8();
        } else if (m.mode == MultiPlayer::Switch) {
            m.variable = r.readU16();
            if (m.version > 5) m.defaultValue = r.readU32();
            for (u32 i = 0; i < m.fileCount; i++) m.switchValues.push_back(r.readU8());
        }
    }
    for (const res::Ref& ref : resource.refs()) {
        if (ref.flags == 1) m.children.push_back({ref.key, ref.role});
    }
    return m;
}

Bank parseBank(const res::Resource& resource) {
    resource.expectTag("SNK_");
    Bank b;
    for (const res::Ref& ref : resource.refs()) {
        if (ref.resolvedByLoader()) b.items.push_back({ref.key, ref.role});
    }
    return b;
}

}  // namespace snd
