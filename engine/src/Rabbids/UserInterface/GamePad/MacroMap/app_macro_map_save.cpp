// rabbids::APPMacroMap's part of the save: its state into the player's macromapState and back
// (rabbids_save::MacromapState, docs/gameplay/flow/macro_map.md 6).
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/Flow/macromap_state.h"

namespace rabbids {

void APPMacroMap::stateRecord(MacromapState& out) const {
    // 0x10214E90: each array 20 entries (10 for the links and the names), 1 or 0
    out.visibleLevelParts.assign(size_t(kLevels), 0);
    out.visibleShelter.assign(size_t(kLevels), 0);
    out.visibleSewer.assign(size_t(kLevels), 0);
    out.visiblePins.assign(size_t(kLevels), 0);
    for (size_t i = 0; i < size_t(kLevels); i++) {
        out.visibleLevelParts[i] = levels_[i].visited;  // +0x1B4
        out.visibleShelter[i] = levels_[i].shelter;     // +0x1D4
        out.visibleSewer[i] = levels_[i].sewer;         // +0x1CC
        out.visiblePins[i] = levels_[i].pin;            // +0x1E8
    }

    out.visibleLinks.assign(size_t(kLinks), 0);
    for (size_t i = 0; i < size_t(kLinks); i++) out.visibleLinks[i] = links_[i].open;  // +0x6B8
    out.visibleNames.assign(size_t(kRegions), 0);
    for (size_t i = 0; i < size_t(kRegions); i++) out.visibleNames[i] = regions_[i].on;  // +0x704
    out.zombiePlayerLevel = zombiePlace_;        // +0x7B8
    out.objectiveLevel = objectivePlace_;        // +0x7BC
    out.missionItemsLevel = lostItemsPlace_;  // +0x7C0
    out.currentShelter = shelter_;               // +0x7B4
    out.currentLevel = currentPlace_;            // +0x7B0
}

void APPMacroMap::stateRestore(const MacromapState& in) {
    // 0x10214A30. A level array that isn't empty gives the twenty levels' flags ([I] past a shorter
    // array's end the DLL reads on; the snapshot always writes twenty: taken as 0 here)
    auto flag = [](const std::vector<u32>& a, size_t i) { return i < a.size() && a[i] != 0; };
    if (!in.visibleLevelParts.empty())
        for (size_t i = 0; i < size_t(kLevels); i++) levels_[i].visited = flag(in.visibleLevelParts, i);
    if (!in.visibleShelter.empty())
        for (size_t i = 0; i < size_t(kLevels); i++) levels_[i].shelter = flag(in.visibleShelter, i);
    if (!in.visibleSewer.empty())
        for (size_t i = 0; i < size_t(kLevels); i++) levels_[i].sewer = flag(in.visibleSewer, i);

    // The links and the names: as many as the array has, ten at most
    for (size_t i = 0; i < in.visibleLinks.size() && i < size_t(kLinks); i++) links_[i].open = in.visibleLinks[i] != 0;
    for (size_t i = 0; i < in.visibleNames.size() && i < size_t(kRegions); i++)
        regions_[i].on = in.visibleNames[i] != 0;
    if (!in.visiblePins.empty()) {
        // With the pins only: the places (the current one none, no level current; the record's
        // currentLevel isn't read)
        for (size_t i = 0; i < size_t(kLevels); i++) levels_[i].pin = flag(in.visiblePins, i);
        zombiePlace_ = in.zombiePlayerLevel;
        objectivePlace_ = in.objectiveLevel;
        lostItemsPlace_ = in.missionItemsLevel;
        shelter_ = in.currentShelter;
        currentPlace_ = kLevels;
        for (Level& l : levels_) l.current = false;
    }

    // A place set before (0x102153B0's pending +0x1A4, +0x1A8): current and visited again, its
    // region (0x10215430); a link opened before (+0x1AC, +0x1B0): open again
    if (placePending_ && placeNotice_ < kLevels) {
        // ([I] a negative place: the DLL writes before the table; none from the scripts' levels)
        if (0 <= placeNotice_) {
            levels_[size_t(placeNotice_)].current = true;
            levels_[size_t(placeNotice_)].visited = true;
        }

        currentPlace_ = placeNotice_;
        regionOn(placeNotice_);
    }

    placePending_ = false;
    placeNotice_ = kLevels;
    if (linkPending_ && u32(linkNotice_) < u32(kLinks)) links_[size_t(linkNotice_)].open = true;
    linkPending_ = false;
    linkNotice_ = kLinks;
}

}  // namespace rabbids
