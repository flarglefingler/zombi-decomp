// rabbids::APPAim's scanner on the HUD (0x101D9960, 0x101DA670, 0x101D5F30, 0x101DB180, 0x101DA140,
// 0x101DB200; docs/gameplay/scanner.md 6).
#include "rabbids/drc/app_aim.h"
#include "rabbids/gpe/pickable_object.h"
#include "rabbids/gpe/scanner/scanner_pickable.h"
#include "rabbids/class_registration.h"
#include "rabbids/hud/hud.h"
#include "rabbids/hud/hud_drc.h"
#include "rabbids/hud/hud_element.h"
#include "rabbids/interfaces.h"
#include "rabbids/gpe/scanner/minimap_objective.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/missions/mission.h"
#include "rabbids/missions/mission_manager.h"

namespace rabbids {

namespace {

// The HUD's GamePad part (the game manager's HUD +0xD8), which the scanner's HUD needs
zd_HudDrc* hudPart() {
    zd_Hud* hud = zd_GameHud();
    return hud ? hud->drcPart() : nullptr;
}

bool containerType(i32 t) {
    // 0x101DA4B0
    switch (t) {
        case 5: case 6: case 7: case 8: case 9: case 0x1B: case 0x1C: case 0x1D: case 0x21: case 0x39: case 0x55: return true;
        default: return false;
    }
}

}  // namespace

void APPAim::textsLoad() {
    // 0x101DB200: once (+0x4AC 0), the menus' bank's file 1 entries 0..46 (0x101DB0E0(1, i)); then, with
    // the game player and the HUD's GamePad part, scannerInitEvent with entries 14..17 (0x1012B170)
    if (texts_.empty()) {
        for (i32 i = 0; i < 0x2F; i++) texts_.push_back(text(1, i));
        scannerInitSent_ = false;
    }
    if (!scannerInitSent_ && player_ && hudPart()) {
        zd_HudDrc::scannerInit(texts_[14], texts_[15], texts_[16], texts_[17]);
        scannerInitSent_ = true;
    }
}

void APPAim::linesClear(i32 count) {
    // 0x101DB180: the lines from 4 − count to 3 shown (+0x340 + i) hidden (0x1012A790(0, i, "", 1, 0))
    zd_HudDrc* part = hudPart();
    for (i32 i = 4 - count; i < 4; i++) {
        if (part && linesShown_[size_t(i)]) {
            linesShown_[size_t(i)] = false;
            part->scannerLineDisplay(false, i, "", 1, false);
        }
    }
}

void APPAim::lineShow(const std::string& text, i32 icon, bool flag) {
    // 0x101DA140 (its last argument 0): line 0 shown (+0x340, 0x1012A790(1, 0, text, icon, flag)), the
    // others hidden (0x101DB180(3))
    if (zd_HudDrc* part = hudPart()) {
        linesShown_[0] = true;
        part->scannerLineDisplay(true, 0, text, icon, flag);
    }
    linesClear(3);
}

void APPAim::display(bool shown, i32 progress, const Target* t, i32 last) {
    // 0x101D9960
    zd_HudDrc* part = hudPart();
    if (!part) return;
    std::string name, line1, line2;
    i32 icon = 0;
    ScannerPickable* p = t ? t->pickable : nullptr;
    zd_OBJ* obj = t ? t->object() : nullptr;
    if (shown && t && obj && p) {
        // The target's name, its details (a pickup's item's name) and its line's icon (0x101DA670 with 0)
        const i32 type = p->type();
        std::string details;
        i32 count = 0;
        i32 lineIcon = 2;
        if (type == ScannerPickable::kMiniMapObjective) {
            // Its mission's name (0x102E6B40 by m_mission_enumID, 0x102E6C80); "MISSION NAME" without one.
            // ([I] The other find, 0x102E6B00 by m_objective_enumID with 0x102E6C50, isn't mirrored)
            name = "MISSION NAME";
            const MiniMap_Objective* mo = instanceOf<MiniMap_Objective>(obj);
            MissionManager* mm = MissionManager::instance();
            if (const s_mission* m = mo && mm ? mm->mission(mo->missionEnumId()) : nullptr) name = MissionManager::text(m->oasisRankName);
            lineIcon = 1;
        } else if (type == ScannerPickable::kZombie) {
            name = entityName(1);  // (0x101DB050(1, 1); [I] the virucide's and the loot's variants)
        } else if (type == ScannerPickable::kDestructible || type == ScannerPickable::kDestructibleAlt) {
            name = type == ScannerPickable::kDestructible ? texts_[42] : texts_[0];  // (+0x498 / +0x3F0)
            count = 1;
            details = texts_[46];  // (+0x4A8)
            lineIcon = 0x2E;       // (0x101D5ED0)
        } else {
            // (A loot callback's container type, 0x10093150 / 0x101D5B10: [I] none.) Its name by its
            // type, a blocker's always; the type's line icon (0x101D5ED0); a pickup's item's name as its
            // details (0x101DACA0)
            count = -1;
            if (blockerType(type)) {
                name = entityName(type);
            } else {
                switch (type) {
                    case ScannerPickable::kLoot: case ScannerPickable::kCctvHub: case ScannerPickable::kCctvHubAnalysed:
                    case 0x4C: case 0x4D: case 0x57:
                        name = entityName(type);
                        break;
                    case 0x4B: name = analysable(type) ? entityName(type) : ""; break;
                    case 0x4E: name = p->scanKnown() ? entityName(type) : ""; break;
                    default: name = texts_[0]; break;
                }
                lineIcon = type == 0x49 ? 0x24 : type == 0x4C ? 0x2B : 2;
            }
            if (const PickableObject* pick = instanceOf<PickableObject>(obj)) details = itemName(pick->inventoryType(), true);
        }
        // The icon (0x101DAB00 -> 0x101D5F30)
        icon = iconOf(*t, count);
        bool flag = false;
        std::string text;
        if (!analysing_) {
            // Not analysed at this level: detected / being detected
            line1 = texts_[11];
            line2 = texts_[13];
            if (!p->scanKnown()) {
                if (p->scanning()) {
                    text = texts_[12];
                    flag = true;
                }
            } else if (count < 1) {
                if (count == 0) {
                    text = texts_[2];
                    flag = true;
                }
            } else {
                text = texts_[1];
                flag = true;
            }
            lineIcon = 1;
        } else if (type == ScannerPickable::kMiniMapObjective) {
            // Its objective's line (0x102E6BB0 by its mission and objective numbers, 0x102E6D20);
            // "OBJECTIVE DESCRIPTION" without one. ([I] The other find, 0x102E6B00, isn't mirrored)
            last = 0;
            text = "OBJECTIVE DESCRIPTION";
            const MiniMap_Objective* mo = instanceOf<MiniMap_Objective>(obj);
            MissionManager* mm = MissionManager::instance();
            if (const s_objective* o = mo && mm ? mm->objective(mo->missionEnumId(), mo->objectiveEnumId()) : nullptr)
                text = MissionManager::text(o->oasisRankText);
            lineIcon = 1;
            flag = true;
        } else if (doorHackingDevice(p)) {
            line1 = texts_[6];
            line2 = texts_[22];
            if (!scanOver(p)) {
                if (p->scanning()) {
                    text = texts_[7];
                    flag = true;
                }
                lineIcon = 1;
            } else {
                text = texts_[23];
                flag = true;
                lineIcon = 0xF;
            }
        } else if (blockerType(type)) {
            line1 = type == ScannerPickable::kDoorHack ? texts_[6] : texts_[3];
            line2 = texts_[13];
            lineIcon = 1;
            if (!p->scanKnown()) {
                if (p->scanning()) {
                    text = type == ScannerPickable::kDoorHack ? texts_[7] : texts_[4];
                    flag = true;
                }
            } else {
                flag = true;
                if (doorHackingDevice_ && (type == 0x16 || type == 0x12)) {
                    text = texts_[44];
                    lineIcon = 0x16;
                } else if (type == ScannerPickable::kDoorHack) {
                    text = texts_[10];
                    lineIcon = 0x19;
                } else {
                    // Its m_scannedBlockers entry's m_helpOasisRank (0x101DA610, 0x101DB0E0(0, rank)); its
                    // unblocker's item's icon ([I] 0x101D5E80 / 0x101D56F0: 1)
                    const Blocker* b = nullptr;
                    for (const Blocker& e : blockers_)
                        if (e.type == type) {
                            b = &e;
                            break;
                        }
                    if (!b) {
                        text = "[DBG]UNKNOWN UNBLOCKER ??? \n Please check m_scannedBlockers in DRC_AppScanner.ai";
                        lineIcon = 2;
                    } else {
                        text = APPAim::text(0, b->helpRank);
                    }
                }
            }
        } else if (type == ScannerPickable::kZombie || containerType(type)) {
            line1 = texts_[3];
            line2 = texts_[5];
            if (p->scanKnown()) {
                // (0x101DA1B0: the zombie's or container's contents in the lines: [I] not mirrored)
                part->scannerDisplay(shown, progress, name, line1, line2, icon, levelClass_, last);
                return;
            }
            if (p->scanning()) {
                text = texts_[4];
            } else if (count < 1) {
                if (count == 0) text = texts_[2];
            } else {
                text = texts_[1];
            }
            flag = true;
            lineIcon = 1;
        } else {
            switch (type) {
                case ScannerPickable::kLoot:
                    // ([I] the loot's use and its lines: not mirrored)
                    line1 = texts_[3];
                    line2 = texts_[5];
                    if (p->scanKnown() || !p->scanning()) {
                        part->scannerDisplay(shown, progress, name, line1, line2, icon, levelClass_, last);
                        return;
                    }
                    text = texts_[4];
                    flag = true;
                    lineIcon = 1;
                    break;
                case ScannerPickable::kCctvHub:
                case ScannerPickable::kCctvHubAnalysed:
                    line1 = texts_[6];
                    line2 = type == ScannerPickable::kCctvHubAnalysed ? texts_[8] : texts_[13];
                    if (!p->scanKnown()) {
                        if (p->scanning()) {
                            text = texts_[7];
                            flag = true;
                        }
                        lineIcon = 1;
                    } else {
                        text = texts_[10];
                        flag = true;
                        lineIcon = 0x19;
                    }
                    break;
                case 0x4B:
                    line1 = texts_[3];
                    // (line 2: 0x101DAD30, the message's: [I] not mirrored)
                    if (!p->scanKnown()) {
                        if (p->scanning()) {
                            text = texts_[4];
                            flag = true;
                        }
                    }
                    lineIcon = 1;
                    break;
                case 0x4C:
                    line1 = texts_[11];
                    line2 = texts_[13];
                    if (!p->scanKnown()) {
                        if (p->scanning()) {
                            text = texts_[12];
                            flag = true;
                        }
                        lineIcon = 1;
                    } else {
                        text = texts_[37];
                        flag = true;
                        lineIcon = 0x2B;
                    }
                    break;
                case 0x4D:
                    line1 = texts_[3];
                    line2 = texts_[39];
                    if (!p->scanKnown()) {
                        if (p->scanning()) {
                            text = texts_[4];
                            flag = true;
                        }
                    } else {
                        text = texts_[38];
                        flag = true;
                    }
                    lineIcon = 1;
                    break;
                case 0x4E:
                    line1 = texts_[40];
                    line2 = texts_[13];
                    if (!p->scanKnown() && p->scanning()) {
                        text = texts_[41];
                        flag = true;
                    }
                    lineIcon = 1;
                    break;
                default:
                    line1 = texts_[3];
                    line2 = texts_[5];
                    if (!p->scanKnown()) {
                        if (p->scanning()) {
                            text = texts_[4];
                            flag = true;
                        }
                        lineIcon = 1;
                    } else {
                        text = details;
                        flag = true;
                    }
                    break;
            }
        }
        lineShow(text, lineIcon, flag);  // 0x101DA140
    }
    part->scannerDisplay(shown, progress, name, line1, line2, icon, levelClass_, last);  // 0x1012A650
}

i32 APPAim::iconOf(const Target& t, i32 count) {
    // 0x101DAB00's variant, then 0x101D5F30
    const ScannerPickable* p = t.pickable;
    const i32 type = p ? p->type() : 0;
    i32 variant = 0;
    switch (type) {
        case ScannerPickable::kZombie:
            if (0 < count && (analysable(type) || p->scanKnown())) variant = 1;
            break;  // ([I] the virucide's 2)
        case ScannerPickable::kLoot:
            if (p->scanKnown()) variant = 2;  // ([I] the loot's 0x1017F750: 1)
            break;
        case 0x4B: case 0x4D:
            if (p->scanKnown()) variant = 1;
            break;
        default: break;  // (0x4C: the macro map's 0x102141B0: [I] 0)
    }
    if (type == ScannerPickable::kMiniMapObjective) return 0x1A;  // ([I] the minimap's 0x101EBAA0: 0x1B)
    if (blockerType(type)) return type == ScannerPickable::kDoor ? 0x17 : 0xB;
    switch (type) {
        case 0xF: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26: case 0x27: case 0x28:
        case 0x29: case 0x2A: case 0x2B: case 0x2C: case 0x2D: case 0x2E: case 0x2F:
        case 0x30: case 0x31: case 0x32: case 0x33: case 0x34:
        case 2: case 3: case 4: case 10: case 0x11: case 0x13: case 0x15: case 0x17: case 0x19: case 0x1F:
        case 0x20: case 0x38: case 0x3A: case 0x3B: case 0x3C: case 0x3D: case 0x3E: case 0x3F: case 0x40:
        case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47: case 0x48: case 0x4A:
        case 0x4F: case 0x51: case 0x54: case 0x57:
            return 0xC;  // (0x101DA530's)
        default: break;
    }
    if (type == 0x21) return 0xF;
    if (containerType(type)) return 4;
    switch (type) {
        case ScannerPickable::kZombie: return variant == 2 ? 6 : variant == 1 ? 5 : 7;
        case ScannerPickable::kLoot: return variant == 1 ? 0x10 : variant == 2 ? 0xE : 0x11;
        case ScannerPickable::kCctvHub: return 8;
        case ScannerPickable::kCctvHubAnalysed: return 10;
        case 0x4B: case 0x4D: return variant == 1 ? 0x12 : 0x11;
        case 0x4C: return 0x13;
        case 0x4E: return 0x18;
        case ScannerPickable::kDestructible: return 0x19;
        default: return 0xD;
    }
}

}  // namespace rabbids
