#include "rabbids/curves.h"

#include "core/bytes.h"
#include "core/log.h"

namespace rabbids {

const k3d::Curve* Curves::get(u32 key) {
    if (!key) return nullptr;
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second.get();
    std::unique_ptr<k3d::Curve> curve;
    try {
        auto bytes = library_.read(key);
        if (!bytes) throw core::LoadError("not in the archives");
        // The game reads a resource by its header's section sizes. Three curves carry spare
        // samples after them (PadControl_Move_StrafeAngleFromPadAngle.crv, the player's, among
        // them), which res::Resource rejects, so they're cut off here.
        if (bytes->size() >= 12) {
            const u64 used = 0x20 + u64(core::readU32(bytes->data())) + core::readU32(bytes->data() + 8);
            if (used < bytes->size()) bytes->resize(size_t(used));
        }
        curve = std::make_unique<k3d::Curve>(k3d::parseCurve(res::Resource(std::move(*bytes))));
    } catch (const std::exception& e) {
        LOG_WARN("curve %08X (%s): %s", key, library_.nameOf(key).c_str(), e.what());
    }
    return cache_.emplace(key, std::move(curve)).first->second.get();
}

}  // namespace rabbids
