#include "AiNative/interface_registry.h"

namespace LyN::AiNative {

void* InterfaceRegistryImplementation::interfaceGet(const char* name) {
    const auto it = interfaces_.find(name ? name : "");
    return it == interfaces_.end() ? nullptr : it->second;
}

}  // namespace LyN::AiNative
