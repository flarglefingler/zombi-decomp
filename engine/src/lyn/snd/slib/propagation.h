#pragma once

#include <array>
#include <span>
#include <vector>

#include "gear/math.h"
#include "gear/types.h"

namespace physics { class Interface; }
namespace navigation { class Interface; }

// SLib's propagation object (0x5C1DF0, update 0x5CD310). A positioned instance has one
// probe when its type-24 filter requests 0x40000000 (0x5F5250): a 0.07 s ray from the listener to the source, followed only when blocked by two
// paths on navigation layer 7. Its output +0x1D0 is a low-pass cutoff read by 0x5CF1F0; its +0x10 is the point the sound
// is heard from (0x5D5CE0 places a registered voice there), smoothed by 0x5D0310 towards the point the path gives (+0x1C).
// The probes that look in one direction share a leader's result for up to two seconds (0x5CF960, 0x5CD610).
namespace snd {

class Propagation {
public:
    struct Config {
        u32 layer = 0;
        f32 listenerHeight = 0;                // +0x0C: added to the listener's height for the rays
        f32 probeInterval = 0, maxDistance = 0, blendStart = 0, sampleSpacing = 0;
        f32 perceivedAngle = 0;                // +0x20: the share of the angle to the target the perceived point keeps (0x5D0310)
        f32 perceivedDistance = 0;             // +0x24: the share of the distance change it takes
        f32 pathWeight = 0, offset = 0, twoPathRatio = 0, turnMin = 0, turnHard = 0;
        u32 turnLimit = 0;
        f32 smoothing = 0;
        std::array<u32, 10> linkCutoffs{};
        f32 angle1 = 0, angle2 = 0, angle3 = 0;
        u32 angleCutoff1 = 0, angleCutoff2 = 0, angleCutoff3 = 0;
        u32 noPathCutoff = 0;
        f32 followInterval = 0;  // +0x88: seconds between two draws of the leaders
        f32 followTime = 0;      // +0x8C: seconds a probe follows a leader
        f32 followAngle = 0;     // +0x90: degrees within which a probe follows a leader
        f32 keyedGrace = 0;      // +0x94: seconds a keyed probe outlives its last sound (on the grace list)
        u32 keyedGraceMax = 0;   // +0x98: entries the grace list takes
    };
    struct Probe {
        u32 state = 1;  // 0x5CE550's states 1..6 (+0x00)
        f32 timer = 0;  // +0x04
        // The point the sound is heard from (+0x10): the source until the probe has completed a cycle, then smoothed
        // towards `target` (0x5D0310)
        core::Vec3 perceived;
        core::Vec3 target;    // +0x1C: the point the line or the path gives (0x5CE550's states 3 to 5)
        core::Vec3 listener;  // +0x28: the listener when the cycle began
        core::Vec3 source;    // +0x34: the instance's position, taken each update (0x5D0790)
        bool blocked = false;  // +0x1E4
        // The reset (0x5E7860) leaves +0x1D0 at 0: no result yet, which 0x5CF1F0 hands on as "none".
        // The first completed cycle (state 6) blends from it: 0.9 of the target at the config's 0.1.
        u32 targetCutoff = 20000;  // +0x1D4
        u32 cutoff = 0;            // +0x1D0
        f32 distance = 0;          // +0x1D8
        // +0x1DC: what the cycle found: 0 the first path, 1 the second, 2 both, 3 a clear line (or out of range), 4 no path
        u32 result = 4;
        bool completed = false;  // +0x1E8: a cycle has been completed
        bool fresh = true;       // +0x1EC: cleared by a completed cycle, set when it joins a leader
        bool leading = false;    // +0x1F0: on the leader list
        Probe* leader = nullptr;  // +0x1E0: the probe whose direction it follows, none: it steps itself
        bool holder = false;     // +0x200: it holds one of the 16 query holders (state 3 gives it back)
        // +0x1F4 / +0x1F8 (0x5D01C0): the object and bone whose keyed probe this one follows (it is then on the followers'
        // list and steps no more), none / 0xFF
        const void* keyObject = nullptr;
        u32 keyBone = 0xFF;
        struct Path {
            bool valid = false;  // the path object's status is complete
            f32 length = 0;
            u32 cutoff = 20000;  // +0x1C8: the lowest of its links' cutoffs
            std::array<core::Vec3, 16> samples{};
            u32 count = 0;       // +0x1C0
        } paths[2];
    };

    // Default_Propagation.spo v2: 0x5D0040 copies its fields into 0x5C1DF0's object.
    static Config parse(std::span<const u8> data);
    explicit Propagation(Config config) : config_(config) {}
    void interfaces(physics::Interface* physics, navigation::Interface* navigation) {
        physics_ = physics; navigation_ = navigation;
    }
    // 0x5CE550: one update of a probe that steps itself. `listener` is the listener's position without the config's
    // height. A probe that completes a cycle looks for a leader (0x5CF960) among `leaders`.
    void step(Probe& probe, core::Vec3 listener, f32 dt, std::vector<Probe*>& leaders);
    // 0x5CD610: a probe that follows `leader` takes its direction
    void follow(Probe& probe, const Probe& leader, f32 dt) const;
    // 0x5CF960: the probe follows the first leader in a direction within the config's angle, else it leads
    void join(Probe& probe, std::vector<Probe*>& leaders);
    // 0x5CE1D0 / 0x5CEE90: a probe released gives its query holder back
    void release(Probe& probe);
    // 0x5D0310: `perceived` turned towards `target` about `listener` by the share of the angle the config does not keep
    // and moved in distance by its share; its height is the source's
    void perceive(core::Vec3& perceived, core::Vec3 target, core::Vec3 source, core::Vec3 listener) const;
    const Config& config() const { return config_; }
    size_t holdersFree() const { return holders_; }

private:
    bool rayBlocked(core::Vec3 from, core::Vec3 to) const;
    Probe::Path findPath(core::Vec3 from, core::Vec3 to, f32 spacing) const;
    u32 turnCutoff(const Probe::Path& path) const;  // 0x5CDD10
    core::Vec3 pathDirection(const Probe::Path& path) const;  // 0x5CDFE0
    void clearLine(Probe& probe) const;  // 0x5CE60B

    Config config_;
    physics::Interface* physics_ = nullptr;
    navigation::Interface* navigation_ = nullptr;
    size_t holders_ = 16;  // 0x5CE120's pool of query holders (the rays of one update are limited to them)
};

}  // namespace snd
