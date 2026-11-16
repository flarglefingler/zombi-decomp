#include "AiNative/interface_registry.h"

namespace ai {

void* InterfaceRegistryImplementation::interfaceGet(const char* name) {
    const auto it = interfaces_.find(name ? name : "");
    return it == interfaces_.end() ? nullptr : it->second;
}

}  // namespace ai
