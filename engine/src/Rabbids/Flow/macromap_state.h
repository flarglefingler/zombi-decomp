#pragma once

#include <vector>

#include "Gear/Core/Types.h"

namespace rabbids {

// rabbids_save::MacromapState (hash 0xB7E778EB, 0x74 bytes, registration 0x101B6AF0): the player's
// macromapState (rabbids_save::Player), the save manager's +0xCC8, which the GamePad's macro map
// fills at the snapshot (0x101BFD50 -> 0x101BFC00 -> 0x10214E90) and reads back at the player's
// state's load (0x101BE380 -> 0x101BE220 -> 0x10214A30). Every field is a u32 (type 6); the arrays
// hold 0 or 1 (docs/gameplay/flow/macro_map.md 6)
struct MacromapState {
    std::vector<u32> visibleLevelParts;  // +0x00: each level's visited flag (20)
    std::vector<u32> visibleShelter;     // +0x10: each level's shelter (20)
    std::vector<u32> visibleSewer;       // +0x20: each level's manhole (20)
    std::vector<u32> visibleLinks;       // +0x30: each link open (10)
    std::vector<u32> visibleNames;       // +0x40: each region's name shown (10)
    std::vector<u32> visiblePins;        // +0x50: each level's pin (20)
    i32 zombiePlayerLevel = 0;           // +0x60: the zombie's place (the map's +0x7B8)
    i32 objectiveLevel = 0;              // +0x64: the objective's place (+0x7BC)
    i32 missionItemsLevel = 0;           // +0x68: the objectives' highlight (+0x7C0)
    i32 currentShelter = 0;              // +0x6C: the shelter (+0x7B4)
    i32 currentLevel = 0;                // +0x70: the current place (+0x7B0; written, never read back)
};

}  // namespace rabbids
