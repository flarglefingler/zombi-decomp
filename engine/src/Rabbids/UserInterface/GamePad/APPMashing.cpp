#include "Rabbids/UserInterface/GamePad/APPMashing.h"

#include <cstdio>
#include <string>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Flow/Loading/LoadingKinds.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Reflection/Reflection.h"

// APPMashing (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   APPMashing.cpp                    (no class of its own)
//   APPMashing.cpp                     (no class of its own)

namespace Rabbids {

namespace {

constexpr u32 kPlayer = 1;  // FIRe's player 1

// The element's frame, played or not (0x10096440, the DLL's inline form)
void frameSet(HudElement& e, i32 frame, bool play) {
    if (e.frame() != frame || (e.flags() & 4) != (play ? 4u : 0u)) {
        e.frameSet(frame);
        e.flagsSet((e.flags() & ~4u) | (play ? 4u : 0u) | 8u);
    }
}

}  // namespace

APPMashing::APPMashing(const reflx::View& values) : DRCApplication(values) {
    // 0x1022F1D0: the bar's and the message's elements on FIRe's player 1 (0x101252B0)
    bar_ = std::make_unique<HudElement>("dps_mashing_bar", kPlayer);
    message_ = std::make_unique<HudElement>("dps_mashing_message", kPlayer);
}

APPMashing::~APPMashing() = default;

void APPMashing::setup(i32 mode, i32 presses, OBJ* target) {
    // 0x102304C0 retains an OBJ reference, not the object pointer.
    mode_ = mode;
    presses_ = presses;
    target_ = target ? g_AIFunctionTable->OBJ_ObjRefGet(target) : nullptr;
}

bool APPMashing::ready() {
    // 0x1022F4E0
    if (!DRCApplication::ready()) return false;  // 0x101CF0B0
    const PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!actor || !actor->inventory()) return false;  // (vt+0x12C's +0xDB0)
    Hud* hud = gameHud();                        // 0x100241F0 (the game manager's HUD, +0x508)
    hudDrc_ = hud ? hud->drcPart() : nullptr;          // (its +0xD8)
    if (!hudDrc_) return false;
    bar_->elementCreate();      // vt+0x14
    message_->elementCreate();
    presses_ = 3;
    timer_ = -1.0f;
    kit_ = object ? g_AIFunctionTable->OBJ_MDFGet(object, 0x16, 0) : nullptr;

    return true;
}

void APPMashing::displayMashEvent(bool on) {
    // displayMashEvent(on ? "1" : "0", the mode (L"%d"), "5", "4", the menu bank's file 5 entry 0xDF
    // (0x101CEDD0(1) -> 0x101CECC0(0xDF): its text, L"" without))
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = 5;
    s.txdRank = 0xDF;
    s.subRank = 0;
    const std::string mode = std::to_string(mode_), icon = s.text();
    const char* argv[5] = {on ? "1" : "0", mode.c_str(), "5", "4", icon.c_str()};
    fire->eventCall(kPlayer, "displayMashEvent", 5, argv);  // vt+0xC
}

void APPMashing::activeSet(bool on) {
    // 0x1022F5B0
    DRCApplication::activeSet(on);  // 0x101CF350
    PlayerManager* in = controller_;
    if (!on) {
        if (area_) area_->visibleSet(false);
        bar_->visibleSet(false);
        message_->visibleSet(false);
        displayMashEvent(false);
        area_.reset();  // (its vt+0: deleted)
        if (zone_ != 0x80) {
            if (in) in->zoneRemove(zone_);  // 0x10196BE0
            zone_ = 0x80;
        }

        mode_ = 0;
        presses_ = 3;
        return;
    }

    if (manager_) manager_->elementsShow(this);  // 0x102AF880
    started_ = false;
    timer_ = -1.0f;
    result_ = 0;
    displayMashEvent(true);
    area_ = std::make_unique<HudElement>("dps_mashing_area", kPlayer);
    area_->elementCreate();  // vt+0x14
    area_->placeRead();      // 0x101258C0: its size and place read (FIRe vt+0x94, vt+0x9C)

    // 0x10196AF0
    if (1 <= mode_ && mode_ <= 5 && in) zone_ = in->zoneAdd(0.29099998f, 0.36099997f, 0.73799998f, 0.60299999f);
    area_->visibleSet(true);
    frameSet(*bar_, 1, false);
    bar_->visibleSet(true);

    // The message at frame 1, played (flags 4 and 8 set)
    if (message_->frame() != 1 || !(message_->flags() & 4)) {
        message_->flagsSet(message_->flags() | 0xC);
        message_->frameSet(1);
    }

    message_->visibleSet(true);
    gauge_ = keyLast_ = touchLast_ = padLast_ = 1.0f;
}

void APPMashing::iconsUpdate() {
    // 0x1022F930
    if (on_) iconsShow(false);
}

void APPMashing::update(f32 dt) {
    // 0x1022FB10
    DRCApplication::update(dt);  // 0x101CF6E0
    iconsUpdate();                   // vt+0x64
    if (!on_) {
        if (wasOn_) wasOn_ = false;  // (0x101FFEF0: nothing)
        return;
    }

    if (!wasOn_) wasOn_ = true;
    PlayerManager* in = controller_;
    const bool asked = manager_ && manager_->askedIs(type_);  // 0x102ABF60
    if (!asked) {
        if (timer_ != -1.0f) {
            // The wait after the top: past 0.7 s, succeeded and closed (vt+0xA0); mode 1: its target's
            // manhole (0x1001E210 -> 0x10212C40) unlocked (0x101B3AB0).
            // Modes 2/3 add the eye or a dose through the inventory (0x101F3720).
            timer_ = timer_ + dt;
            if (0.7f < timer_) {
                result_ = 1;
                closingStart(dt);  // vt+0xA0
                timer_ = -1.0f;
                if (mode_ == 1) {
                    OBJ* target = target_ ? g_AIFunctionTable->SCR_ObjRefResolve(target_) : nullptr;
                    if (ShortcutLoading* s = target ? instanceOf<ShortcutLoading>(target) : nullptr) s->unlock();
                } else if (mode_ == 2 || mode_ == 3) {
                    if (AppInventory* inventory = manager_ ? manager_->inventory() : nullptr)
                        inventory->add(mode_ == 2 ? 0x217 : 0x1FB, Gear::Mat4::identity(), 1, 1);
                }
            }
        } else {
            const f32 before = gauge_;
            const f32 step = 50.0f / f32(f64(presses_));

            // Action 0x103's binding in the menus' set (the controller's +0xBC, with the pad's slot,
            // the sequence check 0x10288D60 and the set's mask), a key and pad button binding
            // (vtable 0x103194D0, made by 0x10005210): its keyboard source, the key held (vt+0x8,
            // 0x100051B0's key part of 0x10001A80) and changed (vt+0x10, 0x10005AD0: just pressed or
            // released), E; its pad source, the button held (vt+0x4, 0x10005160) and changed (vt+0xC,
            // 0x10005A60), A
            if (in && in->menuKeyPressed(0x103)) {
                if (keyLast_ == gauge_) gauge_ = step + gauge_;
                keyLast_ = gauge_;
            }

            if (in && in->menuPadPressed(0x103)) {
                if (padLast_ == gauge_) gauge_ = step + gauge_;
                padLast_ = gauge_;
            }

            // The touch's: pressed (+0x33A8's 8) in the area's zone (0x101CEFE0)
            if (in && (in->touchFlags() & 8) && zone_ < 0x80 && in->zonePressed(zone_)) {
                if (touchLast_ == gauge_) gauge_ = step + gauge_;
                touchLast_ = gauge_;
            }

            if (gauge_ <= before) {
                // No rise: down by 50 / 3 a second, at least 1; the sources' last gauges with it
                gauge_ = gauge_ - dt * 50.0f * 0.33333334f;
                if (gauge_ < 1.0f) gauge_ = 1.0f;
                if (gauge_ < keyLast_) keyLast_ = gauge_;
                if (gauge_ < padLast_) padLast_ = gauge_;
                if (gauge_ < touchLast_) touchLast_ = gauge_;
            } else {
                if (gauge_ < 50.0f) {
                    if (area_) frameSet(*area_, 2, true);
                } else {
                    // The top: the icons hidden, the gauge 50, the area at frame 0xD, the message at
                    // frame 1 and hidden, the wait started (mode 1: the manager's sound 0x28, 0x102ABF90)
                    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
                        fire->eventCall(kPlayer, "hideMashIconsEvent", 0, nullptr);
                    gauge_ = 50.0f;
                    if (area_) frameSet(*area_, 0xD, true);
                    frameSet(*message_, 1, false);
                    message_->visibleSet(false);
                    timer_ = 0.0f;
                    if (mode_ == 1 && manager_) manager_->soundPlay(0x28);
                }

                // Each rise: its kit's item by the mode at the game player's actor (SND_Play)
                if (player_) {
                    static const i32 kItems[6] = {-1, 1, 4, 5, 3, 2};
                    const i32 item = 1 <= mode_ && mode_ <= 5 ? kItems[mode_] : -1;
                    if (kit_ && item != -1 && player_->actor)
                        g_AIFunctionTable->SND_Play(kit_, item, player_->actor->object, 0);
                }
            }

            // The bar's frame: the gauge rounded (away from 0)
            const f32 g = gauge_ <= 0.0f ? gauge_ - 0.5f : gauge_ + 0.5f;
            frameSet(*bar_, i32(g), false);
        }
    }

    // (LAB_1023026B) The elements' updates, then the give-up
    if (area_) area_->update(dt);
    bar_->update(dt);
    message_->update(dt);
    giveUpInput(dt);
}

void APPMashing::giveUpInput(f32 dt) {
    // 0x1022F950
    PlayerManager* in = controller_;
    const bool q = in && in->menuPressed(0x119);
    const bool escape = g_AIFunctionTable->IO_KeyboardKeyJustPressed(0x1B) != 0;

    if (q || escape) {
        result_ = 2;
        closingStart(dt);  // vt+0xA0
    }

    // The close button (the manager's 0x102ABEA0(0, 0): the X, zone +0x5D0, released on it)
    if (manager_ && manager_->buttonReleased(0, 0)) {
        result_ = 2;
        closingStart(dt);  // vt+0xA0
    }
}

void APPMashing::closingPhase(f32 dt) {
    // 0x1022F3A0
    (void)dt;
    flags_ &= ~1u;
    if (manager_) manager_->mashingClose();  // 0x102ACD50
    if (mode_ == 1) {
        // The target's manhole (0x10212C40) told its generic action: 0x100002A succeeded, else 0x100002B
        OBJ* target = target_ ? g_AIFunctionTable->SCR_ObjRefResolve(target_) : nullptr;
        if (ShortcutLoading* s = target ? instanceOf<ShortcutLoading>(target) : nullptr)
            s->animToPlaySet(result_ == 1 ? 0x100002A : 0x100002B);  // (vt+0xF8)

        return;
    }

    if (mode_ == 2 || mode_ == 3) {
        OBJ* target = target_ ? g_AIFunctionTable->SCR_ObjRefResolve(target_) : nullptr;
        if (BunnyActor* zombie = target ? instanceOf<BunnyActor>(target) : nullptr)
            zombie->virucideExtractionResult(result_ == 1);  // 0x10096050 / 0x10096090
        return;
    }

    if (mode_ == 4 || mode_ == 5) {
        if (resultPointer_) *resultPointer_ = result_ == 1;
        flags_ |= 1u;
    }
}

AppSlider::AppSlider(const reflx::View& values) : DRCApplication(values) {
    // 0x10206190 with the reflected fields (0x10206200). ([I] m_templates isn't read: the slides
    // aren't mirrored)
    Tuning tuning(values, kClassName);
    m_ZombieMode = tuning.readBool("m_ZombieMode");
    m_TimeToDisplayZombie = tuning.readFloat("m_TimeToDisplayZombie");
    m_TimeToWaitDisplayingZombie = tuning.readFloat("m_TimeToWaitDisplayingZombie");
}

}  // namespace Rabbids
