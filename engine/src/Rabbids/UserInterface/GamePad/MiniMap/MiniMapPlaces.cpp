#include <cmath>
#include <string>

#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"

// The places rabbids::MiniMap marks on its map besides the icons and the sonar (MiniMapIcons.cpp): the doors as bars
// (doorsUpdate, 0x101E91D0), the exits, the area texts that name a way out (exitsUpdate, 0x101E86E0), the dangers'
// circles (dangersUpdate, 0x101E8BB0) and the online loot's trust question, which nothing in the DLL asks, so it stays
// closed (trustUpdate 0x101ECB50, trustDraw 0x101E98E0, trustReset 0x101EBE60, trustZonesFree 0x101E8560).
// Was: minimap_trust.cpp, minimap_doors.cpp, minimap_exits.cpp, minimap_dangers.cpp.
// Specified by docs/gameplay/minimap.md 4.5 (the dangers), 4.6 (the doors), 4.7 (the exits) and 4.8 (the trust).

namespace Rabbids {

namespace {

// The minimap's state word (+0x444, listed in MiniMap.h): the trust question's bits
constexpr u32 kStateTrustWanted = 0x100000;  // the online loot asked for the question
constexpr u32 kStateTrustAsked = 0x200000;   // the question is asked (nothing in the DLL sets it)
constexpr u32 kStateTrustDrawn = 0x400000;   // its "+" and "-" are drawn
constexpr u32 kStateTrustOpen = 0x600000;    // the two above: cleared when it closes
constexpr f32 kTrustTimeLeft = 5.0f;         // +0x34C: the question's seconds (its value when closed)

// The exits (0x101E86E0): four pairs of a sortie icon and its text, from the players list's area texts
constexpr u32 kMaxExits = 4;
constexpr i32 kAreaTextKind = 0xD;         // shownOnFloor's kind of an area text
constexpr i32 kMenuBankAreaTexts = 9;      // the menu bank's text file of the area texts' names
constexpr size_t kExitHtmlCapacity = 0x7F;  // the exit's text, with its markup, 0x80 characters at most with the end
constexpr i32 kAreaTextAlignLeft = 0;       // m_TextAlign: 0 left, 1 right, else centre
constexpr i32 kAreaTextAlignRight = 1;

// The tools' log event of an exit shown (minimapLog's first argument, printed by ZOMBI --headless --minimap)
constexpr i32 kLogExitShown = 12;

// The doors' icon frames (the MINI_MAP_ITEM clip, docs/gameplay/minimap.md 4.4): 1 closed, 2 open, 3 closed and
// attacked this frame (the door's flags' damage-changed bit, 0x40, gives the 2 added to 1)
constexpr i32 kDoorFrameClosed = 1;
constexpr i32 kDoorFrameOpen = 2;
constexpr u32 kDoorDamageChangedShift = 6;
constexpr f32 kDoorMiddleOffset = 0.8f;  // DAT_1031AFE0: along its X axis

// The angles (0x10325AFC, 0x1031B040): a quarter turn and a whole one
constexpr f32 kHalfPi = 1.5707964f;
constexpr f32 kTwoPi = 6.2831855f;

// The AI modifier type (OBJ_MDFGet) of the gamecode's own models
constexpr i32 kAiModifierType = 0x45;

// The map's rectangle a danger's circle edge must fall in (view 1's ratios), and the shortest direction normalised
constexpr f32 kMapEdgeMinX = 0.13f;
constexpr f32 kMapEdgeMaxX = 0.87f;
constexpr f32 kMapEdgeMinY = 0.02f;
constexpr f32 kMapEdgeMaxY = 0.98f;
constexpr f32 kMinDirectionLength = 0.01f;

// 0x10300540: the angle from `from` to `to` (acos of their normalised dot, 0 for a null one, clamped to
// [−1, 1]), negative when (from × to) · axis is below 0
f32 signedAngleOfSight(const Gear::Vec3& from, const Gear::Vec3& to, const Gear::Vec3& axis) {
    const f32 lengths =
        (to.x * to.x + to.y * to.y + to.z * to.z) * (from.x * from.x + from.y * from.y + from.z * from.z);
    f32 cosine = 0.0f;

    if (-lengths < 0.0f) cosine = (from.x * to.x + from.y * to.y + from.z * to.z) / std::sqrt(lengths);

    f32 clamped = -1.0f;
    if (0.0f <= cosine - -1.0f) clamped = cosine;
    if (1.0f - cosine < 0.0f) clamped = 1.0f;

    const f32 angle = std::acos(clamped);
    const Gear::Vec3 cross{from.y * to.z - from.z * to.y, from.z * to.x - from.x * to.z, from.x * to.y - from.y * to.x};

    return axis.x * cross.x + axis.y * cross.y + axis.z * cross.z < 0.0f ? -angle : angle;
}

}  // namespace

// rabbids::MiniMap's trust question: an online loot's "Trusted" / "Not trusted" on the GamePad's touch
// (docs/gameplay/minimap.md 4.8). Nothing in the DLL asks it (+0x444's 0x200000 is never set): it stays
// closed.
void MiniMap::trustZonesFree() {
    // 0x101E8560 (the controller's 0x10196BE0)
    PlayerManager* playerManager = PlayerManager::instance();
    for (u32& zone : trustZones_) {
        if (zone == PlayerManager::kZones) continue;

        if (playerManager) playerManager->zoneRemove(zone);

        zone = PlayerManager::kZones;
    }
}

void MiniMap::trustReset() {
    // 0x101EBE60
    state_ &= ~kStateTrustOpen;
    trustTarget_ = nullptr;
    trustTimer_ = kTrustTimeLeft;
    if (controller_) trustZonesFree();  // 0x101E8560
}

void MiniMap::trustUpdate(f32 dt) {
    // 0x101ECB50: asked (0x100000, 0x200000, +0x350) with time left (+0x34C): the time counted; the loot's
    // trust asked (0x101D8290) has its zones (0x101E8470) and answers (0x101E8130): unanswered, the
    // question drawn (0x400000); else its zones freed and not drawn. Not asked: closed (0x101EBE60).
    // [I] The online loot (0x101D8290, 0x101E8130's 0x1017FBB0 / 0x1017F5F0) isn't mirrored: never asked
    if ((state_ & kStateTrustWanted) && (state_ & kStateTrustAsked) && trustTarget_ && 0.0f <= trustTimer_) {
        trustTimer_ = trustTimer_ - dt;
        trustZonesFree();
        state_ &= ~kStateTrustDrawn;

        return;
    }

    trustReset();
}

void MiniMap::trustDraw() {
    // 0x101E98E0: asked with a target: the loot's question (0x1017F2C0) and, drawn, "+" and "−" at the
    // rectangles (+0x30C, +0x318) in the controller's view (STR). [I] Never asked (0x101ECB50)
    if (!(state_ & kStateTrustAsked) || !trustTarget_) return;
}

// rabbids::MiniMap's doors: the players list's doors as bars, red while they're being bashed
// (docs/gameplay/minimap.md 4.6).
void MiniMap::doorsUpdate(f32 dt) {
    // 0x101E91D0 (Ghidra drops its loop as unreachable, the copy's count looking constant; read from
    // its code): with the players list, a copy of its doors (+0x1114, 0x101D1E10); each door takes the
    // next marker icon (0x101EC270, before the markers') and counts (+0x374)
    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return;

    const std::vector<Door*> doors = playerManager->doors();
    const GameManager* gameManager = GameManager::instance();
    const Gear::Vec3 axisX{1.0f, 0.0f, 0.0f};
    const Gear::Vec3 axisZ{0.0f, 0.0f, 1.0f};

    for (Door* door : doors) {
        if (!door) continue;

        HudElement* icon = markerIcon();
        field374_++;
        if (!icon) continue;

        // Shown with its floor's plan visible (0x10155D00), on the minimap's floor (0x101EBAA0, kind 0)
        // and the HUD's gauges shown (the AI manager's game manager, 0x10288C10)
        if (door->minimapFloorShown() && shownOnFloor(door->object, 0) && gameManager &&
            gameManager->hudGaugesShown()) {
            // Its frame of MINI_MAP_ITEM: closed 1 (mc_door_closed), 3 while its damage changed this
            // frame (D+0x690's 0x40: mc_door_attack, its red blink), 2 open, opening or not displayed
            // (mc_door_open, hidden below)
            const u32 doorFlags = door->flags();
            i32 frame = kDoorFrameOpen;
            if (!(doorFlags & Door::kFlagOpen) && door->displayVisual() && !(doorFlags & Door::kFlagOpening)) {
                frame = i32(((doorFlags >> kDoorDamageChangedShift) & 1) * 2 | kDoorFrameClosed);
            }

            // At its place plus 0.8 (DAT_1031AFE0) along its X axis (vt+0x24), unscaled (0x101EC3A0)
            const Gear::Vec3 doorXAxis = door->object->xAxisGet();
            markerIconPlace(
                icon, frame, door->object,
                {doorXAxis.x * kDoorMiddleOffset, doorXAxis.y * kDoorMiddleOffset, doorXAxis.z * kDoorMiddleOffset},
                1.0f);

            // Turned by its initial sight (D+0x5AC) from X and X from the camera's banking (+0x37C),
            // about Z, + π/2 (DAT_10325AFC), brought above 0 by 2π (DAT_1031B040)
            f32 angle = signedAngleOfSight(door->initSight(), axisX, axisZ) +
                        signedAngleOfSight(axisX, cameraBanking_, axisZ) + kHalfPi;
            if (angle < 0.0f) angle += kTwoPi;

            icon->rotationSet(angle);  // vt+0xC
            if (frame == kDoorFrameOpen) icon->visibleSet(false);  // 0x10098A80(0)
        } else {
            icon->visibleSet(false);
        }

        icon->update(dt);  // vt+0x10
    }
}

// rabbids::MiniMap's exits: the players list's area texts as the minimap's exits (docs/gameplay/minimap.md 4.7).
void MiniMap::exitsUpdate() {
    // 0x101E86E0: a copy of the players list's area texts (+0x1144, 0x101E7DF0); the first four shown,
    // with the game manager's HUD gauges (0x10288C10), on the player's floor (kind 0xD), become the exits
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    PlayerManager* playerManager = PlayerManager::instance();
    u32 exitsShown = 0;

    if (playerManager) {
        const auto areaTexts = playerManager->minimapAreaTexts();
        for (size_t i = 0; i < areaTexts.size() && exitsShown != kMaxExits; i++) {
            OBJ* areaObject = areaTexts[i].object ? aiTable.SCR_ObjRefResolve(areaTexts[i].object) : nullptr;
            const MiniMap_AreaText* areaText = areaTexts[i].instance;
            if (!areaObject || !areaText) continue;

            // Its text: m_AreaTextNameToOasis's first entry of its m_AreaText, the menu bank's (the players
            // list's +0x1000) file 9 entry; "??? oasis(-1)" without one or with −1
            std::string name = "??? oasis(-1)";
            for (const AreaTextOasis& entry : m_AreaTextNameToOasis) {
                if (entry.name == areaText->areaText()) {
                    if (entry.oasis != -1) {
                        StringStruct oasisText;  // (0x1004EF70 with DAT_103817C4, 0x10010D10)
                        oasisText.owner = playerManager->localizationMenuBank();
                        oasisText.txtRank = kMenuBankAreaTexts;
                        oasisText.txdRank = entry.oasis;
                        oasisText.subRank = 0;
                        name = oasisText.text();
                    }

                    break;
                }
            }

            const GameManager* gameManager = GameManager::instance();
            if (!areaText->shown() || !gameManager || !gameManager->hudGaugesShown() ||
                !shownOnFloor(areaObject, kAreaTextKind)) {
                continue;
            }

            // The pair (0x101EB6D0): dps_minimap_sortieN at its place in view 1, its text in its alignment
            // (m_TextAlign: 0 left, 1 right, else center; "<p align=\"%s\">%ls</p>", 0x80 characters at most)
            // turned by the camera's banking against X plus X against its object's sight (0x10300540)
            HudElement* sortie = exits_[size_t(exitsShown) * 2].get();
            HudElement* label = exits_[size_t(exitsShown) * 2 + 1].get();
            label->visibleSet(true);
            sortie->visibleSet(true);

            // (The nested ternary stays: an if chain compiles to other instructions)
            const char* align = areaText->textAlign() == kAreaTextAlignLeft    ? "left"
                                : areaText->textAlign() == kAreaTextAlignRight ? "right"
                                                                               : "center";
            std::string html = std::string("<p align=\"") + align + "\">" + name + "</p>";

            if (html.size() > kExitHtmlCapacity) html.resize(kExitHtmlCapacity);

            label->textSet(html);  // 0x10125720

            const Gear::Vec3 position = areaObject->posGet();
            Gear::Vec3 screen{};
            aiTable.CAM_View3Dto2D(1, &position, &screen);
            sortie->positionSetRatio(screen.x, screen.y, 1, true);

            const Gear::Vec3 axisX{1.0f, 0.0f, 0.0f};
            const Gear::Vec3 axisZ{0.0f, 0.0f, 1.0f};

            // the camera's banking (vt+0x34)
            const f32 bankingAngle = signedAngleOfSight(axisX, object->bankingGet(), axisZ);

            // its object's sight (vt+0x2C)
            const f32 sightAngle = signedAngleOfSight(areaObject->sightGet(), axisX, axisZ);
            f32 angle = sightAngle + bankingAngle;

            if (angle < 0.0f) angle = angle + kTwoPi;

            label->rotationSet(angle);  // vt+0xC
            minimapLog(kLogExitShown, areaObject, i32(exitsShown));  // (tools)
            exitsShown++;
        }
    }

    exitCount_ = exitsShown;

    // The pairs past them hidden
    for (u32 pair = exitsShown; pair < kMaxExits; pair++) {
        exits_[size_t(pair) * 2]->visibleSet(false);
        exits_[size_t(pair) * 2 + 1]->visibleSet(false);
    }
}

// rabbids::MiniMap's dangers: the players list's MiniMap_Dangers as circles (docs/gameplay/minimap.md 4.5).
void MiniMap::dangersUpdate(f32 dt) {
    // 0x101E8BB0 (Ghidra drops its loops; read from its code): a copy of the players list's dangers
    // (+0x1134, 0x101E7DF0); with the HUD's GamePad part
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager || !hudDrc()) return;

    const auto dangers = playerManager->minimapDangers();
    const u32 count = u32(dangers.size());

    // The icons to the count: past it removed from the last (0x1012AE10 with the count, #181), short of
    // it made (0x10129DD0: shown, opaque, scale 1)
    while (count < dangerIcons_.size()) {
        HudDrc::dangerRemove(u32(dangerIcons_.size()));
        dangerIcons_.pop_back();
    }

    while (dangerIcons_.size() < count) {
        auto newIcon = HudDrc::dangerAdd(u32(dangerIcons_.size()));
        newIcon->elementCreate();  // vt+0x14
        newIcon->visibleSet(true);
        newIcon->alphaSetIfChanged(1.0f);
        newIcon->scaleSet(1.0f, 1.0f);
        dangerIcons_.push_back(std::move(newIcon));
    }

    for (u32 i = 0; i < count; i++) {
        HudElement* icon = dangerIcons_[i].get();
        OBJ* dangerObject = dangers[i].object ? aiTable.SCR_ObjRefResolve(dangers[i].object) : nullptr;
        const GameManager* gameManager = GameManager::instance();

        if (!dangerObject || !shownOnFloor(dangerObject, 0) || !gameManager || !gameManager->hudGaugesShown()) {
            icon->visibleSet(false);
            icon->update(dt);
            continue;
        }

        const Gear::Vec3 position = dangerObject->posGet();
        f32 scale = 1.0f;

        // Shown while its object's first AI modifier applies (OBJ_MDFGet, MDF_IsApply) and its circle's
        // edge toward the player is within the map (0.13..0.87, 0.02..0.98): its icon's state (+0x3C) as
        // the frame, at its centre, of m_UI_DangerCircleScale × its radius
        MDF* aiModifier = aiTable.OBJ_MDFGet(dangerObject, kAiModifierType, 0);
        bool shown = aiModifier && aiTable.MDF_IsApply(aiModifier) != 0;
        const MiniMap_Danger* danger = dangers[i].instance;

        if (!danger) {
            shown = false;
        } else {
            const f32 radius = danger->radius();  // +0x34
            const Gear::Vec3 player = playerPos();
            f32 towardX = player.x - position.x;
            f32 towardY = player.y - position.y;
            f32 towardZ = 0.0f;
            const f32 distanceToPlayer = std::sqrt(towardY * towardY + towardX * towardX);

            if (kMinDirectionLength < distanceToPlayer) {
                const f32 inverseLength = 1.0f / distanceToPlayer;
                towardX = towardX * inverseLength * radius;
                towardY = towardY * inverseLength * radius;
                towardZ = radius * (inverseLength * 0.0f);
            }

            Gear::Vec3 edge{towardX + position.x, towardY + position.y, position.z + towardZ};

            // (MTH_VecDotProduct of the offset with itself, below 0: the edge at the centre; never)
            if ((towardX * towardX + towardY * towardY) + towardZ * towardZ < 0.0f) edge = position;

            Gear::Vec3 screen{};
            aiTable.CAM_View3Dto2D(1, &edge, &screen);
            if (kMapEdgeMinX <= screen.x && screen.x <= kMapEdgeMaxX && kMapEdgeMinY <= screen.y &&
                screen.y <= kMapEdgeMaxY) {
                const i32 frame = danger->iconState();
                if (icon->frame() != frame || (icon->flags() & HudElement::kFlagFramePlays)) {
                    icon->frameSet(frame);
                    icon->flagsSet((icon->flags() & ~HudElement::kFlagFramePlays) | HudElement::kFlagFrameToSend);
                }

                scale = m_UI_DangerCircleScale * radius;
                aiTable.CAM_View3Dto2D(1, &position, &screen);
                icon->positionSetRatio(screen.x, screen.y, 1, true);
            } else {
                shown = false;
            }
        }

        icon->visibleSet(shown);
        icon->alphaSetIfChanged(1.0f);
        icon->scaleSet(scale, scale);
        icon->update(dt);
    }
}

}  // namespace Rabbids
