#pragma once

#include <array>

#include "Gear/Types.h"

// rabbids::APPMacroMap's constant tables, which its constructor (0x10212E90) fills: each level's scroll
// (+0x1458) and the travel's navigation between the levels by the stick's direction (+0x8C8). Private to
// Rabbids/UserInterface/GamePad/MacroMap/.
namespace Rabbids::macro_map {

// +0x1458 + 8 × level: the scroll that shows the level (x, y)
// Columns: x, y. Rows: the levels (the areas, two each), in the order of the name tables below (kParts and the
// others): 0 safehouse, 1 and 2 supermarket, 3 to 5 buckingham front, 6 and 7 buckingham bunker, 8 and 9 buckingham
// palace, 10 and 11 ravensflat, 12 and 13 tower, 14 and 15 gas station, 16 and 17 nursery, 18 and 19 church
inline constexpr std::array<std::array<f32, 2>, 20> kScrolls = {{
    {-316.0f, -208.0f},   // 0 safehouse
    {-592.0f, -192.0f},   // 1 supermarket park
    {-592.0f, -192.0f},   // 2 supermarket supermarket
    {0.0f, -167.2f},      // 3 buckingham front gate
    {0.0f, -167.2f},      // 4 buckingham front swamp
    {0.0f, -167.2f},      // 5 buckingham front sewer
    {0.0f, -384.0f},      // 6 buckingham bunker bunker
    {0.0f, -384.0f},      // 7 buckingham bunker royal vault
    {0.0f, -384.0f},      // 8 buckingham palace palace
    {0.0f, -384.0f},      // 9 buckingham palace museum
    {-624.0f, -384.0f},   // 10 ravensflat warehouse
    {-624.0f, -384.0f},   // 11 ravensflat building
    {-495.2f, -334.4f},   // 12 tower pier
    {-495.2f, -334.4f},   // 13 tower tower
    {-556.0f, 0.0f},      // 14 gas station square
    {-556.0f, 0.0f},      // 15 gas station street
    {-683.2f, 0.0f},      // 16 nursery front yard
    {-683.2f, 0.0f},      // 17 nursery school
    {-100.8f, 0.0f},      // 18 church catacomb
    {-100.8f, 0.0f},      // 19 church courtyard
}};

// +0x8C8 + (level × 8 + direction) × 0x10: from a level, by the stick's direction (0 up, 1 up right,
// 2 right, 3 down right, 4 down, 5 down left, 6 left, 7 up left), up to four levels tried in order (−1
// none); the constructor's −1 fill (0x280 words) with its writes
// Rows: the 20 levels (named in the comment of each block), then the 8 directions; columns: the first to the fourth
// level tried. A level without a sewer button (null in kSewerButtons) has all -1 here (nothing to select from it)
inline constexpr std::array<std::array<std::array<i8, 4>, 8>, 20> kNavigation = {{
    // level 0, safehouse
    {{{18, 15, 16, -1},
      {15, 16, -1, -1},
      {1, 13, 16, 10},
      {13, 10, -1, -1},
      {13, 10, 9, 6},
      {9, 6, -1, -1},
      {4, 9, 6, 18},
      {18, -1, -1, -1}}},
    // level 1, supermarket park
    {{{15, 16, -1, -1},
      {16, -1, -1, -1},
      {16, -1, -1, -1},
      {10, -1, -1, -1},
      {13, 10, -1, -1},
      {13, -1, -1, -1},
      {0, -1, -1, -1},
      {18, -1, -1, -1}}},
    // level 2, supermarket supermarket
    {{{-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 3, buckingham front gate
    {{{-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 4, buckingham front swamp
    {{{18, -1, -1, -1},
      {18, 15, -1, -1},
      {0, -1, -1, -1},
      {13, 10, -1, -1},
      {9, 6, -1, -1},
      {6, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 5, buckingham front sewer
    {{{-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 6, buckingham bunker bunker
    {{{4, 18, -1, -1},
      {4, 18, 0, -1},
      {9, 13, 10, 0},
      {10, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 7, buckingham bunker royal vault
    {{{-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 8, buckingham palace palace
    {{{-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 9, buckingham palace museum
    {{{4, 18, 0, -1},
      {0, -1, -1, -1},
      {13, 10, 0, -1},
      {10, -1, -1, -1},
      {-1, -1, -1, -1},
      {6, -1, -1, -1},
      {6, -1, -1, -1},
      {4, -1, -1, -1}}},
    // level 10, ravensflat warehouse
    {{{1, 13, 15, 16},
      {16, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {13, 9, 6, 0},
      {13, 0, -1, -1}}},
    // level 11, ravensflat building
    {{{-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 12, tower pier
    {{{-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 13, tower tower
    {{{1, 15, 16, 0},
      {1, 16, -1, -1},
      {10, -1, -1, -1},
      {10, -1, -1, -1},
      {10, -1, -1, -1},
      {-1, -1, -1, -1},
      {9, 6, 0, -1},
      {0, -1, -1, -1}}},
    // level 14, gas station square
    {{{-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 15, gas station street
    {{{-1, -1, -1, -1},
      {16, -1, -1, -1},
      {16, -1, -1, -1},
      {10, -1, -1, -1},
      {1, 13, 10, 0},
      {0, -1, -1, -1},
      {18, 0, -1, -1},
      {-1, -1, -1, -1}}},
    // level 16, nursery front yard
    {{{-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {10, 1, 13, 0},
      {1, 0, -1, -1},
      {15, 18, 1, 0},
      {-1, -1, -1, -1}}},
    // level 17, nursery school
    {{{-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 18, church catacomb
    {{{-1, -1, -1, -1},
      {15, 16, -1, -1},
      {15, 16, -1, -1},
      {1, 0, -1, -1},
      {0, -1, -1, -1},
      {4, 6, 9, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
    // level 19, church courtyard
    {{{-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1},
      {-1, -1, -1, -1}}},
}};

// The elements' names (0x1035A258 .. 0x1035A5C8, the readiness's tables, null where a level has
// none): per level its part, zombie, objective, sewer, sewer button, glow, pin, shelter and shelter
// flag; per link; per region its name
// Header row: one table per kind of element, each at the address above its definition, in the DLL's order of memory:
// kParts, kZombies, kObjectives, kSewers, kSewerButtons, kGlows, kPins, kShelters, kShelterFlags (twenty entries
// each, 0x50 bytes), then kLinks (ten) and kRegions (ten)
// Each level table is indexed by the level, as the scroll and navigation rows above (0 safehouse ... 19 church
// courtyard); a null entry is a level without that element (a sewer only where there is a manhole, a shelter only
// in four levels)
// 0x1035A258
inline constexpr const char* kParts[20] = {
    "dps_safehouse_part",
    "dps_supermarket_park_part",
    "dps_supermarket_supermarket_part",
    "dps_buckinghamfront_gate_part",
    "dps_buckinghamfront_swamp_part",
    "dps_buckinghamfront_sewer_part",
    "dps_buckinghambunker_bunker_part",
    "dps_buckinghambunker_royalvault_part",
    "dps_buckinghampalace_palace_part",
    "dps_buckinghampalace_museum_part",
    "dps_ravensflat_warehouse_part",
    "dps_ravensflat_building_part",
    "dps_tower_pier_part",
    "dps_tower_tower_part",
    "dps_gasstation_square_part",
    "dps_gasstation_street_part",
    "dps_nursery_frontyard_part",
    "dps_nursery_school_part",
    "dps_church_catacomb_part",
    "dps_church_courtyard_part",
};

// 0x1035A2A8
inline constexpr const char* kZombies[20] = {
    "dps_safehouse_zombie",
    "dps_supermarket_park_zombie",
    "dps_supermarket_supermarket_zombie",
    "dps_buckinghamfront_gate_zombie",
    "dps_buckinghamfront_swamp_zombie",
    "dps_buckinghamfront_sewer_zombie",
    "dps_buckinghambunker_bunker_zombie",
    "dps_buckinghambunker_royalvault_zombie",
    "dps_buckinghampalace_palace_zombie",
    "dps_buckinghampalace_museum_zombie",
    "dps_ravensflat_warehouse_zombie",
    "dps_ravensflat_building_zombie",
    "dps_tower_pier_zombie",
    "dps_tower_tower_zombie",
    "dps_gasstation_square_zombie",
    "dps_gasstation_street_zombie",
    "dps_nursery_frontyard_zombie",
    "dps_nursery_school_zombie",
    "dps_church_catacomb_zombie",
    "dps_courtyard_zombie",
};

// 0x1035A2F8
inline constexpr const char* kObjectives[20] = {
    "dps_safehouse_objective",
    "dps_supermarket_park_objective",
    "dps_supermarket_supermarket_objective",
    "dps_buckinghamfront_gate_objective",
    "dps_buckinghamfront_swamp_objective",
    "dps_buckinghamfront_sewer_objective",
    "dps_buckinghambunker_bunker_objective",
    "dps_buckinghambunker_royalvault_objective",
    "dps_buckinghampalace_palace_objective",
    "dps_buckinghampalace_museum_objective",
    "dps_ravensflat_warehouse_objective",
    "dps_ravensflat_building_objective",
    "dps_tower_pier_objective",
    "dps_tower_tower_objective",
    "dps_gasstation_square_objective",
    "dps_gasstation_street_objective",
    "dps_nursery_frontyard_objective",
    "dps_nursery_school_objective",
    "dps_church_catacomb_objective",
    "dps_church_courtyard_objective",
};

// 0x1035A348
inline constexpr const char* kSewers[20] = {
    "dps_safehouse_sewer",
    "dps_supermarket_supermarket_sewer",
    nullptr,
    nullptr,
    "dps_buckinghamfront_swamp_sewer",
    nullptr,
    "dps_buckinghambunker_bunker_sewer",
    nullptr,
    nullptr,
    "dps_buckinghampalace_museum_sewer",
    "dps_ravensflat_warehouse_sewer",
    nullptr,
    nullptr,
    "dps_tower_tower_sewer",
    nullptr,
    "dps_gasstation_street_sewer",
    "dps_nursery_frontyard_sewer",
    nullptr,
    "dps_church_catacomb_sewer",
    nullptr,
};

// 0x1035A398
inline constexpr const char* kSewerButtons[20] = {
    "dps_safehouse_sewer_button",
    "dps_supermarket_supermarket_sewer_button",
    nullptr,
    nullptr,
    "dps_buckinghamfront_swamp_sewer_button",
    nullptr,
    "dps_buckinghambunker_bunker_sewer_button",
    nullptr,
    nullptr,
    "dps_buckinghampalace_museum_sewer_button",
    "dps_ravensflat_warehouse_sewer_button",
    nullptr,
    nullptr,
    "dps_tower_tower_sewer_button",
    nullptr,
    "dps_gasstation_street_sewer_button",
    "dps_nursery_frontyard_sewer_button",
    nullptr,
    "dps_church_catacomb_sewer_button",
    nullptr,
};

// 0x1035A3E8
inline constexpr const char* kGlows[20] = {
    "dps_safehouse_glow",
    "dps_supermarket_park_glow",
    "dps_supermarket_supermarket_glow",
    "dps_buckinghamfront_gate_glow",
    "dps_buckinghamfront_swamp_glow",
    "dps_buckinghamfront_sewer_glow",
    "dps_buckinghambunker_bunker_glow",
    "dps_buckinghambunker_royalvault_glow",
    "dps_buckinghampalace_palace_glow",
    "dps_buckinghampalace_museum_glow",
    "dps_ravensflat_warehouse_glow",
    "dps_ravensflat_building_glow",
    "dps_tower_pier_glow",
    "dps_tower_tower_glow",
    "dps_gasstation_square_glow",
    "dps_gasstation_street_glow",
    "dps_nursery_frontyard_glow",
    "dps_nursery_school_glow",
    "dps_church_catacomb_glow",
    "dps_church_courtyard_glow",
};

// 0x1035A438
inline constexpr const char* kPins[20] = {
    "dps_safehouse_pin",
    "dps_supermarket_park_pin",
    "dps_supermarket_supermarket_pin",
    "dps_buckinghamfront_gate_pin",
    "dps_buckinghamfront_swamp_pin",
    "dps_buckinghamfront_sewer_pin",
    "dps_buckinghambunker_bunker_pin",
    "dps_buckinghambunker_royalvault_pin",
    "dps_buckinghampalace_palace_pin",
    "dps_buckinghampalace_museum_pin",
    "dps_ravensflat_warehouse_pin",
    "dps_ravensflat_building_pin",
    "dps_tower_pier_pin",
    "dps_tower_tower_pin",
    "dps_gasstation_square_pin",
    "dps_gasstation_street_pin",
    "dps_nursery_frontyard_pin",
    "dps_nursery_school_pin",
    "dps_church_catacomb_pin",
    "dps_church_courtyard_pin",
};

// 0x1035A4D8
inline constexpr const char* kShelters[20] = {
    "dps_safehouse_shelter",
    nullptr,
    nullptr,
    "dps_buckinghamfront_gate_shelter",
    nullptr,
    nullptr,
    "dps_buckinghambunker_bunker_shelter",
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    "dps_gasstation_street_shelter",
    nullptr,
    nullptr,
    nullptr,
    nullptr,
};

// 0x1035A528
inline constexpr const char* kShelterFlags[20] = {
    "dps_safehouse_shelterflag",
    nullptr,
    nullptr,
    "dps_buckinghamfront_gate_shelterflag",
    nullptr,
    nullptr,
    "dps_buckinghambunker_bunker_shelterflag",
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    "dps_gasstation_street_shelterflag",
    nullptr,
    nullptr,
    nullptr,
    nullptr,
};

// 0x1035A578
inline constexpr const char* kLinks[10] = {
    "dps_bunker_front",           "dps_bunker_palace",         "dps_bunker_ravensflat",      "dps_front_tower",
    "dps_safehouse_front",        "dps_safehouse_church",      "dps_supermarket_gasstation", "dps_gasstation_nursery",
    "dps_ravensflat_supermarket", "dps_supermarket_safehouse",
};

// 0x1035A5A0
inline constexpr const char* kRegions[10] = {
    "dps_safehouse_name",        "dps_supermarket_name", "dps_buckinghamfront_name", "dps_buckinghambunker_name",
    "dps_buckinghampalace_name", "dps_ravensflat_name",  "dps_tower_name",           "dps_gasstation_name",
    "dps_nursery_name",          "dps_church_name",
};

}  // namespace Rabbids::macro_map
