#include "Pilot/ActorManager.h"

#include "Gear/Logging/Log.h"

#include <algorithm>

namespace LyN::Pilot {

bool ActorManager::add(u16 id, const void* owner, const Gear::Mat4& frame) {
    // 0x413A60: an existing id is refused, not replaced.
    if (!actors_.emplace(id, Actor{owner, frame}).second) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9008, "Actor already registered : %d", id);
        return false;
    }

    revision_++;
    return true;
}

void ActorManager::remove(u16 id, const void* owner) {
    // 0x413BA0, through EditorImplementation 0xBA0290.
    const auto found = actors_.find(id);
    if (found != actors_.end() && found->second.owner == owner) {
        actors_.erase(found);
        revision_++;
    }
}

void ActorManager::place(u16 id, const void* owner, const Gear::Mat4& frame) {
    // 0xB9FAD0 -> 0xBC5700 -> 0x405210.
    const auto found = actors_.find(id);
    if (found != actors_.end() && found->second.owner == owner) {
        if (!std::equal(std::begin(frame.m), std::end(frame.m), std::begin(found->second.frame.m))) revision_++;
        found->second.frame = frame;
    }
}

const Gear::Mat4* ActorManager::frame(i32 id) const {
    // 0x413A20: the exact id, null when absent.
    if (id < 0 || id > 0xFFFF) return nullptr;
    const auto found = actors_.find(u16(id));
    return found == actors_.end() ? nullptr : &found->second.frame;
}

}  // namespace LyN::Pilot
