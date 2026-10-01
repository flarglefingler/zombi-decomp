#include "motion/modifier.h"

#include <unordered_map>

#include "core/log.h"
#include "res/resource.h"

namespace motion {

std::unique_ptr<Modifier> Modifier::load(const big::Library& library, u32 mtnKey, u32 objectKey) {
    // The files are shared by every object that has them (the level's doors, the zombies' fixed part)
    static std::unordered_map<u32, std::shared_ptr<const File>> files;
    auto it = files.find(mtnKey);
    if (it == files.end()) {
        auto bytes = library.read(mtnKey);
        if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", mtnKey));
        it = files.emplace(mtnKey, std::make_shared<const File>(parseFile(res::Resource(std::move(*bytes))))).first;
    }
    return std::make_unique<Modifier>(mtnKey, objectKey, it->second);
}

}  // namespace motion
