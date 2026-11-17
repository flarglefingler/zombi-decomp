#include <cmath>
#include <cstdio>

#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Flow/Universe.h"

// DrcManagerApps (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   DrcManagerApps.cpp            (no class of its own)
//   DrcManagerApps.cpp         (no class of its own)
//   DrcManagerApps.cpp          (no class of its own)
//   DrcManagerApps.cpp            (no class of its own)

namespace Rabbids {

// rabbids::DRCManager's jamming: a jammer near the player jams the Prepper pad's minimap and scanner
// (docs/gameplay/minimap.md 4.10).
void DRCManager::jam(OBJ* source, i32 mask) {
    // 0x102AC2E0: the mask (+0x670: 1 the minimap, 2 the scanner) set when it's 3 or none was, else 3 when
    // it differs; the closest source kept (+0x664, +0x668: its distance to the game player's actor)
    if (mask == 0) return;
    if (mask == 3 || jamMask_ == 0)
        jamMask_ = u32(mask);
    else if (u32(mask) != jamMask_)
        jamMask_ = 3;
    if (!source || !player_ || !player_->actor) return;  // ([I] the DLL reads the game player's actor without a test)
    const Gear::Vec3 s = source->posGet();
    const Gear::Vec3 p = player_->actor->object->posGet();
    const bool kept = jamSource_ && g_AIFunctionTable->SCR_ObjRefResolve(jamSource_);
    const f32 d = std::sqrt((p.y - s.y) * (p.y - s.y) + (p.x - s.x) * (p.x - s.x) + (p.z - s.z) * (p.z - s.z));

    if (kept && jamDistance_ <= d) return;
    jamDistance_ = d;
    jamSource_ = g_AIFunctionTable->OBJ_ObjRefGet(source);  // 0x1000B810
}

void DRCManager::jammingUpdate() {
    // 0x102AE7A0
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const bool wasJamming = jamSound_;
    jammed_ = jamSound_ = false;
    if (fire) fire->movieElementSetVisible(2, elements_[kJam], false);  // dps_jam

    // Jammed: the minimap on with the mask's 1, or the scanner (0x102AAB80(0x12)) on with its 2; the jam's
    // sound with either bit
    const auto* scanner = dynamic_cast<const DRCApplication*>(application(kAim));
    const bool scannerOn = scanner && scanner->on();
    if (jamMask_ != 0) {
        const DRCApplication* minimap = applicationAt(kMiniMap);
        if ((minimap && minimap->on() && (jamMask_ & 1)) || (scannerOn && (jamMask_ & 2))) jammed_ = true;
        if ((jamMask_ & 1) || (jamMask_ & 2)) jamSound_ = true;
    }

    // Its sound: 0x23 (the tracked list) at its start, the tracked one stopped and 0x24 at its end
    if (jamSound_ && !wasJamming) {
        sounds_.playItem(0x23, true, nullptr, 0, false, i64(0xFFFFFFFFu));  // 0x1003A180
    } else if (!jamSound_ && wasJamming) {
        sounds_.trackedStop();  // 0x1003A4B0
        sounds_.playItem(0x24, true, nullptr, 0, false, i64(0xFFFFFFFFu));
    }

    // The source's distance as the parameter 0xB0 on the own list (0x10039E60(.., 1): the untracked list,
    // not the jam's: docs/known-bugs.md #182)
    if (jamSound_) sounds_.listParamSet(true, 0xB0, jamDistance_);

    // dps_jam (player 2) at (0, 0) and shown while jammed
    if (fire && fire->isMovieElementValid(2, elements_[kJam])) {
        if (jammed_) fire->movieElementSetPosXY(2, elements_[kJam], 0.0f, 0.0f);  // vt+0x64
        fire->movieElementSetVisible(2, elements_[kJam], jammed_);
    }

    jamMask_ = 0;
    jamSource_ = nullptr;
}

// rabbids::DRCManager: ZD_LOOT_TRACE's line of its state (docs/gameplay/loot.md 9). A diagnostic of
// ours: it reads, it changes nothing.
namespace {

// A slot holder (the player's puncher or grabber, +0xE54 / +0xE50) as "-" or "<key>/<serial> alive 0|1"
void holderText(OBJ* holder, char* out, size_t size) {
    if (!holder) {
        std::snprintf(out, size, "-");
        return;
    }

    const Actor* actor = instanceOf<Actor>(holder);
    std::snprintf(out, size, "%08X/%u alive %d", holder->saveKeyGet(), holder->debugSerialGet(),
                  actor && actor->alive() ? 1 : 0);
}

}  // namespace

void DRCManager::lootTrace(const char* why) const {
    if (!loot_trace::on()) return;
    const AppInventory* inv = inventory();
    const PlayableActor* actor = player_ ? player_->actor : nullptr;

    // Who holds the player's attack slots: a zombie that has begun its attack closes the loot screen with no exit
    // (0x101FD4B0, docs/gameplay/loot.md 10), and a holder that never lands its blow leaves the kneel
    char puncher[64], grabber[64];
    holderText(actor ? actor->puncher() : nullptr, puncher, sizeof puncher);
    holderText(actor ? actor->grabber() : nullptr, grabber, sizeof grabber);
    loot_trace::line("drc %s: ready %d current %d asked %d open %d close %d | inventory entry %d on %d looting %d "
                     "ref %d naked %d | pause %d usable %d canDo43 %d level %d may-open %d may-pause %d | "
                     "puncher %s grabber %s",
                     why, ready_ ? 1 : 0, current_, asked_, open_ ? 1 : 0, close_ ? 1 : 0,
                     entries_[kInventory].present ? 1 : 0, inv && inv->on() ? 1 : 0, inv && inv->looting() ? 1 : 0,
                     inv && inv->lootRefSet() ? 1 : 0, inv && inv->naked() ? 1 : 0,
                     int(g_AIFunctionTable->WOR_PauseIsActive(0, 0)), appsUsable() ? 1 : 0,
                     actor && actor->canDo(0x43, false) ? 1 : 0, player_ ? player_->drcLevel : -1,
                     groupOneMayOpen() ? 1 : 0, pauseMayCome() ? 1 : 0, puncher, grabber);
}

// rabbids::DRCManager's macro map: the travel a manhole asks, the CCTV's quick view, their ends
// (docs/gameplay/flow/macro_map.md 5).
namespace {}  // namespace

APPMacroMap* DRCManager::macroMap() const {
    // 0x102AAE70
    return dynamic_cast<APPMacroMap*>(entries_[kMacroMap].app);
}

void DRCManager::macroMapTravelOpen(OBJ* manhole) {
    // 0x102AC9A0
    travelAsked_ = true;
    if (entries_[kMacroMap].group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0) current_ = kMacroMap;
    if (APPMacroMap* map = macroMap()) map->travelOpen(manhole);
}

void DRCManager::macroMapQuickView(i32 level) {
    // 0x102AC930
    quickViewAsked_ = true;
    if (current_ == kCctvApplication) current_ = -1;
    if (entries_[kMacroMap].group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0) current_ = kMacroMap;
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
    if (entries_[kCctvApplication].group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0)
        current_ = kCctvApplication;
}

bool DRCManager::macroMapTravelling() const {
    // 0x102ABE50
    if (current_ != kMacroMap) return false;
    const APPMacroMap* map = macroMap();
    return map && map->travel();
}

// rabbids::DRCManager's scanner: the open and close behaviour 0x47 asks for (docs/gameplay/scanner.md 3).
void DRCManager::scannerOpen() {
    // 0x102ACAF0: its entry's group at +0x254, the current one's at +0x5C + 0x1C × current; its
    // application (+0x24C) turned on without a check (an entry without one keeps its on state, onState)
    if (current_ == kAim || jammed()) return;
    if (entries_[kAim].group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0) current_ = kAim;
    entries_[kAim].activeSet(true);  // vt+0x70(1)
    events_ |= kScannerEntering;
    scannerLog(1);  // (tools)
}

void DRCManager::scannerClose() {
    // 0x102ACDC0
    if (current_ != kAim) return;
    events_ |= kScannerExiting;
    current_ = -1;
    scannerLog(2);  // (tools)
}

}  // namespace Rabbids
