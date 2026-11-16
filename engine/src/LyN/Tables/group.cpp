#include "Tables/group.h"

#include "Gear/Logging/Log.h"

namespace LyN::Tables {

int Group::find(u32 id) const {
    // 0x6A1130: the ids as u16
    for (size_t i = 0; i < objects.size(); i++)
        if (objects[i].id == u16(id)) return int(i);
    return -1;
}

Group parseGroup(const LyN::Resource::Resource& resource) {
    // 0x7A66B0: per reference (the header's count), the object and the reference's u16 at +8
    resource.expectTag("GRP_");
    Group g;
    for (const LyN::Resource::Ref& ref : resource.refs()) g.objects.push_back({ref.key, u16(ref.role)});

    return g;
}

}  // namespace LyN::Tables
