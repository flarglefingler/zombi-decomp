#include "AiNative/ClassRegistrator.h"

namespace LyN::AiNative {

void ClassRegistrator::recordRegister(const reflx::RecordDescriptor& record) {
    records_.insert_or_assign(record.hash, record);
}

const reflx::RecordDescriptor* ClassRegistrator::record(u32 hash) const {
    const auto found = records_.find(hash);
    return found == records_.end() ? nullptr : &found->second;
}

void ClassRegistrator::classRegister(u32 hash, const char* name, reflx::CreateFn create) {
    hashes_[hash] = name;
    byName_[name] = create;
}

void ClassRegistrator::methodRegister(u32 classHash, const reflx::Method* method) {
    // vt+0x28: the record kept under the class (a second record of the same hash replaces the first)
    if (method) methods_[classHash][method->hash] = method;
}

const reflx::Method* ClassRegistrator::methodGet(u32 classHash, u32 methodHash) {
    // vt+0x48
    return method(classHash, methodHash);
}

const reflx::Method* ClassRegistrator::method(u32 classHash, u32 methodHash) const {
    const auto c = methods_.find(classHash);
    if (c == methods_.end()) return nullptr;
    const auto m = c->second.find(methodHash);
    return m == c->second.end() ? nullptr : m->second;
}

reflx::CreateFn ClassRegistrator::find(std::string_view name) const {
    const auto it = byName_.find(std::string(name));
    return it == byName_.end() ? nullptr : it->second;
}

}  // namespace LyN::AiNative
