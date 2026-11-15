#include "rabbids/bunny/hit_action_map.h"

namespace rabbids {

zd_HitActionMap& zd_HitActionMap::get() {
    // 0x10273EF0: made on first use
    static zd_HitActionMap map;
    return map;
}

bool zd_HitActionMap::find(const zd_HitKey& key, i32* generic) const {
    // 0x100D0760: the lower bound (0x1008DE40), the end when its key isn't the one asked for
    const auto it = entries_.find(order(key));
    if (it == entries_.end()) return false;
    *generic = it->second;

    return true;
}

}  // namespace rabbids
