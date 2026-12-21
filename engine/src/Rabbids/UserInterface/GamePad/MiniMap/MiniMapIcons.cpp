#include <algorithm>
#include <cmath>
#include <string>
#include <cstdio>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"
#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickableKinds.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"

// What rabbids::MiniMap puts on its map each frame, besides the camera and the floors (MiniMap.cpp):
//   - the icons: which objects show on the player's floor (shownOnFloor, 0x101EBAA0), the ellipse that keeps a point
//     on the map (ellipseClamp, 0x101EB450), the player (playerUpdate, 0x101EAF60) and the objectives
//     (objectivesUpdate, 0x101E9F10);
//   - the markers: the game manager's marked objects as icons (markerIcon 0x101EC270, markerIconPlace 0x101EC3A0,
//     markersUpdate 0x101E9450);
//   - the sonar: its cycle, the dots it finds, its wave on the HUD and its sounds (sonarStart 0x101EC160, sonarEnd
//     0x101EC200, sonarUpdate 0x101ECBE0, sonarSound 0x101ED8F0, dotLifetime 0x101EB730).
// The doors, dangers, exits and the trust question are in MiniMapPlaces.cpp.
// Was: minimap_icons.cpp, minimap_markers.cpp, minimap_sonar.cpp.
// Specified by docs/gameplay/minimap.md 4.2 (the sonar), 4.3 (the icons) and 4.4 (the markers).

namespace Rabbids {

namespace {

// The minimap's state word (+0x444, listed in MiniMap.h): the bits read here
constexpr u32 kStateClose = 1;                 // the camera at the close distance (else the far one)
constexpr u32 kStateZooming = 2;               // zooming between the far and the close distance
constexpr u32 kStateDotsChanged = 0x30;        // the dots shown fell (0x10) or rose (0x20) against the last count
constexpr u32 kStateSonarRunning = 0x800;      // a sonar is running
constexpr u32 kStateIconsDrawn = 0x40000;      // the icons drawn (the minimap current or the inventory shown)
constexpr u32 kStateMinimapCurrent = 0x80000;  // the minimap is the current application
constexpr u32 kStateDotsDrawnMask = 0xC0000;   // either of the two above

// The halves of the dots' fell / rose bits (kStateDotsChanged = (kDotsRose | kDotsFell) << kDotsShift)
constexpr u32 kDotsFell = 1;
constexpr u32 kDotsRose = 2;
constexpr u32 kDotsShift = 4;

// m_IconDisplayMode: how an object is tested against the map's floor (0x101EBAA0)
constexpr i32 kDisplayByFloorIndex = 1;  // its floor's index against the player's
constexpr i32 kDisplayEverything = 3;    // every object, whatever its floor
constexpr u32 kNoFloorIndex = 0x29A;     // 666: the player's floor index when it has none

// The AI modifier type (OBJ_MDFGet, MDF_GetType) of the gamecode's own models, and of a sound kit
constexpr i32 kAiModifierType = 0x45;
constexpr i32 kSoundKitModifierType = 0x16;

// The kinds an object is tested as in the height mode (shownOnFloor's `kind`: the icon's frame)
constexpr i32 kZombieKindFirst = 5;  // 5..7 the zombies'
constexpr i32 kZombieKindLast = 7;
constexpr i32 kFakeZombieKind = 0x19;

// The sonar dot icon's frames (the MINI_MAP_ITEM clip, docs/gameplay/minimap.md 4.4)
constexpr i32 kDotFramePreviousSurvivor = 6;  // a zombie that was a player
constexpr i32 kDotFrameZombie = 7;
constexpr i32 kDotFrameOther = 0x19;

// The markers' kinds (GameManager::Marker::kind: the icon's frame) and the frames a CCTV camera's icon takes
constexpr i32 kMarkerKindUnknown = 0;       // drawn as the text with three question marks, not as an icon
constexpr i32 kMarkerKindCctvCamera = 9;    // a CCTV camera pointing at its hub
constexpr i32 kItemFrameFloorBelow = 0x15;  // 21: the camera's hub is on a lower floor
constexpr i32 kItemFrameFloorAbove = 0x16;  // 22: the camera's hub is on a higher floor

// The objectives' icon frames (the movie's MC_MAP_OBJECTIVES clip, docs/gameplay/minimap.md 4.3)
constexpr i32 kObjectiveFramePrimary = 1;     // the icon (MISSION_PRIMARY)
constexpr i32 kObjectiveFrameCircle = 2;      // the circle (a disc with a rim)
constexpr i32 kObjectiveFrameRing = 4;        // the big icon (m_icon 2): a white ring
constexpr i32 kObjectiveFrameOtherFloor = 8;  // greyed: on another floor
constexpr i32 kArrowFramePrimary = 5;         // the arrows' frames, in the same order
constexpr i32 kArrowFrameRing = 6;
constexpr i32 kArrowFrameOtherFloor = 9;

// MiniMap_Objective::icon() (m_icon)
constexpr i32 kObjectiveIconCircle = 1;
constexpr i32 kObjectiveIconBig = 2;

// The map's rectangle a circle's edge must fall in (view 1's ratios), else the circle gives way to an icon
constexpr f32 kMapEdgeMinX = 0.13f;
constexpr f32 kMapEdgeMaxX = 0.87f;
constexpr f32 kMapEdgeMinY = 0.02f;
constexpr f32 kMapEdgeMaxY = 0.98f;

// The map's ellipse (0x101EB450): the point's offset from the centre, 2.5 times the root of 1.5 dy² + 2 dx², is 1
// on it
constexpr f32 kEllipseWeightY = 1.5f;
constexpr f32 kEllipseWeightX = 2.0f;
constexpr f32 kEllipseScale = 2.5f;

// Where the player's and the arrows' icons are kept inside the screen (0.05..0.95, 0.2..0.95)
constexpr f32 kInnerMinX = 0.05f;
constexpr f32 kInnerMaxX = 0.95f;
constexpr f32 kInnerMinY = 0.2f;
constexpr f32 kInnerMaxY = 0.95f;

// The angles (0x10325AFC, 0x1031B040): a quarter turn and a whole one
constexpr f32 kPi = 3.1415927f;
constexpr f32 kHalfPi = 1.5707964f;
constexpr f32 kTwoPi = 6.2831855f;

// A direction shorter than this isn't normalised (a circle's edge toward the player)
constexpr f32 kMinDirectionLength = 0.01f;

// The GamePad's touch picks the object nearest to it within this distance of the map (999 is the nothing yet)
constexpr f32 kNoTouchDistance = 999.0f;
constexpr f32 kTouchPickDistance = 0.025f;

// The sonar's dots on the map: the rectangle they count in (a hundredth inside the screen), the alpha's scale, the
// text buffer and the closest dot's distance before one is found
constexpr f32 kDotMapMin = 0.01f;
constexpr f32 kDotMapMax = 0.99f;
constexpr f32 kAlphaByteScale = 256.0f;
constexpr size_t kDotLabelCapacity = 64;
constexpr f32 kFarthestDistanceSquared = 1e8f;

// The sonar's cycle counter wraps to 0 past 100 (0x101EC160); the reload gauge's frame is a percentage
constexpr u32 kSonarCycleLast = 100;
constexpr f32 kPercent = 100.0f;

// The sonar's sound kit items (OBJ_MDFGet(object, 0x16), 0x101EC160, 0x101EC200 and 0x101ECBE0)
constexpr i32 kSonarItemStart = 5;
constexpr i32 kSonarItemEnd = 6;
constexpr i32 kSonarItemStartManual = 0xF;
constexpr i32 kSonarItemReloaded = 0x10;

// [I] The flags word every minimap sound item is played with (0xFFFFFFFF)
constexpr i64 kPlayItemFlags = i64(0xFFFFFFFFu);

// The sonar's HUD wave: the radius's margin and the scale's two factors (their product is 0.09: two multiplies)
constexpr f32 kSonarWaveRadiusMargin = 0.5f;
constexpr f32 kSonarWaveScaleFactor = 0.9f;
constexpr f32 kSonarWaveScaleTenth = 0.1f;

// The sonar's key (the controller's action 0x12, set 0) and its button's frames
constexpr u32 kActionSonar = 0x12;
constexpr i32 kSonarButtonFramePressed = 0x1B;  // playing while the sonar starts

// A new dot's sound (sonarSound, 0x101ED8F0): sixteen a cycle, ten seconds apart, by how close the closest dot is
constexpr u32 kSonarSoundsPerCycle = 0x10;
constexpr f32 kSonarSoundSpacing = 10.0f;
constexpr i32 kSoundFirstFar = 1;      // the first of the cycle, the closest past m_sonarSoundZombieAggressiveRadius
constexpr i32 kSoundAfterSilence = 2;  // the first of the cycle, the spacing's timer run out
constexpr i32 kSoundFirstNear = 3;     // the first of the cycle, the closest within the radius
constexpr i32 kSoundNearAgain = 7;     // a later one, within the radius
constexpr i32 kSoundFarAgain = 8;      // a later one, past it

// The tools' log events (minimapLog's first argument, printed by ZOMBI --headless --minimap)
constexpr i32 kLogSonarCycle = 7;
constexpr i32 kLogSonarDot = 8;
constexpr i32 kLogSonarSound = 9;
constexpr i32 kLogObjectiveLostHidden = 14;

OBJ* resolve(OBJRef* reference) { return reference ? g_AIFunctionTable->SCR_ObjRefResolve(reference) : nullptr; }

// The arrow's angle of a point off the map's ellipse: the signed angle from X to its offset about Z
// (0x10300540) + π/2, kept positive
f32 arrowAngle(f32 dx, f32 dy) {
    f32 angle = signedAngle({1.0f, 0.0f, 0.0f}, {dx, dy, 0.0f}, {0.0f, 0.0f, 1.0f}) + kHalfPi;

    if (angle < 0.0f) angle = angle + kTwoPi;

    return angle;
}

// The DLL's inline 0x10098A80
void shownSet(HudElement* element, bool shown) { element->visibleSet(shown); }

// The alpha 1 when it differs (the inline 0x100E2420)
void opaque(HudElement* element) { element->alphaSetIfChanged(1.0f); }

// The frame to send when it differs or plays (the DLL's inline: flag 4 cleared, 8 set)
void frameShow(HudElement* element, i32 frame) {
    if (element->frame() != frame || (element->flags() & HudElement::kFlagFramePlays)) {
        element->frameSet(frame);
        element->flagsSet((element->flags() & ~HudElement::kFlagFramePlays) | HudElement::kFlagFrameToSend);
    }
}

// An object's place: its sonar entry's with one (0x10006150, 0x101EB360), else its own
Gear::Vec3 placeOf(OBJ* markedObject) {
    if (const PlayerManager* playerManager = PlayerManager::instance()) {
        for (const SonarActor* actor : playerManager->sonarActors()) {
            if (actor && resolve(actor->object) == markedObject) return actor->position;
        }
    }

    return markedObject->posGet();
}

std::u16string wide(const std::string& narrow) { return std::u16string(narrow.begin(), narrow.end()); }

}  // namespace

// rabbids::MiniMap's icons: what's shown on the player's floor, the objectives and the player
// (docs/gameplay/minimap.md 4.3).
bool MiniMap::shownOnFloor(OBJ* object, i32 kind) const {
    // 0x101EBAA0
    if (m_IconDisplayMode == kDisplayEverything) return true;

    PlayerManager* playerManager = PlayerManager::instance();  // (DAT_103952F4)
    Gear::Vec3 position = object->posGet();                    // vt+0x18

    // Its sonar entry's place with one (0x10006150, 0x101EB360)
    if (playerManager) {
        for (const SonarActor* actor : playerManager->sonarActors()) {
            if (actor && resolve(actor->object) == object) {
                position = actor->position;
                break;
            }
        }
    }

    // Its AI instances (OBJ_MdfCountGet, OBJ_MdfByRankGet, the type 0x45's): the first
    // rabbids::MiniMap_Objective (0x299AA557), the first other rabbids::ScannerPickable (0x6BCC1851), the
    // first rabbids::MiniMap_AreaText (0x3E429644)
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    MiniMap_Objective* objective = nullptr;
    ScannerPickable* pickable = nullptr;
    const MiniMap_AreaText* areaText = nullptr;
    const i64 modifierCount = aiTable.OBJ_MdfCountGet(object);

    for (i64 rank = 0; rank < modifierCount; rank++) {
        MDF* modifier = aiTable.OBJ_MdfByRankGet(object, rank);
        if (!modifier || aiTable.MDF_GetType(modifier) != kAiModifierType) continue;

        ai::Model* model = g_ai_EngineInterface->modelGet(modifier);
        if (!objective) {
            if (auto* foundObjective = dynamic_cast<MiniMap_Objective*>(model)) {
                objective = foundObjective;
                continue;
            }
        }

        if (!pickable) {
            if (auto* foundPickable = dynamic_cast<ScannerPickable*>(model)) {
                pickable = foundPickable;
                continue;
            }
        }

        if (!areaText) areaText = dynamic_cast<const MiniMap_AreaText*>(model);
    }

    if (modifierCount != 0) {
        if (objective) {
            // An objective's floor, else the floor its object stands in (0x102DAE30) with one
            if (objective->useObjectiveFloor()) return objective->objectiveFloor() == floorId_;

            if (playerManager) {
                u32 floorIndex = 0;
                playerManager->minimapFloorOf(objective->object->posGet(), &floorIndex);
                if (floorIndex < playerManager->minimapFloors().size()) {
                    return playerManager->minimapFloors()[floorIndex].floor == floorId_;
                }
            }
        }

        if (pickable) {
            // A pickable's floor, found once (0x101DF420) but for a zombie's or a destructible's
            if (pickable->type() != ScannerPickable::kZombie && pickable->type() != ScannerPickable::kDestructible) {
                if (pickable->useSpecificFloor()) return pickable->specificFloor() == floorId_;

                pickable->minimapFloorFind();
            }

            if (pickable->useSpecificFloor()) return pickable->specificFloor() == floorId_;
        }

        if (areaText && areaText->useSpecificFloor()) return areaText->specificFloor() == floorId_;
    }

    if (m_IconDisplayMode != 0) {
        // 1: its floor's index against the player's (666 none)
        if (!playerManager) return false;

        u32 floorIndex = 0;
        playerManager->minimapFloorOf(position, &floorIndex);

        return m_IconDisplayMode == kDisplayByFloorIndex && floorIndex_ != kNoFloorIndex && floorIndex == floorIndex_;
    }

    // 0: its height against the player's within its kind's deltas (5..7 the zombies', 0x19 the fake
    // zombies', an objective's, the others')
    if (!player_) return false;

    const f32 heightDelta = position.z - playerPos().z;
    if (objective) return objectiveZMin_ <= heightDelta && heightDelta <= objectiveZMax_;
    if (kZombieKindFirst <= kind && kind <= kZombieKindLast) {
        return zombiesZMin_ <= heightDelta && heightDelta <= m_Floor_Delta_Z_max;
    }

    if (kind == kFakeZombieKind) return fakeZMin_ <= heightDelta && heightDelta <= fakeZMax_;

    return otherZMin_ <= heightDelta && heightDelta <= otherZMax_;
}

bool MiniMap::ellipseClamp(const Gear::Vec3& point, Gear::Vec3* out, f32* angle, bool inner, const Gear::Vec3& centre,
                           bool arrow) const {
    // 0x101EB450
    Gear::Vec3 projected{};
    g_AIFunctionTable->CAM_View3Dto2D(1, &point, &projected);

    f32 dx = projected.x - centre.x;
    f32 dy = projected.y - centre.y;
    bool inside = true;
    const f32 ellipseDistance = std::sqrt(dy * dy * kEllipseWeightY + dx * dx * kEllipseWeightX) * kEllipseScale;

    if (ellipseDistance > 1.0f) {
        dx = (1.0f / ellipseDistance) * dx;
        dy = (1.0f / ellipseDistance) * dy;
        inside = false;
    }

    const f32 x = centre.x + dx;
    const f32 y = centre.y + dy;
    auto keepWithin = [](f32 value, f32 low, f32 high) {
        f32 result = low;
        if (0.0f <= value - low) result = value;
        if (high - value < 0.0f) result = high;

        return result;
    };

    if (!inner) {
        out->x = keepWithin(x, 0.0f, 1.0f);
        out->y = keepWithin(y, 0.0f, 1.0f);
    } else {
        out->x = keepWithin(x, kInnerMinX, kInnerMaxX);
        out->y = keepWithin(y, kInnerMinY, kInnerMaxY);
    }

    out->z = 0.0f;
    *angle = kPi;
    if (ellipseDistance <= 1.0f && !arrow) return true;

    *angle = arrowAngle(x - centre.x, y - centre.y);

    return inside;
}

void MiniMap::playerUpdate() {
    // 0x101EAF60: the player's place in view 1 within the map's ellipse (kept to 0.05..0.95, 0.2..0.95):
    // inside, dps_player there and dps_playerArrow hidden; outside, dps_player there at frame 1 and the
    // arrow at frame 1 turned to it
    HudDrc* hud = hudDrc();
    if (!hud) return;

    HudElement* icon = hud->playerIcon();    // +0x10
    HudElement* arrow = hud->playerArrow();  // +0x0C
    // Co-op: keep teammates at their projected positions up to the rectangular radar edge.
    // Floor volumes can share a floor number. Compare the number as objective markers do.
    if (CoopLink::active() && g_FIRe_FIRe_Interface && icon->element() >= 0) {
        FIRe::FIRe_Interface::Placement copies[PlayerManager::kSlotCount - 1];
        u32 count = 0;
        PlayerManager* players = PlayerManager::instance();
        for (u32 slot = 1; players && slot < PlayerManager::kSlotCount; ++slot) {
            const Player* teammate = players->player(slot);
            const PlayableActor* actor = teammate && teammate->remote ? teammate->actor : nullptr;
            if (!actor || !actor->object || !actor->alive()) continue;
            const Gear::Vec3 at = actor->object->posGet();
            const f32 dz = at.z - playerPos().z;
            bool sameFloor = objectiveZMin_ <= dz && dz <= objectiveZMax_;
            u32 floor = 0;
            if (players->minimapFloorOf(at, &floor) && floor < players->minimapFloors().size())
                sameFloor = players->minimapFloors()[floor].floor == floorId_;
            // Project both ends before edge clamping. The artwork points up at zero rotation.
            const HumanPuppet* body = actor->puppet();
            const Gear::Vec3 sight = body && body->object ? body->object->sightGet() : actor->object->sightGet();
            const Gear::Vec3 ahead{at.x + sight.x, at.y + sight.y, at.z};
            Gear::Vec3 origin{}, tip{};
            g_AIFunctionTable->CAM_View3Dto2D(1, &at, &origin);
            g_AIFunctionTable->CAM_View3Dto2D(1, &ahead, &tip);
            const f32 heading = std::atan2((tip.x - origin.x) * HudElement::kLayout1Width,
                                           (origin.y - tip.y) * HudElement::kLayout1Height);
            constexpr f32 halfW = HudElement::kLayout1Width * 0.5f;
            constexpr f32 halfH = HudElement::kLayout1Height * 0.5f;
            constexpr f32 inset = 12.0f;
            const f32 dx = (origin.x - 0.5f) * HudElement::kLayout1Width;
            const f32 dy = (origin.y - 0.5f) * HudElement::kLayout1Height;
            const f32 scale = std::max({1.0f, std::fabs(dx) / (halfW - inset), std::fabs(dy) / (halfH - inset)});
            copies[count++] = {halfW + dx / scale, halfH + dy / scale, sameFloor ? 1.0f : 0.35f, heading,
                               scale == 1.0f};
        }
        g_FIRe_FIRe_Interface->movieElementCopies(icon->player(), icon->element(), copies, count);
    }
    const Gear::Vec3 player = playerPos();
    Gear::Vec3 iconPlace;
    f32 angle = 0;
    const bool inside = ellipseClamp(player, &iconPlace, &angle, true, {0.5f, 0.5f, 0.0f}, false);

    if (!inside) {
        frameShow(icon, 1);
        icon->positionSetRatio(iconPlace.x, iconPlace.y, 1, true);
        shownSet(icon, true);
        opaque(icon);
        icon->scaleSet(1.0f, 1.0f);
        frameShow(arrow, 1);
        shownSet(arrow, true);
        opaque(arrow);
        arrow->rotationSet(angle);  // vt+0xC

        return;
    }

    icon->positionSetRatio(iconPlace.x, iconPlace.y, 1, true);
    shownSet(icon, true);
    shownSet(arrow, false);
}

void MiniMap::objectivesUpdate(f32 dt) {
    // 0x101E9F10
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    arrowsUsed_ = 0;
    if (touched_) selected_ = nullptr;

    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return;

    const auto list = playerManager->minimapObjectives();  // (0x101E7FF0's copy)
    const u32 count = u32(list.size());
    if (!hudDrc()) return;

    // The icons to the list's count: past it removed from the last (0x1012AEB0 with the count, not the
    // index: docs/known-bugs.md #181), short of it made (0x10129EB0: shown, opaque, scale 1)
    while (count < objectiveIcons_.size()) {
        HudDrc::objectiveRemove(u32(objectiveIcons_.size()), false);
        objectiveIcons_.pop_back();
    }

    while (objectiveIcons_.size() < count) {
        auto newIcon = HudDrc::objectiveAdd(u32(objectiveIcons_.size()), false);
        newIcon->elementCreate();  // vt+0x14
        shownSet(newIcon.get(), true);
        opaque(newIcon.get());
        newIcon->scaleSet(1.0f, 1.0f);
        objectiveIcons_.push_back(std::move(newIcon));
    }

    f32 nearestTouch = kNoTouchDistance;
    for (u32 i = 0; i < count; i++) {
        const auto& entry = list[i];
        HudElement* icon = objectiveIcons_[i].get();
        OBJ* objectiveObject = resolve(entry.object);
        bool shown = objectiveObject != nullptr;

        // The save manager's +0xBF8 with the active mission of m_HasGenericObjective: its objectives
        // hidden but the generic one 0xB's (0x101E9F10)
        const bool lostHidden = shown && entry.instance && entry.instance->hiddenByLostItems();
        if (lostHidden) shown = false;

        if (lostHiddenLogged_.size() != count) lostHiddenLogged_.resize(count, false);

        if (lostHidden != lostHiddenLogged_[i]) {  // (tools only: the original keeps no such record)
            lostHiddenLogged_[i] = lostHidden;
            minimapLog(kLogObjectiveLostHidden, objectiveObject, lostHidden);
        }

        // The game manager's HUD gauges hidden by a cinematic (0x10288C10): hidden
        if (shown) {
            if (const GameManager* gameManager = GameManager::instance();
                gameManager && !gameManager->hudGaugesShown()) {
                shown = false;
            }
        }

        if (!shown) {
            shownSet(icon, false);
            icon->update(dt);
            continue;
        }

        const Gear::Vec3 position = objectiveObject->posGet();
        MiniMap_Objective* objective = entry.instance;
        const bool bigIcon = objective && objective->icon() == kObjectiveIconBig;  // m_icon
        const bool onFloor = shownOnFloor(objectiveObject, 0);
        bool circle = false;  // (local_6)
        bool arrow = false;   // (local_30)
        f32 angle = 0.0f;
        f32 scale = 1.0f;
        Gear::Vec3 screen{};

        if (!onFloor || !objective || objective->icon() != kObjectiveIconCircle) {
            // An icon: within the map's ellipse at the screen's edge, its arrow outside
            arrow = !ellipseClamp(position, &screen, &angle, false, {0.5f, 0.5f, 0.0f}, false);
            icon->positionSetRatio(screen.x, screen.y, 1, true);

            // (The nested ternary stays: an if chain or a helper compiles to other instructions)
            frameShow(icon, !onFloor   ? kObjectiveFrameOtherFloor
                            : !bigIcon ? kObjectiveFramePrimary
                                       : kObjectiveFrameRing);
        } else {
            // A circle (m_icon 1) on the floor: of m_CircleRadius, its edge toward the player
            scale = objective->circleRadius();
            circle = true;

            const Gear::Vec3 player = playerPos();
            f32 towardX = player.x - position.x;
            f32 towardY = player.y - position.y;
            f32 towardZ = 0.0f;
            const f32 distanceToPlayer = std::sqrt(towardY * towardY + towardX * towardX);

            if (kMinDirectionLength < distanceToPlayer) {
                const f32 inverseLength = 1.0f / distanceToPlayer;
                const f32 radius = objective->circleRadius();
                towardX = radius * inverseLength * towardX;
                towardY = radius * towardY * inverseLength;
                towardZ = radius * inverseLength * 0.0f;
            }

            Gear::Vec3 edge{towardX + position.x, towardY + position.y, towardZ + position.z};

            // (MTH_VecDotProduct of the offset with itself, below 0: the edge at the centre; never)
            if ((towardX * towardX + towardY * towardY) + towardZ * towardZ < 0.0f) edge = position;

            aiTable.CAM_View3Dto2D(1, &edge, &screen);
            if (screen.x < kMapEdgeMinX || kMapEdgeMaxX < screen.x || screen.y < kMapEdgeMinY ||
                kMapEdgeMaxY < screen.y) {
                // Its edge off the map: an icon at frame 1 within the ellipse, its arrow
                circle = false;
                arrow = true;
                icon->framePlaySet(kObjectiveFramePrimary, false);
                scale = 1.0f;
                arrow = true;
                ellipseClamp(position, &screen, &angle, true, {0.5f, 0.5f, 0.0f}, false);
                // (0x101EB450's inline copy: the angle only when outside the ellipse)
            } else {
                icon->framePlaySet(kObjectiveFrameCircle, false);
                scale = m_UI_ObjectiveCircleScale * scale;
                aiTable.CAM_View3Dto2D(1, &position, &screen);
            }

            icon->positionSetRatio(screen.x, screen.y, 1, true);
        }

        // Shown while its object's first AI modifier applies (MDF_IsApply), opaque
        MDF* aiModifier = aiTable.OBJ_MDFGet(objectiveObject, kAiModifierType, 0);
        shownSet(icon, aiModifier && aiTable.MDF_IsApply(aiModifier) != 0);
        opaque(icon);

        // A new icon's grow (m_crvNewIconScale over the entry's time, +8: the players list's own counted)
        if (!circle && m_crvNewIconScale) {
            const f32 lastTime = aiTable.MTH_FloatCurveMaxXGet(m_crvNewIconScale);
            if (entry.time < lastTime) {
                playerManager->minimapObjectiveTimeAdd(i, dt);
                scale = aiTable.MTH_FloatCurve(m_crvNewIconScale, entry.time) * scale;
            }
        }

        icon->scaleSet(scale, scale);
        if (arrow) {
            // Its arrow (miniMapObjArrow_%d, made when there are too few), at the icon's place, turned
            arrowsUsed_++;

            HudElement* arrowIcon = nullptr;
            if (arrowIcons_.size() < arrowsUsed_) {
                auto newArrow = HudDrc::objectiveAdd(u32(arrowIcons_.size()), true);
                newArrow->elementCreate();
                arrowIcon = newArrow.get();
                arrowIcons_.push_back(std::move(newArrow));
            } else {
                arrowIcon = arrowIcons_[arrowsUsed_ - 1].get();
            }

            shownSet(arrowIcon, true);
            opaque(arrowIcon);
            arrowIcon->scaleSet(scale, scale);

            // (The nested ternary stays: an if chain or a helper compiles to other instructions)
            frameShow(arrowIcon, !shownOnFloor(objectiveObject, 0) ? kArrowFrameOtherFloor
                                 : !bigIcon                        ? kArrowFramePrimary
                                                                   : kArrowFrameRing);
            arrowIcon->rotationSet(angle);

            f32 iconX = 0;
            f32 iconY = 0;
            icon->positionGetRatio(&iconX, &iconY, 1, true);  // 0x10125430
            arrowIcon->positionSetRatio(iconX, iconY, 1, true);
            arrowIcon->update(dt);
        }

        // The GamePad's touch's selection (+0x410) and popup (+0x430): [I] never on PC
        if (touched_ || popupShown_) {
            const f32 touchDx = touchPos_.x - screen.x;
            const f32 touchDy = touchPos_.y - screen.y;
            const f32 touchDistance = std::sqrt(touchDy * touchDy + touchDx * touchDx);

            if (!popupShown_) {
                if (touchDistance < nearestTouch && touchDistance < kTouchPickDistance) {
                    nearestTouch = touchDistance;
                    selected_ = entry.object;
                    selectedPos_ = {screen.x, screen.y, screen.z};
                }
            } else if (resolve(popupObject_) == objectiveObject) {
                selectedPos_ = {screen.x, screen.y, screen.z};
            }
        }

        icon->update(dt);
    }

    // The arrows past those used removed from the last (with the count, #181)
    while (arrowsUsed_ < arrowIcons_.size()) {
        HudDrc::objectiveRemove(u32(arrowIcons_.size()), true);
        arrowIcons_.pop_back();
    }
}

// rabbids::MiniMap's markers: the game manager's marked objects as icons (docs/gameplay/minimap.md 4.4).
HudElement* MiniMap::markerIcon() {
    // 0x101EC270
    if (!hudDrc()) return nullptr;

    HudElement* icon = nullptr;
    if (markerIconsUsed_ < markerIcons_.size()) {
        icon = markerIcons_[markerIconsUsed_].get();
    } else {
        auto newIcon = HudDrc::itemAdd(markerIconsUsed_);  // 0x10129E40
        icon = newIcon.get();
        markerIcons_.push_back(std::move(newIcon));
        icon->elementCreate();  // vt+0x14
    }

    icon->visibleSet(true);
    icon->alphaSetIfChanged(1.0f);
    icon->scaleSet(1.0f, 1.0f);
    markerIconsUsed_++;

    return icon;
}

bool MiniMap::markerIconPlace(HudElement* icon, i32 frame, OBJ* object, const Gear::Vec3& offset, f32 scale) {
    // 0x101EC3A0
    if (!icon) return false;

    if (icon->frame() != frame || (icon->flags() & HudElement::kFlagFramePlays)) {
        icon->frameSet(frame);
        icon->flagsSet((icon->flags() & ~HudElement::kFlagFramePlays) | HudElement::kFlagFrameToSend);
    }

    icon->visibleSet(true);

    Gear::Vec3 place = placeOf(object);
    place = {offset.x + place.x, offset.y + place.y, offset.z + place.z};

    Gear::Vec3 screen{};
    g_AIFunctionTable->CAM_View3Dto2D(1, &place, &screen);
    icon->positionSetRatio(screen.x, screen.y, 1, true);

    // Scaled by the zoom: close (1) the far / close ratio, zooming (2) blended over its time
    const f32 ratio = m_cameraDistanceFar / m_cameraDistanceClose;
    f32 iconScale = (state_ & kStateClose) ? ratio : scale;
    if (state_ & kStateZooming) {
        const f32 zoom = zoomTime_;
        iconScale = !(state_ & kStateClose) ? zoom * ratio + (scale - zoom) : (scale - zoom) * ratio + zoom;
    }

    icon->scaleSet(iconScale, iconScale);

    return true;
}

void MiniMap::markersUpdate(f32 dt) {
    // 0x101E9450: with the AI manager's game manager, a copy of its markers (0x101E7F00)
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    GameManager* gameManager = GameManager::instance();
    if (!gameManager) return;

    f32 nearestTouch = kNoTouchDistance;
    bool gone = false;
    const std::vector<GameManager::Marker> markers = gameManager->markers();

    for (size_t i = 0; i < markers.size(); i++) {
        const GameManager::Marker& marker = markers[i];
        OBJ* markedObject = resolve(marker.object);
        if (!markedObject) {
            gone = true;
            continue;
        }

        const Gear::Vec3 place = placeOf(markedObject);
        if (!shownOnFloor(markedObject, marker.kind)) continue;  // 0x101EBAA0

        if (state_ & kStateMinimapCurrent) {
            // The GamePad's touch's nearest marker (+0x410): [I] never on PC
            if (touched_) {
                Gear::Vec3 screen{};
                aiTable.CAM_View3Dto2D(1, &place, &screen);

                const f32 touchDy = touchPos_.y - screen.y;
                const f32 touchDx = touchPos_.x - screen.x;
                const f32 touchDistance = std::sqrt(touchDy * touchDy + touchDx * touchDx);

                if (touchDistance < nearestTouch && touchDistance < kTouchPickDistance) {
                    nearestTouch = touchDistance;
                    selected_ = aiTable.OBJ_ObjRefGet(markedObject);  // 0x1000B810
                }
            }

            if (marker.kind == kMarkerKindUnknown) {
                // Kind 0: "???" at its place in view 1 (STR, DAT_1033A6CC)
                Gear::Vec3 screen{};
                aiTable.CAM_View3Dto2D(1, &place, &screen);
                aiTable.STR_DisplayViewport_W(u"???", &screen, 0, 1);
            } else {
                HudElement* icon = markerIcon();  // 0x101EC270
                markersCount_++;
                if (icon) {
                    i32 frame = marker.kind;
                    f32 angle = 0.0f;
                    if (marker.kind == kMarkerKindCctvCamera) {
                        // A CCTV camera: 0x16 with its hub on a higher floor, 0x15 a lower one; on the same, the
                        // icon turned to its hub (0x101EB450 around the camera's place, the inner limits, as an
                        // arrow)
                        if (marker.floor < marker.targetFloor) {
                            frame = kItemFrameFloorAbove;
                        } else if (marker.targetFloor < marker.floor) {
                            frame = kItemFrameFloorBelow;
                        } else if (OBJ* hub = resolve(marker.target)) {
                            const Gear::Vec3 hubPlace = hub->posGet();
                            Gear::Vec3 centre{};
                            aiTable.CAM_View3Dto2D(1, &place, &centre);
                            centre.z = 0.0f;

                            Gear::Vec3 hubIconPlace{};
                            ellipseClamp(hubPlace, &hubIconPlace, &angle, true, centre, true);
                            icon->positionSetRatio(hubIconPlace.x, hubIconPlace.y, 1, true);
                        }
                    }

                    icon->rotationSet(angle);  // vt+0xC

                    // A new marker's grow (m_crvNewIconScale over its time, +0x18: the manager's own counted)
                    f32 scale = 1.0f;
                    if (m_crvNewIconScale) {
                        const f32 lastTime = aiTable.MTH_FloatCurveMaxXGet(m_crvNewIconScale);
                        if (marker.time < lastTime) {
                            gameManager->markers()[i].time += dt;
                            scale = aiTable.MTH_FloatCurve(m_crvNewIconScale, marker.time);
                        }
                    }

                    markerIconPlace(icon, frame, markedObject, {}, scale);  // 0x101EC3A0
                    icon->update(dt);  // vt+0x10
                }
            }
        }

        // A container's (0x10093150) emptied (vt+0x58 0): the markers to clean
        if (const AI_InteractiveObjectCallback* loot = instanceOf<AI_InteractiveObjectCallback>(markedObject);
            loot && loot->entryCount() == 0) {
            gone = true;
        }
    }

    if (gone) gameManager->markersClean();  // 0x10289120
}

// rabbids::MiniMap's sonar: its cycle, the dots it finds, its wave on the HUD and its sounds
// (docs/gameplay/minimap.md 4.2).
f32 MiniMap::dotLifetime() const {
    // 0x101EB730
    return m_sonarDotDisplayDuration_MatchCycle ? m_sonarReloadDuration + m_sonarDuration : m_sonarDotDisplayDuration;
}

void MiniMap::sonarStart() {
    // 0x101EC160
    state_ |= kStateSonarRunning;
    sonarTime_ = 0.0f;
    soundKit_.playItem(kSonarItemStart, false, object, 0, false, kPlayItemFlags);  // 0x10039F00 into +0x2BC
    if (!m_sonarAutoReload) soundKit_.playItem(kSonarItemStartManual, false, object, 0, false, kPlayItemFlags);

    sonarCycle_++;
    state_ &= ~kStateDotsChanged;
    if (kSonarCycleLast < u32(sonarCycle_)) sonarCycle_ = 0;

    sonarSounds_ = 0;
    dotsShown_ = 0;
    minimapLog(kLogSonarCycle, object, sonarCycle_, 1);  // (tools)
}

void MiniMap::sonarEnd() {
    // 0x101EC200
    state_ &= ~kStateSonarRunning;
    soundKit_.playItem(kSonarItemEnd, false, object, 0, false, kPlayItemFlags);
    minimapLog(kLogSonarCycle, object, sonarCycle_, 0);  // (tools)
}

// One routine in the DLL (0x101ECBE0), kept whole: its steps share many locals and the original's order of reads
void MiniMap::sonarUpdate(f32 dt) {
    // 0x101ECBE0
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    PlayerManager* playerManager = PlayerManager::instance();

    // The radius now: the default's, or while running m_sonarRadius; times the sonar's progress (at most 1)
    const f32 baseRadius = (state_ & kStateSonarRunning) ? m_sonarRadius : m_defaultRadius;
    f32 progress = sonarTime_ / m_sonarDuration;
    if (0.0f <= progress - 1.0f) progress = 1.0f;

    const f32 radius = progress * baseRadius;
    (void)object->posGet();  // (vt+0x18, its result unused)

    // The players list's sonar entries (+0x1154, a copy, 0x101D1E10): each detectable one within the radius
    // (in the plane) found while a sonar runs or by its owner's flag (+0x20) and shown on the floor
    // (0x101EBAA0) is found once a cycle (+0x14): a new dot (0x101E7830, 0x101EE7C0), or with
    // m_sonarDotDisplayDuration_MatchCycle its dot's time back to 0
    dotsInRadius_ = 0;
    const std::vector<SonarActor*> entries = playerManager ? playerManager->sonarActors() : std::vector<SonarActor*>{};
    for (SonarActor* entry : entries) {
        OBJ* entryObject = entry ? resolve(entry->object) : nullptr;
        if (!entryObject) continue;

        // Its dot, the first of the same object
        i32 dotIndex = -1;
        for (size_t i = 0; i < dots_.size(); i++) {
            if (resolve(dots_[i].object) == entryObject) {  // (0x1001E210)
                dotIndex = i32(i);
                break;
            }
        }

        const f32 dx = entry->position.x - player3D_.x;
        const f32 dy = entry->position.y - player3D_.y;
        const f32 distance = std::sqrt(dx * dx + dy * dy);

        // (A scanner pickable's 0x101E05B0, its result unused)
        if (!(distance < radius) || (!(state_ & kStateSonarRunning) && !entry->ownerFlag)) continue;

        // The icon's frame: a zombie's (0x10049490) 7, a previous survivor's (+0xE7A) 6, another 0x19
        const BunnyActor* zombie = instanceOf<BunnyActor>(entryObject);
        if (zombie && CoopLink::replicaDead(*zombie)) continue;
        i32 frame = kDotFrameOther;
        if (zombie) frame = zombie->playerZombie() ? kDotFramePreviousSurvivor : kDotFrameZombie;

        if (!shownOnFloor(entryObject, frame) || !entry->detectable || entry->cycle == sonarCycle_) continue;

        entry->cycle = sonarCycle_;
        newDot_ = true;
        if (dotIndex == -1) {
            Dot dot;
            dot.object = aiTable.OBJ_ObjRefGet(entryObject);
            dot.entry = entry;
            dot.shown = true;
            dot.position = entry->position;
            dot.time = 0.0f;
            dot.frame = frame;
            dots_.push_back(dot);
            minimapLog(kLogSonarDot, entryObject, frame);  // (tools)
        } else if (m_sonarDotDisplayDuration_MatchCycle) {
            dots_[size_t(dotIndex)].time = 0.0f;
        }
    }

    const DRCManager* drcManager = manager_;
    if (drcManager && drcManager->jamMask() != 0) return;  // (the manager's +0x670)

    // The dots: gone or past their lifetime out; the others' place and time, drawn (STR in view 1) while
    // the minimap is current, and counted when in the map's rectangle; the closest to the camera
    closest_ = nullptr;
    closestDist2_ = kFarthestDistanceSquared;
    u32 dotsOnMap = 0;
    const GameFlow* flow = GameFlow::instance();
    for (size_t i = 0; i < dots_.size();) {
        Dot& dot = dots_[i];
        OBJ* dotObject = resolve(dot.object);
        // A previous ping can still be on screen when the host confirms the kill.
        const auto* replica = dotObject && CoopLink::guest() ? instanceOf<BunnyActor>(dotObject) : nullptr;
        if (dotLifetime() <= dot.time || !dotObject || (replica && CoopLink::replicaDead(*replica))) {
            dots_.erase(dots_.begin() + i32(i));  // 0x100D8C20
            continue;
        }

        const SonarActor* entry = dot.entry;
        const f32 dx = entry->position.x - player3D_.x;
        const f32 dy = entry->position.y - player3D_.y;
        const f32 distance = std::sqrt(dx * dx + dy * dy);
        bool shown = false;

        if (m_sonarDotDisplayDuration_MatchCycle) {
            shown = true;
        } else if (((state_ & kStateSonarRunning) || entry->ownerFlag) && distance < radius) {
            shown = true;
        }

        if (shown) {
            dot.position = entry->position;
            dotsInRadius_++;
        }

        dot.shown = shown;
        dot.time = dot.time + dt;

        const f32 fade = dot.time / dotLifetime();
        f32 fadeClamped = fade;
        if (fade < 0.0f) fadeClamped = 0.0f;
        if (1.0f - fade < 0.0f) fadeClamped = 1.0f;

        const u32 gameFlags = flow ? flow->flags() : 0;
        if (!(gameFlags & GameFlow::kFlagPaused) && !(gameFlags & GameFlow::kFlagLoading) &&
            !(gameFlags & GameFlow::kFlagLifeEnd) && (state_ & kStateDotsDrawnMask)) {
            // A scanner pickable known for good (0x1001B0F0, 0x101E05B0) isn't drawn
            bool draw = true;
            if (const ScannerPickable* pickable = instanceOf<ScannerPickable>(dotObject);
                pickable && pickable->scanDone()) {
                draw = false;
            }

            if (state_ & kStateMinimapCurrent) {
                Gear::Vec3 screen{};
                if (draw) {
                    // "/jxcyc//F8//A%02X" with the alpha (1 − its fade) × 256, then grey (//C00888888/C) out of
                    // the radius or blue (//C000000FF/C) in it: font 8's 'C' centred at its place in view 1
                    aiTable.CAM_View3Dto2D(1, &dot.position, &screen);

                    char label[kDotLabelCapacity];
                    std::snprintf(label, sizeof label, "/jxcyc//F8//A%02X",
                                  i32((1.0f - fadeClamped) * kAlphaByteScale) /* fistp, truncated */);

                    std::string text = label;
                    text += shown ? "//C000000FF/C" : "//C00888888/C";

                    const std::u16string wideText = wide(text);
                    aiTable.STR_DisplayViewport_W(wideText.c_str(), &screen, 0, 1);
                }

                if (shown && kDotMapMin <= screen.x && kDotMapMin <= screen.y && screen.x <= kDotMapMax &&
                    screen.y <= kDotMapMax) {
                    dotsOnMap++;
                }
            } else if (state_ & kStateIconsDrawn) {
                dotsOnMap++;
            }
        }

        const Gear::Vec3 cameraPlace = object->posGet();  // vt+0x18
        const f32 cameraDx = cameraPlace.x - dot.position.x;
        const f32 cameraDy = cameraPlace.y - dot.position.y;
        const f32 cameraDistanceSquared = cameraDy * cameraDy + cameraDx * cameraDx;

        if (cameraDistanceSquared < closestDist2_) {
            closestDist2_ = cameraDistanceSquared;
            closest_ = dot.object;
        }

        i++;
    }

    // The dots shown rose (0x20) or fell (0x10) against the last count, when a dot was found
    if (!newDot_) {
        state_ &= ~kStateDotsChanged;
        dotsShown_ = 0;
    } else {
        state_ = ((((dotsShown_ < dotsOnMap) ? kDotsRose : 0u) | ((dotsOnMap < dotsShown_) ? kDotsFell : 0u))
                  << kDotsShift) |
                 (state_ & ~kStateDotsChanged);
        dotsShown_ = dotsOnMap;
    }

    // The HUD's sonar wave (dps_sonarWave): hidden without a sonar running; else at the player's place in
    // view 1, its rotation 0, its scale (the radius + 0.5) × 0.09 (or m_DBG_SonarForceGreenCircleScale),
    // faded over the last m_sonarGreenCircleDurationFadingRatio of the sonar's duration
    HudDrc* hud = hudDrc();
    if (hud) {
        HudElement* wave = hud->sonarWave();
        if (!(state_ & kStateSonarRunning)) {
            wave->visibleSet(false);
        } else {
            wave->positionSetRatio(player2D_.x, player2D_.y, 1, true);
            wave->visibleSet(true);
            wave->rotationSet(0.0f);  // vt+0xC

            f32 scale = (radius + kSonarWaveRadiusMargin) * kSonarWaveScaleFactor * kSonarWaveScaleTenth;
            if (0.0f < m_DBG_SonarForceGreenCircleScale) scale = m_DBG_SonarForceGreenCircleScale;

            wave->scaleSet(scale, scale);  // vt+8

            const f32 fadeStart = 1.0f - m_sonarGreenCircleDurationFadingRatio;
            if (fadeStart <= progress) {
                greenAlpha_ = 1.0f - (sonarTime_ - m_sonarDuration * fadeStart) /
                                         (m_sonarDuration * m_sonarGreenCircleDurationFadingRatio);
            } else {
                greenAlpha_ = 1.0f;
            }

            wave->alphaSetIfChanged(greenAlpha_);
        }
    }

    const u32 gameFlags = flow ? flow->flags() : 0;
    if ((gameFlags & GameFlow::kFlagPaused) || (gameFlags & GameFlow::kFlagLoading)) return;

    // The cycle: m_sonarDuration + m_sonarReloadDuration; just past it this frame
    const f32 cycle = m_sonarReloadDuration + m_sonarDuration;
    const f32 timeBefore = sonarTime_;
    sonarTime_ = timeBefore + dt;

    const bool justReloaded = !(cycle < timeBefore) && !(sonarTime_ <= cycle);
    HudElement* button = hud ? hud->buttonSonar() : nullptr;  // +0x20
    HudElement* gauge = hud ? hud->buttonSonarGauge() : nullptr;  // +0x24

    if (!controller_ || !button || !gauge) return;

    if (!m_sonarAutoReload) {
        // The manual sonar (below level 3): the button and its gauge shown; the gauge's frame the reload's
        // progress (1..100) or, just reloaded, both at frame 1 (the button's playing) and the reload's
        // sound 0x10
        button->visibleSet(true);  // 0x10098A80(1)
        gauge->visibleSet(true);

        if (!justReloaded) {
            if (sonarTime_ < cycle) {
                f32 percent = (sonarTime_ / cycle) * kPercent;
                if (percent - 1.0f < 0.0f) percent = 1.0f;

                gauge->framePlaySet(i32(percent), false);  // 0x10096440 (fistp, truncated)
            }
        } else {
            button->framePlaySet(1, true);
            gauge->framePlaySet(1, false);
            soundKit_.playItem(kSonarItemReloaded, false, object, 0, false, kPlayItemFlags);
        }

        if (!(state_ & kStateSonarRunning)) {
            // Reloaded, shown, with the game player and a controller with its pad: the sonar's key
            // (action 0x12, the set's mask 0x40000, the set 0) just pressed (the condition's vt+0x1C held,
            // vt+0x20 changed) with the game manager's inputs allowed (0x10288D60): used (+0x440), the
            // DRC manager's sonar tutorial hidden when shown (+0x6CC: 2 or 3 to 5), started, the button's
            // frame 0x1B playing. (The telemetry counters' notices, TrackingGlobalManager 0x102E10C0(0xF) /
            // 0x102E1280(0x24): [I] not mirrored)
            if (shown_ && cycle < sonarTime_ && player_ && controller_->held(kActionSonar) &&
                controller_->changed(kActionSonar)) {
                sonarUsedTime_ = aiTable.TIME_Get();
                if (DRCManager* drcManagerToTell = manager_) drcManagerToTell->sonarTutorialUsed();

                sonarStart();
                button->framePlaySet(kSonarButtonFramePressed, true);
            }
        } else if (m_sonarDuration <= sonarTime_ && sonarTime_ != m_sonarDuration) {
            sonarEnd();
        }
    } else {
        // The automatic sonar (level 3 on): the button and gauge hidden; a sonar each cycle
        button->visibleSet(false);

        gauge->visibleSet(false);
        if (!(state_ & kStateSonarRunning)) {
            if (cycle < sonarTime_) sonarStart();
        } else if (m_sonarDuration <= sonarTime_ && sonarTime_ != m_sonarDuration) {
            sonarEnd();
        }
    }
}

void MiniMap::sonarSound(f32 dt) {
    // 0x101ED8F0
    i32 sound = 0;
    if (newDot_) {
        newDot_ = false;
        if (sonarSounds_ < kSonarSoundsPerCycle) {
            const bool first = sonarSounds_ == 0;
            if (0.0f < soundTimer_ || !first) {
                if (closest_ && resolve(closest_)) {
                    const f32 radiusSquared = m_sonarSoundZombieAggressiveRadius * m_sonarSoundZombieAggressiveRadius;
                    if (radiusSquared <= closestDist2_) {
                        // the closest past m_sonarSoundZombieAggressiveRadius
                        sound = first ? kSoundFirstFar : kSoundFarAgain;
                    } else {
                        sound = first ? kSoundFirstNear : kSoundNearAgain;  // within it
                    }
                }
            } else {
                sound = kSoundAfterSilence;
            }

            sonarSounds_++;
            soundTimer_ = kSonarSoundSpacing;
        }
    }

    f32 timer = soundTimer_ - dt;
    if (timer < 0.0f) timer = 0.0f;

    soundTimer_ = timer;
    if (sound == 0) return;

    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    if (MDF* soundKit = aiTable.OBJ_MDFGet(object, kSoundKitModifierType, 0)) {
        aiTable.SND_Play(soundKit, sound, object, 0);
        minimapLog(kLogSonarSound, object, sound);  // (tools)
    }
}

}  // namespace Rabbids
