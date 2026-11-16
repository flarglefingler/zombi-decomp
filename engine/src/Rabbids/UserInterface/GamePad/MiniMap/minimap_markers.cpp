// rabbids::MiniMap's markers: the game manager's marked objects as icons (docs/gameplay/minimap.md 4.4).
#include <cmath>
#include <string>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/MiniMap/sonar_actor.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

OBJ* resolve(OBJRef* r) { return r ? g_AIFunctionTable->SCR_ObjRefResolve(r) : nullptr; }

// An object's place: its sonar entry's with one (0x10006150, 0x101EB360), else its own
core::Vec3 placeOf(OBJ* obj) {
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

bool MiniMap::markerIconPlace(HudElement* icon, i32 frame, OBJ* obj, const core::Vec3& offset, f32 scale) {
    // 0x101EC3A0
    if (!icon) return false;
    if (icon->frame() != frame || (icon->flags() & 4)) {
        icon->frameSet(frame);
        icon->flagsSet((icon->flags() & ~4u) | 8u);
    }

    icon->visibleSet(true);
    core::Vec3 p = placeOf(obj);
    p = {offset.x + p.x, offset.y + p.y, offset.z + p.z};
    core::Vec3 at{};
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

        const core::Vec3 place = placeOf(obj);
        if (!shownOnFloor(obj, m.kind)) continue;  // 0x101EBAA0
        if (state_ & 0x80000) {
            // The GamePad's touch's nearest marker (+0x410): [I] never on PC
            if (touched_) {
                core::Vec3 at{};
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
                core::Vec3 at{};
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
                            const core::Vec3 hubPlace = hub->posGet();
                            core::Vec3 centre{};
                            ai.CAM_View3Dto2D(1, &place, &centre);
                            centre.z = 0.0f;
                            core::Vec3 out{};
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

}  // namespace rabbids
