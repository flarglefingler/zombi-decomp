#pragma once

#include <array>
#include <unordered_map>
#include <vector>

#include "Gear/Types.h"

// ShadowMapPool: the spot lights' shadow maps and who holds them. The exe makes a fixed number of maps per level
// (DAT_00D303F0, DAT_00D303F4, DAT_00D303F8: 24, 6 and 1, read by the pool's constructor 0x4A0140, never written)
// and a light that casts shadows takes one of its level's each frame, in the order the view's deferred list holds the
// lights (0x4B3F30 -> 0x49CF40); a light that finds none is drawn unshadowed (0x4AFD20: 0x4B4950 fails) and with no
// shaft. The routines mirrored, all checked to the decision under the emulator (tools/shadow_pool_golden.py, `zd_dump
// --check-shadow-pool`):
//   0x4A0500  the light's map: the one it holds while that was drawn this update tick, else a free one of its level,
//             else the least recently used one not used this frame, else none; the light lets go of its old one and
//             the map's old owner of the map
//   0x4A0680  that choice (a free slot first, in index order; else the smallest stamp below the frame's, the first of
//             equal ones)
//   0x49CC90  a light lets go of its map (the map is free and must be drawn again)
//   0x49D5C0  every map held is let go of, with the update tick (0x476DD0: the device's update counter +0x344, then
//             0x49D5C0 on the pool), so every frame starts with all maps free and the lights' order alone decides
//   0x4AF9E0  a map drawn is stamped with the update counter
// The device's draw counter (+0x348, 0x47F210) is the stamp of a use. Level 3 is the sun's map (0x4A0500's own
// branch: the sun's one buffer, not a pool; the engine's sun draws its own cascades); a level below 0 or above 3 takes
// the level 0 pool as the exe's `else` does. The mode of a light (+0x94: 0, 1 and 2) picks which of the light's two
// map slots (+0xBC, +0xD0) it uses; every shipped shadow spot is mode 2 (1,496 of 1,496 .lig, tools/data_census.py
// lights), which uses +0xBC only, and that is the slot modelled. docs/formats/lighting.md (Spot shadow maps).
namespace LyN::K3D {

class ShadowMapPool {
public:
    static constexpr u32 kLevels = 3;
    static constexpr std::array<u32, kLevels> kMapCounts = {24, 6, 1};  // DAT_00D303F0 / F4 / F8
    static constexpr int kSunLevel = 3;

    using Owner = u64;  // a light: the caller's identity for it

    // A map: its level's pool and its index in it
    struct Map {
        u32 pool = 0;
        u32 index = 0;
        bool operator==(const Map& other) const { return pool == other.pool && index == other.index; }
    };

    ShadowMapPool();

    // 0x476DD0: the update tick (+0x344 counts it) and 0x49D5C0, which lets go of every map held
    void updateTick();

    // 0x47F210: a new draw frame (+0x348): the stamp the maps used in it carry
    void drawFrame() { drawStamp_++; }

    // 0x4A0500 (the light's first slot, +0xBC): the map `owner` holds from now on for a light of `level` (the light's
    // +0x93: 0 to 2), or none
    bool acquire(Owner owner, int level, Map& map);

    // 0x4AF9E0: the owner's map was drawn this update tick. False when the owner holds none; `stale` says the map was
    // not drawn yet this tick (the exe draws it only then)
    bool drawn(Owner owner, bool& stale);

    // 0x49CC90: the owner lets go of its map
    void release(Owner owner);

    bool holds(Owner owner, Map* map = nullptr) const;

    // How many maps of a pool have an owner now
    u32 held(u32 pool) const;

    u32 updateCount() const { return updateTick_; }
    u32 drawCount() const { return drawStamp_; }

    // The pool a light of this level takes from (0x4A0500: level 1 and 2 their own, the sun's 3 not a pool, else 0)
    static u32 poolOf(int level) { return level == 1 ? 1u : level == 2 ? 2u : 0u; }

private:
    struct Slot {
        bool used = false;
        Owner owner = 0;  // +0x90
        u32 stamp = 0;  // +0x84: the draw frame it was last used in
        u32 drawnTick = 0;  // +0x88: the update tick it was last drawn in (0: must be drawn)
    };

    // 0x4A0680: the slot to take, or -1
    int choose(u32 pool) const;

    std::array<std::vector<Slot>, kLevels> pools_;
    std::unordered_map<Owner, Map> holders_;  // the lights' +0xBC
    u32 updateTick_ = 0;  // device +0x344
    u32 drawStamp_ = 0;  // device +0x348
};

}  // namespace LyN::K3D
