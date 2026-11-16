// rabbids::MiniMap's sonar: its cycle, the dots it finds, its wave on the HUD and its sounds
// (docs/gameplay/minimap.md 4.2).
#include <cmath>
#include <cstdio>
#include <string>

#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Gameplay/MiniMap/sonar_actor.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

OBJ* resolve(OBJRef* r) { return r ? g_AIFunctionTable->SCR_ObjRefResolve(r) : nullptr; }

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
                core::Vec3 at{};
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

        const core::Vec3 cam = object->posGet();  // vt+0x18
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
    HudElement* button = hud ? hud->buttonSonar() : nullptr;     // +0x20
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

}  // namespace rabbids
