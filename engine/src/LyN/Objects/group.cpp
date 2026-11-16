#include "Objects/group.h"

#include "Gear/Logging/Log.h"

namespace LyN::Objects {

// 0x7E0D40: the modifier header, the group's own reference (0 in the files), the member
// count, then per member a reference and a flag, a 0x40-byte name and, from version 2, the
// prefab revision.
Group parseGroup(const LyN::Resource::Resource& resource) {
    resource.expectTag("GRP");
    LyN::Resource::Reader r(resource.data());
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError("group without 0xC0DEC0DE header");
    const u16 mdfVersion = r.readU16();
    if (mdfVersion == 3) r.skip(2);
    Group g;
    g.flags = r.readU32();
    r.skip(2 + 2 + 4);  // type, id, reference slot
    r.readU32();  // the group's own reference
    const u32 count = r.readU32();
    g.members.resize(count);
    for (Group::Member& m : g.members) {
        m.key = r.readU32();
        m.flag = r.readU32();
    }

    g.name = r.readFixedString(0x40);
    if (resource.version() >= 2) g.prefabRevision = r.readU32();
    return g;
}

}  // namespace LyN::Objects
