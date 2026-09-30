#include "ai/interface_registry.h"

namespace ai {

void* InterfaceRegistry::zd_InterfaceGet(const char* name) {
    const auto it = interfaces_.find(name ? name : "");
    return it == interfaces_.end() ? nullptr : it->second;
}

}  // namespace ai
