// rabbids::ScannerPickable's type, from the object's other AI instances (0x101E08D0;
// docs/gameplay/scanner.md 2).
#include <bit>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Gameplay/Doors/door.h"
#include "Rabbids/Gameplay/Doors/door_blocker.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Props/pickable_object.h"
#include "Rabbids/Gameplay/Raven/gpe_raven.h"
#include "Rabbids/Gameplay/Scanner/minimap_objective.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/Library/interfaces.h"

namespace rabbids {

namespace {

f32 bits(u32 b) { return std::bit_cast<f32>(b); }

// 0x101E08D0's table of a pickup's item type (m_Pickable_InventoryType) to the scanner's type; 0 for
// one it doesn't name (then 2, the default)
i32 itemType(i32 item) {
    if (item < 0x12F) {
        if (item == 0x12E) return 0x33;
        switch (item) {
            case 1:
            case 0xE:
                return 0x22;
            case 2:
            case 0xF:
            case 0x10:
                return 0x24;
            case 4:
                return 0x26;
            case 0xB:
            case 0xC:
                return 0x27;
            case 0xD:
                return 0x23;
            case 0x11:
            case 0x12:
                return 0x25;
            case 0x13:
            case 0x14:
                return 0x28;
            case 0x51:
                return 0x30;
            case 0x52:
                return 0x31;
            case 0x55:
                return 0x32;
            case 0x65:
                return 0x29;
            case 0x66:
                return 0x2B;
            case 0x68:
                return 0x2D;
            case 0x6A:
                return 0x2E;
            case 0x6B:
            case 0x6E:
                return 0x2F;
            case 0x6C:
                return 0x2A;
            case 0x6D:
                return 0x2C;
            case 0xC9:
            case 0xCA:
            case 0xCB:
                return 0x20;
            case 0xCC:
            case 0xCD:
            case 0xCE:
            case 0xCF:
            case 0xD0:
                return 0x1F;
            case 0xD3:
            case 0xD4:
            case 0xD5:
                return ScannerPickable::kDestructible;
            default:
                return 0;
        }
    }

    if (item < 0x25A) {
        if (item == 0x259) return 0x54;
        switch (item) {
            case 0x12F:
                return 0x34;

            // (2 written, then the 0x65 case's 0x29)
            case 0x1C3:
            case 0x1C4:
            case 0x1C5:
            case 0x1C6:
            case 0x1C7:
            case 0x1C8:
                return 0x29;
            case 0x1F8:
                return 0x19;
            case 0x1FA:
                return 0x17;
            case 0x200:
                return 0xF;
            case 0x201:
                return 0x11;
            case 0x202:
                return 0x13;
            case 0x203:
                return 0x15;
            case 0x204:
                return 0x21;
            case 0x208:
                return 0x38;
            case 0x209:
                return 0x3A;
            case 0x20A:
                return 0x3B;
            case 0x20B:
                return 0x3C;
            case 0x20C:
                return 0x3D;
            case 0x20D:
                return 0x3E;
            case 0x20E:
                return 0x3F;
            case 0x20F:
                return 0x40;
            case 0x210:
                return 0x41;
            case 0x211:
                return 0x42;
            case 0x212:
                return 0x43;
            case 0x213:
                return 0x48;
            case 0x214:
                return 0x45;
            case 0x215:
                return 0x46;
            case 0x216:
                return 0x47;
            case 0x217:
                return 0x44;
            case 0x218:
                return 0x4A;
            default:
                return 0;
        }
    }

    return 0;
}

}  // namespace

i32 ScannerPickable::lootScannerType(i32 lootType) {
    // 0x101D5B10
    switch (lootType) {
        case 1:
            return 0x1C;
        case 2:
        case 9:
            return kZombie;
        case 3:
            return 8;
        case 4:
            return 6;
        case 5:
            return 5;
        case 6:
            return 0x1D;
        case 7:
            return 7;
        case 8:
            return 0x1B;
        case 10:
            return 0x21;
        case 11:
            return 0x39;
        case 12:
            return 0x55;
        case 13:
            return 9;
        default:
            return 0;
    }
}

bool ScannerPickable::cardCode(i32 item) {
    // 0x101E0520
    switch (item) {
        case 0x1FA:
        case 0x205:
        case 0x20B:
        case 0x20C:
        case 0x20D:
        case 0x20E:
            return true;
        default:
            return false;
    }
}

void ScannerPickable::classify() {
    // 0x101E08D0
    if (classified_) return;

    // A minimap objective (0x1001AFB0): 0x56, analysed, every update (the type isn't kept as classified)
    if (instanceOf<MiniMap_Objective>(object)) {
        m_type = kMiniMapObjective;
        state_ = kAnalysed;
        return;
    }

    // 0x1004EA90 asks for GPE_Raven, not GPE_Destructible_Gen.
    if (instanceOf<GPE_Raven>(object)) destructible_ = true;
    if (destructible_ || destructibleAlt_) {
        if (m_type != kDestructible && m_type != kDestructibleAlt) m_type = kDestructible;
    } else if ((door_ = instanceOf<Door>(object))) {
        // A door (0x100A6800, +0xD0): its offsets and 0x1A; the last of its active locks that's on
        // decides
        m_horizontalOffset = bits(0x3F19999A);  // 0.6
        m_verticalOffset = bits(0x3F99999A);    // 1.2
        m_TvMarkerLocalOffset = {bits(0x3F19999A), 0.0f, bits(0x3F99999A)};
        m_type = kDoor;
        for (const DoorBlocker& l : door_->locks()) {
            if (!l.active() || !l.on()) continue;  // 0x1016CFE0, +0x34
            switch (l.type()) {
                case 3:
                    m_type = 0x18;
                    break;
                case 4:
                    m_type = 0x37;
                    break;
                case 5:
                    m_type = 0x35;
                    break;
                case 6:
                    m_type = 0x36;
                    break;
                case 7:
                    if (l.inventoryItem() == 0x203) {
                        m_type = 0x14;
                    } else if (ScannerPickable::cardCode(l.inventoryItem())) {
                        m_type = 0x16;
                        m_horizontalOffset = bits(0x3F933333);  // 1.15
                        m_verticalOffset = bits(0x3FA66666);    // 1.3
                    } else if (l.inventoryItem() == 0x217) {
                        m_type = 0x53;
                    }

                    break;
                case 8:
                    m_type = 0x12;
                    m_horizontalOffset = bits(0x3F933333);
                    m_verticalOffset = bits(0x3FA66666);
                    break;
                case 9:
                    m_type = 0x10;
                    m_horizontalOffset = bits(0x3F947AE1);  // 1.16
                    m_verticalOffset = bits(0x3F8CCCCD);    // 1.1
                    m_YOffset = bits(0xBDCCCCCD);           // −0.1

                    break;
                case 10:
                    m_type = kDoorHack;
                    m_horizontalOffset = bits(0x3F8F5C29);  // 1.12
                    m_verticalOffset = bits(0x3FF33333);    // 1.9
                    break;
                default:
                    break;
            }
        }
    } else if (const AI_InteractiveObjectCallback* l = instanceOf<AI_InteractiveObjectCallback>(object)) {
        // A loot callback (0x10093150, class 0x3788BB4A): its container type (+0x58, m_lootType) by
        // 0x101D5B10's table, 0 for one it doesn't name (then 2). A zombie's body (2) and the previous
        // survivor's (9) make a zombie (1): Zombie_Actor's own m_type is 9
        m_type = lootScannerType(l->lootType());
    } else if (const PickableObject* p = instanceOf<PickableObject>(object)) {
        // A pickup (0x100D9000): its item's type, 0 for one the table doesn't name
        m_type = itemType(p->inventoryType());
    }

    if (m_type == 0) m_type = kDefault;
    if (m_type == 0x4B) {
        // A message: persistent; an m_messageLdType 2 one takes m_Code from m_CodeDoor's door's
        // digicode (its type-9 locks' m_Digicode_UnlockNumber, +0x68)
        m_persistant = true;
        if (m_messageLdType == 2 && m_CodeDoor)
            if (OBJ* o = g_ai_EngineInterface->levelObjectGet(m_CodeDoor))
                if (const Door* d = instanceOf<Door>(o))
                    for (const DoorBlocker& l : d->locks())
                        if (l.type() == 9) m_Code = l.digicodeUnlockNumber();
    }

    if (m_type == kCctvHub && m_CCTVCameraHub) {
        // A CCTV camera adds itself to its hub's m_CCTVHubRelatedCameras (0x101E02C0)
        if (OBJ* o = g_ai_EngineInterface->levelObjectGet(m_CCTVCameraHub))
            if (ScannerPickable* hub = instanceOf<ScannerPickable>(o))
                hub->m_CCTVHubRelatedCameras.push_back(object->saveKeyGet());
    }

    classified_ = true;
}

}  // namespace rabbids
