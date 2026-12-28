#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <string>

#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Gameplay/Hazards/C4_Wall.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Gameplay/GPE_Raven.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickableKinds.h"

// ScannerPickable (source): the core of rabbids::ScannerPickable (hash 0x6BCC1851, registration 0x101E1900,
// constructor 0x101E18E0 -> 0x101DED40), what the Prepper pad's scanner detects and analyses. In this file, in
// this order: the part the scanner drives (the reflected fields, reset 0x101E1880, update 0x101E1350, the state
// 0x101E0800, the focus release 0x101E0890, the aim point 0x101E0000), the pickable's mark on the minimap (the
// game manager's markers 0x101DF010 / 0x101DF190, its floor 0x101DF420) and its marker on the TV (0x101DF630).
// The type's classification, the scan's result and the minimap objective are in ScannerPickableKinds.cpp.
// Was: scanner_pickable.cpp (the core), scanner_pickable_mark.cpp (the marks), scanner_pickable_marker.cpp (the
// world marker), in that order.
// Docs: docs/gameplay/scanner.md, docs/gameplay/minimap.md 5.

namespace Rabbids {

namespace {

// The object 0x101E1350 leaves out of the game manager's list: the Safe House's generator
// (GPE_Generator.obj, its key)
constexpr u32 kGeneratorKey = 0x51114878;

// The scanner's record in the save (0x101E07C0 writes it, 0x101E0770 reads it): 0 none, 1 detected, 2 analysed
constexpr u32 kSavedNone = 0;
constexpr u32 kSavedDetected = 1;
constexpr u32 kSavedAnalysed = 2;

// A door's m_InitialState (+0x1B8) that is open: 1 open (+1), 2 open (-1) (docs/gpe/doors.md)
constexpr i32 kDoorOpenForward = 1;
constexpr i32 kDoorOpenBackward = 2;

// The tools' scanner events (scannerLog's first argument, FlowEvent::kScanner in Abi/Inspection.h)
constexpr i32 kLogStateChanged = 4;    // the pickable's state changed (b its type, c its state)
constexpr i32 kLogMarkerChanged = 12;  // the TV marker came on or went off (b 1 / 0)

// The minimap marker's icon frame by the pickable's type (0x101DF190; docs/gameplay/minimap.md 5)
constexpr i32 kIconContainer = 4;
constexpr i32 kIconZombieWithContents = 5;
constexpr i32 kIconZombiePreviousSurvivor = 6;  // a previous survivor's zombie (BunnyActor +0xE7A)
constexpr i32 kIconZombieEmpty = 7;             // nothing on it: `contents` below 1
constexpr i32 kIconCctvCamera = 8;
constexpr i32 kIconCctvHub = 0xA;
constexpr i32 kIconBlocker = 0xB;
constexpr i32 kIconItem = 0xC;
constexpr i32 kIconOther = 0xD;
constexpr i32 kIconLoot = 0xE;
constexpr i32 kIconDoor = 0x17;
constexpr i32 kIconMessage = 0x12;              // the types 0x4B and 0x4D
constexpr i32 kIconManhole = 0x13;              // the type 0x4C
constexpr i32 kIconHiddenType = 0x18;           // the type 0x4E
constexpr i32 kIconDestructible = 0x19;

// The TV marker's alpha: the opaque one of a minimap objective's glyph (0x101DF630), as the two hex digits
constexpr int kAlphaOpaque = 0xFF;

// OBJ_CustomBitsGet's "custom bit 2" (0x6CDA30 & 2): the scanner marks such an object even when it is not
// rendered (0x101DF630)
constexpr i32 kCustomBit2Mask = 2;

std::vector<u32> keys(const reflx::View& values, const char* name) {
    std::vector<u32> out;
    for (size_t i = 0, count = values.arraySize(name); i < count; i++)
        out.push_back(values.keyElement(name, i).value_or(0));
    return out;
}

}  // namespace

ScannerPickable::ScannerPickable(const reflx::View& values) {
    // 0x101DED40 (the lists empty) with the reflected fields (0x101E1900)
    Tuning tuning(values, kClassName);
    m_type = tuning.readInt("m_type");
    m_messageLdType = tuning.readInt("m_messageLdType");
    m_Text_Oasis_ID = tuning.readInt("m_Text_Oasis_ID");
    m_Code = tuning.readInt("m_Code");
    m_CodeDoor = tuning.readKey("m_CodeDoor");
    m_Mask_1000[0] = tuning.readBool("m_Mask_1000");
    m_Mask_1000[1] = tuning.readBool("m_Mask_0100");
    m_Mask_1000[2] = tuning.readBool("m_Mask_0010");
    m_Mask_1000[3] = tuning.readBool("m_Mask_0001");
    m_CCTVCameraHub = tuning.readKey("m_CCTVCameraHub");
    m_FakeCCTVCameraHub = tuning.readKey("m_FakeCCTVCameraHub");
    m_CCTVHubRelatedCameras = keys(values, "m_CCTVHubRelatedCameras");

    m_CCTVHubRelatedMiniMaps = keys(values, "m_CCTVHubRelatedMiniMaps");
    m_Use_Specific_MiniMap_Floor = tuning.readBool("m_Use_Specific_MiniMap_Floor");
    m_Specific_MiniMap_Floor_ID = tuning.readInt("m_Specific_MiniMap_Floor_ID");
    m_verticalOffset = tuning.readFloat("m_verticalOffset");
    m_horizontalOffset = tuning.readFloat("m_horizontalOffset");
    m_YOffset = tuning.readFloat("m_YOffset");
    m_TvMarkerLocalOffset = tuning.readVec3("m_TvMarkerLocalOffset");
    m_overrideMinDistance = tuning.readBool("m_overrideMinDistance");
    m_minDistance = tuning.readFloat("m_minDistance");
    m_excludedObjects = keys(values, "m_excludedObjects");
    m_ScanDuration = tuning.readFloat("m_ScanDuration");
    m_persistant = tuning.readBool("m_persistant");
    m_LD_Marked_And_Analyzed = tuning.readBool("m_LD_Marked_And_Analyzed");
}

ScannerPickable::~ScannerPickable() = default;

void ScannerPickable::reset() {
    // 0x101E1880 (+0xC0 as a word: the first update to come, +0xC1 clear)
    firstUpdate_ = true;
    scanning_ = false;
    retired_ = false;
    state_ = kNone;
    hasScanner_ = false;
    classified_ = false;
    door_ = nullptr;
    restoreRead_ = false;
    time_ = 0;
    destructible_ = false;

    // +0xE4 as a dword: the four flags cleared together (written in the chain's order, last field first)
    revealWithoutBlink_ = false;
    markerWithoutGrow_ = false;
    restored_ = false;
    destructibleAlt_ = false;
}

void ScannerPickable::update(f32 dt) {
    // 0x101E1350
    // The first update, with the AI manager's game manager (+0x44): the object into the game
    // manager's list (0x10288A10), but the Safe House's generator (the object's vt+0x60 key)
    GameManager* gameManager = GameManager::instance();
    if (firstUpdate_ && gameManager) {
        firstUpdate_ = false;
        if (object->saveKeyGet() != kGeneratorKey) gameManager->scannableAdd(object);
    }

    // Nothing more until the DRC manager has its application 18, the scanner's (0x102AABF0(0x12))
    if (!hasScanner_) {
        DRCManager* drcManager = DRCManager::instance();
        if (drcManager && drcManager->applicationAt(DRCManager::kAim)) hasScanner_ = true;
        if (!hasScanner_) return;
    }

    time_ = time_ + dt;
    classify();  // 0x101E08D0

    // 0x101DF590 -> 0x101BE5D0 -> 0x101E0770. A saved zero also overrides the LD default.
    if (!restoreRead_) {
        bool saved = false;
        if (m_type == kCctvHub || m_type == kCctvHubAnalysed || APPAim::blockerType(m_type)) {
            if (Universe* universe = Universe::instance()) {
                if (const auto record = universe->saves().scannerRead(object->saveKeyGet())) {
                    saved = true;
                    if (*record <= kSavedAnalysed) {
                        const i32 previous = state_;
                        if (*record == kSavedNone) {
                            state_ = kNone;
                        } else if (*record == kSavedDetected) {
                            state_ = kDetected;
                        } else {
                            state_ = kAnalysed;
                        }

                        restored_ = *record != kSavedNone;
                        if (state_ != previous) scannerLog(kLogStateChanged, object, m_type, state_);
                    }
                }
            }
        }

        if (!saved && m_LD_Marked_And_Analyzed) {
            state_ = kAnalysed;
            restored_ = true;
        }

        restoreRead_ = true;
    }

    if (restored_) {
        // (+0xE6 as the word 0x101)
        revealWithoutBlink_ = true;
        markerWithoutGrow_ = true;
        if (door_ && state_ == kAnalysed &&
            (door_->initialState() == kDoorOpenForward || door_->initialState() == kDoorOpenBackward)) {
            retired_ = true;
            restored_ = false;
        } else if (m_type == kCctvHub || m_type == kCctvHubAnalysed) {
            // The hub's result (0x101DFB80), then, done, its mark (0x101DF190(its object, −1, none, 0, 0):
            // the game manager's markers)
            if (result(object)) {
                restored_ = false;
                mark(object, -1, nullptr, 0, 0);
            }
        } else {
            mark(object, -1, nullptr, 0, 0);  // 0x101DF190
            restored_ = false;
        }
    }
    // (A zombie (type 1) with the scanner's m_DBG_Display_Virucide (+0x1D9): its puppet's
    // EXTRACTION / VIRUCIDE debug text over its head, STR_DisplayViewport_W: [I] not mirrored)
}

void ScannerPickable::stateSet(i32 state, bool record) {
    // 0x101E0800: only hubs and blocker types, and only stable scan states, write a record.
    if (state_ != state) scannerLog(kLogStateChanged, object, m_type, state);
    state_ = state;
    if (!record || !(m_type == kCctvHub || m_type == kCctvHubAnalysed || APPAim::blockerType(m_type))) return;
    if (state != kNone && state != kDetected && state != kAnalysedOnce && state != kAnalysed) return;

    // 0x101E07C0: 0 none, 1 detected, 2 analysed (both transient and persistent).
    u32 savedState = kSavedNone;
    if (state == kDetected) {
        savedState = kSavedDetected;
    } else if (analysed()) {
        savedState = kSavedAnalysed;
    }

    if (Universe* universe = Universe::instance()) universe->saves().scannerWrite(object->saveKeyGet(), savedState);
}

void ScannerPickable::focusRelease() {
    // 0x101E0890
    if (!focused_) return;
    if (state_ == kDetecting || state_ == kAnalysing) {
        stateSet(kNone, true);
        scanning_ = false;
    }

    focused_ = false;
}

Gear::Vec3 ScannerPickable::point(bool local, const Gear::Vec3& from) const {
    // 0x101E0000
#pragma clang fp contract(off)
    const Gear::Vec3& localOffset = m_TvMarkerLocalOffset;
    const Gear::Vec3 xAxis = object->xAxisGet();
    const Gear::Vec3 sight = object->sightGet();
    const Gear::Vec3 position = object->posGet();

    if (local && 0.01f < std::sqrt(localOffset.x * localOffset.x + localOffset.y * localOffset.y +
                                   localOffset.z * localOffset.z)) {
        return {position.x + xAxis.x * localOffset.x + sight.x * localOffset.y,
                position.y + xAxis.y * localOffset.x + sight.y * localOffset.y,
                position.z + localOffset.z + xAxis.z * localOffset.x + sight.z * localOffset.y};
    }

    // A door's point is mirrored to the side `from` (the player's position) is on
    f32 sign = 1.0f;
    if (door_ && (from.x != 0.0f || from.y != 0.0f || from.z != 0.0f)) {
        if (0.0f < (from.y - position.y) * sight.y + (from.x - position.x) * sight.x + (from.z - position.z) * sight.z)
            sign = -1.0f;
    }

    const f32 signedYOffset = m_YOffset * sign;
    return {position.x + xAxis.x * m_horizontalOffset + signedYOffset * sight.x,
            position.y + xAxis.y * m_horizontalOffset + sight.y * signedYOffset,
            position.z + m_verticalOffset + xAxis.z * m_horizontalOffset + sight.z * signedYOffset};
}

// rabbids::ScannerPickable's mark on the minimap (the game manager's markers) and its floor
// (docs/gameplay/minimap.md 5).
void ScannerPickable::markAdd(i32 kind, OBJ* marked, OBJ* target, i32 floor, i32 targetFloor) {
    // 0x101DF010: with the AI manager's game manager; without an object its own (0x1000B810); that
    // object's marker of the target out (0x102893A0), then the new one (0x101DEE20, 0x102889A0), its grow
    // skipped (time 99) when its analysis was restored (+0xE6, then cleared)
    GameManager* gameManager = GameManager::instance();
    if (!gameManager) return;
    if (!marked) marked = object;
    gameManager->markerRemove(marked, target);
    GameManager::Marker marker;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    marker.object = ai.OBJ_ObjRefGet(marked);
    marker.kind = kind;
    marker.target = target ? ai.OBJ_ObjRefGet(target) : nullptr;
    marker.floor = floor;
    marker.targetFloor = targetFloor;
    if (markerWithoutGrow_) {
        marker.time = 99.0f;
        markerWithoutGrow_ = false;
    }

    gameManager->markerAdd(marker);
}

void ScannerPickable::mark(OBJ* marked, i32 contents, OBJ* target, i32 floor, i32 targetFloor) {
    // 0x101DF190: the icon's frame by its type
    if (!marked) marked = object;
    const i32 scannerType = m_type;
    i32 kind = 0;
    if (scannerType == kDoor) {
        // An analysed door (5) that's open or not shown: none
        if (door_ && state_ == kAnalysed && door_->openOrHidden()) return;
        kind = kIconDoor;
    } else {
        if (scannerType == kDoorHack) return;
        if (APPAim::blockerType(scannerType)) {  // 0x101DA430
            // 0x101DF190: an exploded C4 wall no longer has a blocker marker.
            if (scannerType == kC4Wall) {
                const C4_Wall* wall = instanceOf<C4_Wall>(object);
                if (wall && wall->exploded()) return;
            }

            kind = kIconBlocker;
        } else {
            switch (scannerType) {
                case kZombie: {
                    // The target's puppet's actor (0x10140E70, +0xBC): a previous survivor's zombie (+0xE7A)
                    // 6, else 7 with nothing on it, 5 with its contents
                    const Puppet* puppet = instanceOf<Puppet>(marked);
                    const BunnyActor* actor = puppet ? dynamic_cast<const BunnyActor*>(puppet->entity()) : nullptr;
                    if (actor && actor->playerZombie()) {
                        kind = kIconZombiePreviousSurvivor;
                    } else if (contents < 1) {
                        kind = kIconZombieEmpty;
                    } else {
                        kind = kIconZombieWithContents;
                    }

                    break;
                }
                case kLoot:
                    kind = kIconLoot;
                    break;
                case kCctvHub:
                    kind = kIconCctvCamera;
                    break;
                case kCctvHubAnalysed:
                    kind = kIconCctvHub;
                    break;
                case kMessage:
                case kDeeCypher:
                    kind = kIconMessage;

                    break;
                case kManhole:
                    kind = kIconManhole;
                    break;
                case kHiddenUntilKnown:
                    kind = kIconHiddenType;
                    break;
                default:
                    if (APPAim::containerType(scannerType)) {  // 0x101DA4B0
                        kind = kIconContainer;
                    } else if (APPAim::itemType(scannerType)) {  // 0x101DA530
                        kind = kIconItem;
                    } else if (scannerType == kDestructible) {
                        kind = kIconDestructible;
                    } else {
                        kind = kIconOther;
                    }

                    break;
            }
        }
    }

    markAdd(kind, marked, target, floor, targetFloor);  // 0x101DF010
}

void ScannerPickable::retireUnmark() {
    // 0x101E0720
    retired_ = true;
    GameManager* gameManager = GameManager::instance();
    if (!gameManager) return;
    if (const BunnyActor* zombie = instanceOf<BunnyActor>(object))  // 0x10049490
        if (const BaseEnemy_Puppet* body = zombie->body()) gameManager->markerRemove(body->object, nullptr);  // vt+0xA4
}

void ScannerPickable::minimapFloorFind() {
    // 0x101DF420: with the players list past its first second, the floor of its door's object's position
    // (+0xD0), else of its point (0x101E0000(0, the zero vector)); found, its floor (+0x7C set, +0x80)
    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager || playerManager->minimapTime() <= 1.0f) return;
    const Gear::Vec3 position = door_ ? door_->object->posGet() : point(false, Gear::Vec3{});
    u32 index = 0;
    if (playerManager->minimapFloorOf(position, &index) && index < playerManager->minimapFloors().size()) {
        m_Use_Specific_MiniMap_Floor = true;
        m_Specific_MiniMap_Floor_ID = playerManager->minimapFloors()[index].floor;
    }
}

// rabbids::ScannerPickable's marker in the player's view (0x101DF630), which the game manager
// (0x10289BA0) asks of every scannable at the player camera's frame end: what the scanner has
// detected or analysed stays marked on the TV as a small glyph at its place, in a colour by what
// it is, fading out toward the scanner's detection distance. docs/gameplay/scanner.md.
namespace {

// The glyph's STR text (0x101DFB11..0x101DFB46): centred (jxcyc), font 8, the alpha as two hex digits,
// then the colour and the scale 0.3 of the glyph "F"
constexpr const char16_t* kBlue = u"/C003B2BD2/";
constexpr const char16_t* kGreen = u"/C0000FF00/";
constexpr const char16_t* kOrange = u"/C000088FF/";
constexpr const char16_t* kLight = u"/C00ACB523/";
constexpr const char16_t* kBlack = u"/C00000000/";

void markerDraw(const Gear::Vec3& at, i64 viewport, int alpha, const char16_t* colour) {
    char head[32];
    std::snprintf(head, sizeof(head), "/jxcyc//F8//A%02X", alpha);
    std::u16string text;
    for (const char* c = head; *c; ++c) text.push_back(char16_t(*c));
    text += u"/";
    text += colour;
    text += u"/S0.3/F";
    g_AIFunctionTable->STR_DisplayViewport_W(text.c_str(), &at, 0, viewport);
}

// Where a marker of `at` is displayed: its point in view 0, unless behind it; for a headset's eyes, `at` itself
bool markerPlace(const Gear::Vec3& at, Gear::Vec3& place, i64& viewport) {
#ifdef ZD_VR
    if (g_io_Interface && g_io_Interface->hands().eyes) {
        place = at;
        viewport = io::kWorldTextViewport;
        return true;
    }
#endif
    viewport = 0;
    g_AIFunctionTable->CAM_View3Dto2D(0, &at, &place);
    return place.z > 0.0f;
}

// 0x10098720: a zombie's marker stays while its loot callback (0x10093150) has entries (vt+0x58) or it
// is not dead; a dead one whose body is empty (the scripted dead stance without a hit, or the empty
// text shown) loses it, and so does its marker on the minimap (0x102893A0)
bool zombieMarkerValid(BunnyActor& zombie) {
    AI_InteractiveObjectCallback* loot = instanceOf<AI_InteractiveObjectCallback>(zombie.object);
    if (loot && loot->entryCount() != 0) return true;
    if (zombie.healthOf(false) <= 0.0f &&
        (!zombie.deadStance() || zombie.hitReceived() || (loot && loot->emptyShown()))) {
        if (GameManager* gameManager = GameManager::instance())
            if (BaseEnemy_Puppet* body = zombie.body()) gameManager->markerRemove(body->object, nullptr);
        return false;
    }

    return true;
}

}  // namespace

bool ScannerPickable::worldMarkerDraw() {
    // 0x101DF630. The DRC manager's application 18 (+0xC4, kept once found)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    DRCManager* drcManager = DRCManager::instance();
    APPAim* scanner = drcManager ? dynamic_cast<APPAim*>(drcManager->applicationAt(DRCManager::kAim)) : nullptr;

    if (scanner) hasScanner_ = true;
    if (!hasScanner_ || !scanner) return false;

    // The minimap's objective (type 0x56): only the "get back the lost items" one (0xB), with items to
    // get back (0x101BCE00), in the objective's green, at full alpha
    if (m_type == kMiniMapObjective) {
        Universe* universe = Universe::instance();
        if (!universe || !universe->saves().hasLostItems()) return false;
        MiniMap_Objective* objective = instanceOf<MiniMap_Objective>(object);  // 0x1001AFB0
        if (!objective || objective->objectiveEnumId() != MiniMap_Objective::kGetBackLostItemsObjective) return false;
        const Gear::Vec3 at = point(true, {});
        Gear::Vec3 place{};
        i64 viewport = 0;
        if (!markerPlace(at, place, viewport)) return false;
        markerDraw(place, viewport, kAlphaOpaque, kGreen);

        return true;
    }

    // Detected or analysed, and still a candidate
    if (state_ != kDetected && state_ != kAnalysed) return false;
    if (retired_) return false;

    // The game player 0 (0x102DBCF0(0)); without it nothing shows
    PlayerManager* playerManager = PlayerManager::instance();
    const Player* player = playerManager ? playerManager->slot(0) : nullptr;

    Gear::Vec3 at = point(true, {});
    const char16_t* colour = nullptr;
    if (!destructible_ && !destructibleAlt_) {
        if (m_type == kZombie) {
            // The zombie's body (its BunnyActor, 0x10049490; vt+0xA4) rendering, its marker still valid
            // (a lost one retires the pickable): over its head by 0.3 m, blue
            BunnyActor* zombie = instanceOf<BunnyActor>(object);
            BaseEnemy_Puppet* body = zombie ? zombie->body() : nullptr;
            if (!body) return false;
            if (!ai.OBJ_IsRender(body->object)) return false;
            if (!zombieMarkerValid(*zombie)) {
                retired_ = true;
                return false;
            }

            at = body->headPosition();
            at.z = at.z + 0.3f;
            colour = kBlue;
        } else {
            // It renders, or has its custom bit 2 (0x6CDA30 & 2)
            if (!ai.OBJ_IsRender(object) && !(ai.OBJ_CustomBitsGet(object) & kCustomBit2Mask)) return false;
            at = point(true, {});
            if (APPAim::blockerType(m_type)) {  // 0x101DA430
                colour = kOrange;
            } else {
                switch (m_type) {
                    case kCctvHub:
                    case kCctvHubAnalysed:
                    case kLoot:
                    case kMessage:
                    case kDeeCypher:
                    case kHiddenUntilKnown:
                        return false;  // no glyph: the hubs, the loot containers, the messages
                    case kManhole:
                    case kLostItemsBag:
                        colour = kGreen;
                        break;
                    case kDestructible:
                        colour = kBlue;
                        break;
                    default:
                        // 0x101DA530 / 0x101DA4B0
                        colour = APPAim::itemType(m_type) || APPAim::containerType(m_type) ? kLight : kBlack;
                        break;
                }
            }
        }
    } else {
        // A raven (+0xDC: its own scan point, 0x10181990) or the other destructible (+0xE4): 0.2 m
        // up, blue for type 0x50 else the light green
        colour = m_type == kDestructible ? kBlue : kLight;

        if (destructible_)
            if (GPE_Raven* raven = instanceOf<GPE_Raven>(object)) at = raven->scanPoint();
        at.z = at.z + 0.2f;
    }

    if (!player) return false;

    // The distance from the player's position (0x1019A150: its actor's object) within the scanner's
    // range; the alpha 1 at 5 m inside it, 0 at the edge
    const Gear::Vec3 playerPosition = player->actor ? player->actor->object->posGet() : Gear::Vec3{};
    const f32 squaredDeltaX = (playerPosition.x - at.x) * (playerPosition.x - at.x);
    const f32 playerDistance = std::sqrt(((playerPosition.y - at.y) * (playerPosition.y - at.y) + squaredDeltaX) +
                                         (playerPosition.z - at.z) * (playerPosition.z - at.z));
    const f32 range = scanner->distanceDetection();

    if (range <= playerDistance) return false;
    Gear::Vec3 place{};
    i64 viewport = 0;
    if (!markerPlace(at, place, viewport)) return false;
    const f32 fade = (range - playerDistance) * 0.2f;
    f32 clamped = fade;
    if (fade < 0.0f) clamped = 0.0f;
    if (1.0f - fade < 0.0f) clamped = 1.0f;
    markerDraw(place, viewport, int(std::lrint(clamped * 255.0f)), colour);  // 255: the alpha's full scale (0xFF)

    return true;
}

void ScannerPickable::worldMarker() {
    // (the tools' row: the marker coming on or going off)
    const bool shown = worldMarkerDraw();
    if (shown != markerShown_) {
        markerShown_ = shown;
        scannerLog(kLogMarkerChanged, object, shown ? 1 : 0);
    }
}

}  // namespace Rabbids
