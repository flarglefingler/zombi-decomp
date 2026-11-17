#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <string>

#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Managers/ai_manager.h"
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

// ScannerPickable (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   scanner_pickable.cpp                    (no class of its own)
//   scanner_pickable_mark.cpp          (no class of its own)
//   scanner_pickable_marker.cpp      (no class of its own)

namespace Rabbids {

namespace {

// The object 0x101E1350 leaves out of the game manager's list: the Safe House's generator
// (GPE_Generator.obj, its key)
constexpr u32 kGeneratorKey = 0x51114878;

std::vector<u32> keys(const reflx::View& v, const char* name) {
    std::vector<u32> out;
    for (size_t i = 0, n = v.arraySize(name); i < n; i++) out.push_back(v.keyElement(name, i).value_or(0));
    return out;
}

}  // namespace

ScannerPickable::ScannerPickable(const reflx::View& values) {
    // 0x101DED40 (the lists empty) with the reflected fields (0x101E1900)
    Tuning t(values, kClassName);
    m_type = t.i("m_type");
    m_messageLdType = t.i("m_messageLdType");
    m_Text_Oasis_ID = t.i("m_Text_Oasis_ID");
    m_Code = t.i("m_Code");
    m_CodeDoor = t.key("m_CodeDoor");
    m_Mask_1000[0] = t.b("m_Mask_1000");
    m_Mask_1000[1] = t.b("m_Mask_0100");
    m_Mask_1000[2] = t.b("m_Mask_0010");
    m_Mask_1000[3] = t.b("m_Mask_0001");
    m_CCTVCameraHub = t.key("m_CCTVCameraHub");
    m_FakeCCTVCameraHub = t.key("m_FakeCCTVCameraHub");
    m_CCTVHubRelatedCameras = keys(values, "m_CCTVHubRelatedCameras");

    m_CCTVHubRelatedMiniMaps = keys(values, "m_CCTVHubRelatedMiniMaps");
    m_Use_Specific_MiniMap_Floor = t.b("m_Use_Specific_MiniMap_Floor");
    m_Specific_MiniMap_Floor_ID = t.i("m_Specific_MiniMap_Floor_ID");
    m_verticalOffset = t.f("m_verticalOffset");
    m_horizontalOffset = t.f("m_horizontalOffset");
    m_YOffset = t.f("m_YOffset");
    m_TvMarkerLocalOffset = t.v("m_TvMarkerLocalOffset");
    m_overrideMinDistance = t.b("m_overrideMinDistance");
    m_minDistance = t.f("m_minDistance");
    m_excludedObjects = keys(values, "m_excludedObjects");
    m_ScanDuration = t.f("m_ScanDuration");
    m_persistant = t.b("m_persistant");
    m_LD_Marked_And_Analyzed = t.b("m_LD_Marked_And_Analyzed");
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
    destructibleAlt_ = restored_ = flagE6_ = flagE7_ = false;  // +0xE4 as a dword
}

void ScannerPickable::update(f32 dt) {
    // 0x101E1350
    // The first update, with the AI manager's game manager (+0x44): the object into the game
    // manager's list (0x10288A10), but the Safe House's generator (the object's vt+0x60 key)
    GameManager* gm = GameManager::instance();
    if (firstUpdate_ && gm) {
        firstUpdate_ = false;
        if (object->saveKeyGet() != kGeneratorKey) gm->scannableAdd(object);
    }

    // Nothing more until the DRC manager has its application 18, the scanner's (0x102AABF0(0x12))
    if (!hasScanner_) {
        DRCManager* drc = DRCManager::instance();
        if (drc && drc->applicationAt(DRCManager::kAim)) hasScanner_ = true;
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
                    if (*record <= 2) {
                        const i32 previous = state_;
                        state_ = *record == 0 ? kNone : (*record == 1 ? kDetected : kAnalysed);
                        restored_ = *record != 0;
                        if (state_ != previous) scannerLog(4, object, m_type, state_);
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
        flagE6_ = flagE7_ = true;  // (+0xE6 as the word 0x101)
        if (door_ && state_ == kAnalysed && (door_->initialState() == 1 || door_->initialState() == 2)) {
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
    if (state_ != state) scannerLog(4, object, m_type, state);
    state_ = state;
    if (!record || !(m_type == kCctvHub || m_type == kCctvHubAnalysed || APPAim::blockerType(m_type))) return;
    if (state != kNone && state != kDetected && state != kAnalysedOnce && state != kAnalysed) return;

    // 0x101E07C0: 0 none, 1 detected, 2 analysed (both transient and persistent).
    const u32 savedState = state == kDetected ? 1 : (analysed() ? 2 : 0);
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
    const Gear::Vec3& o = m_TvMarkerLocalOffset;
    const Gear::Vec3 x = object->xAxisGet(), y = object->sightGet(), p = object->posGet();
    if (local && 0.01f < std::sqrt(o.x * o.x + o.y * o.y + o.z * o.z)) {
        return {p.x + x.x * o.x + y.x * o.y, p.y + x.y * o.x + y.y * o.y, p.z + o.z + x.z * o.x + y.z * o.y};
    }

    // A door's point is mirrored to the side `from` (the player's position) is on
    f32 sign = 1.0f;
    if (door_ && (from.x != 0.0f || from.y != 0.0f || from.z != 0.0f)) {
        if (0.0f < (from.y - p.y) * y.y + (from.x - p.x) * y.x + (from.z - p.z) * y.z) sign = -1.0f;
    }

    const f32 f = m_YOffset * sign;
    return {p.x + x.x * m_horizontalOffset + f * y.x, p.y + x.y * m_horizontalOffset + y.y * f,
            p.z + m_verticalOffset + x.z * m_horizontalOffset + y.z * f};
}

// rabbids::ScannerPickable's mark on the minimap (the game manager's markers) and its floor
// (docs/gameplay/minimap.md 5).
void ScannerPickable::markAdd(i32 kind, OBJ* marked, OBJ* target, i32 floor, i32 targetFloor) {
    // 0x101DF010: with the AI manager's game manager; without an object its own (0x1000B810); that
    // object's marker of the target out (0x102893A0), then the new one (0x101DEE20, 0x102889A0), its grow
    // skipped (time 99) when its analysis was restored (+0xE6, then cleared)
    GameManager* gm = GameManager::instance();
    if (!gm) return;
    if (!marked) marked = object;
    gm->markerRemove(marked, target);
    GameManager::Marker m;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    m.object = ai.OBJ_ObjRefGet(marked);
    m.kind = kind;
    m.target = target ? ai.OBJ_ObjRefGet(target) : nullptr;
    m.floor = floor;
    m.targetFloor = targetFloor;
    if (flagE6_) {
        m.time = 99.0f;
        flagE6_ = false;
    }

    gm->markerAdd(m);
}

void ScannerPickable::mark(OBJ* marked, i32 contents, OBJ* target, i32 floor, i32 targetFloor) {
    // 0x101DF190: the icon's frame by its type
    if (!marked) marked = object;
    const i32 t = m_type;
    i32 kind = 0;
    if (t == kDoor) {
        // An analysed door (5) that's open or not shown: none
        if (door_ && state_ == kAnalysed && door_->openOrHidden()) return;
        kind = 0x17;
    } else {
        if (t == kDoorHack) return;
        if (APPAim::blockerType(t)) {  // 0x101DA430
            // 0x101DF190: an exploded C4 wall no longer has a blocker marker.
            if (t == 0xE)
                if (const C4_Wall* wall = instanceOf<C4_Wall>(object); wall && wall->exploded()) return;
            kind = 0xB;
        } else {
            switch (t) {
                case kZombie: {
                    // The target's puppet's actor (0x10140E70, +0xBC): a previous survivor's zombie (+0xE7A)
                    // 6, else 7 with nothing on it, 5 with its contents
                    const Puppet* puppet = instanceOf<Puppet>(marked);
                    const BunnyActor* actor = puppet ? dynamic_cast<const BunnyActor*>(puppet->entity()) : nullptr;
                    kind = actor && actor->playerZombie() ? 6 : (contents < 1 ? 7 : 5);

                    break;
                }
                case kLoot:
                    kind = 0xE;
                    break;
                case kCctvHub:
                    kind = 8;
                    break;
                case kCctvHubAnalysed:
                    kind = 0xA;
                    break;
                case 0x4B:
                case 0x4D:
                    kind = 0x12;

                    break;
                case 0x4C:
                    kind = 0x13;
                    break;
                case 0x4E:
                    kind = 0x18;
                    break;
                default:
                    kind = APPAim::containerType(t) ? 4                         // 0x101DA4B0
                           : APPAim::itemType(t)    ? 0xC                       // 0x101DA530
                           : t == kDestructible     ? 0x19
                                                    : 0xD;

                    break;
            }
        }
    }

    markAdd(kind, marked, target, floor, targetFloor);  // 0x101DF010
}

void ScannerPickable::retireUnmark() {
    // 0x101E0720
    retired_ = true;
    GameManager* gm = GameManager::instance();
    if (!gm) return;
    if (const BunnyActor* zombie = instanceOf<BunnyActor>(object))  // 0x10049490
        if (const BaseEnemy_Puppet* body = zombie->body()) gm->markerRemove(body->object, nullptr);  // vt+0xA4
}

void ScannerPickable::minimapFloorFind() {
    // 0x101DF420: with the players list past its first second, the floor of its door's object's position
    // (+0xD0), else of its point (0x101E0000(0, the zero vector)); found, its floor (+0x7C set, +0x80)
    PlayerManager* pm = PlayerManager::instance();
    if (!pm || pm->minimapTime() <= 1.0f) return;
    const Gear::Vec3 p = door_ ? door_->object->posGet() : point(false, Gear::Vec3{});
    u32 index = 0;
    if (pm->minimapFloorOf(p, &index) && index < pm->minimapFloors().size()) {
        m_Use_Specific_MiniMap_Floor = true;
        m_Specific_MiniMap_Floor_ID = pm->minimapFloors()[index].floor;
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

void markerDraw(const Gear::Vec3& at, int alpha, const char16_t* colour) {
    char head[32];
    std::snprintf(head, sizeof(head), "/jxcyc//F8//A%02X", alpha);
    std::u16string text;
    for (const char* c = head; *c; ++c) text.push_back(char16_t(*c));
    text += u"/";
    text += colour;
    text += u"/S0.3/F";
    g_AIFunctionTable->STR_DisplayViewport_W(text.c_str(), &at, 0, 0);
}

// 0x10098720: a zombie's marker stays while its loot callback (0x10093150) has entries (vt+0x58) or it
// is not dead; a dead one whose body is empty (the scripted dead stance without a hit, or the empty
// text shown) loses it, and so does its marker on the minimap (0x102893A0)
bool zombieMarkerValid(BunnyActor& z) {
    AI_InteractiveObjectCallback* loot = instanceOf<AI_InteractiveObjectCallback>(z.object);
    if (loot && loot->entryCount() != 0) return true;
    if (z.healthOf(false) <= 0.0f && (!z.deadStance() || z.hitReceived() || (loot && loot->emptyShown()))) {
        if (GameManager* gm = GameManager::instance())
            if (BaseEnemy_Puppet* body = z.body()) gm->markerRemove(body->object, nullptr);
        return false;
    }

    return true;
}

}  // namespace

bool ScannerPickable::worldMarkerDraw() {
    // 0x101DF630. The DRC manager's application 18 (+0xC4, kept once found)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    DRCManager* drc = DRCManager::instance();
    APPAim* scanner = drc ? dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr;

    if (scanner) hasScanner_ = true;
    if (!hasScanner_ || !scanner) return false;

    // The minimap's objective (type 0x56): only the "get back the lost items" one (0xB), with items to
    // get back (0x101BCE00), in the objective's green, at full alpha
    if (m_type == kMiniMapObjective) {
        Universe* u = Universe::instance();
        if (!u || !u->saves().hasLostItems()) return false;
        MiniMap_Objective* objective = instanceOf<MiniMap_Objective>(object);  // 0x1001AFB0
        if (!objective || objective->objectiveEnumId() != 0xB) return false;
        const Gear::Vec3 at = point(true, {});
        Gear::Vec3 screen{};
        ai.CAM_View3Dto2D(0, &at, &screen);
        if (screen.z <= 0.0f) return false;
        markerDraw(screen, 0xFF, kGreen);

        return true;
    }

    // Detected or analysed, and still a candidate
    if (state_ != kDetected && state_ != kAnalysed) return false;
    if (retired_) return false;

    // The game player 0 (0x102DBCF0(0)); without it nothing shows
    PlayerManager* pm = PlayerManager::instance();
    const Player* player = pm ? pm->slot(0) : nullptr;

    Gear::Vec3 at = point(true, {});
    const char16_t* colour = nullptr;
    if (!destructible_ && !destructibleAlt_) {
        if (m_type == kZombie) {
            // The zombie's body (its BunnyActor, 0x10049490; vt+0xA4) rendering, its marker still valid
            // (a lost one retires the pickable): over its head by 0.3 m, blue
            BunnyActor* z = instanceOf<BunnyActor>(object);
            BaseEnemy_Puppet* body = z ? z->body() : nullptr;
            if (!body) return false;
            if (!ai.OBJ_IsRender(body->object)) return false;
            if (!zombieMarkerValid(*z)) {
                retired_ = true;
                return false;
            }

            at = body->headPosition();
            at.z = at.z + 0.3f;
            colour = kBlue;
        } else {
            // It renders, or has its custom bit 2 (0x6CDA30 & 2)
            if (!ai.OBJ_IsRender(object) && !(ai.OBJ_CustomBitsGet(object) & 2)) return false;
            at = point(true, {});
            if (APPAim::blockerType(m_type)) {  // 0x101DA430
                colour = kOrange;
            } else {
                switch (m_type) {
                    case 0xC:
                    case 0xD:
                    case 0xB:
                    case 0x4B:
                    case 0x4D:
                    case 0x4E:
                        return false;  // no glyph: the hubs, the loot containers, the messages
                    case 0x4C:
                    case 0x21:
                        colour = kGreen;
                        break;
                    case 0x50:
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
        colour = m_type == 0x50 ? kBlue : kLight;

        if (destructible_)
            if (GPE_Raven* raven = instanceOf<GPE_Raven>(object)) at = raven->scanPoint();
        at.z = at.z + 0.2f;
    }

    if (!player) return false;

    // The distance from the player's position (0x1019A150: its actor's object) within the scanner's
    // range; the alpha 1 at 5 m inside it, 0 at the edge
    const Gear::Vec3 p = player->actor ? player->actor->object->posGet() : Gear::Vec3{};
    const f32 dx = (p.x - at.x) * (p.x - at.x);
    const f32 dist = std::sqrt(((p.y - at.y) * (p.y - at.y) + dx) + (p.z - at.z) * (p.z - at.z));
    const f32 range = scanner->distanceDetection();

    if (range <= dist) return false;
    Gear::Vec3 screen{};
    ai.CAM_View3Dto2D(0, &at, &screen);
    if (screen.z <= 0.0f) return false;
    const f32 a = (range - dist) * 0.2f;
    f32 clamped = a;
    if (a < 0.0f) clamped = 0.0f;
    if (1.0f - a < 0.0f) clamped = 1.0f;
    markerDraw(screen, int(std::lrint(clamped * 255.0f)), colour);

    return true;
}

void ScannerPickable::worldMarker() {
    // (the tools' row: the marker coming on or going off)
    const bool shown = worldMarkerDraw();
    if (shown != markerShown_) {
        markerShown_ = shown;
        scannerLog(12, object, shown ? 1 : 0);
    }
}

}  // namespace Rabbids
