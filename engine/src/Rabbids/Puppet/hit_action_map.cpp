#include "Rabbids/Puppet/hit_action_map.h"

namespace rabbids {

HitActionMap& HitActionMap::get() {
    // 0x10273EF0: made on first use
    static HitActionMap map;
    return map;
}

bool HitActionMap::find(const HitKey& key, i32* generic) const {
    // 0x100D0760: the lower bound (0x1008DE40), the end when its key isn't the one asked for
    const auto it = entries_.find(order(key));
    if (it == entries_.end()) return false;
    *generic = it->second;

    return true;
}

}  // namespace rabbids
