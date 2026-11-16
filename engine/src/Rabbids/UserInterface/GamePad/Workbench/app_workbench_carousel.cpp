// rabbids::APPWorkbench's weapons' carousel: the strip at the top of the workbench's screen (FIRe's
// player 1, dps_carousel_weapon) with the weapons around the current one, its title, its switch by C
// and V or a tap on its sides (the mouse on PC) and its slide. As the DRC manager's carousel of the
// backpack's applications (Rabbids/UserInterface/GamePad/DrcManager/drc_manager_carousel.cpp), for the weapons. The current
// weapon (+0xF4) moves at the switch's start, the strip's (+0x318) at its end.
// docs/gameplay/workbench.md 4.
#include "Rabbids/UserInterface/GamePad/Workbench/app_workbench.h"

#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION

// (int) of a float: CVTTSS2SI, toward zero
i32 truncated(f32 v) { return i32(v); }

// 0x1021E990: the carousel's names by the table's index (English, in the DLL)
const char* carouselName(i32 index) {
    static const char* const kNames[13] = {"LgA1 Pistol",           "P226 Pistol",
                                           "Magnum Pistol",         "Double-Barrled Shotgun",
                                           "Model 870 Shotgun",     "My Tactical Shotgun",
                                           "Model 4 MK1 Carbine",   "Model 770 Carbine",
                                           "Hunting Crossbow",      "MP5 SD Sub-Machine Gun",
                                           "UMP45 Sub-Machine Gun", "AK-47 Assualt Rifle",
                                           "SA80a2 Assualt Rifle"};

    return 0 <= index && index < 13 ? kNames[index] : "";
}

// 0x1021EBC0: a weapon type's entry of the carousel's table (its icon)
i32 carouselIndex(i32 type) {
    switch (type) {
        case 2:
            return 4;
        case 4:
            return 8;
        case 0xB:
            return 10;
        case 0xC:
            return 9;
        case 0xD:
            return 2;
        case 0xE:
            return 1;
        case 0xF:
            return 3;
        case 0x10:
            return 5;
        case 0x11:
            return 6;
        case 0x12:
            return 7;
        case 0x13:
            return 0xB;
        case 0x14:
            return 0xC;
        default:
            return 0;
    }
}

}  // namespace

void APPWorkbench::weaponPrevious() {
    // 0x10220910: the current weapon one back (wrapping), both refreshes
    current_ -= 1;
    statsRefresh_ = kitsRefresh_ = true;
    if (current_ < 0) current_ = i32(weapons_.size()) - 1;
}

void APPWorkbench::weaponNext() {
    // 0x10220930
    current_ += 1;
    if (current_ == i32(weapons_.size())) current_ = 0;
    statsRefresh_ = kitsRefresh_ = true;
}

i32 APPWorkbench::carouselRight(i32 steps) {
    // 0x1021F6F0: with two weapons or more, the strip's weapon (+0x318) `steps` to the right
    // (wrapping), the asked one (+0x2D0) with it when they were the same
    const bool same = asked_ == carousel_;
    const i32 n = i32(weapons_.size());
    if (n < 2) return asked_;
    i32 i = 0;
    while (--steps > 0)
        if (n <= ++i) return i;
    const i32 v = (i + carousel_ + 1) % n;
    carousel_ = v;
    if (same) asked_ = v;

    return i;
}

void APPWorkbench::carouselLeft(i32 steps) {
    // 0x1021F760: `steps` to the left (each wrapping once)
    const i32 c = carousel_, n = i32(weapons_.size());
    if (n < 2) return;
    i32 k = 0, v = 0;
    while (true) {
        v = (carousel_ - k) - 1;
        if (v < 0) v += n;
        if (--steps < 1) break;
        if (n <= ++k) return;
    }

    carousel_ = v;
    if (asked_ == c) asked_ = v;
}

std::string APPWorkbench::carouselTitle(i32 i) const {
    // "%d - %ls" (0x102FDC20 into 0x104) of the table's entry i: its number (+0x20C) and the name of
    // its index (+0x208, 0x1021E990). The entry is the weapons' list's position, not its weapon's
    // (known-bugs.md #210)
    if (i < 0 || i >= 13) return " - ";
    const Icon& c = icons_[size_t(i)];

    return formatW(0x104, 0x103, "%d - %s", c.number, carouselName(c.index));
}

void APPWorkbench::carouselIconsSend(const std::array<i32, 7>& weapons, const std::string& title) const {
    // 0x1021F8B0: CarouselSetIconEvent on FIRe's player 1, each of the seven weapons' table text by its
    // type (0x1021EBC0, +0x202) and the title; with fewer than two weapons only the middle one, the
    // others "0"
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    const size_t n = weapons_.size();
    std::array<std::string, 8> texts;
    for (size_t u = 0; u < 8; u++) {
        const i32 w = weapons[u < 7 ? u : 6];
        const i32 type = 0 <= w && size_t(w) < n ? weapons_[size_t(w)].type : -1;
        const std::string& icon = icons_[size_t(carouselIndex(type))].text;

        if (u == 7)
            texts[u] = title;
        else if (n < 2)
            texts[u] = u == 3 ? icon : "0";
        else
            texts[u] = icon;
    }

    const char* argv[8];
    for (size_t i = 0; i < 8; i++) argv[i] = texts[i].c_str();
    fire->eventCall(kPlayer, "CarouselSetIconEvent", 8, argv);
}

void APPWorkbench::carouselStart() {
    // 0x10220720: a switch's start: the seven around the strip's weapon for the slide (to the left
    // four before it and two after, to the right two before and four after), sent with the asked
    // one's title, the slide 0; then the switch's first update skipped and the slide running (+0x2E4,
    // +0x2E5)
    const i32 n = i32(weapons_.size());
    const std::string title = carouselTitle(asked_);
    auto back = [n](i32 v) { return v < 0 ? v + n : v; };
    auto ahead = [n](i32 v) { return i32(u32(v + 1) % u32(n)); };
    const i32 c = carousel_;

    if (switching_ == 1 || switching_ == 2) {
        const i32 p1 = back(c - 1), p2 = back(p1 - 1), p3 = back(p2 - 1), p4 = back(p3 - 1);
        const i32 n1 = ahead(c), n2 = ahead(n1);
        neighbours_ = {p4, p3, p2, p1, c, n1, n2};
        carouselIconsSend(neighbours_, title);
        slide_ = 0;
    } else if (switching_ == -1 || switching_ == -2) {
        const i32 p1 = back(c - 1), p2 = back(p1 - 1);
        const i32 n1 = ahead(c), n2 = ahead(n1), n3 = ahead(n2), n4 = ahead(n3);
        neighbours_ = {p2, p1, c, n1, n2, n3, n4};
        carouselIconsSend(neighbours_, title);
        slide_ = 0;
    }

    switchSkip_ = true;
    sliding_ = true;
}

void APPWorkbench::carouselUpdate() {
    // 0x10220960
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (fire) {
        fire->movieElementSetVisible(kPlayer, carouselEl_, true);  // vt+0x74
        fire->movieElementSetPosXY(kPlayer, carouselEl_, 854.0f * 0.5f, 0.0f);  // vt+0x64
        if (carouselFrame_ != -1) fire->movieElementGotoFrame(kPlayer, carouselEl_, carouselFrame_, false);
    }

    carouselFrame_ = -1;
    if (switching_ != 0) {
        carouselSwitch();  // 0x10220D50
        return;
    }

    if (slideDone_) slide_ = 0;
    slideDone_ = false;
    if (sliding_) {
        // The slide's end: past the middle toward a side (0.5), on to it (1.1 at 40 a second, −1 at
        // 20), else back to the middle (at 20); once there (within 0.01), the strip moved one when
        // past 0.9 or below −0.9 (the touch's drag; on PC the slide stays 0)
        bool done;
        const f32 dt = ai.TIME_GetDT();
        if (0.5f < slide_) {
            slide_ = ai.MTH_FloatBlend(slide_, 1.1f, dt * 40.0f);
            done = -0.01f < slide_ - 1.0f;
        } else if (slide_ < -0.5f) {
            slide_ = ai.MTH_FloatBlend(slide_, -1.0f, dt * 20.0f);
            done = slide_ + 1.0f < 0.01f;
        } else {
            slide_ = ai.MTH_FloatBlend(slide_, 0.0f, dt * 20.0f);
            done = slide_ < 0.01f;
        }

        if (done) {
            field2DE_ = false;
            sliding_ = false;
            if (0.9f < slide_) {
                iconsSend_ = true;
                carouselLeft(1);
                movedLeft_ = true;
            } else if (slide_ < -0.9f) {
                iconsSend_ = true;
                carouselRight(1);
                movedRight_ = true;
            }

            slideDone_ = true;
        }
    }

    // The strip's frame (slide × 50 + 51, toward zero) and the title of the weapon it's nearest
    const i32 n = i32(weapons_.size());
    if (n == 0) return;  // (never: the on with no weapon asks the close, and the update stops)
    const i32 frame = truncated(slide_ * 50.0f + 51.0f);
    i32 titled;
    if (76 <= frame) {
        titled = carousel_ - 1;
        if (titled < 0) titled += n;
    } else if (frame < 26) {
        titled = i32(u32(carousel_ + 1) % u32(n));
    } else {
        titled = carousel_;
    }

    iconsSend_ = true;
    if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, frame, false);  // vt+0x84
    if (iconsSend_) {
        auto back = [n](i32 v) { return v < 0 ? v + n : v; };
        const i32 p1 = back(carousel_ - 1), p2 = back(p1 - 1), p3 = back(p2 - 1);
        const i32 n1 = i32(u32(carousel_ + 1) % u32(n)), n2 = i32(u32(n1 + 1) % u32(n)), n3 = i32(u32(n2 + 1) % u32(n));

        carouselIconsSend({p3, p2, p1, carousel_, n1, n2, n3}, carouselTitle(titled));
        iconsSend_ = false;
    }
}

void APPWorkbench::carouselSwitch() {
    // 0x10220D50: the slide to 1.1 (at 5 a second, 2.5 for two), at least 0; the strip's frame by it;
    // the title changed at its middle (each change skipping the next update, +0x2E4); past 1 the
    // strip's weapon moved, the switch over, the seven around it with its title, the frame 0x33 next
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (switchSkip_) {
        switchSkip_ = false;
        return;
    }

    const bool two = switching_ == 2 || switching_ == -2;
    slide_ = ai.MTH_FloatBlend(slide_, 1.1f, ai.TIME_GetDT() * (two ? 2.5f : 5.0f));
    slide_ = ai.MTH_FloatMax(slide_, 0.0f);
    if (slide_ <= 1.0f) {
        i32 frame = 0;
        auto title = [&](i32 neighbour) {
            carouselIconsSend(neighbours_, carouselTitle(neighbours_[size_t(neighbour)]));
            switchSkip_ = true;
        };

        switch (switching_) {
            case -2:
                frame = truncated(101.0f - slide_ * 100.0f);
                if (frame <= 0x4C && titleFar_) {
                    title(3);  // (+0x300)
                    titleFar_ = false;
                }

                if (frame <= 0x1A && titleNext_) {
                    title(4);  // (+0x304)
                    titleNext_ = false;
                }

                break;
            case -1:
                frame = truncated(101.0f - slide_ * 50.0f);
                if (frame <= 0x4C && titleNext_) {
                    title(3);
                    titleNext_ = false;
                }

                break;
            case 1:
                frame = truncated(slide_ * 50.0f + 1.0f);
                if (0x1A <= frame && titleNext_) {
                    title(3);
                    titleNext_ = false;
                }

                break;
            case 2:
                frame = truncated(slide_ * 100.0f + 1.0f);
                if (0x1A <= frame && titleFar_) {
                    title(3);
                    titleNext_ = false;  // (as the DLL: the far one's test, the next one's flag)
                }

                if (0x4C <= frame && titleFar_) {
                    title(2);  // (+0x2FC)
                    titleFar_ = false;
                }

                break;
            default:
                break;
        }

        if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, frame, false);
        return;
    }

    slide_ = ai.MTH_FloatMin(slide_, 1.0f);
    switch (switching_) {
        case -2:
            carouselRight(2);
            break;
        case -1:
            carouselRight(1);
            break;
        case 1:
            carouselLeft(1);
            break;
        case 2:
            carouselLeft(2);
            break;
        default:
            break;
    }

    switching_ = 0;
    slide_ = 0;
    const i32 n = i32(weapons_.size());
    auto back = [n](i32 v) { return v < 0 ? v + n : v; };
    const i32 p1 = back(carousel_ - 1), p2 = back(p1 - 1), p3 = back(p2 - 1);
    const i32 n1 = i32(u32(carousel_ + 1) % u32(n)), n2 = i32(u32(n1 + 1) % u32(n)), n3 = i32(u32(n2 + 1) % u32(n));

    carouselIconsSend({p3, p2, p1, carousel_, n1, n2, n3}, carouselTitle(carousel_));
    carouselFrame_ = 0x33;
}

void APPWorkbench::carouselInput(f32 dt) {
    // 0x102212B0: nothing with the popup up or fewer than two weapons
    (void)dt;
    PlayerManager* in = controller_;
    if (popup_ || weapons_.size() < 2 || !in || !player_) return;
    if (!(in->touchFlags() & 0x20) || switching_ != 0) {
        // C (0x11B) or V (0x11C) in the menus' set, with the pad's slot (+4), no switch nor slide: the
        // current weapon one back (C, the strip to the left) or on (V)
        if (player_->pad == -1) return;
        if (in->menuPressed(0x11B) && switching_ == 0 && !sliding_) {
            weaponPrevious();  // 0x10220910
            switching_ = 1;
        } else if (in->menuPressed(0x11C) && switching_ == 0 && !sliding_) {
            weaponNext();  // 0x10220930
            switching_ = -1;
        } else {
            return;
        }

        notice(0x11);  // 0x101CF150
        carouselStart();
        titleNext_ = true;
        return;
    }

    // A tap released on the strip's zone (+0x2D4) and pressed in it (0x101D3560, 0x10196CC0), no
    // slide: by its x on the GamePad's screen (0x10196D20) 0.54..0.62 one on, 0.62..0.7 two,
    // 0.38..0.46 one back, 0.3..0.38 two. (The press's distance, MTH_VecDistance, is read and not used)
    if (in->zoneReleased(carouselZone_) && in->zoneStartInside(carouselZone_) && !sliding_) {
        const f32 x = in->touchScreen().x;
        if (0.54f < x && x < 0.62f) {
            weaponNext();
            switching_ = -1;
        } else if (0.62f < x && x < 0.7f) {
            weaponNext();
            weaponNext();
            switching_ = -2;
            titleFar_ = true;
        } else if (0.38f < x && x < 0.46f) {
            weaponPrevious();
            switching_ = 1;
        } else if (0.3f < x && x < 0.38f) {
            weaponPrevious();
            weaponPrevious();
            switching_ = 2;
            titleFar_ = true;
        }

        if (switching_ != 0) {
            notice(0x11);
            carouselStart();
            titleNext_ = true;
        }
    }

    field2DE_ = false;
}

}  // namespace rabbids
