#pragma once

#include <array>
#include <span>
#include <vector>

#include "Gear/Math/Math.h"
#include "Gear/Types.h"

// SLib's sound propagation: how a sound behind a wall or a door is heard (the propagation object 0x5C1DF0, its update
// 0x5CD310). Every positioned sound that asks for it owns a probe that now and then casts a ray from the listener to
// the sound and, when a wall is in the way, asks the navigation for the two paths round it; the probe then says where
// the sound seems to come from and how far its low-pass cutoff falls.
//   Propagation         the config read from Default_Propagation.spo (SPO_ v2) and the steps of one probe: step
//                       (0x5CE550), follow (0x5CD610), join (0x5CF960), release (0x5CE1D0 / 0x5CEE90), perceive
//                       (0x5D0310).
//   Propagation::Probe  one sound's state: the cycle it is in, the point it is heard from, its cutoff and its two paths.
// The update over all probes (System::propagationUpdate, 0x5CD310) is in Propagation.cpp.
// Was: Propagation.h.
// Docs: docs/formats/sound.md (Field cutoff and propagation).

namespace physics {
class Interface;
}
namespace navigation {
class Interface;
}

// SLib's propagation object (0x5C1DF0, update 0x5CD310). A positioned instance has one
// probe when its type-24 filter requests 0x40000000 (0x5F5250): a 0.07 s ray from the listener to the source, followed only when blocked by two
// paths on navigation layer 7. Its output +0x1D0 is a low-pass cutoff read by 0x5CF1F0; its +0x10 is the point the sound
// is heard from (0x5D5CE0 places a registered voice there), smoothed by 0x5D0310 towards the point the path gives (+0x1C).
// The probes that look in one direction share a leader's result for up to two seconds (0x5CF960, 0x5CD610).
namespace LyN::Sound {

class Propagation {
public:
    // A low-pass cutoff in Hz that filters nothing (0x5CF0D0 hands it back for a link type it does not know)
    static constexpr u32 kOpenCutoff = 20000;

    // A key's bone that means "the object itself" (0x5CD8E0: bone 0xFF is the object's position)
    static constexpr u32 kNoBone = 0xFF;

    // The cutoffs by link type (+0x44..+0x68): the types 1, 2, 4 ... 512, one cutoff each (0x5CF0D0)
    static constexpr u32 kLinkCutoffCount = 10;

    // The samples a path keeps (0x5CD990)
    static constexpr u32 kPathSampleCount = 16;

    // The query holders (0x5CE120's pool) a probe takes one of for its ray
    static constexpr size_t kHolderCount = 16;

    // The probe's states (0x5CE550); state 4 (asking for the two paths) is carried out inside state 3 and never stored
    static constexpr u32 kProbeWaiting = 1;
    static constexpr u32 kProbeCastRay = 2;
    static constexpr u32 kProbeReadRay = 3;
    static constexpr u32 kProbeAskPaths = 4;
    static constexpr u32 kProbeReadPaths = 5;
    static constexpr u32 kProbeBlend = 6;

    // What a cycle found (Probe::result); 3 and 4 have no path to follow
    static constexpr u32 kResultFirstPath = 0;
    static constexpr u32 kResultSecondPath = 1;
    static constexpr u32 kResultBothPaths = 2;
    static constexpr u32 kResultClearLine = 3;
    static constexpr u32 kResultNoPath = 4;

    struct Config {
        u32 layer = 0;
        f32 listenerHeight = 0;                // +0x0C: added to the listener's height for the rays
        f32 probeInterval = 0;                 // +0x10
        f32 maxDistance = 0;                   // +0x14
        f32 blendStart = 0;                    // +0x18
        f32 sampleSpacing = 0;                 // +0x1C

        // +0x20: the share of the angle to the target the perceived point keeps (0x5D0310)
        f32 perceivedAngle = 0;
        f32 perceivedDistance = 0;             // +0x24: the share of the distance change it takes
        f32 pathWeight = 0;                    // +0x28
        f32 offset = 0;                        // +0x2C
        f32 twoPathRatio = 0;                  // +0x30
        f32 turnMin = 0;                       // +0x34
        f32 turnHard = 0;                      // +0x38
        u32 turnLimit = 0;                     // +0x3C
        f32 smoothing = 0;                     // +0x40
        std::array<u32, kLinkCutoffCount> linkCutoffs{};
        f32 angle1 = 0;
        f32 angle2 = 0;
        f32 angle3 = 0;
        u32 angleCutoff1 = 0;
        u32 angleCutoff2 = 0;
        u32 angleCutoff3 = 0;
        u32 noPathCutoff = 0;                  // +0x84
        f32 followInterval = 0;                // +0x88: seconds between two draws of the leaders
        f32 followTime = 0;                    // +0x8C: seconds a probe follows a leader
        f32 followAngle = 0;                   // +0x90: degrees within which a probe follows a leader
        f32 keyedGrace = 0;  // +0x94: seconds a keyed probe outlives its last sound (on the grace list)
        u32 keyedGraceMax = 0;  // +0x98: entries the grace list takes
    };

    struct Probe {
        u32 state = kProbeWaiting;  // 0x5CE550's states 1..6 (+0x00)
        f32 timer = 0;  // +0x04

        // The point the sound is heard from (+0x10): the source until the probe has completed a cycle, then smoothed
        // towards `target` (0x5D0310)
        Gear::Vec3 perceived;
        Gear::Vec3 target;  // +0x1C: the point the line or the path gives (0x5CE550's states 3 to 5)
        Gear::Vec3 listener;  // +0x28: the listener when the cycle began
        Gear::Vec3 source;  // +0x34: the instance's position, taken each update (0x5D0790)
        bool blocked = false;  // +0x1E4

        // The reset (0x5E7860) leaves +0x1D0 at 0: no result yet, which 0x5CF1F0 hands on as "none".
        // The first completed cycle (state 6) blends from it: 0.9 of the target at the config's 0.1.
        u32 targetCutoff = kOpenCutoff;  // +0x1D4
        u32 cutoff = 0;  // +0x1D0
        f32 distance = 0;  // +0x1D8

        // +0x1DC: what the cycle found: 0 the first path, 1 the second, 2 both, 3 a clear line (or out of range), 4 no path
        u32 result = kResultNoPath;
        bool completed = false;  // +0x1E8: a cycle has been completed
        bool fresh = true;  // +0x1EC: cleared by a completed cycle, set when it joins a leader
        bool leading = false;  // +0x1F0: on the leader list
        Probe* leader = nullptr;  // +0x1E0: the probe whose direction it follows, none: it steps itself
        bool holder = false;  // +0x200: it holds one of the 16 query holders (state 3 gives it back)

        // +0x1F4 / +0x1F8 (0x5D01C0): the object and bone whose keyed probe this one follows (it is then on the followers'
        // list and steps no more), none / 0xFF
        const void* keyObject = nullptr;
        u32 keyBone = kNoBone;

        // What the navigation found for one of the two lines offset either side of the direct one
        struct Path {
            bool valid = false;  // the path object's status is complete
            f32 length = 0;
            u32 cutoff = kOpenCutoff;  // +0x1C8: the lowest of its links' cutoffs
            std::array<Gear::Vec3, kPathSampleCount> samples{};
            u32 count = 0;  // +0x1C0
        } paths[2];
    };

    // Default_Propagation.spo v2: 0x5D0040 copies its fields into 0x5C1DF0's object.
    static Config parse(std::span<const u8> data);
    explicit Propagation(Config config) : config_(config) {}
    void interfaces(physics::Interface* physics, navigation::Interface* navigation) {
        physics_ = physics;
        navigation_ = navigation;
    }

    // 0x5CE550: one update of a probe that steps itself. `listener` is the listener's position without the config's
    // height. A probe that completes a cycle looks for a leader (0x5CF960) among `leaders`.
    void step(Probe& probe, Gear::Vec3 listener, f32 dt, std::vector<Probe*>& leaders);

    // 0x5CD610: a probe that follows `leader` takes its direction
    void follow(Probe& probe, const Probe& leader, f32 dt) const;

    // 0x5CF960: the probe follows the first leader in a direction within the config's angle, else it leads
    void join(Probe& probe, std::vector<Probe*>& leaders);

    // 0x5CE1D0 / 0x5CEE90: a probe released gives its query holder back
    void release(Probe& probe);

    // 0x5D0310: `perceived` turned towards `target` about `listener` by the share of the angle the config does not keep
    // and moved in distance by its share; its height is the source's
    void perceive(Gear::Vec3& perceived, Gear::Vec3 target, Gear::Vec3 source, Gear::Vec3 listener) const;
    const Config& config() const { return config_; }
    size_t holdersFree() const { return holders_; }

private:
    bool rayBlocked(Gear::Vec3 from, Gear::Vec3 to) const;
    Probe::Path findPath(Gear::Vec3 from, Gear::Vec3 to, f32 spacing) const;
    u32 turnCutoff(const Probe::Path& path) const;  // 0x5CDD10
    Gear::Vec3 pathDirection(const Probe::Path& path) const;  // 0x5CDFE0
    void clearLine(Probe& probe) const;  // 0x5CE60B

    Config config_;
    physics::Interface* physics_ = nullptr;
    navigation::Interface* navigation_ = nullptr;
    size_t holders_ = kHolderCount;  // 0x5CE120's pool of query holders (the rays of one update are limited to them)
};

}  // namespace LyN::Sound
