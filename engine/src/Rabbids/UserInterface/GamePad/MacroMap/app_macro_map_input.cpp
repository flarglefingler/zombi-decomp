// rabbids::APPMacroMap's input: the touch (on PC the mouse) that drags the map with its inertia and taps
// the sewer buttons and the popup, the stick that scrolls it or, travelling, picks the manhole to travel
// to, E that asks and confirms, Escape that closes the popup (docs/gameplay/flow/macro_map.md 4).
#include <cmath>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map_tables.h"
#include "Rabbids/Flow/Loading/shortcut_loading.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Effects/fade_params.h"
#include "Rabbids/Effects/sfx_manager.h"

namespace rabbids {

namespace {

constexpr u32 kTouchPressed = 8, kTouchHeld = 0x10, kTouchReleased = 0x20;

// 0x10288D60 with the game manager: a cinematic doesn't lock the inputs
bool inputsAllowed() {
    const GameManager* gm = GameManager::instance();
    return !gm || gm->stickRead();
}

}  // namespace

void APPMacroMap::popupNo() {
    // 0x102149B0
    destination_ = -1;
    if (popupEl_ && (popupEl_->frame() != 8 || !(popupEl_->flags() & 4))) {
        popupEl_->flagsSet(popupEl_->flags() | 0xC);
        popupEl_->frameSet(8);
    }

    popup_ = false;
    popupClosed_ = true;  // (+0x8AC, +0x8AD: one word, 0x100)
    if (manager_) manager_->soundPlay(0x1C);  // 0x102ABF90
}

void APPMacroMap::popupClose() {
    // 0x102149F0
    if (popupEl_ && (popupEl_->frame() != 8 || !(popupEl_->flags() & 4))) {
        popupEl_->flagsSet(popupEl_->flags() | 0xC);
        popupEl_->frameSet(8);
    }

    popup_ = false;
    popupClosed_ = true;
    if (manager_) manager_->soundPlay(0x1C);
}

void APPMacroMap::popupOpen(i32 level, f32 now) {
    // The popup asked for a level: shown, the destination, its frame 2 playing (0x10096440(2, 1)),
    // +0x1448, the time, the manager's sound 0x1D, the choice yes
    popup_ = true;
    destination_ = level;
    if (popupEl_) popupEl_->framePlaySet(2, true);
    popupOpened_ = true;
    lastTap_ = now;
    if (manager_) manager_->soundPlay(0x1D);
    popupChoice_ = 0;
}

void APPMacroMap::travelChoose() {
    // A destination below 20: the manhole (0x1001E210 -> 0x10212C40) told vt+0xF8(0x100002E), the
    // travel chosen (+0x8B6) at this time (+0x8B8), the SFX manager's fade {2, 2.0, 0, −1} (0x10024270,
    // 0x1028E960)
    if (destination_ < 0 || kLevels <= destination_) return;
    OBJ* o = manhole_ ? g_AIFunctionTable->SCR_ObjRefResolve(manhole_) : nullptr;
    if (o)
        if (ShortcutLoading* s = instanceOf<ShortcutLoading>(o)) s->animToPlaySet(0x100002E);
    travelling_ = true;
    travelTime_ = g_AIFunctionTable->TIME_Get();
    if (SFXManager* sfx = SFXManager::instance()) sfx->fade(FadeParams{2, 2.0f, 0, -1});
}

void APPMacroMap::input(f32 dt) {
    // 0x10216770
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    PlayerManager* in = controller_;
    if (!in) return;
    const f32 now = ai.TIME_Get();
    pressed_ = false;
    const u32 touch = in->touchFlags();

    // Held while the popup isn't shown and no zone press: a drag
    if ((touch & kTouchHeld) && popupEl_ && !(popupEl_->flags() & 1) && !zonePressed_) dragging_ = true;
    const core::Vec3 at = in->touchScreen();  // 0x10196D20

    // Outside the travel a touch at the screen's bottom centre (the carousel's call) isn't the map's
    bool bottom = false;
    if (!travel_ && 0.9f < at.y && 0.4f < at.x) bottom = at.x < 0.6f;
    if ((touch & kTouchPressed) && bottom) bottomPress_ = true;
    if (bottomPress_ && (touch & kTouchReleased)) bottomPress_ = false;
    bool used = false;

    if (travel_ && 0.1f < now - lastTap_ && in->zonePressed(zone_)) {
        zonePressed_ = true;
        if (!popup_) {
            // A sewer button of a discovered shortcut but the current place's, within 0.1 of the touch
            const GameManager* gm = GameManager::instance();
            for (i32 i = 0; i < kLevels; i++) {
                if (!levels_[size_t(i)].sewer) continue;
                if (!gm || !gm->shortcutDiscovered(m_LevelToMapId[size_t(i)]) || i == currentPlace_) continue;
                const f32 t = ai.TIME_Get();
                if (!(0.1f < t - lastTap_)) continue;
                const f32 bx = (buttonAt_[size_t(i)].x * 0.8f + scrollX_) / 684.0f;
                if (!(0.0f < bx && bx < 1.0f)) continue;
                const f32 by = (buttonAt_[size_t(i)].y * 0.8f + scrollY_) / 384.0f;
                if (!(0.0f < by && by < 1.0f)) continue;
                core::Vec3 a{(at.x - 0.09953161f) / 0.80093676f, (at.y - 0.10000001f) / 0.8000001f, 1.0f};
                core::Vec3 b{bx, by, 1.0f};
                if (ai.MTH_VecDistance(&a, &b) < 0.1f) {
                    popupOpen(i, now);
                    used = true;
                }
            }
        } else if (0.33372363f < at.x && at.x < 0.46252924f && 0.5291667f < at.y && at.y < 0.6f) {
            // The popup's yes
            lastTap_ = now;
            travelChoose();
            popupClose();
            used = true;
        } else if (0.5386417f < at.x && at.x < 0.66744727f && 0.5291667f < at.y && at.y < 0.6f) {
            // Its no
            lastTap_ = now;
            popupNo();
            used = true;
        }
    }

    if ((!travel_ || !popup_) && !bottomPress_ && !used) {
        if (touch & kTouchPressed) {
            // The press: its place (the last move's, × 854 and × 480), its time, the scroll's start
            const core::Vec3 p = in->touchScreenLast();  // 0x10196E00
            pressAt_ = {p.x * 854.0f, p.y * 480.0f, p.z};
            pressTime_ = now;
            pressed_ = true;
            dragFromX_ = scrollX_;
            dragFromY_ = scrollY_;
            zonePressed_ = false;
            moving_ = false;
        }

        dragging_ = false;
        if (!(touch & kTouchHeld) || (manager_ && manager_->askedIs(type_)) || zonePressed_) {
            if (!travel_) {
                // The stick (0x110) scrolls past 0.2 at 200 a second (x the other way)
                core::Vec3 stick{};
                if (inputsAllowed() && in->menuStick(&stick) &&
                    0.2f < std::sqrt(stick.y * stick.y + stick.x * stick.x + stick.z * stick.z)) {
                    scrollX_ = scrollX_ - stick.x * dt * 200.0f;
                    scrollY_ = stick.y * dt * 200.0f + scrollY_;
                }
            }
        } else {
            // Held: a drag sample (the last 30 kept)
            dragging_ = true;
            const core::Vec3 p = in->touchScreenLast();
            dragX_ = p.x * 854.0f;
            dragY_ = p.y * 480.0f;
            if (29 < sampleCount_) {
                for (i32 i = 0; i < 29; i++) {
                    samples_[size_t(i)] = samples_[size_t(i + 1)];
                    sampleTimes_[size_t(i)] = sampleTimes_[size_t(i + 1)];
                }

                sampleCount_ = 29;
            }

            samples_[size_t(sampleCount_)] = {dragX_, dragY_, 0};
            sampleTimes_[size_t(sampleCount_)] = now;
            sampleCount_++;
        }
    }

    if ((touch & kTouchReleased) && (!travel_ || !popup_)) {
        // The release: the velocity of the last half second's samples, the inertia past 10 (100 at most)
        i32 n = 0;
        const f32 t = ai.TIME_Get();
        f32 sx = 0, sy = 0;

        if (0 < sampleCount_) {
            f32 earliest = t;
            for (i32 i = 0; i < sampleCount_ - 1; i++) {
                const f32 when = sampleTimes_[size_t(i)];
                if (t - when < 0.5f) {
                    n++;
                    sx += samples_[size_t(i + 1)].x - samples_[size_t(i)].x;
                    sy += samples_[size_t(i + 1)].y - samples_[size_t(i)].y;
                    if (when < earliest) earliest = when;
                }
            }

            const f32 inv = 1.0f / (t - earliest);
            core::Vec3 v{(1.0f / f32(n)) * sx * inv, (1.0f / f32(n)) * sy * inv, 0.0f};
            const f32 len = ai.MTH_VecNorm(&v);

            if (10.0f < ai.MTH_FloatAbs(len)) {
                if (100.0f < len) {
                    // (Its × 100 overwritten below by the normalised velocity × 6: known-bugs.md #183)
                    const f32 k = 1.0f / std::sqrt(v.y * v.y + v.x * v.x + v.z * v.z);
                    v = {k * v.x, k * v.y, k * v.z};
                    velocity_ = {v.x * 100.0f, v.y * 100.0f, v.z * 100.0f};
                }

                velocity_ = {v.x * 6.0f, v.y * 6.0f, v.z * 6.0f};
                inertia_ = true;
            }
        }

        sampleCount_ = 0;
    }

    if (dragging_ && !bottom && !bottomPress_) {
        // A drag past 10 pixels moves the scroll from its start
        core::Vec3 a{dragX_, dragY_, 0}, b = pressAt_;
        if (10.0f < ai.MTH_VecDistance(&a, &b)) {
            scrollX_ = (dragX_ - pressAt_.x) + dragFromX_;
            scrollY_ = (dragY_ - pressAt_.y) + dragFromY_;
            scrollKeep(dt);
        }
    }

    // Travelling, a press at the back button (the bottom left, x below 85.4 and y past 393.6): done
    // (+0xD0's 1) and the travel closed (0x102ACCF0)
    if (pressed_ && travel_ && !bottom && 393.6f < pressAt_.y && pressAt_.x < 85.4f) {
        flags_ |= 1;
        if (manager_) manager_->macroMapTravelClose();
    }

    if (!on_) return;
    selectTimer_ = ai.MTH_FloatBlend(selectTimer_, 50.0f, ai.TIME_GetDT() * 3.0f);
    if (!popup_) {
        if (!travel_) return;
        if (!dragging_) {
            // The stick (0x110) past 0.8 long with the timer past 20: one of eight directions (past 0.7)
            // other than the last, its first level of the navigation with a sewer flag
            core::Vec3 s{};
            if (!inputsAllowed() || !in->menuStick(&s) || std::sqrt(s.y * s.y + s.x * s.x + s.z * s.z) <= 0.8f) {
                stickDir_ = -1;
            } else if (20.0f < selectTimer_) {
                i32& d = stickDir_;
                if (0.7f < s.x && 0.7f < s.y && d != 1)
                    d = 1;
                else if (s.x < -0.7f && 0.7f < s.y && d != 7)
                    d = 7;
                else if (0.7f < s.x && s.y < -0.7f && d != 3)
                    d = 3;
                else if (s.x < -0.7f && s.y < -0.7f && d != 5)
                    d = 5;
                else if (0.7f < s.x && d != 2)
                    d = 2;
                else if (s.x < -0.7f && d != 6)
                    d = 6;
                else if (0.7f < s.y && d != 0)
                    d = 0;
                else if (s.y < -0.7f && d != 4)
                    d = 4;
                if (d != -1 && 0 <= selection_ && selection_ < kLevels) {
                    for (i8 l : macro_map::kNavigation[size_t(selection_)][size_t(d)]) {
                        if (l == -1 || !levels_[size_t(l)].sewer) continue;
                        if (l != selection_) {
                            selection_ = l;
                            selectTimer_ = 0;
                            moving_ = true;
                        }

                        break;
                    }
                }
            }

            if (!moving_) {
                stickDir_ = -1;
            } else {
                // The scroll moves to the selection's (500 a second, distance × 6.25 within 80)
                const f32 tx = macro_map::kScrolls[size_t(selection_)][0];
                const f32 ty = macro_map::kScrolls[size_t(selection_)][1];
                if (scrollX_ != tx || scrollY_ != ty) {
                    const f32 dy = ty - scrollY_, dx = tx - scrollX_;
                    const f32 dist = std::sqrt(dy * dy + dx * dx);
                    f32 speed = dist < 80.0f ? dist * 6.25f : 500.0f;

                    speed = speed * dt;
                    if (speed + 1.0f < dist) {
                        scrollX_ = dx * speed * (1.0f / dist) + scrollX_;
                        scrollY_ = dy * speed * (1.0f / dist) + scrollY_;
                    } else {
                        scrollX_ = tx;
                        scrollY_ = ty;
                        moving_ = false;
                    }
                }
            }
        }

        // E (0x103) on a discovered shortcut but the current place's: the popup for it
        const GameManager* gm = GameManager::instance();
        if (!gm || !gm->shortcutDiscovered(m_LevelToMapId[size_t(selection_)])) return;
        if (!inputsAllowed() || !in->menuPressed(0x103)) return;
        if (currentPlace_ == selection_) return;
        popupOpen(selection_, now);

        return;
    }

    // The popup: the stick picks yes or no (x past 0.7, the timer past 20; the notice 0xE)
    popupTimer_ = ai.MTH_FloatBlend(popupTimer_, 50.0f, ai.TIME_GetDT() * 3.0f);
    core::Vec3 s{};
    if (inputsAllowed() && in->menuStick(&s) && 0.8f < std::sqrt(s.y * s.y + s.x * s.x + s.z * s.z) &&
        20.0f < popupTimer_) {
        i32 c = popupChoice_;
        if (0.7f < s.x)
            c = popupChoice_ + 1;
        else if (s.x < -0.7f)
            c = popupChoice_ - 1;
        c = c < 0 ? 0 : (c > 1 ? 1 : c);
        if (c != popupChoice_) {
            popupTimer_ = 0;
            popupChoice_ = c;
            notice(0xE);  // 0x101CF150
        }
    }

    // E: yes travels, no closes it; Escape closes it
    if (inputsAllowed() && in->menuPressed(0x103)) {
        if (popupChoice_ == 0) {
            travelChoose();
            popupClose();
            return;
        }

        lastTap_ = now;
        popupNo();
        return;
    }

    if (ai.IO_KeyboardKeyJustPressed(0x1B) != 0) {
        lastTap_ = now;
        popupNo();
    }
}

}  // namespace rabbids
