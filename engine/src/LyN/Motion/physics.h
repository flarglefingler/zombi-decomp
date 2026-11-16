#pragma once

#include <memory>
#include <vector>

#include "Gear/Core/Types.h"

// The physics manager (the exe's 0x63FB60 object, DAT_00D327E8; docs/formats/motion.md 3): the
// two physics worlds, the collision groups' tables (Motion/collision_group.h) and the frame's step
// (0x647E00), which the frame runs after the old-transform pass and before the world's event 1
// (0x603290). [I] In the exe the manager is also physics::Interface (the gamecode's queries); here
// the interface is physics::Queries, whose stand-ins answer the queries until MOTION's own
// (docs/formats/motion.md 11, package 7), and the manager is its own object, which the session
// makes and the MTN modifiers reach through instance().
namespace physics {
class Interface;
}
namespace LyN::Sound {
class SlibAi;
}

namespace LyN::Motion {

class PhysicsWorld;

class Physics {
public:
    // 0x63FB60, then 0x645850: "Physics Main World" (flags 1, mode 0, 2 substeps) and "Physics Zde
    // World" (flags 1, mode 0, 1 substep, 1 velocity iteration: 0x877BF0)
    Physics();
    ~Physics();
    Physics(const Physics&) = delete;
    Physics& operator=(const Physics&) = delete;

    // DAT_00D327E8: the manager the MTN modifiers create their entities in (null: none, the
    // modifiers stay inert, as the tools that don't run MOTION want)
    static Physics* instance();
    static void setInstance(Physics* p);

    // 0x645820: world 0 (Main) or 1 (Zde)
    PhysicsWorld& world(u32 index) { return *worlds_[index]; }
    const PhysicsWorld& world(u32 index) const { return *worlds_[index]; }
    size_t worldCount() const { return worlds_.size(); }

    // 0x647E00(1): unless paused (+0x20, +0x21), each world's step (0x7317A0) with stepDt, then
    // the frame counter (+0x14) and the physics time (+0x18). (The asynchronous queries, iface
    // vt+0xFC(1), run after it: the caller's.)
    void update(f32 frameDt);

    // 0x645620: the frame's dt (TIME's, DAT_00D93A64) unless +0x1C (1/15) is positive and below it
    f32 stepDt(f32 frameDt) const;

    u32 frame() const { return frame_; }  // +0x14
    f32 time() const { return time_; }    // +0x18
    bool paused = false;                   // +0x20 / +0x21

    // [I] The exe's manager is physics::Interface itself; here the queries' object (physics::
    // Queries), which MOTION's own rays go through (the contact surface 0x647B30, the extraction
    // 0x72D060), and SLib's interface (DAT_00DF81FC), which its contact sounds play through. Null:
    // none (the tools without them)
    physics::Interface* queries = nullptr;
    LyN::Sound::SlibAi* sound = nullptr;

    // DAT_00D32700: the RagdollMaxCount option (0x5FEA10: 5 by default; `RagdollMaxCount:N`, a bare
    // `RagdollMaxCount` 0), which physics::Interface vt+0x10C answers (0x645530)
    u32 ragdollMaxCount = 5;

private:
    std::vector<std::unique_ptr<PhysicsWorld>> worlds_;  // +8 / +0xC
    u32 frame_ = 0;                // +0x14
    f32 time_ = 0;                 // +0x18
    f32 maxDt_ = 0.06666667f;      // +0x1C (0x3D888889)
};

}  // namespace LyN::Motion
