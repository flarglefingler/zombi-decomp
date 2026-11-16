#pragma once

#include <unordered_map>

#include "Gear/Math/Math.h"

namespace LyN::Pilot {

// ActorManager (0x403980, vtable 0xD23B78): navmesh frames indexed by actor id.
class ActorManager {
public:
    bool add(u16 id, const void* owner, const Gear::Mat4& frame);
    void remove(u16 id, const void* owner);
    void place(u16 id, const void* owner, const Gear::Mat4& frame);
    const Gear::Mat4* frame(i32 id) const;
    u64 revision() const { return revision_; }

private:
    struct Actor {
        const void* owner;
        Gear::Mat4 frame;
    };

    std::unordered_map<u16, Actor> actors_;
    u64 revision_ = 0;
};

}  // namespace LyN::Pilot
