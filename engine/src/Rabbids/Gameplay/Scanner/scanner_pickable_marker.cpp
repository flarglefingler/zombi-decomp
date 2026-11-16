// rabbids::ScannerPickable's marker in the player's view (0x101DF630), which the game manager
// (0x10289BA0) asks of every scannable at the player camera's frame end: what the scanner has
// detected or analysed stays marked on the TV as a small glyph at its place, in a colour by what
// it is, fading out toward the scanner's detection distance. docs/gameplay/scanner.md.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppAim/app_aim.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Raven/gpe_raven.h"
#include "Rabbids/Gameplay/Scanner/minimap_objective.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/puppet.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"

namespace rabbids {

namespace {

// The glyph's STR text (0x101DFB11..0x101DFB46): centred (jxcyc), font 8, the alpha as two hex digits,
// then the colour and the scale 0.3 of the glyph "F"
constexpr const char16_t* kBlue = u"/C003B2BD2/";
constexpr const char16_t* kGreen = u"/C0000FF00/";
constexpr const char16_t* kOrange = u"/C000088FF/";
constexpr const char16_t* kLight = u"/C00ACB523/";
constexpr const char16_t* kBlack = u"/C00000000/";

void markerDraw(const core::Vec3& at, int alpha, const char16_t* colour) {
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
        const core::Vec3 at = point(true, {});
        core::Vec3 screen{};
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

    core::Vec3 at = point(true, {});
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
    const core::Vec3 p = player->actor ? player->actor->object->posGet() : core::Vec3{};
    const f32 dx = (p.x - at.x) * (p.x - at.x);
    const f32 dist = std::sqrt(((p.y - at.y) * (p.y - at.y) + dx) + (p.z - at.z) * (p.z - at.z));
    const f32 range = scanner->distanceDetection();

    if (range <= dist) return false;
    core::Vec3 screen{};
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

}  // namespace rabbids
