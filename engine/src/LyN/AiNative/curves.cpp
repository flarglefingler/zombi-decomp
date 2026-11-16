#include "AiNative/curves.h"

#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"

namespace LyN::AiNative {

const LyN::K3D::Curve* Curves::get(u32 key) {
    if (!key) return nullptr;
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second.get();
    std::unique_ptr<LyN::K3D::Curve> curve;
    try {
        auto bytes = library_.read(key);
        if (!bytes) throw Gear::LoadError("not in the archives");
        curve = std::make_unique<LyN::K3D::Curve>(LyN::K3D::parseCurve(LyN::Resource::Resource(std::move(*bytes))));
    } catch (const std::exception& e) {
        Gear::logCoded("AI", Gear::Severity::Warning, 9003, "curve $k%08X (%s): %s", key, library_.nameOf(key).c_str(),
                       e.what());
    }

    return cache_.emplace(key, std::move(curve)).first->second.get();
}

}  // namespace LyN::AiNative
