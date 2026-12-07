#pragma once

#include <cstdint>
#include <deque>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Gear/Math/Math.h"
#include "Gear/Types.h"

namespace LyN::World {
class Objects;
}
namespace Host::Network {
class CoopSession;
}

// CoopWorld: the level objects' places in a co-op session (docs/after-finishing/coop.md 12, step C5), engine level and
// the host's. The host's world moves its level objects (the doors, the lifts, the movers, the props the physics
// pushes): the flush names each whose matrix changed (Objects::matrixObserverSet), and about 20 times a second the host
// sends those that moved since they were last sent (a first byte of 0xF1 on the state channel, unreliable). A guest
// shows each 100 ms in the past, between the two states round that time, set on the object after its own object pass
// and before the flush, so whatever its own gamecode did to that object this frame is not what shows. The exe's own
// replication natives (`REP_*`, dead reckoning) are empty stubs with no caller: this is ours.
//
// Not the player's or the zombies' objects (copies, `GameObject::duplicated`): the gamecode's CoopLink does those.
namespace Host::Tools {

class CoopWorld {
public:
    CoopWorld(LyN::World::Objects& objects, Network::CoopSession& session);
    ~CoopWorld();
    CoopWorld(const CoopWorld&) = delete;
    CoopWorld& operator=(const CoopWorld&) = delete;

    // The guest's, before the flush: the states received read, the shown places set
    void guestFrame();

    // The host's, after the flush: the places that changed since the last send, about 20 times a second
    void hostFrame(f64 frameMilliseconds);

    // How many objects the last frames moved (the checks' trace)
    size_t movedCount() const { return lastMoved_; }

private:
    struct Matrix12 {
        f32 values[12] = {};
    };

    struct Sample {
        u32 hostMilliseconds = 0;
        Matrix12 matrix;
    };

    static Matrix12 matrixOf(const Gear::Mat4& matrix);

    LyN::World::Objects& objects_;
    Network::CoopSession& session_;

    // host
    std::unordered_map<u32, Matrix12> pending_;  // the latest of each object that changed since the last send
    std::unordered_map<u32, Matrix12> sent_;     // what each was last sent as
    f64 sendClock_ = 0;
    size_t lastMoved_ = 0;

    // guest
    std::unordered_map<u32, std::deque<Sample>> tracks_;
    std::deque<f64> offsets_;
    f64 offset_ =
        0;  // in use: follows offsetLeast_ smoothly (kOffsetSlewPerSecond), so the shown time never jumps (coop.md 12.68)
    f64 offsetLeast_ = 0;  // the least (arrival - sent) of the window
    f64 lastFrameMilliseconds_ = 0;
    bool offsetKnown_ = false;
    u32 traceTick_ = 0;
};

}  // namespace Host::Tools
