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

// What the scanner of rabbids::APPAim shows on the TV's HUD: the target's name, its two header lines, its text, its
// icon and its info lines (display, targetInfo, contentsShow, lineShow, linesClear), the icon tables (itemIcon,
// iconOf, the line icon of a type), the texts loaded once from the menus' bank (textsLoad), the blue light button's
// page (scannerLightPage) and a message's code line (messageCode). The scan itself is AppAimScan.cpp and the
// scanner's look and focus are AppAimScanner.cpp.
// Was: app_aim_scanner_hud.cpp.
// Docs: docs/gameplay/scanner.md 6.

namespace Rabbids {

// rabbids::APPAim's scanner on the HUD (0x101D9960, 0x101DA670, 0x101DA1B0, 0x101DAB00, 0x101D5F30,
// 0x101DB180, 0x101DA140, 0x101DB200, 0x101DAD30; docs/gameplay/scanner.md 6).
namespace {

// The scanner pickable types (m_type) that the HUD names by number (docs/gameplay/scanner.md 2); the others have an
// enumerator in ScannerPickable::Type
// [I] a type whose line icon is its own (0x101D5ED0); nothing else is known
constexpr i32 kEntityType49 = 0x49;
constexpr i32 kUnanalysedItemType = 0x57;    // [I] an item type the pad never analyses (0x101D8A10 returns false)

// The info lines of the HUD (displayLootEvent, +0x340..+0x343 linesShown_): four, the first one shown for a target
// and the others for a known zombie's or container's contents
constexpr i32 kInfoLineCount = 4;

// the contents shown when there are more than four: three, then a "more" line
constexpr i32 kContentsLinesWhenMore = 3;
constexpr i32 kMoreLine = 3;                 // the line of the "more" text
constexpr i32 kDetailsEntryLimit = 5;  // the first five entries of a zombie's or container's contents as details

// The line icons of the HUD's info lines (the icon of displayLootEvent; docs/gameplay/scanner.md 6)
constexpr i32 kLineIconInfo = 1;  // [I] the info lines' own icon (detected, scanning, the contents' count)
constexpr i32 kLineIconPlain = 2;  // no icon of its own: a pickup's item's icon is taken instead
constexpr i32 kLineIconKeyCard = 0xF;  // the key card (the door hacking device's completed scan)
constexpr i32 kLineIconDeviceHack = 0x16;  // [I] the door hacking device on a code lock, known
constexpr i32 kLineIconHacked = 0x19;  // [I] a known hack (a CCTV hub, a door's DRC hack)
constexpr i32 kLineIconType49 = 0x24;  // [I] type 0x49's (0x101D5ED0)
constexpr i32 kLineIconManhole = 0x2B;  // the manhole's (0x101D5ED0)
constexpr i32 kLineIconDestructible = 0x2E;  // the destructibles' (0x101D5ED0)

// The icons of a target (0x101D5F30: the tags and the HUD's icon of the target), by what it is
constexpr i32 kTargetIconObjectiveOnFloor = 0x1A;  // a minimap objective on the player's floor
constexpr i32 kTargetIconObjectiveOffFloor = 0x1B;  // a minimap objective off it
constexpr i32 kTargetIconDoor = 0x17;
constexpr i32 kTargetIconBlocker = 0xB;  // the other blockers
constexpr i32 kTargetIconItem = 0xC;
constexpr i32 kTargetIconLostItems = 0xF;  // type 0x21, the bag of the lost items
constexpr i32 kTargetIconContainer = 4;
constexpr i32 kTargetIconZombie = 7;
constexpr i32 kTargetIconZombieWithContents = 5;
constexpr i32 kTargetIconPreviousSurvivor = 6;
constexpr i32 kTargetIconLoot = 0x11;
constexpr i32 kTargetIconLootKnown = 0xE;
constexpr i32 kTargetIconLootOnline = 0x10;  // ([I] the online loot's: not mirrored)
constexpr i32 kTargetIconCctvHub = 8;
constexpr i32 kTargetIconCctvHubAnalysed = 10;
constexpr i32 kTargetIconMessage = 0x11;
constexpr i32 kTargetIconMessageKnown = 0x12;
constexpr i32 kTargetIconManhole = 0x13;
constexpr i32 kTargetIconHiddenUntilKnown = 0x18;
constexpr i32 kTargetIconDestructible = 0x19;
constexpr i32 kTargetIconDefault = 0xD;

// The menus' text bank (APPAim::text(bank, rank): the players list's m_LocalizationMenuBank file `bank`)
// [I] the help texts: a blocker's m_scannedBlockers help rank, the survivors' name
constexpr i32 kBankHelp = 0;
constexpr i32 kBankScanner = 1;  // the scanner's own texts, entries 0..46 (0x101DB200)
constexpr i32 kBankMessages = 4;  // a message's text (m_messageLdType 1, entry m_Text_Oasis_ID)
constexpr i32 kScannerTextCount = 0x2F;  // the entries of the scanner's file 1 loaded: 0..46

// The entries of the scanner's file 1 (texts_) and of the other files that the HUD shows. [I] The names say the line
// each one fills (the strings were not read): the use is what the DLL's code gives (0x101D9960, 0x101DA670).
constexpr i32 kTextDefaultName = 0;  // the name of the plain objects
constexpr i32 kTextHasContents = 1;  // a not analysed or unknown target with contents
constexpr i32 kTextEmpty = 2;  // the same, with no contents
constexpr i32 kTextHeader = 3;  // the first header line of an analysed target
constexpr i32 kTextScanning = 4;  // the text while it is scanned
constexpr i32 kTextHeaderContents = 5;  // the second header line of a pickup, a zombie, a container
constexpr i32 kTextHackHeader = 6;  // the first header line of a hack (a door hack, a CCTV hub)
constexpr i32 kTextHackScanning = 7;
constexpr i32 kTextHackAnalysedHeader = 8;  // the second header line of an analysed CCTV hub
constexpr i32 kTextHackDone = 10;  // a known door hack's or CCTV hub's text
constexpr i32 kTextDetectHeader = 11;  // the first header line of a target not analysed at this level
constexpr i32 kTextDetectScanning = 12;
constexpr i32 kTextDetectHeader2 = 13;  // the second header line of the same, of a blocker, a hub
constexpr i32 kTextInit1 = 14;  // the four texts of scannerInit (0x1012B170): entries 14..17
constexpr i32 kTextInit2 = 15;
constexpr i32 kTextInit3 = 16;
constexpr i32 kTextInit4 = 17;
constexpr i32 kTextVirucideCarrier = 20;  // a zombie that carries the virucide (+0x440)
constexpr i32 kTextVirucidePrevious = 21;  // a previous survivor that carries it (+0x444)
constexpr i32 kTextDeviceHeader2 = 22;  // the door hacking device's second header line
constexpr i32 kTextDeviceDone = 23;
constexpr i32 kTextManholeKnown = 37;
constexpr i32 kTextCypherKnown = 38;
constexpr i32 kTextCypherHeader2 = 39;
constexpr i32 kTextHiddenHeader = 40;  // a 0x4E's first header line
constexpr i32 kTextHiddenScanning = 41;
constexpr i32 kTextDestructibleName = 42;
constexpr i32 kTextDeviceKnown = 44;  // the door hacking device on a code lock, known
constexpr i32 kTextDestructibleDetails = 46;
constexpr i32 kTextPreviousSurvivor = 0x33;  // (kBankHelp) a previous survivor without the virucide
constexpr i32 kTextPreviousSurvivorDead = 0x2D;  // (kBankScanner) the same, laid dead by a phase (+0xE8A)
constexpr i32 kTextContentsNone = 0x12;  // (kBankScanner) the "empty" line of a known zombie or container
constexpr i32 kTextContentsMore = 0x13;  // (kBankScanner) the "more" line past four entries

// The item table's split (0x101D56F0): item types below it first, 0x12D alone, then the types up to 0x266
constexpr i32 kItemTypeLowEnd = 0x12E;
constexpr i32 kItemTypeLastLow = 0x12D;
constexpr i32 kItemTypeLast = 0x266;
constexpr i32 kItemTypeRangeFirst = 0x259;  // 0x259..0x266: one icon

// The message's text buffer (0x101DAD30): 0x40 wide characters, 63 and the end; UTF-8 lead bytes by their size
constexpr size_t kMessageBufferUnits = 0x3F;
constexpr u8 kUtf8OneByteEnd = 0x80;
constexpr u8 kUtf8TwoByteEnd = 0xE0;
constexpr u8 kUtf8ThreeByteEnd = 0xF0;
constexpr i32 kMessageCodeDigits = 4;  // m_Code's digits (the masks m_Mask_1000 .. m_Mask_0001)

// The HUD's GamePad part (the game manager's HUD +0xD8), which the scanner's HUD needs
HudDrc* hudPart() {
    Hud* hud = gameHud();
    return hud ? hud->drcPart() : nullptr;
}

// 0x101D5ED0: a scanner type's line icon (0x24 for 0x49, 0x2B for 0x4C, 0x2E for the destructibles)
i32 entityLineIcon(i32 type) {
    switch (type) {
        case kEntityType49:
            return kLineIconType49;
        case ScannerPickable::kManhole:
            return kLineIconManhole;
        case ScannerPickable::kDestructible:
        case ScannerPickable::kDestructibleAlt:
            return kLineIconDestructible;
        default:
            return kLineIconPlain;
    }
}

// The zombie of a scanned object: its rabbids::Puppet's actor (0x10140E70, +0xBC)
const BunnyActor* zombieOf(OBJ* object) {
    const Puppet* puppet = object ? instanceOf<Puppet>(object) : nullptr;
    return puppet ? dynamic_cast<const BunnyActor*>(puppet->entity()) : nullptr;
}

// The bytes of a UTF-8 sequence by its lead byte (the message text's buffer is counted in wide characters)
size_t utf8SequenceLength(u8 lead) {
    if (lead < kUtf8OneByteEnd) return 1;
    if (lead < kUtf8TwoByteEnd) return 2;
    if (lead < kUtf8ThreeByteEnd) return 3;

    return 4;
}

}  // namespace

i32 APPAim::itemIcon(i32 item) {
    // 0x101D56F0: an inventory item's line icon. The DLL's table: `case` the item types (m_InventoryItemType) that
    // share an icon, `return` the line icon (the frame of the HUD's icon element); any other item has the plain
    // icon (2)
    if (item < kItemTypeLowEnd) {
        if (item == kItemTypeLastLow) return 0x1B;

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
                return kLineIconPlain;
        }
    }

    if (kItemTypeLast < item) return kLineIconPlain;
    if (kItemTypeRangeFirst <= item) return 0x22;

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
            return kLineIconKeyCard;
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
            return kLineIconPlain;
    }
}

bool APPAim::matchupItem(i32 type, i32* item) const {
    // 0x101D5E80: the inventory item the first matchup of a scanner type names
    *item = -1;
    for (const Matchup& matchup : m_matchupScannerInventory) {
        if (matchup.scannerPickableType == type) {
            *item = matchup.inventoryItemType;
            return true;
        }
    }

    return false;
}

bool APPAim::blockerHelp(i32 type, i32* unblocker, i32* helpRank) const {
    // 0x101DA610: a blocker's m_scannedBlockers entry, its unblocker's type and its help text's rank
    *unblocker = 0;
    *helpRank = -1;
    for (const Blocker& blocker : m_scannedBlockers) {
        if (blocker.type == type) {
            *unblocker = blocker.unblocker;
            *helpRank = blocker.helpRank;
            return true;
        }
    }

    return false;
}

void APPAim::textsLoad() {
    // 0x101DB200: once (+0x4AC 0), the menus' bank's file 1 entries 0..46 (0x101DB0E0(1, i)); then, with
    // the game player and the HUD's GamePad part, scannerInitEvent with entries 14..17 (0x1012B170)
    if (texts_.empty()) {
        for (i32 i = 0; i < kScannerTextCount; i++) texts_.push_back(text(kBankScanner, i));
        scannerInitSent_ = false;
    }

    if (!scannerInitSent_ && player_ && hudPart()) {
        HudDrc::scannerInit(texts_[kTextInit1], texts_[kTextInit2], texts_[kTextInit3], texts_[kTextInit4]);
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
    if (page == 0) {
        state = 1;
    } else if (page == 1) {
        visible = 1;
        state = 2;
    } else if (page == 2) {
        visible = 1;
        state = 3;
    }

    HudDrc::scannerLight(visible, state);  // 0x1012B1B0
    lightPage_ = page;
}

void APPAim::linesClear(i32 count) {
    // 0x101DB180: the lines from 4 − count to 3 shown (+0x340 + i) hidden (0x1012A790(0, i, "", 1, 0))
    HudDrc* part = hudPart();
    for (i32 i = kInfoLineCount - count; i < kInfoLineCount; i++) {
        if (part && linesShown_[size_t(i)]) {
            linesShown_[size_t(i)] = false;
            part->scannerLineDisplay(false, i, "", 1, false);
        }
    }
}

void APPAim::lineShow(const std::string& lineText, i32 icon, bool flag) {
    // 0x101DA140 (its last argument 0): line 0 shown (+0x340, 0x1012A790(1, 0, text, icon, flag)), the
    // others hidden (0x101DB180(3))
    if (HudDrc* part = hudPart()) {
        linesShown_[0] = true;
        part->scannerLineDisplay(true, 0, lineText, icon, flag);
    }

    linesClear(kInfoLineCount - 1);
}

std::string APPAim::messageCode(const ScannerPickable& pickable) {
    // 0x101DAD30: a message's (0x4B) code. Its m_messageLdType 2: m_Code's four digits, each shown with
    // its m_Mask_1000 .. m_Mask_0001 set, else "X" ("%d" / "X" joined by "-"). Its m_messageLdType 1: the
    // text of the players list's +0x1000 object (the menu bank) in file 4, entry m_Text_Oasis_ID (+0x38;
    // 0x10010D10), written "%ls" into the 0x40-character buffer. No shipped message carries it (the 14
    // 0x4B pickables all have 2, tools/check_scanner_message.py), so it is a transcription nothing reaches
    textsLoad();  // 0x101DB200
    if (pickable.messageLdType() == 1) {
        // (a buffer of 0x40 wide characters: 63 and the end)
        const std::string full = text(kBankMessages, pickable.textOasisId());
        size_t at = 0, units = 0;
        while (at < full.size() && units < kMessageBufferUnits) {
            const u8 lead = u8(full[at]);
            const size_t length = utf8SequenceLength(lead);
            const size_t wideUnits = length == 4 ? 2 : 1;

            if (units + wideUnits > kMessageBufferUnits) break;
            units += wideUnits;
            at += length;
        }

        messageCode_ = full.substr(0, at);
    }

    if (pickable.messageLdType() == 2) {
        const u32 code = u32(pickable.code());
        const u32 lowThree = code % 1000, lowTwo = lowThree % 100;
        const u32 digits[kMessageCodeDigits] = {(code - lowThree) / 1000, (lowThree - lowTwo) / 100,
                                                (lowTwo - lowTwo % 10) / 10, lowTwo % 10};
        std::string out;

        for (int i = 0; i < kMessageCodeDigits; i++) {
            if (i) out += "-";
            out += pickable.mask(i) ? std::to_string(digits[i]) : std::string("X");
        }

        messageCode_ = out;
    }

    return messageCode_;
}

void APPAim::targetInfo(const Target& target, std::string* name, std::string* details, i32* count, i32 index,
                        i32* lineIcon) {
    // 0x101DA670: a target's name, its details (an item's name; a zombie's or container's contents: the
    // `index`th entry, or with −1 the first five each with its count) and the count of its contents,
    // and the line's icon
    *count = 0;
    name->clear();
    *lineIcon = kLineIconPlain;

    OBJ* targetObject = target.object();
    if (!targetObject || !target.pickable) return;

    details->clear();
    const AI_InteractiveObjectCallback* loot = nullptr;  // (local_c)
    i32 type = target.pickable->type();
    if (type == ScannerPickable::kMiniMapObjective) {
        // Its mission's name (0x102E6B40 by m_mission_enumID, else 0x102E6B00 by m_objective_enumID with
        // 0x102E6C50; 0x102E6C80); "MISSION NAME" without one
        *name = "MISSION NAME";
        const MiniMap_Objective* objectiveMarker = instanceOf<MiniMap_Objective>(targetObject);  // 0x1001AFB0
        MissionManager* missionManager = MissionManager::instance();
        const s_mission* mission =
            objectiveMarker && missionManager ? missionManager->mission(objectiveMarker->missionEnumId()) : nullptr;

        if (!mission && objectiveMarker && missionManager &&
            missionManager->genericObjective(objectiveMarker->objectiveEnumId()))
            mission = missionManager->activeWithGenericObjective();
        if (mission) *name = MissionManager::text(mission->oasisRankName);

        *count = 0;
        *lineIcon = kLineIconInfo;

        return;
    }

    if (type == ScannerPickable::kZombie) {
        // A zombie: "Infected" (0x101DB050(1, 1)); with the virucide (0x100974D0) +0x440, a previous
        // survivor's +0x444; a previous survivor's without it the menus' text (0, 0x33), or (1, 0x2D) laid
        // dead by a phase (+0xE8A); then its loot callback's contents (+0xE5C)
        *name = entityName(1, true);
        const BunnyActor* zombie = zombieOf(targetObject);
        if (!zombie) return;

        loot = zombie->loot();
        if (!zombie->virucide()) {
            if (zombie->playerZombie())
                *name = zombie->deadStance() ? text(kBankScanner, kTextPreviousSurvivorDead)
                                             : text(kBankHelp, kTextPreviousSurvivor);
        } else {
            *name = zombie->playerZombie() ? texts_[kTextVirucidePrevious] : texts_[kTextVirucideCarrier];
        }
    } else if (type == ScannerPickable::kDestructible || type == ScannerPickable::kDestructibleAlt) {
        // A destructible: +0x498 (0x51: +0x3F0), one, +0x4A8 as its details
        *name = type == ScannerPickable::kDestructible ? texts_[kTextDestructibleName] : texts_[kTextDefaultName];
        *count = 1;
        *details += texts_[kTextDestructibleDetails];
        *lineIcon = entityLineIcon(type);

        return;
    } else {
        loot = instanceOf<AI_InteractiveObjectCallback>(targetObject);  // 0x10093150
        if (!loot || loot->lootType() == 0) {
            // Not a container: its own type's name (a blocker's always; 0xB, 0xC, 0xD, 0x4C, 0x4D and 0x57
            // theirs; a message's while analysable, a 0x4E once known, else "???"; the others +0x3F0)
            // and line icon (0x101D5ED0); a pickup's item's name as its details and, for the plain icon,
            // the item's (0x101D56F0)
            *count = -1;
            const ScannerPickable* own = instanceOf<ScannerPickable>(targetObject);  // 0x1001B0F0
            type = own ? own->type() : type;
            if (!blockerType(type)) {
                switch (type) {
                    case ScannerPickable::kLoot:
                    case ScannerPickable::kCctvHub:
                    case ScannerPickable::kCctvHubAnalysed:
                    case ScannerPickable::kManhole:
                    case ScannerPickable::kDeeCypher:
                    case kUnanalysedItemType:
                        *name = entityName(type, true);
                        break;
                    case ScannerPickable::kMessage:
                        *name = analysable(type) ? entityName(type, true) : "???";
                        break;
                    case ScannerPickable::kHiddenUntilKnown:
                        *name = own && own->scanKnown() ? entityName(type, true) : "???";
                        break;
                    default:
                        *name = texts_[kTextDefaultName];
                        break;
                }

                *lineIcon = entityLineIcon(type);
            } else {
                *name = entityName(type, true);
            }

            if (const PickableObject* pickup = instanceOf<PickableObject>(targetObject); pickup && index < 1) {
                const i32 item = pickup->inventoryType();  // +0x430
                *details += itemName(item, true);
                if (*lineIcon == kLineIconPlain) *lineIcon = itemIcon(item);
            }

            target.pickable->typeSet(type);  // (+0x30, its own)
            return;
        }

        // A container: its type by its m_lootType (0x101D5B10) and that type's name; the pickable's
        // type becomes it
        type = ScannerPickable::lootScannerType(loot->lootType());
        *name = entityName(type, true);
        target.pickable->typeSet(type);
    }

    // The contents (LAB_101DA93B): the loot's entries ({type, count}, vt+0x58)
    if (!loot) return;

    const i32 entryCount = loot->entryCount();
    *count = entryCount;
    for (i32 i = 0; i < entryCount; i++) {
        const AI_InteractiveObjectCallback::Item& entry = loot->item(i);
        if (index == -1) {
            if (i < kDetailsEntryLimit)
                *details += itemName(entry.type, true) + " : " + std::to_string(entry.count) + "\n";
        } else if (index == i) {
            *details += itemName(entry.type, true);
            if (*lineIcon == kLineIconPlain) *lineIcon = itemIcon(entry.type);
        }
    }
}

void APPAim::contentsShow(const Target& target, i32 count) {
    // 0x101DA1B0: a known zombie's or container's contents on the info lines: an entry a line (its name
    // and icon, a pickup's item's icon for a plain one), the first three and +0x4BC's line when there are
    // more than four; none: +0x438's line; the lines past them hidden
    HudDrc* part = hudPart();
    if (count == -1) count = 1;

    bool more = false;
    if (kInfoLineCount < count) {
        const i32 type = target.pickable->type();
        if (APPAim::containerType(type) || type == ScannerPickable::kZombie) {
            more = true;
            count = kContentsLinesWhenMore;
        }
    }

    for (i32 i = 0; i < count; i++) {
        std::string name, details;
        i32 entryCount = 0, icon = 0;
        targetInfo(target, &name, &details, &entryCount, i, &icon);
        if (icon == kLineIconPlain) {
            if (OBJ* targetObject = target.object()) {
                if (const PickableObject* pickup = instanceOf<PickableObject>(targetObject))
                    icon = itemIcon(pickup->inventoryType());
            }
        }

        if (i < kInfoLineCount && part && (!linesShown_[size_t(i)] || i == 0)) {
            linesShown_[size_t(i)] = true;
            part->scannerLineDisplay(true, i, details, icon, true);
        }
    }

    const i32 type = target.pickable->type();
    if ((type == ScannerPickable::kZombie || APPAim::containerType(type)) && count == 0) {
        if (part) {
            linesShown_[0] = true;
            part->scannerLineDisplay(true, 0, text(kBankScanner, kTextContentsNone), 1, true);
        }

        count = 1;
    }

    if (more) {
        if (part && !linesShown_[kMoreLine]) {
            linesShown_[kMoreLine] = true;
            part->scannerLineDisplay(true, kMoreLine, text(kBankScanner, kTextContentsMore), 1, true);
        }

        return;
    }

    for (; count < kInfoLineCount; count++) {
        if (part && linesShown_[size_t(count)]) {
            linesShown_[size_t(count)] = false;
            part->scannerLineDisplay(false, count, "", 1, false);
        }
    }
}

// Whole on purpose (about 220 lines): it mirrors the one routine 0x101D9960, whose branches share the locals
// (header lines, text, icon, flag) and the early `send` returns; a cut into steps would need private member
// functions (the steps read texts_, messageCode, contentsShow, blockerHelp and scanOver), which the header
// would have to declare.
void APPAim::display(bool shown, i32 progress, const Target* target, i32 last) {
    // 0x101D9960
    HudDrc* part = hudPart();
    if (!part) return;

    std::string name, line1, line2, details, infoText;
    i32 icon = 0, count = 0, lineIcon = 0;
    bool lineFlag = false;

    // 0x1012A650
    auto send = [&]() { part->scannerDisplay(shown, progress, name, line1, line2, icon, levelClass_, last); };
    if (!shown || !target) return send();

    targetInfo(*target, &name, &details, &count, 0, &lineIcon);  // 0x101DA670
    if (!target->pickable) return send();

    ScannerPickable* pickable = target->pickable;
    OBJ* targetObject = target->object();
    icon = iconOf(*target, count);  // 0x101DAB00
    const i32 type = pickable->type();

    if (!analysing_) {
        // Not analysed at this level: detected / being detected
        line1 = texts_[kTextDetectHeader];
        line2 = texts_[kTextDetectHeader2];
        if (!pickable->scanKnown()) {
            if (pickable->scanning()) {
                infoText = texts_[kTextDetectScanning];
                lineFlag = true;
            }
        } else if (count < 1) {
            if (count == 0) {
                infoText = texts_[kTextEmpty];
                lineFlag = true;
            }
        } else {
            infoText = texts_[kTextHasContents];
            lineFlag = true;
        }

        lineIcon = kLineIconInfo;
    } else if (type == ScannerPickable::kMiniMapObjective) {
        // Its objective's line (0x102E6BB0 by its mission and objective numbers, else 0x102E6B00;
        // 0x102E6D20); "OBJECTIVE DESCRIPTION" without one
        last = 0;
        infoText = "OBJECTIVE DESCRIPTION";
        const MiniMap_Objective* objectiveMarker = targetObject ? instanceOf<MiniMap_Objective>(targetObject) : nullptr;
        MissionManager* missionManager = MissionManager::instance();
        const s_objective* objective =
            objectiveMarker && missionManager
                ? missionManager->objective(objectiveMarker->missionEnumId(), objectiveMarker->objectiveEnumId())
                : nullptr;

        if (!objective && objectiveMarker && missionManager)
            objective = missionManager->genericObjective(objectiveMarker->objectiveEnumId());
        if (objective) infoText = MissionManager::text(objective->oasisRankText);

        lineIcon = kLineIconInfo;
        lineFlag = true;
    } else if (doorHackingDevice(pickable)) {
        line1 = texts_[kTextHackHeader];
        line2 = texts_[kTextDeviceHeader2];
        if (!scanOver(pickable)) {
            if (pickable->scanning()) {
                infoText = texts_[kTextHackScanning];
                lineFlag = true;
            }

            lineIcon = kLineIconInfo;
        } else {
            infoText = texts_[kTextDeviceDone];
            lineFlag = true;
            lineIcon = kLineIconKeyCard;
        }
    } else if (blockerType(type)) {
        line1 = type == ScannerPickable::kDoorHack ? texts_[kTextHackHeader] : texts_[kTextHeader];
        line2 = texts_[kTextDetectHeader2];
        lineIcon = kLineIconInfo;

        if (!pickable->scanKnown()) {
            if (pickable->scanning()) {
                infoText = type == ScannerPickable::kDoorHack ? texts_[kTextHackScanning] : texts_[kTextScanning];
                lineFlag = true;
            }
        } else {
            lineFlag = true;
            if (m_DoorHackingDevice &&
                (type == ScannerPickable::kDoorCardCode || type == ScannerPickable::kDoorCardLock)) {
                infoText = texts_[kTextDeviceKnown];
                lineIcon = kLineIconDeviceHack;
            } else if (type == ScannerPickable::kDoorHack) {
                infoText = texts_[kTextHackDone];
                lineIcon = kLineIconHacked;
            } else {
                // Its m_scannedBlockers entry's help text (0x101DA610, 0x101DB0E0(0, rank)) and its
                // unblocker's item's icon (0x101D5E80, 0x101D56F0)
                i32 unblocker = 0, rank = -1, item = -1;
                if (!blockerHelp(type, &unblocker, &rank)) {
                    infoText = "[DBG]UNKNOWN UNBLOCKER ??? \n Please check m_scannedBlockers in DRC_AppScanner.ai";
                    lineIcon = kLineIconPlain;
                } else {
                    infoText = APPAim::text(kBankHelp, rank);
                    if (matchupItem(unblocker, &item)) lineIcon = itemIcon(item);
                }
            }
        }
    } else if (type == ScannerPickable::kZombie || APPAim::containerType(type)) {
        line1 = texts_[kTextHeader];

        line2 = texts_[kTextHeaderContents];
        if (pickable->scanKnown()) {
            contentsShow(*target, count);  // 0x101DA1B0
            return send();
        }

        if (pickable->scanning()) {
            infoText = texts_[kTextScanning];
        } else if (count < 1) {
            if (count == 0) infoText = texts_[kTextEmpty];
        } else {
            infoText = texts_[kTextHasContents];
        }

        lineFlag = true;
        lineIcon = kLineIconInfo;
    } else {
        switch (type) {
            case ScannerPickable::kLoot:
                // ([I] The online loot's sequence, the class 0x7C15CA88's (0x101D4860, 0x1017F750,
                // 0x101D8290, its lines 0x101DAF40 / 0x101DAF80), isn't mirrored: as the default's)
                line1 = texts_[kTextHeader];
                line2 = texts_[kTextHeaderContents];
                if (pickable->scanKnown() || !pickable->scanning()) return send();

                infoText = texts_[kTextScanning];
                lineFlag = true;
                lineIcon = kLineIconInfo;

                break;
            case ScannerPickable::kCctvHub:
            case ScannerPickable::kCctvHubAnalysed:
                line1 = texts_[kTextHackHeader];
                line2 = type == ScannerPickable::kCctvHubAnalysed ? texts_[kTextHackAnalysedHeader]
                                                                  : texts_[kTextDetectHeader2];
                if (!pickable->scanKnown()) {
                    if (pickable->scanning()) {
                        infoText = texts_[kTextHackScanning];
                        lineFlag = true;
                    }

                    lineIcon = kLineIconInfo;
                } else {
                    infoText = texts_[kTextHackDone];
                    lineFlag = true;
                    lineIcon = kLineIconHacked;
                }

                break;
            case ScannerPickable::kMessage:
                line1 = texts_[kTextHeader];
                line2 = messageCode(*pickable);  // 0x101DAD30
                if (!pickable->scanKnown()) {
                    if (pickable->scanning()) {
                        infoText = texts_[kTextScanning];
                        lineFlag = true;
                    }
                }

                lineIcon = kLineIconInfo;
                break;
            case ScannerPickable::kManhole:
                line1 = texts_[kTextDetectHeader];
                line2 = texts_[kTextDetectHeader2];
                if (!pickable->scanKnown()) {
                    if (pickable->scanning()) {
                        infoText = texts_[kTextDetectScanning];
                        lineFlag = true;
                    }

                    lineIcon = kLineIconInfo;
                } else {
                    infoText = texts_[kTextManholeKnown];
                    lineFlag = true;
                    lineIcon = kLineIconManhole;
                }

                break;
            case ScannerPickable::kDeeCypher:
                line1 = texts_[kTextHeader];
                line2 = texts_[kTextCypherHeader2];
                if (!pickable->scanKnown()) {
                    if (pickable->scanning()) {
                        infoText = texts_[kTextScanning];
                        lineFlag = true;
                    }
                } else {
                    infoText = texts_[kTextCypherKnown];
                    lineFlag = true;
                }

                lineIcon = kLineIconInfo;
                break;
            case ScannerPickable::kHiddenUntilKnown:
                line1 = texts_[kTextHiddenHeader];
                line2 = texts_[kTextDetectHeader2];
                if (!pickable->scanKnown() && pickable->scanning()) {
                    infoText = texts_[kTextHiddenScanning];
                    lineFlag = true;
                }

                lineIcon = kLineIconInfo;
                break;
            default:
                // A pickup and the rest: its details (its item's name) once known, with the info's icon
                line1 = texts_[kTextHeader];
                line2 = texts_[kTextHeaderContents];
                if (!pickable->scanKnown()) {
                    if (pickable->scanning()) {
                        infoText = texts_[kTextScanning];
                        lineFlag = true;
                    }

                    lineIcon = kLineIconInfo;
                } else {
                    infoText = details;
                    lineFlag = true;
                }

                break;
        }
    }

    lineShow(infoText, lineIcon, lineFlag);  // 0x101DA140
    send();
}

i32 APPAim::iconOf(const Target& target, i32 count) {
    // 0x101DAB00: the variant, then 0x101D5F30
    const ScannerPickable* pickable = target.pickable;
    const i32 type = pickable ? pickable->type() : 0;
    i32 variant = 0;

    switch (type) {
        case ScannerPickable::kZombie: {
            // 1 with contents and analysable or known; 2 a previous survivor's (+0xE7A)
            if (0 < count && (analysable(type) || pickable->scanKnown())) variant = 1;

            const BunnyActor* zombie = zombieOf(target.object());
            if (zombie && zombie->playerZombie()) variant = 2;

            break;
        }
        case ScannerPickable::kLoot:
            if (pickable->scanKnown()) variant = 2;  // ([I] the online loot's 0x1017F750: 1)
            break;
        case ScannerPickable::kMessage:
        case ScannerPickable::kDeeCypher:
            if (pickable->scanKnown()) variant = 1;
            break;
        case ScannerPickable::kManhole: {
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
        return minimap_ && !minimap_->shownOnFloor(target.object(), 0) ? kTargetIconObjectiveOffFloor
                                                                       : kTargetIconObjectiveOnFloor;
    if (blockerType(type)) return type == ScannerPickable::kDoor ? kTargetIconDoor : kTargetIconBlocker;
    if (APPAim::itemType(type)) return kTargetIconItem;
    if (type == ScannerPickable::kLostItemsBag) return kTargetIconLostItems;
    if (APPAim::containerType(type)) return kTargetIconContainer;

    switch (type) {
        case ScannerPickable::kZombie:
            if (variant == 2) return kTargetIconPreviousSurvivor;
            if (variant == 1) return kTargetIconZombieWithContents;

            return kTargetIconZombie;
        case ScannerPickable::kLoot:
            if (variant == 1) return kTargetIconLootOnline;
            if (variant == 2) return kTargetIconLootKnown;

            return kTargetIconLoot;
        case ScannerPickable::kCctvHub:
            return kTargetIconCctvHub;
        case ScannerPickable::kCctvHubAnalysed:
            return kTargetIconCctvHubAnalysed;
        case ScannerPickable::kMessage:
        case ScannerPickable::kDeeCypher:
            return variant == 1 ? kTargetIconMessageKnown : kTargetIconMessage;
        case ScannerPickable::kManhole:
            return kTargetIconManhole;
        case ScannerPickable::kHiddenUntilKnown:
            return kTargetIconHiddenUntilKnown;
        case ScannerPickable::kDestructible:
            return kTargetIconDestructible;
        default:
            return kTargetIconDefault;
    }
}

}  // namespace Rabbids
