#include "AiNative/curves.h"

#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"

namespace ai {

const k3d::Curve* Curves::get(u32 key) {
    if (!key) return nullptr;
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second.get();
    std::unique_ptr<k3d::Curve> curve;
    try {
        auto bytes = library_.read(key);
        if (!bytes) throw core::LoadError("not in the archives");
        curve = std::make_unique<k3d::Curve>(k3d::parseCurve(res::Resource(std::move(*bytes))));
    } catch (const std::exception& e) {
        LOG_WARN("curve %08X (%s): %s", key, library_.nameOf(key).c_str(), e.what());
    }

    return cache_.emplace(key, std::move(curve)).first->second.get();
}

}  // namespace ai
