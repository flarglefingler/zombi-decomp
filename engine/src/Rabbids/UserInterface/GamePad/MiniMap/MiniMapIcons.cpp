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
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"

// MiniMapIcons (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   MiniMapIcons.cpp                  (no class of its own)
//   MiniMapIcons.cpp                (no class of its own)
//   MiniMapIcons.cpp                  (no class of its own)

namespace Rabbids {

// rabbids::MiniMap's icons: what's shown on the player's floor, the objectives and the player
// (docs/gameplay/minimap.md 4.3).
namespace {

OBJ* resolve(OBJRef* r) { return r ? g_AIFunctionTable->SCR_ObjRefResolve(r) : nullptr; }

constexpr f32 kPi = 3.1415927f;

// The arrow's angle of a point off the map's ellipse: the signed angle from X to its offset about Z
// (0x10300540) + π/2, kept positive
f32 arrowAngle(f32 dx, f32 dy) {
    f32 a = signedAngle({1.0f, 0.0f, 0.0f}, {dx, dy, 0.0f}, {0.0f, 0.0f, 1.0f}) + 1.5707964f;
    if (a < 0.0f) a = a + 6.2831855f;
    return a;
}

// The DLL's inline 0x10098A80
void shownSet(HudElement* e, bool shown) { e->visibleSet(shown); }

// The alpha 1 when it differs (the inline 0x100E2420)
void opaque(HudElement* e) { e->alphaSetIfChanged(1.0f); }

// The frame to send when it differs or plays (the DLL's inline: flag 4 cleared, 8 set)
void frameShow(HudElement* e, i32 frame) {
    if (e->frame() != frame || (e->flags() & 4)) {
        e->frameSet(frame);
        e->flagsSet((e->flags() & ~4u) | 8u);
    }
}

}  // namespace

bool MiniMap::shownOnFloor(OBJ* obj, i32 kind) const {
    // 0x101EBAA0
    if (m_IconDisplayMode == 3) return true;
    PlayerManager* pm = PlayerManager::instance();  // (DAT_103952F4)
    Gear::Vec3 pos = obj->posGet();  // vt+0x18

    // Its sonar entry's place with one (0x10006150, 0x101EB360)
    if (pm)
        for (const SonarActor* s : pm->sonarActors())
            if (s && resolve(s->object) == obj) {
                pos = s->position;
                break;
            }

    // Its AI instances (OBJ_MdfCountGet, OBJ_MdfByRankGet, the type 0x45's): the first
    // rabbids::MiniMap_Objective (0x299AA557), the first other rabbids::ScannerPickable (0x6BCC1851), the
    // first rabbids::MiniMap_AreaText (0x3E429644)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MiniMap_Objective* objective = nullptr;
    ScannerPickable* pickable = nullptr;
    const MiniMap_AreaText* text = nullptr;
    const i64 count = ai.OBJ_MdfCountGet(obj);

    for (i64 rank = 0; rank < count; rank++) {
        MDF* m = ai.OBJ_MdfByRankGet(obj, rank);
        if (!m || ai.MDF_GetType(m) != 0x45) continue;
        ai::Model* model = g_ai_EngineInterface->modelGet(m);
        if (!objective)
            if (auto* o = dynamic_cast<MiniMap_Objective*>(model)) {
                objective = o;
                continue;
            }
        if (!pickable)
            if (auto* p = dynamic_cast<ScannerPickable*>(model)) {
                pickable = p;
                continue;
            }
        if (!text) text = dynamic_cast<const MiniMap_AreaText*>(model);
    }

    if (count != 0) {
        if (objective) {
            // An objective's floor, else the floor its object stands in (0x102DAE30) with one
            if (objective->useObjectiveFloor()) return objective->objectiveFloor() == floorId_;
            if (pm) {
                u32 index = 0;
                pm->minimapFloorOf(objective->object->posGet(), &index);
                if (index < pm->minimapFloors().size()) return pm->minimapFloors()[index].floor == floorId_;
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

        if (text && text->useSpecificFloor()) return text->specificFloor() == floorId_;
    }

    if (m_IconDisplayMode != 0) {
        // 1: its floor's index against the player's (666 none)
        if (!pm) return false;
        u32 index = 0;
        pm->minimapFloorOf(pos, &index);

        return m_IconDisplayMode == 1 && floorIndex_ != 0x29A && index == floorIndex_;
    }

    // 0: its height against the player's within its kind's deltas (5..7 the zombies', 0x19 the fake
    // zombies', an objective's, the others')
    if (!player_) return false;
    const f32 dz = pos.z - playerPos().z;
    if (objective) return objectiveZMin_ <= dz && dz <= objectiveZMax_;
    if (4 < kind && kind < 8) return zombiesZMin_ <= dz && dz <= m_Floor_Delta_Z_max;
    if (kind == 0x19) return fakeZMin_ <= dz && dz <= fakeZMax_;

    return otherZMin_ <= dz && dz <= otherZMax_;
}

bool MiniMap::ellipseClamp(const Gear::Vec3& point, Gear::Vec3* out, f32* angle, bool inner, const Gear::Vec3& centre,
                           bool arrow) const {
    // 0x101EB450
    Gear::Vec3 p{};
    g_AIFunctionTable->CAM_View3Dto2D(1, &point, &p);
    f32 dx = p.x - centre.x, dy = p.y - centre.y;
    bool inside = true;
    const f32 e = std::sqrt(dy * dy * 1.5f + dx * dx * 2.0f) * 2.5f;

    if (e > 1.0f) {
        dx = (1.0f / e) * dx;
        dy = (1.0f / e) * dy;
        inside = false;
    }

    const f32 x = centre.x + dx, y = centre.y + dy;
    auto keep = [](f32 v, f32 lo, f32 hi) {
        f32 r = lo;
        if (0.0f <= v - lo) r = v;
        if (hi - v < 0.0f) r = hi;
        return r;
    };

    if (!inner) {
        out->x = keep(x, 0.0f, 1.0f);
        out->y = keep(y, 0.0f, 1.0f);
    } else {
        out->x = keep(x, 0.05f, 0.95f);
        out->y = keep(y, 0.2f, 0.95f);
    }

    out->z = 0.0f;
    *angle = kPi;
    if (e <= 1.0f && !arrow) return true;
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
    const Gear::Vec3 player = playerPos();
    Gear::Vec3 out;
    f32 angle = 0;
    const bool inside = ellipseClamp(player, &out, &angle, true, {0.5f, 0.5f, 0.0f}, false);

    if (!inside) {
        frameShow(icon, 1);
        icon->positionSetRatio(out.x, out.y, 1, true);
        shownSet(icon, true);
        opaque(icon);
        icon->scaleSet(1.0f, 1.0f);
        frameShow(arrow, 1);
        shownSet(arrow, true);
        opaque(arrow);
        arrow->rotationSet(angle);  // vt+0xC

        return;
    }

    icon->positionSetRatio(out.x, out.y, 1, true);
    shownSet(icon, true);
    shownSet(arrow, false);
}

void MiniMap::objectivesUpdate(f32 dt) {
    // 0x101E9F10
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    arrowsUsed_ = 0;
    if (touched_) selected_ = nullptr;
    PlayerManager* pm = PlayerManager::instance();
    if (!pm) return;
    const auto list = pm->minimapObjectives();  // (0x101E7FF0's copy)
    const u32 n = u32(list.size());
    if (!hudDrc()) return;

    // The icons to the list's count: past it removed from the last (0x1012AEB0 with the count, not the
    // index: docs/known-bugs.md #181), short of it made (0x10129EB0: shown, opaque, scale 1)
    while (n < objectiveIcons_.size()) {
        HudDrc::objectiveRemove(u32(objectiveIcons_.size()), false);
        objectiveIcons_.pop_back();
    }
    while (objectiveIcons_.size() < n) {
        auto icon = HudDrc::objectiveAdd(u32(objectiveIcons_.size()), false);
        icon->elementCreate();  // vt+0x14
        shownSet(icon.get(), true);
        opaque(icon.get());
        icon->scaleSet(1.0f, 1.0f);
        objectiveIcons_.push_back(std::move(icon));
    }

    f32 best = 999.0f;
    for (u32 i = 0; i < n; i++) {
        const auto& entry = list[i];
        HudElement* icon = objectiveIcons_[i].get();
        OBJ* obj = resolve(entry.object);
        bool shown = obj != nullptr;

        // The save manager's +0xBF8 with the active mission of m_HasGenericObjective: its objectives
        // hidden but the generic one 0xB's (0x101E9F10)
        const bool lostHidden = shown && entry.instance && entry.instance->hiddenByLostItems();
        if (lostHidden) shown = false;
        if (lostHiddenLogged_.size() != n) lostHiddenLogged_.resize(n, false);
        if (lostHidden != lostHiddenLogged_[i]) {  // (tools only: the original keeps no such record)
            lostHiddenLogged_[i] = lostHidden;
            minimapLog(14, obj, lostHidden);
        }

        // The game manager's HUD gauges hidden by a cinematic (0x10288C10): hidden
        if (shown)
            if (const GameManager* gm = GameManager::instance(); gm && !gm->hudGaugesShown()) shown = false;
        if (!shown) {
            shownSet(icon, false);
            icon->update(dt);
            continue;
        }

        const Gear::Vec3 pos = obj->posGet();
        MiniMap_Objective* objective = entry.instance;
        const bool big = objective && objective->icon() == 2;  // m_icon
        const bool onFloor = shownOnFloor(obj, 0);
        bool circle = false;  // (local_6)
        bool arrow = false;   // (local_30)
        f32 angle = 0.0f;
        f32 scale = 1.0f;
        Gear::Vec3 at{};

        if (!onFloor || !objective || objective->icon() != 1) {
            // An icon: within the map's ellipse at the screen's edge, its arrow outside
            arrow = !ellipseClamp(pos, &at, &angle, false, {0.5f, 0.5f, 0.0f}, false);
            icon->positionSetRatio(at.x, at.y, 1, true);
            frameShow(icon, !onFloor ? 8 : !big ? 1 : 4);
        } else {
            // A circle (m_icon 1) on the floor: of m_CircleRadius, its edge toward the player
            scale = objective->circleRadius();
            circle = true;
            const Gear::Vec3 player = playerPos();
            f32 vx = player.x - pos.x, vy = player.y - pos.y, vz = 0.0f;
            const f32 len = std::sqrt(vy * vy + vx * vx);

            if (0.01f < len) {
                const f32 k = 1.0f / len;
                const f32 r = objective->circleRadius();
                vx = r * k * vx;
                vy = r * vy * k;
                vz = r * k * 0.0f;
            }

            Gear::Vec3 edge{vx + pos.x, vy + pos.y, vz + pos.z};

            // (MTH_VecDotProduct of the offset with itself, below 0: the edge at the centre; never)
            if ((vx * vx + vy * vy) + vz * vz < 0.0f) edge = pos;
            ai.CAM_View3Dto2D(1, &edge, &at);
            if (at.x < 0.13f || 0.87f < at.x || at.y < 0.02f || 0.98f < at.y) {
                // Its edge off the map: an icon at frame 1 within the ellipse, its arrow
                circle = false;
                arrow = true;
                icon->framePlaySet(1, false);
                scale = 1.0f;
                arrow = true;
                ellipseClamp(pos, &at, &angle, true, {0.5f, 0.5f, 0.0f}, false);
                // (0x101EB450's inline copy: the angle only when outside the ellipse)
            } else {
                icon->framePlaySet(2, false);
                scale = m_UI_ObjectiveCircleScale * scale;
                ai.CAM_View3Dto2D(1, &pos, &at);
            }

            icon->positionSetRatio(at.x, at.y, 1, true);
        }

        // Shown while its object's first AI modifier applies (MDF_IsApply), opaque
        MDF* aiMdf = ai.OBJ_MDFGet(obj, 0x45, 0);
        shownSet(icon, aiMdf && ai.MDF_IsApply(aiMdf) != 0);
        opaque(icon);

        // A new icon's grow (m_crvNewIconScale over the entry's time, +8: the players list's own counted)
        if (!circle && m_crvNewIconScale) {
            const f32 last = ai.MTH_FloatCurveMaxXGet(m_crvNewIconScale);
            if (entry.time < last) {
                pm->minimapObjectiveTimeAdd(i, dt);
                scale = ai.MTH_FloatCurve(m_crvNewIconScale, entry.time) * scale;
            }
        }

        icon->scaleSet(scale, scale);
        if (arrow) {
            // Its arrow (miniMapObjArrow_%d, made when there are too few), at the icon's place, turned
            arrowsUsed_++;
            HudElement* a = nullptr;
            if (arrowIcons_.size() < arrowsUsed_) {
                auto made = HudDrc::objectiveAdd(u32(arrowIcons_.size()), true);
                made->elementCreate();
                a = made.get();
                arrowIcons_.push_back(std::move(made));
            } else {
                a = arrowIcons_[arrowsUsed_ - 1].get();
            }

            shownSet(a, true);
            opaque(a);
            a->scaleSet(scale, scale);
            frameShow(a, !shownOnFloor(obj, 0) ? 9 : !big ? 5 : 6);
            a->rotationSet(angle);
            f32 ax = 0, ay = 0;
            icon->positionGetRatio(&ax, &ay, 1, true);  // 0x10125430
            a->positionSetRatio(ax, ay, 1, true);
            a->update(dt);
        }

        // The GamePad's touch's selection (+0x410) and popup (+0x430): [I] never on PC
        if (touched_ || popupShown_) {
            const f32 tx = touchPos_.x - at.x, ty = touchPos_.y - at.y;
            const f32 dist = std::sqrt(ty * ty + tx * tx);
            if (!popupShown_) {
                if (dist < best && dist < 0.025f) {
                    best = dist;
                    selected_ = entry.object;
                    selectedPos_ = {at.x, at.y, at.z};
                }
            } else if (resolve(popupObject_) == obj) {
                selectedPos_ = {at.x, at.y, at.z};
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
namespace {

// An object's place: its sonar entry's with one (0x10006150, 0x101EB360), else its own
Gear::Vec3 placeOf(OBJ* obj) {
    if (const PlayerManager* pm = PlayerManager::instance())
        for (const SonarActor* s : pm->sonarActors())
            if (s && resolve(s->object) == obj) return s->position;
    return obj->posGet();
}

}  // namespace

HudElement* MiniMap::markerIcon() {
    // 0x101EC270
    if (!hudDrc()) return nullptr;
    HudElement* icon = nullptr;
    if (markerIconsUsed_ < markerIcons_.size()) {
        icon = markerIcons_[markerIconsUsed_].get();
    } else {
        auto made = HudDrc::itemAdd(markerIconsUsed_);  // 0x10129E40
        icon = made.get();
        markerIcons_.push_back(std::move(made));
        icon->elementCreate();  // vt+0x14
    }

    icon->visibleSet(true);
    icon->alphaSetIfChanged(1.0f);
    icon->scaleSet(1.0f, 1.0f);
    markerIconsUsed_++;

    return icon;
}

bool MiniMap::markerIconPlace(HudElement* icon, i32 frame, OBJ* obj, const Gear::Vec3& offset, f32 scale) {
    // 0x101EC3A0
    if (!icon) return false;
    if (icon->frame() != frame || (icon->flags() & 4)) {
        icon->frameSet(frame);
        icon->flagsSet((icon->flags() & ~4u) | 8u);
    }

    icon->visibleSet(true);
    Gear::Vec3 p = placeOf(obj);
    p = {offset.x + p.x, offset.y + p.y, offset.z + p.z};
    Gear::Vec3 at{};
    g_AIFunctionTable->CAM_View3Dto2D(1, &p, &at);
    icon->positionSetRatio(at.x, at.y, 1, true);

    // Scaled by the zoom: close (1) the far / close ratio, zooming (2) blended over its time
    const f32 ratio = m_cameraDistanceFar / m_cameraDistanceClose;
    f32 s = (state_ & 1) ? ratio : scale;
    if (state_ & 2) {
        const f32 t = zoomTime_;
        s = !(state_ & 1) ? t * ratio + (scale - t) : (scale - t) * ratio + t;
    }

    icon->scaleSet(s, s);
    return true;
}

void MiniMap::markersUpdate(f32 dt) {
    // 0x101E9450: with the AI manager's game manager, a copy of its markers (0x101E7F00)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    GameManager* gm = GameManager::instance();
    if (!gm) return;
    f32 best = 999.0f;
    bool gone = false;
    const std::vector<GameManager::Marker> markers = gm->markers();

    for (size_t i = 0; i < markers.size(); i++) {
        const GameManager::Marker& m = markers[i];
        OBJ* obj = resolve(m.object);
        if (!obj) {
            gone = true;
            continue;
        }

        const Gear::Vec3 place = placeOf(obj);
        if (!shownOnFloor(obj, m.kind)) continue;  // 0x101EBAA0
        if (state_ & 0x80000) {
            // The GamePad's touch's nearest marker (+0x410): [I] never on PC
            if (touched_) {
                Gear::Vec3 at{};
                ai.CAM_View3Dto2D(1, &place, &at);
                const f32 ty = touchPos_.y - at.y, tx = touchPos_.x - at.x;
                const f32 dist = std::sqrt(ty * ty + tx * tx);
                if (dist < best && dist < 0.025f) {
                    best = dist;
                    selected_ = ai.OBJ_ObjRefGet(obj);  // 0x1000B810
                }
            }

            if (m.kind == 0) {
                // Kind 0: "???" at its place in view 1 (STR, DAT_1033A6CC)
                Gear::Vec3 at{};
                ai.CAM_View3Dto2D(1, &place, &at);
                ai.STR_DisplayViewport_W(u"???", &at, 0, 1);
            } else {
                HudElement* icon = markerIcon();  // 0x101EC270
                markersCount_++;
                if (icon) {
                    i32 frame = m.kind;
                    f32 angle = 0.0f;
                    if (m.kind == 9) {
                        // A CCTV camera: 0x16 with its hub on a higher floor, 0x15 a lower one; on the same, the
                        // icon turned to its hub (0x101EB450 around the camera's place, the inner limits, as an
                        // arrow)
                        if (m.floor < m.targetFloor) {
                            frame = 0x16;
                        } else if (m.targetFloor < m.floor) {
                            frame = 0x15;
                        } else if (OBJ* hub = resolve(m.target)) {
                            const Gear::Vec3 hubPlace = hub->posGet();
                            Gear::Vec3 centre{};
                            ai.CAM_View3Dto2D(1, &place, &centre);
                            centre.z = 0.0f;
                            Gear::Vec3 out{};
                            ellipseClamp(hubPlace, &out, &angle, true, centre, true);
                            icon->positionSetRatio(out.x, out.y, 1, true);
                        }
                    }

                    icon->rotationSet(angle);  // vt+0xC

                    // A new marker's grow (m_crvNewIconScale over its time, +0x18: the manager's own counted)
                    f32 scale = 1.0f;
                    if (m_crvNewIconScale) {
                        const f32 last = ai.MTH_FloatCurveMaxXGet(m_crvNewIconScale);
                        if (m.time < last) {
                            gm->markers()[i].time += dt;
                            scale = ai.MTH_FloatCurve(m_crvNewIconScale, m.time);
                        }
                    }

                    markerIconPlace(icon, frame, obj, {}, scale);  // 0x101EC3A0
                    icon->update(dt);  // vt+0x10
                }
            }
        }

        // A container's (0x10093150) emptied (vt+0x58 0): the markers to clean
        if (const AI_InteractiveObjectCallback* loot = instanceOf<AI_InteractiveObjectCallback>(obj);
            loot && loot->entryCount() == 0)
            gone = true;
    }

    if (gone) gm->markersClean();  // 0x10289120
}

// rabbids::MiniMap's sonar: its cycle, the dots it finds, its wave on the HUD and its sounds
// (docs/gameplay/minimap.md 4.2).
namespace {

std::u16string wide(const std::string& s) { return std::u16string(s.begin(), s.end()); }

}  // namespace

f32 MiniMap::dotLifetime() const {
    // 0x101EB730
    return m_sonarDotDisplayDuration_MatchCycle ? m_sonarReloadDuration + m_sonarDuration : m_sonarDotDisplayDuration;
}

void MiniMap::sonarStart() {
    // 0x101EC160
    state_ |= 0x800;
    sonarTime_ = 0.0f;
    soundKit_.playItem(5, false, object, 0, false, i64(0xFFFFFFFFu));  // 0x10039F00 into +0x2BC
    if (!m_sonarAutoReload) soundKit_.playItem(0xF, false, object, 0, false, i64(0xFFFFFFFFu));
    sonarCycle_++;
    state_ &= ~0x30u;
    if (100 < u32(sonarCycle_)) sonarCycle_ = 0;
    sonarSounds_ = 0;
    dotsShown_ = 0;
    minimapLog(7, object, sonarCycle_, 1);  // (tools)
}

void MiniMap::sonarEnd() {
    // 0x101EC200
    state_ &= ~0x800u;
    soundKit_.playItem(6, false, object, 0, false, i64(0xFFFFFFFFu));
    minimapLog(7, object, sonarCycle_, 0);  // (tools)
}

void MiniMap::sonarUpdate(f32 dt) {
    // 0x101ECBE0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    PlayerManager* pm = PlayerManager::instance();

    // The radius now: the default's, or while running m_sonarRadius; times the sonar's progress (at most 1)
    const f32 base = (state_ & 0x800) ? m_sonarRadius : m_defaultRadius;
    f32 progress = sonarTime_ / m_sonarDuration;
    if (0.0f <= progress - 1.0f) progress = 1.0f;
    const f32 radius = progress * base;
    (void)object->posGet();  // (vt+0x18, its result unused)

    // The players list's sonar entries (+0x1154, a copy, 0x101D1E10): each detectable one within the radius
    // (in the plane) found while a sonar runs or by its owner's flag (+0x20) and shown on the floor
    // (0x101EBAA0) is found once a cycle (+0x14): a new dot (0x101E7830, 0x101EE7C0), or with
    // m_sonarDotDisplayDuration_MatchCycle its dot's time back to 0
    dotsInRadius_ = 0;
    const std::vector<SonarActor*> entries = pm ? pm->sonarActors() : std::vector<SonarActor*>{};
    for (SonarActor* entry : entries) {
        OBJ* obj = entry ? resolve(entry->object) : nullptr;
        if (!obj) continue;

        // Its dot, the first of the same object
        i32 dotIndex = -1;
        for (size_t i = 0; i < dots_.size(); i++)
            if (resolve(dots_[i].object) == obj) {  // (0x1001E210)
                dotIndex = i32(i);
                break;
            }
        const f32 dx = entry->position.x - player3D_.x, dy = entry->position.y - player3D_.y;
        const f32 distance = std::sqrt(dx * dx + dy * dy);

        // (A scanner pickable's 0x101E05B0, its result unused)
        if (!(distance < radius) || (!(state_ & 0x800) && !entry->ownerFlag)) continue;

        // The icon's frame: a zombie's (0x10049490) 7, a previous survivor's (+0xE7A) 6, another 0x19
        const BunnyActor* zombie = instanceOf<BunnyActor>(obj);
        const i32 frame = !zombie ? 0x19 : (zombie->playerZombie() ? 6 : 7);
        if (!shownOnFloor(obj, frame) || !entry->detectable || entry->cycle == sonarCycle_) continue;
        entry->cycle = sonarCycle_;
        newDot_ = true;
        if (dotIndex == -1) {
            Dot d;
            d.object = ai.OBJ_ObjRefGet(obj);
            d.entry = entry;
            d.shown = true;
            d.position = entry->position;
            d.time = 0.0f;
            d.frame = frame;
            dots_.push_back(d);
            minimapLog(8, obj, frame);  // (tools)
        } else if (m_sonarDotDisplayDuration_MatchCycle) {
            dots_[size_t(dotIndex)].time = 0.0f;
        }
    }

    const DRCManager* drc = manager_;
    if (drc && drc->jamMask() != 0) return;  // (the manager's +0x670)

    // The dots: gone or past their lifetime out; the others' place and time, drawn (STR in view 1) while
    // the minimap is current, and counted when in the map's rectangle; the closest to the camera
    closest_ = nullptr;
    closestDist2_ = 1e8f;
    u32 onMap = 0;
    const GameFlow* flow = GameFlow::instance();
    for (size_t i = 0; i < dots_.size();) {
        Dot& d = dots_[i];
        OBJ* obj = resolve(d.object);
        if (dotLifetime() <= d.time || !obj) {
            dots_.erase(dots_.begin() + i32(i));  // 0x100D8C20
            continue;
        }

        const SonarActor* entry = d.entry;
        const f32 dx = entry->position.x - player3D_.x, dy = entry->position.y - player3D_.y;
        const f32 distance = std::sqrt(dx * dx + dy * dy);
        bool shown = false;

        if (m_sonarDotDisplayDuration_MatchCycle) {
            shown = true;
        } else if (((state_ & 0x800) || entry->ownerFlag) && distance < radius) {
            shown = true;
        }

        if (shown) {
            d.position = entry->position;
            dotsInRadius_++;
        }

        d.shown = shown;
        d.time = d.time + dt;
        f32 fade = d.time / dotLifetime();
        f32 w = fade;
        if (fade < 0.0f) w = 0.0f;
        if (1.0f - fade < 0.0f) w = 1.0f;
        const u32 gf = flow ? flow->flags() : 0;
        if (!(gf & 0x10) && !(gf & 0x100) && !(gf & 8) && (state_ & 0xC0000)) {
            // A scanner pickable known for good (0x1001B0F0, 0x101E05B0) isn't drawn
            bool draw = true;
            if (const ScannerPickable* p = instanceOf<ScannerPickable>(obj); p && p->scanDone()) draw = false;
            if (state_ & 0x80000) {
                Gear::Vec3 at{};
                if (draw) {
                    // "/jxcyc//F8//A%02X" with the alpha (1 − its fade) × 256, then grey (//C00888888/C) out of
                    // the radius or blue (//C000000FF/C) in it: font 8's 'C' centred at its place in view 1
                    ai.CAM_View3Dto2D(1, &d.position, &at);
                    char text[64];
                    std::snprintf(text, sizeof text, "/jxcyc//F8//A%02X",
                                  i32((1.0f - w) * 256.0f) /* fistp, truncated */);
                    std::string s = text;
                    s += shown ? "//C000000FF/C" : "//C00888888/C";
                    const std::u16string u = wide(s);
                    ai.STR_DisplayViewport_W(u.c_str(), &at, 0, 1);
                }

                if (shown && 0.01f <= at.x && 0.01f <= at.y && at.x <= 0.99f && at.y <= 0.99f) onMap++;
            } else if (state_ & 0x40000) {
                onMap++;
            }
        }

        const Gear::Vec3 cam = object->posGet();  // vt+0x18
        const f32 cx = cam.x - d.position.x, cy = cam.y - d.position.y;
        const f32 dist2 = cy * cy + cx * cx;

        if (dist2 < closestDist2_) {
            closestDist2_ = dist2;
            closest_ = d.object;
        }

        i++;
    }

    // The dots shown rose (0x20) or fell (0x10) against the last count, when a dot was found
    if (!newDot_) {
        state_ &= ~0x30u;
        dotsShown_ = 0;
    } else {
        state_ = ((((dotsShown_ < onMap) ? 2u : 0u) | ((onMap < dotsShown_) ? 1u : 0u)) << 4) | (state_ & ~0x30u);
        dotsShown_ = onMap;
    }

    // The HUD's sonar wave (dps_sonarWave): hidden without a sonar running; else at the player's place in
    // view 1, its rotation 0, its scale (the radius + 0.5) × 0.09 (or m_DBG_SonarForceGreenCircleScale),
    // faded over the last m_sonarGreenCircleDurationFadingRatio of the sonar's duration
    HudDrc* hud = hudDrc();
    if (hud) {
        HudElement* wave = hud->sonarWave();
        if (!(state_ & 0x800)) {
            wave->visibleSet(false);
        } else {
            wave->positionSetRatio(player2D_.x, player2D_.y, 1, true);
            wave->visibleSet(true);
            wave->rotationSet(0.0f);  // vt+0xC
            f32 scale = (radius + 0.5f) * 0.9f * 0.1f;
            if (0.0f < m_DBG_SonarForceGreenCircleScale) scale = m_DBG_SonarForceGreenCircleScale;
            wave->scaleSet(scale, scale);  // vt+8
            const f32 fadeStart = 1.0f - m_sonarGreenCircleDurationFadingRatio;
            if (fadeStart <= progress)
                greenAlpha_ = 1.0f - (sonarTime_ - m_sonarDuration * fadeStart) /
                                         (m_sonarDuration * m_sonarGreenCircleDurationFadingRatio);
            else
                greenAlpha_ = 1.0f;
            wave->alphaSetIfChanged(greenAlpha_);
        }
    }

    const u32 gf = flow ? flow->flags() : 0;
    if ((gf & 0x10) || (gf & 0x100)) return;

    // The cycle: m_sonarDuration + m_sonarReloadDuration; just past it this frame
    const f32 cycle = m_sonarReloadDuration + m_sonarDuration;
    const f32 before = sonarTime_;
    sonarTime_ = before + dt;
    const bool justReloaded = !(cycle < before) && !(sonarTime_ <= cycle);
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
                f32 pct = (sonarTime_ / cycle) * 100.0f;
                if (pct - 1.0f < 0.0f) pct = 1.0f;
                gauge->framePlaySet(i32(pct), false);  // 0x10096440 (fistp, truncated)
            }
        } else {
            button->framePlaySet(1, true);
            gauge->framePlaySet(1, false);
            soundKit_.playItem(0x10, false, object, 0, false, i64(0xFFFFFFFFu));
        }

        if (!(state_ & 0x800)) {
            // Reloaded, shown, with the game player and a controller with its pad: the sonar's key
            // (action 0x12, the set's mask 0x40000, the set 0) just pressed (the condition's vt+0x1C held,
            // vt+0x20 changed) with the game manager's inputs allowed (0x10288D60): used (+0x440), the
            // DRC manager's sonar tutorial hidden when shown (+0x6CC: 2 or 3 to 5), started, the button's
            // frame 0x1B playing. (The telemetry counters' notices, TrackingGlobalManager 0x102E10C0(0xF) /
            // 0x102E1280(0x24): [I] not mirrored)
            if (shown_ && cycle < sonarTime_ && player_ && controller_->held(0x12) && controller_->changed(0x12)) {
                sonarUsedTime_ = ai.TIME_Get();
                if (DRCManager* m = manager_) m->sonarTutorialUsed();
                sonarStart();
                button->framePlaySet(0x1B, true);
            }
        } else if (m_sonarDuration <= sonarTime_ && sonarTime_ != m_sonarDuration) {
            sonarEnd();
        }
    } else {
        // The automatic sonar (level 3 on): the button and gauge hidden; a sonar each cycle
        button->visibleSet(false);

        gauge->visibleSet(false);
        if (!(state_ & 0x800)) {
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
        if (sonarSounds_ < 0x10) {
            const bool first = sonarSounds_ == 0;
            if (0.0f < soundTimer_ || !first) {
                if (closest_ && resolve(closest_)) {
                    const f32 r2 = m_sonarSoundZombieAggressiveRadius * m_sonarSoundZombieAggressiveRadius;
                    if (r2 <= closestDist2_)
                        sound = first ? 1 : 8;  // the closest past m_sonarSoundZombieAggressiveRadius
                    else
                        sound = first ? 3 : 7;  // within it
                }
            } else {
                sound = 2;
            }

            sonarSounds_++;
            soundTimer_ = 10.0f;
        }
    }

    f32 t = soundTimer_ - dt;
    if (t < 0.0f) t = 0.0f;
    soundTimer_ = t;
    if (sound == 0) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (MDF* kit = ai.OBJ_MDFGet(object, 0x16, 0)) {
        ai.SND_Play(kit, sound, object, 0);
        minimapLog(9, object, sound);  // (tools)
    }
}

}  // namespace Rabbids
