#include "ai/class_registrator.h"

namespace ai {

void ClassRegistrator::zd_ClassRegister(u32 hash, const char* name, reflx::zd_CreateFn create) {
    hashes_[hash] = name;
    byName_[name] = create;
}

reflx::zd_CreateFn ClassRegistrator::find(std::string_view name) const {
    const auto it = byName_.find(std::string(name));
    return it == byName_.end() ? nullptr : it->second;
}

}  // namespace ai
