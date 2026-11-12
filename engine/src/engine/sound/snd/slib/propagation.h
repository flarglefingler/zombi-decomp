#pragma once

#include <array>
#include <span>

#include "core/math.h"
#include "core/types.h"

namespace physics { class Interface; }
namespace navigation { class Interface; }

// SLib's propagation object (0x5C1DF0, update 0x5CD310). A positioned instance has one
// probe when its type-24 filter requests 0x40000000 (0x5F5250): a 0.07 s ray from the listener to the source, followed only when blocked by two
// paths on navigation layer 7. Its output +0x1D0 is a low-pass cutoff read by 0x5CF1F0.
namespace snd {

class Propagation {
public:
    struct Config {
        u32 layer = 0;
        f32 probeInterval = 0, maxDistance = 0, blendStart = 0, sampleSpacing = 0;
        f32 pathWeight = 0, offset = 0, twoPathRatio = 0, turnMin = 0, turnHard = 0;
        u32 turnLimit = 0;
        f32 smoothing = 0;
        std::array<u32, 10> linkCutoffs{};
        f32 angle1 = 0, angle2 = 0, angle3 = 0;
        u32 angleCutoff1 = 0, angleCutoff2 = 0, angleCutoff3 = 0;
        u32 noPathCutoff = 0;
        f32 keyedGrace = 0;     // P+0x94: seconds a keyed probe outlives its last sound (on the grace list)
        u32 keyedGraceMax = 0;  // P+0x98: entries the grace list takes
    };
    struct Probe {
        u32 state = 1;  // 0x5CE550's states 1..6
        f32 timer = 0, distance = 0;
        core::Vec3 listener, source;
        bool blocked = false;
        // The reset (0x5E7860) leaves +0x1D0 at 0: no result yet, which 0x5CF1F0 hands on as "none".
        // The first completed cycle (state 6) blends from it: 0.9 of the target at the config's 0.1.
        u32 target = 20000, cutoff = 0;
        struct Path {
            bool valid = false;
            f32 length = 0;
            u32 cutoff = 20000;
            std::array<core::Vec3, 16> samples{};
            u32 count = 0;
        } paths[2];
    };

    // Default_Propagation.spo v2: 0x5D0040 copies its fields into 0x5C1DF0's object.
    static Config parse(std::span<const u8> data);
    explicit Propagation(Config config) : config_(config) {}
    void interfaces(physics::Interface* physics, navigation::Interface* navigation) {
        physics_ = physics; navigation_ = navigation;
    }
    void step(Probe& probe, core::Vec3 listener, core::Vec3 source, f32 dt) const;
    const Config& config() const { return config_; }

private:
    bool rayBlocked(core::Vec3 from, core::Vec3 to) const;
    Probe::Path findPath(core::Vec3 from, core::Vec3 to, f32 spacing) const;
    u32 pathCutoff(const Probe::Path& path) const;

    Config config_;
    physics::Interface* physics_ = nullptr;
    navigation::Interface* navigation_ = nullptr;
};

}  // namespace snd
