#include <cstdio>

#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickableKinds.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/Missions/Mission.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Puppet/Puppet.h"

// AppAimScannerHud (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AppAimScannerHud.cpp            (no class of its own)

namespace Rabbids {

// rabbids::APPAim's scanner on the HUD (0x101D9960, 0x101DA670, 0x101DA1B0, 0x101DAB00, 0x101D5F30,
// 0x101DB180, 0x101DA140, 0x101DB200, 0x101DAD30; docs/gameplay/scanner.md 6).
namespace {

// The HUD's GamePad part (the game manager's HUD +0xD8), which the scanner's HUD needs
HudDrc* hudPart() {
    Hud* hud = gameHud();
    return hud ? hud->drcPart() : nullptr;
}

// 0x101D5ED0: a scanner type's line icon (0x24 for 0x49, 0x2B for 0x4C, 0x2E for the destructibles)
i32 entityLineIcon(i32 type) {
    switch (type) {
        case 0x49:
            return 0x24;
        case 0x4C:
            return 0x2B;
        case 0x50:
        case 0x51:
            return 0x2E;
        default:
            return 2;
    }
}

// The zombie of a scanned object: its rabbids::Puppet's actor (0x10140E70, +0xBC)
const BunnyActor* zombieOf(OBJ* object) {
    const Puppet* p = object ? instanceOf<Puppet>(object) : nullptr;
    return p ? dynamic_cast<const BunnyActor*>(p->entity()) : nullptr;
}

}  // namespace

i32 APPAim::itemIcon(i32 item) {
    // 0x101D56F0: an inventory item's line icon
    if (item < 0x12E) {
        if (item == 0x12D) return 0x1B;
        switch (item) {
            case 1:
            case 0xE:
            case 0x65:
                return 3;
            case 2:
            case 0xF:
            case 0x10:
            case 0x66:
                return 0xB;
            case 4:
            case 0x68:
                return 6;
            case 6:
                return 0x2C;
            case 10:
            case 0x6E:
                return 0x1B;
            case 0xB:
            case 0xC:
            case 0x6A:
                return 0xD;
            case 0xD:
            case 0x6C:
                return 0x21;
            case 0x11:
            case 0x12:
            case 0x6D:
                return 5;
            case 0x13:
            case 0x14:
            case 0x6B:
                return 4;
            case 0x15:
                return 0x5E;
            case 0x16:
                return 0x5D;
            case 0x51:
                return 8;
            case 0x52:
                return 10;
            case 0x55:
                return 0xC;
            case 0xC9:
            case 0xCA:
            case 0xCB:
                return 9;
            case 0xCC:
            case 0xCD:
            case 0xCE:
            case 0xCF:
            case 0xD0:
                return 7;
            case 0xD3:
            case 0xD4:
            case 0xD5:
                return 0x2E;
            default:
                return 2;
        }
    }

    if (0x266 < item) return 2;
    if (0x259 <= item) return 0x22;
    switch (item) {
        case 0x12E:
            return 0xE;
        case 0x12F:
            return 0x1A;
        case 0x1C3:
        case 0x1C4:
        case 0x1C5:
        case 0x1C6:
        case 0x1C7:
        case 0x1C8:
            return 0x20;
        case 0x1F8:
            return 0x18;
        case 0x1F9:
        case 0x1FC:
            return 0x11;
        case 0x1FA:
        case 0x202:
        case 0x20B:
        case 0x20C:
        case 0x20D:
        case 0x20E:
            return 0xF;
        case 0x1FB:
            return 0x12;
        case 0x1FD:
        case 0x1FE:
            return 0x13;
        case 0x1FF:
            return 0x1E;
        case 0x200:
            return 0x14;
        case 0x201:
            return 0x15;
        case 0x203:
        case 0x205:
        case 0x20A:
        case 0x211:
        case 0x212:
            return 0x27;
        case 0x204:
            return 0x1C;
        case 0x207:
            return 0x1D;
        case 0x208:
        case 0x209:
            return 0x1F;
        case 0x20F:
        case 0x210:
            return 0x22;
        case 0x213:
            return 0x23;
        case 0x214:
        case 0x215:
        case 0x216:
            return 0x25;
        case 0x217:
            return 0x26;
        case 0x218:
            return 0x28;
        default:
            return 2;
    }
}

bool APPAim::matchupItem(i32 type, i32* item) const {
    // 0x101D5E80: the inventory item the first matchup of a scanner type names
    *item = -1;
    for (const Matchup& m : m_matchupScannerInventory)
        if (m.scannerPickableType == type) {
            *item = m.inventoryItemType;
            return true;
        }

    return false;
}

bool APPAim::blockerHelp(i32 type, i32* unblocker, i32* helpRank) const {
    // 0x101DA610: a blocker's m_scannedBlockers entry, its unblocker's type and its help text's rank
    *unblocker = 0;
    *helpRank = -1;
    for (const Blocker& b : m_scannedBlockers)
        if (b.type == type) {
            *unblocker = b.unblocker;
            *helpRank = b.helpRank;
            return true;
        }

    return false;
}

void APPAim::textsLoad() {
    // 0x101DB200: once (+0x4AC 0), the menus' bank's file 1 entries 0..46 (0x101DB0E0(1, i)); then, with
    // the game player and the HUD's GamePad part, scannerInitEvent with entries 14..17 (0x1012B170)
    if (texts_.empty()) {
        for (i32 i = 0; i < 0x2F; i++) texts_.push_back(text(1, i));
        scannerInitSent_ = false;
    }

    if (!scannerInitSent_ && player_ && hudPart()) {
        HudDrc::scannerInit(texts_[14], texts_[15], texts_[16], texts_[17]);
        scannerInitSent_ = true;
    }
}

void APPAim::scannerLightPage(i32 page, bool force) {
    // 0x101D83E0
    if (!force && lightPage_ == page) return;
    if (!player_) return;
    textsLoad();
    if (!hudPart()) return;

    // Page 0 hides the button (state 1); 1 and 2 show it at state 2 and 3; another page hides it at 0
    i32 visible = 0, state = 0;
    if (page == 0)
        state = 1;
    else if (page == 1)
        visible = 1, state = 2;
    else if (page == 2)
        visible = 1, state = 3;
    HudDrc::scannerLight(visible, state);  // 0x1012B1B0
    lightPage_ = page;
}

void APPAim::linesClear(i32 count) {
    // 0x101DB180: the lines from 4 − count to 3 shown (+0x340 + i) hidden (0x1012A790(0, i, "", 1, 0))
    HudDrc* part = hudPart();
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
    if (HudDrc* part = hudPart()) {
        linesShown_[0] = true;
        part->scannerLineDisplay(true, 0, text, icon, flag);
    }

    linesClear(3);
}

std::string APPAim::messageCode(const ScannerPickable& p) {
    // 0x101DAD30: a message's (0x4B) code. Its m_messageLdType 2: m_Code's four digits, each shown with
    // its m_Mask_1000 .. m_Mask_0001 set, else "X" ("%d" / "X" joined by "-"). Its m_messageLdType 1: the
    // text of the players list's +0x1000 object (the menu bank) in file 4, entry m_Text_Oasis_ID (+0x38;
    // 0x10010D10), written "%ls" into the 0x40-character buffer. No shipped message carries it (the 14
    // 0x4B pickables all have 2, tools/check_scanner_message.py), so it is a transcription nothing reaches
    textsLoad();  // 0x101DB200
    if (p.messageLdType() == 1) {
        // (a buffer of 0x40 wide characters: 63 and the end)
        const std::string full = text(4, p.textOasisId());
        size_t at = 0, units = 0;
        while (at < full.size() && units < 0x3F) {
            const u8 c = u8(full[at]);
            const size_t len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
            const size_t w = len == 4 ? 2 : 1;

            if (units + w > 0x3F) break;
            units += w;
            at += len;
        }

        messageCode_ = full.substr(0, at);
    }

    if (p.messageLdType() == 2) {
        const u32 code = u32(p.code());
        const u32 lowThree = code % 1000, lowTwo = lowThree % 100;
        const u32 digits[4] = {(code - lowThree) / 1000, (lowThree - lowTwo) / 100, (lowTwo - lowTwo % 10) / 10,
                               lowTwo % 10};
        std::string out;

        for (int i = 0; i < 4; i++) {
            if (i) out += "-";
            out += p.mask(i) ? std::to_string(digits[i]) : std::string("X");
        }

        messageCode_ = out;
    }

    return messageCode_;
}

void APPAim::targetInfo(const Target& t, std::string* name, std::string* details, i32* count, i32 index,
                        i32* lineIcon) {
    // 0x101DA670: a target's name, its details (an item's name; a zombie's or container's contents: the
    // `index`th entry, or with −1 the first five each with its count) and the count of its contents,
    // and the line's icon
    *count = 0;
    name->clear();
    *lineIcon = 2;
    OBJ* obj = t.object();
    if (!obj || !t.pickable) return;
    details->clear();
    const AI_InteractiveObjectCallback* loot = nullptr;  // (local_c)
    i32 type = t.pickable->type();
    if (type == ScannerPickable::kMiniMapObjective) {
        // Its mission's name (0x102E6B40 by m_mission_enumID, else 0x102E6B00 by m_objective_enumID with
        // 0x102E6C50; 0x102E6C80); "MISSION NAME" without one
        *name = "MISSION NAME";
        const MiniMap_Objective* mo = instanceOf<MiniMap_Objective>(obj);  // 0x1001AFB0
        MissionManager* mm = MissionManager::instance();
        const s_mission* m = mo && mm ? mm->mission(mo->missionEnumId()) : nullptr;

        if (!m && mo && mm && mm->genericObjective(mo->objectiveEnumId())) m = mm->activeWithGenericObjective();
        if (m) *name = MissionManager::text(m->oasisRankName);
        *count = 0;
        *lineIcon = 1;

        return;
    }

    if (type == ScannerPickable::kZombie) {
        // A zombie: "Infected" (0x101DB050(1, 1)); with the virucide (0x100974D0) +0x440, a previous
        // survivor's +0x444; a previous survivor's without it the menus' text (0, 0x33), or (1, 0x2D) laid
        // dead by a phase (+0xE8A); then its loot callback's contents (+0xE5C)
        *name = entityName(1, true);
        const BunnyActor* zombie = zombieOf(obj);
        if (!zombie) return;
        loot = zombie->loot();
        if (!zombie->virucide()) {
            if (zombie->playerZombie()) *name = zombie->deadStance() ? text(1, 0x2D) : text(0, 0x33);
        } else {
            *name = zombie->playerZombie() ? texts_[21] : texts_[20];
        }
    } else if (type == ScannerPickable::kDestructible || type == ScannerPickable::kDestructibleAlt) {
        // A destructible: +0x498 (0x51: +0x3F0), one, +0x4A8 as its details
        *name = type == ScannerPickable::kDestructible ? texts_[42] : texts_[0];
        *count = 1;
        *details += texts_[46];
        *lineIcon = entityLineIcon(type);

        return;
    } else {
        loot = instanceOf<AI_InteractiveObjectCallback>(obj);  // 0x10093150
        if (!loot || loot->lootType() == 0) {
            // Not a container: its own type's name (a blocker's always; 0xB, 0xC, 0xD, 0x4C, 0x4D and 0x57
            // theirs; a message's while analysable, a 0x4E once known, else "???"; the others +0x3F0)
            // and line icon (0x101D5ED0); a pickup's item's name as its details and, for the plain icon,
            // the item's (0x101D56F0)
            *count = -1;
            const ScannerPickable* own = instanceOf<ScannerPickable>(obj);  // 0x1001B0F0
            type = own ? own->type() : type;
            if (!blockerType(type)) {
                switch (type) {
                    case ScannerPickable::kLoot:
                    case ScannerPickable::kCctvHub:
                    case ScannerPickable::kCctvHubAnalysed:
                    case 0x4C:
                    case 0x4D:
                    case 0x57:
                        *name = entityName(type, true);
                        break;
                    case 0x4B:
                        *name = analysable(type) ? entityName(type, true) : "???";
                        break;
                    case 0x4E:
                        *name = own && own->scanKnown() ? entityName(type, true) : "???";
                        break;
                    default:
                        *name = texts_[0];
                        break;
                }

                *lineIcon = entityLineIcon(type);
            } else {
                *name = entityName(type, true);
            }

            if (const PickableObject* pick = instanceOf<PickableObject>(obj); pick && index < 1) {
                const i32 item = pick->inventoryType();  // +0x430
                *details += itemName(item, true);
                if (*lineIcon == 2) *lineIcon = itemIcon(item);
            }

            t.pickable->typeSet(type);  // (+0x30, its own)
            return;
        }

        // A container: its type by its m_lootType (0x101D5B10) and that type's name; the pickable's
        // type becomes it
        type = ScannerPickable::lootScannerType(loot->lootType());
        *name = entityName(type, true);
        t.pickable->typeSet(type);
    }

    // The contents (LAB_101DA93B): the loot's entries ({type, count}, vt+0x58)
    if (!loot) return;
    const i32 n = loot->entryCount();
    *count = n;
    for (i32 i = 0; i < n; i++) {
        const AI_InteractiveObjectCallback::Item& item = loot->item(i);
        if (index == -1) {
            if (i < 5) *details += itemName(item.type, true) + " : " + std::to_string(item.count) + "\n";
        } else if (index == i) {
            *details += itemName(item.type, true);
            if (*lineIcon == 2) *lineIcon = itemIcon(item.type);
        }
    }
}

void APPAim::contentsShow(const Target& t, i32 count) {
    // 0x101DA1B0: a known zombie's or container's contents on the info lines: an entry a line (its name
    // and icon, a pickup's item's icon for a plain one), the first three and +0x4BC's line when there are
    // more than four; none: +0x438's line; the lines past them hidden
    HudDrc* part = hudPart();
    if (count == -1) count = 1;
    bool more = false;
    if (4 < count) {
        const i32 type = t.pickable->type();
        if (APPAim::containerType(type) || type == ScannerPickable::kZombie) {
            more = true;
            count = 3;
        }
    }

    for (i32 i = 0; i < count; i++) {
        std::string name, details;
        i32 n = 0, icon = 0;
        targetInfo(t, &name, &details, &n, i, &icon);
        if (icon == 2)
            if (OBJ* o = t.object())
                if (const PickableObject* pick = instanceOf<PickableObject>(o)) icon = itemIcon(pick->inventoryType());
        if (i < 4 && part && (!linesShown_[size_t(i)] || i == 0)) {
            linesShown_[size_t(i)] = true;
            part->scannerLineDisplay(true, i, details, icon, true);
        }
    }

    const i32 type = t.pickable->type();
    if ((type == ScannerPickable::kZombie || APPAim::containerType(type)) && count == 0) {
        if (part) {
            linesShown_[0] = true;
            part->scannerLineDisplay(true, 0, text(1, 0x12), 1, true);
        }

        count = 1;
    }

    if (more) {
        if (part && !linesShown_[3]) {
            linesShown_[3] = true;
            part->scannerLineDisplay(true, 3, text(1, 0x13), 1, true);
        }

        return;
    }

    for (; count < 4; count++) {
        if (part && linesShown_[size_t(count)]) {
            linesShown_[size_t(count)] = false;
            part->scannerLineDisplay(false, count, "", 1, false);
        }
    }
}

void APPAim::display(bool shown, i32 progress, const Target* t, i32 last) {
    // 0x101D9960
    HudDrc* part = hudPart();
    if (!part) return;
    std::string name, line1, line2, details, text;
    i32 icon = 0, count = 0, lineIcon = 0;
    bool flag = false;

    // 0x1012A650
    auto send = [&]() { part->scannerDisplay(shown, progress, name, line1, line2, icon, levelClass_, last); };
    if (!shown || !t) return send();
    targetInfo(*t, &name, &details, &count, 0, &lineIcon);  // 0x101DA670
    if (!t->pickable) return send();
    ScannerPickable* p = t->pickable;
    OBJ* obj = t->object();
    icon = iconOf(*t, count);  // 0x101DAB00
    const i32 type = p->type();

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
        // Its objective's line (0x102E6BB0 by its mission and objective numbers, else 0x102E6B00;
        // 0x102E6D20); "OBJECTIVE DESCRIPTION" without one
        last = 0;
        text = "OBJECTIVE DESCRIPTION";
        const MiniMap_Objective* mo = obj ? instanceOf<MiniMap_Objective>(obj) : nullptr;
        MissionManager* mm = MissionManager::instance();
        const s_objective* o = mo && mm ? mm->objective(mo->missionEnumId(), mo->objectiveEnumId()) : nullptr;

        if (!o && mo && mm) o = mm->genericObjective(mo->objectiveEnumId());
        if (o) text = MissionManager::text(o->oasisRankText);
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
            if (m_DoorHackingDevice && (type == 0x16 || type == 0x12)) {
                text = texts_[44];
                lineIcon = 0x16;
            } else if (type == ScannerPickable::kDoorHack) {
                text = texts_[10];
                lineIcon = 0x19;
            } else {
                // Its m_scannedBlockers entry's help text (0x101DA610, 0x101DB0E0(0, rank)) and its
                // unblocker's item's icon (0x101D5E80, 0x101D56F0)
                i32 unblocker = 0, rank = -1, item = -1;
                if (!blockerHelp(type, &unblocker, &rank)) {
                    text = "[DBG]UNKNOWN UNBLOCKER ??? \n Please check m_scannedBlockers in DRC_AppScanner.ai";
                    lineIcon = 2;
                } else {
                    text = APPAim::text(0, rank);
                    if (matchupItem(unblocker, &item)) lineIcon = itemIcon(item);
                }
            }
        }
    } else if (type == ScannerPickable::kZombie || APPAim::containerType(type)) {
        line1 = texts_[3];

        line2 = texts_[5];
        if (p->scanKnown()) {
            contentsShow(*t, count);  // 0x101DA1B0
            return send();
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
                // ([I] The online loot's sequence, the class 0x7C15CA88's (0x101D4860, 0x1017F750,
                // 0x101D8290, its lines 0x101DAF40 / 0x101DAF80), isn't mirrored: as the default's)
                line1 = texts_[3];
                line2 = texts_[5];
                if (p->scanKnown() || !p->scanning()) return send();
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
                line2 = messageCode(*p);  // 0x101DAD30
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
                // A pickup and the rest: its details (its item's name) once known, with the info's icon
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
    send();
}

i32 APPAim::iconOf(const Target& t, i32 count) {
    // 0x101DAB00: the variant, then 0x101D5F30
    const ScannerPickable* p = t.pickable;
    const i32 type = p ? p->type() : 0;
    i32 variant = 0;

    switch (type) {
        case ScannerPickable::kZombie: {
            // 1 with contents and analysable or known; 2 a previous survivor's (+0xE7A)
            if (0 < count && (analysable(type) || p->scanKnown())) variant = 1;
            const BunnyActor* zombie = zombieOf(t.object());
            if (zombie && zombie->playerZombie()) variant = 2;

            break;
        }
        case ScannerPickable::kLoot:
            if (p->scanKnown()) variant = 2;  // ([I] the online loot's 0x1017F750: 1)
            break;
        case 0x4B:
        case 0x4D:
            if (p->scanKnown()) variant = 1;
            break;
        case 0x4C: {
            // The DRC manager's application 24 (0x102AABF0(0x18)): 1 with its current place's sewer
            // flag (0x102141B0), which 0x101D5F30's 0x4C (0x13) doesn't read
            const DRCManager* drc = DRCManager::instance();
            const APPMacroMap* map = drc ? drc->macroMap() : nullptr;
            if (map && map->currentPlaceSewer()) variant = 1;

            break;
        }
        default:
            break;
    }

    // 0x101D5F30
    // A minimap objective's: 0x1B off the minimap's floor (0x101EBAA0(its object, 0)), else 0x1A
    if (type == ScannerPickable::kMiniMapObjective)
        return minimap_ && !minimap_->shownOnFloor(t.object(), 0) ? 0x1B : 0x1A;
    if (blockerType(type)) return type == ScannerPickable::kDoor ? 0x17 : 0xB;
    if (APPAim::itemType(type)) return 0xC;
    if (type == 0x21) return 0xF;
    if (APPAim::containerType(type)) return 4;

    switch (type) {
        case ScannerPickable::kZombie:
            return variant == 2 ? 6 : variant == 1 ? 5 : 7;
        case ScannerPickable::kLoot:
            return variant == 1 ? 0x10 : variant == 2 ? 0xE : 0x11;
        case ScannerPickable::kCctvHub:
            return 8;
        case ScannerPickable::kCctvHubAnalysed:
            return 10;
        case 0x4B:
        case 0x4D:
            return variant == 1 ? 0x12 : 0x11;
        case 0x4C:
            return 0x13;
        case 0x4E:
            return 0x18;
        case ScannerPickable::kDestructible:
            return 0x19;
        default:
            return 0xD;
    }
}

}  // namespace Rabbids
