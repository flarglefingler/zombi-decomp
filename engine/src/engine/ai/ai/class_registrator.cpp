#include "ai/class_registrator.h"

namespace ai {

void ClassRegistrator::zd_RecordRegister(const reflx::zd_RecordDescriptor& record) {
    records_.insert_or_assign(record.hash, record);
}

const reflx::zd_RecordDescriptor* ClassRegistrator::record(u32 hash) const {
    const auto found = records_.find(hash);
    return found == records_.end() ? nullptr : &found->second;
}

void ClassRegistrator::zd_ClassRegister(u32 hash, const char* name, reflx::zd_CreateFn create) {
    hashes_[hash] = name;
    byName_[name] = create;
}

void ClassRegistrator::zd_MethodRegister(u32 classHash, const reflx::zd_Method* method) {
    // vt+0x28: the record kept under the class (a second record of the same hash replaces the first)
    if (method) methods_[classHash][method->hash] = method;
}

const reflx::zd_Method* ClassRegistrator::zd_MethodGet(u32 classHash, u32 methodHash) {
    // vt+0x48
    return method(classHash, methodHash);
}

const reflx::zd_Method* ClassRegistrator::method(u32 classHash, u32 methodHash) const {
    const auto c = methods_.find(classHash);
    if (c == methods_.end()) return nullptr;
    const auto m = c->second.find(methodHash);
    return m == c->second.end() ? nullptr : m->second;
}

reflx::zd_CreateFn ClassRegistrator::find(std::string_view name) const {
    const auto it = byName_.find(std::string(name));
    return it == byName_.end() ? nullptr : it->second;
}

}  // namespace ai
