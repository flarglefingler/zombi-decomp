#include "pilot/global_nav_links_manager.h"

#include "core/log.h"

namespace pilot {

bool GlobalNavLinksManager::add(const navigation::zd_LinkDescriptor& desc) {
    if (links_.count(desc.id)) {
        LOG_WARN("Link [0x%016llX] already registered", (unsigned long long)desc.id);
        return false;
    }
    links_[desc.id] = {desc, 0};
    return true;
}

GlobalNavLinksManager::Link* GlobalNavLinksManager::find(u64 id) {
    const auto it = links_.find(id);
    return it == links_.end() ? nullptr : &it->second;
}

}  // namespace pilot
