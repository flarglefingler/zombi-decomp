// rabbids::DRCManager's macro map: the travel a manhole asks, the CCTV's quick view, their ends
// (docs/gameplay/flow/macro_map.md 3).
#include "rabbids/drc/macro_map/app_macro_map.h"
#include "rabbids/managers/drc_manager.h"

namespace rabbids {

namespace {
constexpr i32 kCctvApp = 27;  // the CCTV application (DRC_AppCCTV)
}  // namespace

APPMacroMap* DRCManager::macroMap() const {
    // 0x102AAE70
    return dynamic_cast<APPMacroMap*>(entries_[kMacroMap].app);
}

void DRCManager::macroMapTravelOpen(zd_OBJ* manhole) {
    // 0x102AC9A0
    travelAsked_ = true;
    if (entries_[kMacroMap].group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0)
        current_ = kMacroMap;
    if (APPMacroMap* map = macroMap()) map->travelOpen(manhole);
}

void DRCManager::macroMapQuickView(i32 level) {
    // 0x102AC930
    quickViewAsked_ = true;
    if (current_ == kCctvApp) current_ = -1;
    if (entries_[kMacroMap].group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0)
        current_ = kMacroMap;
    if (APPMacroMap* map = macroMap()) map->quickViewSet(true, level);  // 0x102159B0
}

void DRCManager::macroMapTravelClose() {
    // 0x102ACCF0
    travelAsked_ = false;
    if (current_ == kMacroMap) current_ = -1;
    if (APPMacroMap* map = macroMap()) map->travelClose();  // 0x10215A40, +0x8B4, +0x8C4
}

void DRCManager::macroMapQuickViewClose() {
    // 0x102ACCA0
    quickViewAsked_ = false;
    if (current_ == kMacroMap) current_ = -1;
    if (entries_[kCctvApp].group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0) current_ = kCctvApp;
}

bool DRCManager::macroMapTravelling() const {
    // 0x102ABE50
    if (current_ != kMacroMap) return false;
    const APPMacroMap* map = macroMap();
    return map && map->travel();
}

}  // namespace rabbids
