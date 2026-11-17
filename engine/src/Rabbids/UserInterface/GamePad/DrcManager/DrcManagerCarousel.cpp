// rabbids::DRCManager's carousel: the strip of the group-1 applications at the top of the GamePad's
// screen (FIRe player 2's dps_carousel), its title ("1 - MY RESOURCES") and its icons
// (CarouselSetIconEvent), the switch to the next or previous application by C and V or a tap on the
// strip, its fade (dps_fade_screen); the call buttons (dps_call, dps_call_back); and the close of a
// group-1 application by its keys (0x102AD320's first part). docs/gameplay/inventory.md 9.4, The
// carousel.
#include <cstdio>

#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

namespace Rabbids {

namespace {

constexpr u32 kPlayer = 2;  // FIRe's player 2: the GamePad's movie, HUD_COMMANDER

// (int) of a float: FISTP with the control word's 0xC00 (toward zero)
i32 truncated(f32 v) { return i32(i64(v)); }

}  // namespace

i32 DRCManager::groupOneNext(i32 type) const {
    // 0x102AAEC0
    for (i32 k = 0; k < kTypes; k++) {
        const i32 t = (type + 1 + k) % kTypes;
        if (entries_[size_t(t)].group == 1) return t;
    }

    return -1;
}

i32 DRCManager::groupOnePrevious(i32 type) const {
    // 0x102AAF20: one back each step, −1 wrapping to 0x20
    for (i32 k = 0; k <= 0x20; k++) {
        const i32 t = type - 1 < 0 ? type + 0x20 : type - 1;
        if (entries_[size_t(t)].group == 1) return t;
        type = type - 1;
    }

    return -1;
}

i32 DRCManager::groupOneCount() const {
    // 0x102AAE80
    i32 n = 0;
    for (const Entry& e : entries_)
        if (e.present && e.group == 1) n++;

    return n;
}

void DRCManager::carouselRight(i32 steps) {
    // 0x102AC0B0
    const i32 current = current_, asked = asked_;
    if (groupOneCount() < 2) return;
    for (i32 k = 0; k <= 0x20; k++) {
        const i32 t = (asked_ + 1 + k) % kTypes;
        if (entries_[size_t(t)].group == 1 && --steps < 1) {
            asked_ = t;
            if (current == asked) current_ = t;
            return;
        }
    }
}

void DRCManager::carouselLeft(i32 steps) {
    // 0x102AC150
    const i32 current = current_, asked = asked_;
    if (groupOneCount() < 2) return;
    for (i32 k = 0; k <= 0x20; k++) {
        const i32 back = asked_ - k;
        const i32 t = back - 1 < 0 ? back + 0x20 : back - 1;
        if (entries_[size_t(t)].group == 1 && --steps < 1) {
            asked_ = t;
            if (current == asked) current_ = t;
            return;
        }
    }
}

std::string DRCManager::carouselTitle(i32 type) const {
    // "%d - %ls" (0x102FDC20 into 0x104 characters): the entry's +0x18 and its application's
    // vt+0x68. [I] An entry with no instance here has no name: ""
    if (type < 0 || type >= kTypes) return "";
    const Entry& e = entries_[size_t(type)];
    char number[16];
    std::snprintf(number, sizeof number, "%d", e.groupIndex);

    return std::string(number) + " - " + (e.app ? e.app->name() : std::string());
}

void DRCManager::carouselIconsSend(const std::array<i32, 7>& types, const std::string& title) const {
    // 0x102AC1D0: each type's entry's icon (+0x0C, into 0x104 characters), then the title
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::array<std::string, 8> texts;
    for (size_t i = 0; i < 7; i++) {
        const i32 t = types[i];
        texts[i] = 0 <= t && t < kTypes ? entries_[size_t(t)].icon : std::string();
    }

    texts[7] = title;
    const char* argv[8];
    for (size_t i = 0; i < 8; i++) argv[i] = texts[i].c_str();
    fire->eventCall(kPlayer, "CarouselSetIconEvent", 8, argv);
}

void DRCManager::carouselNeighbours() {
    // 0x102AC690: the seven around the asked one for the slide (the current one's title)
    const std::string title = carouselTitle(current_);
    const i32 asked = asked_;
    if (switching_ == 1 || switching_ == 2) {
        // To the left: the strip slides right, the three before it and the three after it
        const i32 p1 = groupOnePrevious(asked), p2 = groupOnePrevious(p1), p3 = groupOnePrevious(p2);
        const i32 n1 = groupOneNext(asked), n2 = groupOneNext(n1);
        const i32 p4 = groupOnePrevious(p3);

        neighbours_ = {p4, p3, p2, p1, asked, n1, n2};
        carouselIconsSend(neighbours_, title);
        slide_ = 0;
    } else if (switching_ == -1 || switching_ == -2) {
        const i32 p1 = groupOnePrevious(asked), n1 = groupOneNext(asked), n2 = groupOneNext(n1);
        const i32 n3 = groupOneNext(n2), n4 = groupOneNext(n3), p2 = groupOnePrevious(p1);
        neighbours_ = {p2, p1, asked, n1, n2, n3, n4};
        carouselIconsSend(neighbours_, title);
        slide_ = 0;
    }

    switchSkip_ = true;  // (+0x5E4 and +0x5E5: one word, 0x101)
    sliding_ = true;
}

bool DRCManager::carouselShown() const {
    // 0x102AA860 (0x102ABF40: a request, +0x62B or +0x62A)
    if (current_ == -1) return false;
    const AppInventory* inv = inventory();
    if (current_ == kInventory) return inv && !inv->looting() && inv->dragged() == -1;
    if (current_ == kMacroMap) {
        // Neither travelling nor in the quick view (its +0x8B4, +0x8B5)
        const APPMacroMap* map = macroMap();
        return map && !map->travel() && !map->quickView();
    }

    if (current_ != kQuestItems && entries_[size_t(current_)].group != 1) {
        const bool request = open_ || close_;
        if (request && asked_ == kInventory) return !(inv && inv->looting());
        if (!request) return false;
        return entries_[size_t(asked_)].group == 1;
    }

    return true;
}

bool DRCManager::carouselUsable() const {
    // 0x102ABD50
    if (!currentGroupOne()) return false;
    const i32 type = entries_[size_t(current_)].type;
    if (type == kInventory) {
        const AppInventory* inv = inventory();
        return !(inv && inv->looting());
    }

    if (type != kMacroMap) return true;

    // The macro map's: neither travelling nor in the quick view (+0x8B4, +0x8B5)
    const APPMacroMap* map = macroMap();
    return map && !map->travel() && !map->quickView();
}

void DRCManager::soundPlay(i32 item) {
    // 0x102ABF90: the game player's actor (vt+0x12C(4, ...)) and its camera (0x100DF330(4))
    const CAM_PlayableActorCamera* cam = player_ ? player_->camera() : nullptr;
    sounds_.playItem(item, false, cam ? cam->object : nullptr, 0, false, i64(0xFFFFFFFFu));  // 0x1003A180
}

void DRCManager::callButtonsUpdate() {
    // 0x102AE350
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const bool usable = groupOneMayOpen();  // 0x102AA490
    const bool request = close_ || open_ || touchClose_ || touchOpen_;
    const bool minimapOn = entries_[kMiniMap].on();  // (+0x188's +0xA4)

    callShown_ = usable && (minimapOn || request);

    // (The game flags' bit 6, the versus modes': [I] 0)
    if (callShown_ && hasBackpack_) {
        if (ai.MTH_FloatNullEpsilon(callAlpha_ - 1.0f) == 0) {
            callAlpha_ = ai.MTH_FloatBlend(callAlpha_, 1.0f, ai.TIME_GetDT() * 15.0f);
            if (fire) fire->movieElementSetAlpha(kPlayer, callEl_, callAlpha_);
        }

        if (fire) fire->movieElementSetPosXY(kPlayer, callEl_, 427.0f, 480.0f);
    } else {
        f32 alpha = 0;

        // The macro map current travelling (its +0x8B4), or its quick view asked (+0x6C2)
        const bool travelling = current_ == kMacroMap && macroMap() && macroMap()->travel();
        const bool off = !hasBackpack_ || !usable || travelling || quickViewAsked_ || current_ == 0x12 ||
                         current_ == 0x11 || current_ == 0x1F;

        if (off) {
            callAlpha_ = 0;
        } else {
            if (ai.MTH_FloatNullEpsilon(callAlpha_ - 0.2f) != 0) goto back;
            callAlpha_ = ai.MTH_FloatBlend(callAlpha_, 0.2f, ai.TIME_GetDT() * 15.0f);
            alpha = callAlpha_;
        }

        if (fire) fire->movieElementSetAlpha(kPlayer, callEl_, alpha);
    }
back:
    // dps_call_back and its text: the minimap off or a request (and neither +0x6C2 nor +0x6C1)
    if (fire) {
        const bool back = (!minimapOn || request) && !quickViewAsked_ && !travelAsked_;
        fire->movieElementSetVisible(kPlayer, callBackEl_, back);
        fire->movieElementSetVisible(kPlayer, callBackTxtEl_, back);
        if (back) fire->movieElementSetPosXY(kPlayer, callBackEl_, 427.0f, 480.0f);

        // The strip
        const bool shown = carouselShown();
        fire->movieElementSetVisible(kPlayer, carouselEl_, shown);
        if (shown) fire->movieElementSetPosXY(kPlayer, carouselEl_, 427.0f, 0.0f);
    }

    // The events' last two pairs moved on (as the update's end does them again)
    for (u32 set : {0x2000u, 0x20000u}) {
        const u32 seen = set << 2;
        events_ &= ~(seen | (seen << 1));
        if (events_ & set) events_ = (events_ & ~set) | seen;
        if (events_ & (set << 1)) events_ = (events_ & ~(set << 1)) | (seen << 1);
    }
}

void DRCManager::carouselInput() {
    // 0x102AEA00's carousel part
    if (!currentGroupOne() || !controller_) return;
    if (const DRCApplication* app = entries_[size_t(current_)].app; app && app->vtA4()) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if ((controller_->touchFlags() & 0x20) && carouselUsable() && switching_ == 0) {
        // A tap on the strip: released on its zone, pressed there, not past 0.05 (its press's place
        // +0x3374 to the position +0x2C68), the strip not sliding
        const u32 strip = zones_[kZoneStrip];
        if (controller_->zoneReleased(strip) && controller_->zoneStartInside(strip) && !sliding_) {
            Gear::Vec3 start = controller_->touchStart(), at = controller_->touchPosition();
            if (ai.MTH_VecDistance(&start, &at) < 0.05f) {
                const f32 x = controller_->touchScreen().x;  // 0x10196D20
                if (0.54f < x && x < 0.62f) {
                    switching_ = -1;
                } else if (0.62f < x && x < 0.7f) {
                    switching_ = -2;
                    titleFar_ = true;
                } else if (0.38f < x && x < 0.46f) {
                    switching_ = 1;
                } else if (0.3f < x && x < 0.38f) {
                    switching_ = 2;
                    titleFar_ = true;
                }

                if (switching_ != 0) {
                    soundPlay(0x11);
                    carouselNeighbours();
                    titleNext_ = true;
                }
            }
        }

        fadeOn_ = false;
        return;
    }

    // C (0x11B) or V (0x11C), with a pad's slot (+4) and the menus' set (and its mask: [I] T81)
    if (!player_ || player_->pad == -1) return;
    if (switching_ != 0 || sliding_) return;
    if (controller_->menuPressed(0x11B)) {
        switching_ = 1;
    } else if (controller_->menuPressed(0x11C)) {
        switching_ = -1;
    } else {
        return;
    }

    soundPlay(0x11);
    carouselNeighbours();
    titleNext_ = true;
}

void DRCManager::carouselSwitch() {
    // 0x102ADA50
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const i64 one = ai.MTH_IntAbs(switching_);

    if (switchSkip_) {
        switchSkip_ = false;
        return;
    }

    // The fade up to 99
    fade_ = ai.MTH_FloatBlend(fade_, 110.0f, ai.TIME_GetDT() * (one == 1 ? 10.0f : 5.0f));
    f32 f = fade_ < 0.0f ? 0.0f : fade_;
    if (99.0f - fade_ < 0.0f) f = 99.0f;
    fade_ = f;
    if (fire) {
        fire->movieElementGotoFrame(kPlayer, fadeEl_, truncated(f) + 1, false);
        fire->movieElementSetVisible(kPlayer, fadeEl_, true);
    }

    // The slide to 1.1
    const bool two = switching_ == 2 || switching_ == -2;
    slide_ = ai.MTH_FloatBlend(slide_, 1.1f, ai.TIME_GetDT() * (two ? 5.125f : 12.5f));
    slide_ = ai.MTH_FloatMax(slide_, 0.0f);
    if (slide_ <= 1.0f) {
        i32 frame = 0;
        const auto title = [&](i32 type) { carouselIconsSend(neighbours_, carouselTitle(type)); };
        switch (switching_) {
            case 1:
                frame = truncated(slide_ * 50.0f + 1.0f);
                if (frame < 0x1A) break;
                if (titleNext_) {
                    title(neighbours_[3]);  // (+0x600)
                    titleNext_ = false;
                }

                break;
            case 2:
                frame = truncated(slide_ * 100.0f + 1.0f);
                if (0x19 < frame && titleFar_) {
                    title(neighbours_[3]);
                    titleNext_ = false;
                }

                if (0x4B < frame && titleFar_) {
                    title(neighbours_[2]);  // (+0x5FC)
                    titleFar_ = false;
                }

                break;
            case -2:
                frame = truncated(101.0f - slide_ * 100.0f);
                if (frame < 0x4D && titleFar_) {
                    title(neighbours_[3]);
                    titleFar_ = false;
                }

                if (frame <= 0x1A && titleNext_) {
                    title(neighbours_[4]);  // (+0x604)
                    titleNext_ = false;
                }

                break;
            case -1:
                frame = truncated(101.0f - slide_ * 50.0f);
                if (0x4C < frame) break;
                if (titleNext_) {
                    title(neighbours_[3]);
                    titleNext_ = false;
                }

                break;
            default:
                break;
        }

        if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, frame, false);
        return;
    }

    // Past 1: the asked (and current) one moved, the switch over, the strip's middle next
    slide_ = ai.MTH_FloatMin(slide_, 1.0f);
    switch (switching_) {
        case 1:
            carouselLeft(1);
            break;
        case 2:
            carouselLeft(2);
            break;
        case -2:
            carouselRight(2);
            break;
        case -1:
            carouselRight(1);
            break;
        default:
            break;
    }

    const i32 asked = asked_;
    switching_ = 0;
    slide_ = 0;
    const i32 p1 = groupOnePrevious(asked), p2 = groupOnePrevious(p1), p3 = groupOnePrevious(p2);
    const i32 n1 = groupOneNext(asked), n2 = groupOneNext(n1), n3 = groupOneNext(n2);
    carouselIconsSend({p3, p2, p1, asked_, n1, n2, n3}, carouselTitle(asked_));
    carouselFrame_ = 0x33;
}

void DRCManager::fadeRestore() {
    // 0x101DB420: unlike carouselSwitch, this writes frame 99 without adding one.
    fade_ = 99.0f;
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        fire->movieElementSetVisible(kPlayer, fadeEl_, true);
        fire->movieElementGotoFrame(kPlayer, fadeEl_, 99, false);
    }
}

void DRCManager::carouselUpdate() {
    // 0x102AD320
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (carouselFrame_ != -1) {
        if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, carouselFrame_, false);
        carouselFrame_ = -1;
    }

    if (switching_ != 0) {
        carouselSwitch();
        return;
    }

    // The close: a group-1 application current (the macro map neither in its quick view nor travelling,
    // +0x8B5 / +0x8B6), the game player and its controller
    const APPMacroMap* map = current_ == kMacroMap ? macroMap() : nullptr;
    const bool mapBusy = current_ == kMacroMap && (!map || map->quickView() || map->travelling());
    if (currentGroupOne() && !mapBusy && player_ && controller_) {
        bool still = false;
        if (const PlayableActor* actor = player_->actor; actor && actor->object)
            still = actor->fallReference() - actor->object->posGet().z < 0.05f;
        const bool escape = ai.IO_KeyboardKeyJustPressed(0x1B) != 0;

        // (The macro map's popup shown or closed this frame, 0x10214850 / 0x10217C20: no close)
        if ((controller_->menuPressed(0x119) || controller_->menuPressed(0x11A) || escape || !still) &&
            !(map && (map->popupShown() || map->popupClosed()))) {
            if (loot_trace::on()) {
                const PlayableActor* actor = player_->actor;
                loot_trace::line("carousel closes application %d: key 0x119 %d key 0x11A %d escape %d not-still %d "
                                 "(fall reference %.3f feet z %.3f)",
                                 current_, controller_->menuPressed(0x119) ? 1 : 0,
                                 controller_->menuPressed(0x11A) ? 1 : 0, escape ? 1 : 0, still ? 0 : 1,
                                 actor ? f64(actor->fallReference()) : 0.0,
                                 actor && actor->object ? f64(actor->object->posGet().z) : 0.0);
            }

            close(entries_[size_t(current_)].type);  // 0x102AA5F0
        }
    }

    // The fade (+0x5DC never set: down to 0 at 5 a second)
    bool fadeShown = true;
    if (!fadeOn_) {
        fade_ = ai.MTH_FloatBlend(fade_, 0.0f, ai.TIME_GetDT() * 5.0f);
        if (fire) fire->movieElementGotoFrame(kPlayer, fadeEl_, truncated(fade_) + 1, false);
        fadeShown = ai.MTH_FloatNullEpsilon(fade_) == 0;
    } else {
        const i64 one = ai.MTH_IntAbs(switching_);
        fade_ = ai.MTH_FloatBlend(fade_, 110.0f, ai.TIME_GetDT() * (one == 1 ? 10.0f : 5.0f));
        f32 f = fade_ < 0.0f ? 0.0f : fade_;
        if (99.0f - fade_ < 0.0f) f = 99.0f;
        fade_ = f;
        if (fire) fire->movieElementGotoFrame(kPlayer, fadeEl_, truncated(f) + 1, false);
    }

    if (fire) fire->movieElementSetVisible(kPlayer, fadeEl_, fadeShown);
    if (slideDone_) {
        slide_ = 0;
        if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, 0x33, false);
    }

    slideDone_ = false;
    if (!currentGroupOne() && !open_ && !close_) return;
    if (sliding_) {
        // The slide's end (+0x5B4 is 0 here: the switch's start and end leave it so; the touch's
        // drag that would move it isn't the PC's)
        f32 left;
        bool past;
        if (slide_ <= 0.5f) {
            if (-0.5f <= slide_) {
                slide_ = ai.MTH_FloatBlend(slide_, 0.0f, ai.TIME_GetDT() * 5.0f);
                left = slide_;
            } else {
                slide_ = ai.MTH_FloatBlend(slide_, -1.0f, ai.TIME_GetDT() * 5.0f);
                left = slide_ + 1.0f;
            }

            past = 0.01f < left || left == 0.01f;
        } else {
            slide_ = ai.MTH_FloatBlend(slide_, 1.1f, ai.TIME_GetDT() * 10.0f);
            past = slide_ - 1.0f < -0.01f || slide_ - 1.0f == -0.01f;
        }

        if (!past) {
            fadeOn_ = false;
            sliding_ = false;
            if (0.9f < slide_) {
                iconsSend_ = true;
                carouselLeft(1);
                swipeLeft_ = true;
            } else if (slide_ < -0.9f) {
                iconsSend_ = true;
                carouselRight(1);
                swipeRight_ = true;
            }

            slideDone_ = true;
        }
    }

    // The strip's frame by the slide, the title of the one under its middle
    const i32 frame = truncated(slide_ * 50.0f + 51.0f);
    i32 shown = asked_;
    if (frame < 0x4C) {
        if (frame <= 0x19) shown = groupOneNext(asked_);
    } else {
        shown = groupOnePrevious(asked_);
    }

    iconsSend_ = true;
    if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, frame, false);
    if (iconsSend_) {
        const i32 p1 = groupOnePrevious(asked_), p2 = groupOnePrevious(p1), p3 = groupOnePrevious(p2);
        const i32 n1 = groupOneNext(asked_), n2 = groupOneNext(n1), n3 = groupOneNext(n2);
        carouselIconsSend({p3, p2, p1, asked_, n1, n2, n3}, carouselTitle(shown));
        iconsSend_ = false;
    }
}

}  // namespace Rabbids
