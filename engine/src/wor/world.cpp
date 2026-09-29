#include "wor/world.h"

namespace wor {

World parse(u32 key, const res::Resource& resource) {
    resource.expectTag("WOR_");
    World w;
    w.key = key;
    w.refs = resource.refs();
    for (const res::Ref& ref : resource.refs()) {
        if (ref.resolvedByLoader()) w.objectKeys.push_back(ref.key);
    }
    return w;
}

}  // namespace wor
