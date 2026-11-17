#include "Rabbids/Gameplay/Doors/DoorBlocker.h"

#include <algorithm>

#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPDigicode.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

DoorBlocker::DoorBlocker(const reflx::View& values) {
    // 0x1016BDC0 with the reflected fields (0x1016E730)
    Tuning tuning(values, "rabbids::DoorBlocker");
    m_IsEnable = tuning.readInt("m_IsEnable");
    on_ = tuning.readBool("m_IsOn");
    m_LockType = tuning.readInt("m_LockType");
    m_InventoryItem = tuning.readInt("m_InventoryItem");
    m_UseOneTime = tuning.readBool("m_UseOneTime");
    m_Overtime = tuning.readFloat("m_Overtime");
    m_OvertimeApplicationDRC = tuning.readFloat("m_OvertimeApplicationDRC");
    m_CommodeSide = tuning.readInt("m_CommodeSide");
    m_CommodeDistance = tuning.readFloat("m_CommodeDistance");
    m_CommodeSynchroOffset = tuning.readFloat("m_CommodeSynchroOffset");
    m_templateID = tuning.readInt("m_templateID");
    digicodeUnlockNumber_ = tuning.readInt("m_Digicode_UnlockNumber");

    // m_Visual (rabbids::DoorBlocker::BlockerStruct), stored as a one-element array
    reflx::View visual = values.structField("m_Visual");
    if (!visual.valid() && values.arraySize("m_Visual") > 0) visual = values.element("m_Visual", 0);
    blockerKey_ = visual.keyField("m_Blocker").value_or(0);
    visualPosition_ = visual.vec3Field("m_Position").value_or(Gear::Vec3{});
    destroyedKey_ = visual.keyField("m_DestroyedBlocker").value_or(0);
    callback_ = std::make_unique<InteractiveCallback>(values.structField("m_LockUnlockCallback"));
    m_Text_Lock = StringStruct(values, "m_Text_Lock");
    m_Text_Unlock = StringStruct(values, "m_Text_Unlock");
    m_Text_FailUnlock = StringStruct(values, "m_Text_FailUnlock");
    for (size_t i = 0, n = values.arraySize("trig_exec_lock"); i < n; ++i)
        lockExec_.emplace_back(values.element("trig_exec_lock", i));
    for (size_t i = 0, n = values.arraySize("trig_exec_unlock"); i < n; ++i)
        unlockExec_.emplace_back(values.element("trig_exec_unlock", i));
    m_PrepperHack_trigTest = ai::Trigger(values.structField("m_PrepperHack_trigTest"));
    m_PrepperHack_dialogInit = tuning.readInt("m_PrepperHack_dialogInit");
    m_PrepperHack_dialogEnd = tuning.readInt("m_PrepperHack_dialogEnd");
}

void DoorBlocker::init(MDF* owner) {
    // 0x1016E250
    m_PrepperHack_trigTest.bind(owner);
    for (ai::Trigger& trigger : lockExec_) trigger.bind(owner);
    for (ai::Trigger& trigger : unlockExec_) trigger.bind(owner);
    InteractiveCallback& cb = *callback_;

    // The callback on the door's object: its AI modifier none (+0x128), its object and initial
    // frame the door's (0x1015E270), its reset (vt+0x10); the begin and activation delegates
    // (+0x290 0x1016D660, +0x2A0 0x1016D960). (The commode's push never activates it: behaviour 0x4C
    // ends the use itself)
    cb.objectSet(door_, nullptr);
    cb.reset();
    cb.beginCheckSet([this](Player* p) { return beginCheck(p); });
    cb.activationSet([this] { activation(); });
    initialOn_ = on_;  // +0x3E6
    tries_ = 0;        // +0x444
    cb.textSet(on_ ? m_Text_Unlock : m_Text_Lock);  // 0x10098A10
    succeeded_ = false;  // +0x3D5
    used_ = false;       // +0x3E0 (u16, with +0x3E1)
    f3E3_ = false;       // +0x3E3 (u16 0x100: +0x3E4 set)

    placePending_ = true;
    usedOnce_ = false;  // +0x3E5
    onPosition_ = offPosition_ = Gear::Vec3{};
    restoredMoved_ = false;
    m_AnimToPlay = cb.genericAction();  // vt+0xB0
    if (m_LockType == 4) {
        // The damage cleared (+0x3FC; +0x3E8..+0x3F4 too: [I] what reads them isn't traced); of the
        // planks' visual modifiers only the second rendered
        damageBase_ = 0.0f;
        visualSet(0, false);
        visualSet(1, true);
        visualSet(2, false);
        visualSet(3, false);

        // m_Visual.m_Position: 1.5 high, ±0.02 across by its sign
        visualPosition_.z = 1.5f;
        visualPosition_.y = (visualPosition_.y < 0.0f ? -1.0f : 1.0f) * 0.02f;

        // On: the removal's generic action in the third person (cb vt+0xF8, +0x34)
        if (on_) {
            cb.genericActionSet(0x1000035);
            cb.needToUseThirdPersonViewSet(true);
        } else {
            cb.needToUseThirdPersonViewSet(false);
        }

        cb.exclusionAdd(blocker());  // 0x10161350
        cb.cameraModeDefaultSet(0);  // +0x48 (cb+0x48)
        if (cb.camera().mode != 4) cb.cameraModeSet(-1);  // +0x6C
    } else if (m_LockType == 6) {
        cb.cameraModeDefaultSet(0);
        if (cb.camera().mode != 4) cb.cameraModeSet(-1);
        if (OBJ* b = blocker()) cb.exclusionAdd(b);
    }

    hackWait_ = -1.0f;               // +0x438
    hackArmed_ = hackDone_ = false;  // +0x43C (u16)
}

bool DoorBlocker::active() const {
    // 0x1016CFE0
    if (m_LockType == 0) return false;
    if (m_LockType == 5) return m_IsEnable != 0 && !restoredMoved_;
    return m_IsEnable != 0;
}

bool DoorBlocker::saveUnlocked() const {
    // 0x1016DE20: the saved bit is derived from the blocker type and its current state.
    if (m_LockType != 5) return m_LockType == 0 || m_IsEnable == 0 || !on_;
    if ((m_IsEnable == 0 || restoredMoved_) && !restoredMoved_) return false;
    return initialOn_ != on_;
}

void DoorBlocker::saveUnlockedRestore(bool unlocked) {
    // 0x1016D600: zero is a no-op; one releases a blocker, with the commode's moved state.
    if (!unlocked) return;
    if (m_LockType != 4) {
        if (m_LockType == 5) {
            m_IsEnable = 1;
            onSet(!initialOn_);
            restoredMoved_ = !initialOn_;
            return;
        }

        m_IsEnable = 0;
    }

    onSet(false);
}

OBJ* DoorBlocker::blocker() const {
    // (the reference resolved once, as the engine resolves it at load in the original)
    if (!blockerResolved_) {
        blocker_ = blockerKey_ ? g_ai_EngineInterface->levelObjectGet(blockerKey_) : nullptr;
        blockerResolved_ = true;
    }

    return blocker_;
}

OBJ* DoorBlocker::destroyedBlocker() const {
    if (!destroyedResolved_) {
        destroyed_ = destroyedKey_ ? g_ai_EngineInterface->levelObjectGet(destroyedKey_) : nullptr;
        destroyedResolved_ = true;
    }

    return destroyed_;
}

Door* DoorBlocker::door() const { return door_ ? instanceOf<Door>(door_) : nullptr; }

void DoorBlocker::visualOff() {
    // 0x1016D5A0
    if (OBJ* b = blocker()) {
        g_AIFunctionTable->OBJ_ControlApplySet(b, 0);
        g_AIFunctionTable->OBJ_ControlRenderSet(b, 0);
    }
}

void DoorBlocker::onSet(bool on) {
    // 0x1016DE80: the changed state runs its trigger list before storing m_IsOn.
    if (on_ != on) {
        if (!on_) {
            callback_->textSet(m_Text_Unlock);
            for (const ai::Trigger& trigger : lockExec_)
                if (trigger.hasMethod()) trigger.run();
        } else {
            usedOnce_ = true;               // +0x3E5
            callback_->textSet(m_Text_Lock);
            for (const ai::Trigger& trigger : unlockExec_)
                if (trigger.hasMethod()) trigger.run();
        }
    }

    on_ = on;
    placePending_ = true;  // +0x3E4
}

bool DoorBlocker::beginCheck(Player* player) {
    // 0x1016D660: the tool check selects the entry action and whether to walk into third person.
    tries_ = 2;
    if (m_LockType == 4) return barricadeBegin(player);
    if (m_LockType == 3 || m_LockType == 9) {
        const DRCManager* drc = DRCManager::instance();
        const AppInventory* inv = drc ? drc->inventory() : nullptr;
        const bool available = m_LockType == 9 || (inv && inv->countOf(0x1F8) > 0);
        const u32 action = available ? (m_LockType == 3 ? 0x1000001u : 0x100003Du) : 0;

        callback_->genericActionSet(action);
        callback_->savedActionSet(action);
        callback_->needToUseThirdPersonViewSet(available);
        callback_->reachPositionSet(available);
    }

    return true;
}

bool DoorBlocker::barricadeBegin(Player* player) {
    // 0x1016D660's type 4
    InteractiveCallback& cb = *callback_;
    const DRCManager* drc = DRCManager::instance();
    AppInventory* inv = drc ? drc->inventory() : nullptr;  // 0x102AABF0(0xC)

    if (!on_) {
        // Nailing: no generic action (vt+0xF8, vt+0xFC), first person, not walked to (cb+0xE0);
        // the hammer, then a plank
        cb.genericActionSet(0);
        cb.savedActionSet(0);
        cb.needToUseThirdPersonViewSet(false);
        cb.reachPositionSet(false);
        if (!inv || inv->countOf(0x1FF) < 1) {  // 0x101F6E30
            refuse(player, 0x21);
            return false;
        }

        if (0 < inv->countOf(0x207)) return true;
        refuse(player, 0x20);
        return false;
    }

    // Removing: with the hammer, the removal's generic action (0x1000035) in the third person,
    // walked to
    if (inv && 0 < inv->countOf(0x1FF)) {
        cb.genericActionSet(0x1000035);
        cb.savedActionSet(0x1000035);
        cb.needToUseThirdPersonViewSet(true);
        cb.reachPositionSet(true);

        return true;
    }

    cb.genericActionSet(0);
    cb.savedActionSet(0);
    cb.needToUseThirdPersonViewSet(false);
    cb.reachPositionSet(false);
    refuse(player, 0x21);

    return false;
}

void DoorBlocker::refuse(Player* player, i32 rank) {
    // 0x1016D660's text: {the players list's +0x1000, file 7, rank, 0} shown 1.5 s with the player as
    // the callback's user (+0xA8) for the while
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = 7;
    s.txdRank = rank;
    s.subRank = 0;
    InteractiveCallback& cb = *callback_;
    cb.userSet(player);
    cb.timedTextShow(s, 1.5f);  // 0x1015DF70
    cb.userSet(nullptr);
}

void DoorBlocker::visualSet(i32 index, bool on) {
    // 0x1016E1F0
    OBJ* b = blocker();
    if (!b) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (MDF* m = ai.OBJ_MDFGet(b, 3, i64(index))) ai.MDF_ControlRenderSet(m, on ? 1 : 0);
}

void DoorBlocker::damage(f32 doorDamage) {
    // 0x1016D1D0
    if (m_LockType != 4) return;
    if (!on_) {
        damageBase_ = doorDamage;
        return;
    }

    const f32 d = doorDamage - damageBase_;
    if (m_Overtime < d && damageStage_ == 2) {
        damageStage_ = 3;
        damageShow(3);
    } else if (m_Overtime * 0.66f < d && damageStage_ == 1) {
        damageStage_ = 2;
        damageShow(2);
    } else if (m_Overtime * 0.33f < d && damageStage_ == 0) {
        damageStage_ = 1;
        damageShow(1);
    }
}

void DoorBlocker::damageShow(i32 stage) {
    // 0x1016D2E0: the dusts' objects loaded once (DAT_103769B8..C0, ai::EngineInterface vt+0x18:
    // [I] through its stand-in, docs/deviations.md T9)
    static OBJ* dust[3] = {};
    static const u32 kDust[3] = {0x7A300179u, 0x7A30017Au, 0x7A30017Bu};  // VFX_Dust_WoodPlank_Step1..3
    for (int i = 0; i < 3; i++)
        if (!dust[i]) dust[i] = g_ai_EngineInterface->objectGet(kDust[i]);
    OBJ* tpl = nullptr;
    if (stage == 1 || stage == 2) {
        tpl = dust[stage - 1];
        visualSet(0, false);
        visualSet(1, false);
        visualSet(2, true);
        visualSet(3, false);
    } else if (stage == 3) {
        tpl = dust[2];
        visualSet(0, false);
        visualSet(1, false);
        visualSet(2, false);
        visualSet(3, true);
    }

    OBJ* b = blocker();
    if (!b || !tpl) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 at = b->posGet();
    OBJ* copy = ai.OBJ_DuplicatePosSet(tpl, &at);

    ai.OBJ_ControlApplySet(copy, 1);
    ai.OBJ_ControlRenderSet(copy, 1);
}

void DoorBlocker::burst() {
    // 0x1016D010
    if (OBJ* b = blocker()) {
        g_AIFunctionTable->OBJ_ControlApplySet(b, 0);
        g_AIFunctionTable->OBJ_ControlRenderSet(b, 0);
    }

    damageShow(3);
    onSet(false);  // 0x1016DE80
}

void DoorBlocker::barricadeShow() {
    // 0x1016CE60
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* b = blocker();
    if (!b) return;
    ai.OBJ_ControlApplySet(b, 1);
    ai.OBJ_ControlRenderSet(b, 1);
    for (i64 i = 0; i < 4; i++)
        if (MDF* m = ai.OBJ_MDFGet(b, 3, i)) ai.MDF_ControlRenderSet(m, i == 1 ? 1 : 0);
}

void DoorBlocker::useEnd(bool succeeded) {
    // 0x1016E110
    if (!succeeded) return;
    onSet(!on_);  // 0x1016DE80
    switch (m_LockType) {
        case 3:
        case 7:
        case 8:
        case 9:
        case 10: {
            Door* d = door_ ? instanceOf<Door>(door_) : nullptr;  // 0x100A6800 on +0x3D8
            if (!d) return;
            d->padlocksSet(on_);  // 0x1016E020
            if (!on_) {
                d->lockOpen(user_);  // 0x10156000(+0x3DC, 0, 1, 0)
                user_ = nullptr;
            }

            if (m_LockType == 7 || m_LockType == 9) d->locksOff();  // 0x10155F40
            return;
        }
        case 4:
            if (Door* d = door_ ? instanceOf<Door>(door_) : nullptr) d->barricadesSet(on_);  // 0x1016DF50
            return;
        default:
            return;
    }
}

void DoorBlocker::update(f32 dt) {
    // 0x1016C0C0 (vt+0x48): every type runs the callback's update, the visual's placement, the
    // minigame results, the use's end and its failure text; the hack's wait runs at the end. (Types 8
    // and 10 were left out: their callbacks were never updated, so never registered nor offered, and
    // a door they lock could not be tried.)
    {
        tries_ = tries_ < 2 ? 0 : tries_ - 1;
        callback_->callbackUpdate(dt);  // cb vt+0x48 (0x1015D790)
        if (placePending_ && m_IsEnable == 1) {
            placePending_ = false;
            if (m_LockType == 5)
                commodePlace();
            else if (m_LockType == 4)
                barricadePlace();
            else
                visualPlace();  // (the others: nothing without a visual object)
        }

        // The GamePad application's second flag (+0x3E0): cleared (the callback's +0xAC cleared with
        // it is a word nothing reads, T158). The GamePad's application the use went through (0x102AABF0): 0xE
        // (DRC_AppDoorInteraction, which the table's init never fills), else the type's: 0x1E for a
        // barricade or a bar (APPMashing), 0x10 for the others (AppSlider)
        if (appClosed_) appClosed_ = false;
        DRCManager* drc = DRCManager::instance();
        const i32 appType = m_LockType == 3                        ? 17
                            : m_LockType == 9                      ? 29
                            : (m_LockType == 4 || m_LockType == 6) ? 30
                                                                   : 16;
        const DRCApplication* app = drc ? drc->applicationAt(0xE) : nullptr;

        if (!app && drc) app = drc->applicationAt(appType);

        // Its step once it's done (+0xD0's 1), with a use (+0x3E1) through it (+0x3E3), once
        // (+0x3E2): a bar plays the removal's end (0x1000039 succeeded, its bar then neither applied
        // nor rendered; else 0x100003A); a barricade being removed plays the removal's end
        // (0x1000036 succeeded, else 0x1000037) with only its planks' second visual rendered
        if (app && app->done() && used_ && f3E3_ && !f3E2_) {
            if (m_LockType == 3) {
                callback_->genericActionSet(0x1000002);
            } else if (m_LockType == 9) {
                callback_->genericActionSet(0x100003E);
            } else if (m_LockType == 6) {
                callback_->genericActionSet(succeeded_ ? 0x1000039 : 0x100003A);
                if (succeeded_) visualOff();  // (OBJ_ControlApplySet / RenderSet(m_Blocker, 0))
            } else if (m_LockType == 4 && on_) {
                callback_->genericActionSet(succeeded_ ? 0x1000036 : 0x1000037);
                visualSet(0, false);
                visualSet(1, true);
                visualSet(2, false);
                visualSet(3, false);
            }

            f3E2_ = true;
        }

        if (!callback_->inUse() && used_) {  // 0x10161CB0: +0xA0
            // The switch with that application, or for a commode, a bar, a hack, a card lock or a
            // barricade (0x1016C0C0's test: the application, or types 5, 6, 10, 8, 4)
            if (app || m_LockType == 5 || m_LockType == 6 || m_LockType == 10 || m_LockType == 8 || m_LockType == 4) {
                useEnd(succeeded_);  // 0x1016E110

                // (0x102ACBE0(the application, 1): none current when it is, the callback's +0xAC
                // cleared: a word nothing reads, T158)
                if (drc) drc->currentClear(appType);

                // A use that failed shows m_Text_FailUnlock for 1.5 s (0x1016CC78). Padlocks only
                // without a lockpick (0x1016D570); a bar without the door's sound (its "Blocked
                // Door"); a digicode has its own screen and shows none; every other type (a key
                // card, a card lock, a hack, a barricade, a commode) shows it with the door's sound
                // 10 (Handle_Shake)
                if (m_Text_FailUnlock.txdRank != -1 && !succeeded_) {
                    if (m_LockType == 3) {
                        const AppInventory* inv = drc ? drc->inventory() : nullptr;
                        if (!inv || inv->countOf(0x1F8) == 0) failShow(true);
                    } else if (m_LockType == 6) {
                        failShow(false);
                    } else if (m_LockType != 9) {
                        // A card lock, or a code card with the scanner's door hacking device
                        // (0x101E0520, 0x101D8200 on the GamePad's application 0x12): the failure's
                        // text rank 0x4C from now on
                        if (m_LockType == 8 || (m_LockType == 7 && ScannerPickable::cardCode(m_InventoryItem)))
                            if (APPAim* aim =
                                    drc ? dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr;
                                aim && aim->hackingDevice())
                                m_Text_FailUnlock.txdRank = 0x4C;
                        failShow(true);
                    }
                }

                succeeded_ = false;
            }

            used_ = false;
            f3E3_ = false;
            callback_->genericActionSet(m_AnimToPlay);  // vt+0xF8(+0x400)
            if (m_LockType == 4) {
                // A barricade's next use: off 0x1000013, on the removal's 0x1000035, in the third
                // person. (Off with the application 0xE current, its off, vt+0x70(0): none)
                callback_->genericActionSet(on_ ? 0x1000035 : 0x1000013);
                callback_->needToUseThirdPersonViewSet(true);
            }
        }
    }

    if (m_LockType == 10) hackUpdate(dt);
}

void DoorBlocker::activation() {
    // 0x1016D960
    user_ = callback_->user();  // +0x3DC = the callback's +0xA8
    used_ = true;               // (u16 +0x3E1 = 1)
    f3E2_ = false;

    switch (m_LockType) {
        case 3:
        case 9: {
            DRCManager* drc = DRCManager::instance();
            const AppInventory* inv = drc ? drc->inventory() : nullptr;
            f3E3_ = false;
            succeeded_ = false;
            const bool available = m_LockType == 3 ? inv && inv->countOf(0x1F8) > 0 : on_;
            if (available && drc) {
                f3E3_ = true;
                const i32 type = m_LockType == 3 ? 17 : 29;
                drc->applicationOpen(type);
                if (DRCApplication* app = drc->applicationAt(type)) {
                    app->resultPointerSet(&succeeded_);
                    app->doneClear();
                    app->closedPointerSet(&appClosed_);
                    if (m_LockType == 3)
                        app->fieldC0Set(m_templateID);
                    else if (auto* keypad = dynamic_cast<APPDigicode*>(app))
                        keypad->codeSet(digicodeUnlockNumber_);
                }
            }

            break;
        }
        case 7: {
            f3E3_ = true;
            Door* d = door();  // 0x100A6800 on +0x3D8
            const DRCManager* drc = DRCManager::instance();
            if (AppInventory* inv = drc ? drc->inventory() : nullptr; inv && 0 < inv->countOf(m_InventoryItem)) {
                succeeded_ = true;
                inv->itemRemove(m_InventoryItem);  // 0x101F94C0
            }

            // The door's 0x1016D2B0: item 0x14 accepted, 0x15 refused (0x1003A180 on its helper)
            if (d) d->sounds().playItem(succeeded_ ? 0x14 : 0x15, false, nullptr, 0, false, i64(0xFFFFFFFFu));
            break;
        }
        case 4: {
            callback_->cancelledSet(false);  // cb+0xA3
            const DRCManager* drc = DRCManager::instance();
            AppInventory* inv = drc ? drc->inventory() : nullptr;  // 0x102AABF0(0xC)

            if (!on_) {
                // Nailing: (the AI director's statistic 0x102E1280(0x18): [I] not mirrored) a plank taken
                // (0x101F4450(0x207, 1)), the planks shown (0x1016CE60), succeeded, the generic action
                // 0x10000 (the interaction's end), the door's zombie damage cleared (D+0x644) and its
                // sound 0x1E (GPE_Door_BarricadeOn_Gen, 0x1016D290)
                if (inv) inv->take(0x207, 1);
                barricadeShow();
                succeeded_ = true;
                f3E3_ = false;
                callback_->genericActionSet(0x10000);
                if (Door* d = door()) {
                    d->damageSet(0.0f);
                    d->sounds().playItem(0x1E, false, nullptr, 0, false, i64(0xFFFFFFFFu));
                }
            } else if (!inv || inv->countOf(0x1FF) < 1) {
                // Removing without the hammer any more (0x1016D540): the use cancelled
                callback_->cancelledSet(true);
                used_ = false;
                succeeded_ = false;
                f3E3_ = false;
            } else {
                // Removing: the mashing application asked (0x102AC4B0(0x1E, 1)), its result into the
                // lock's succeeded (+0xB8 = +0x3D5, 0x101CF340), not done (+0xD0's 1), its second flag
                // the lock's +0x3E0 (+0xBC, 0x101CF320), opened in mode 4 on the door (0x102ACA00)
                f3E3_ = true;
                succeeded_ = false;
                if (DRCManager* m = DRCManager::instance()) {
                    m->applicationOpen(DRCManager::kMashingApplication);
                    if (DRCApplication* app = m->applicationAt(DRCManager::kMashingApplication)) {
                        app->resultPointerSet(&succeeded_);
                        app->doneClear();
                        app->closedPointerSet(&appClosed_);
                    }

                    m->mashingOpen(4, door_);
                }
            }

            break;
        }
        case 6:
            // A bar: the mashing application asked (0x102AC4B0(0x1E, 1)), its result into the lock's
            // succeeded (+0xB8 = +0x3D5, 0x101CF340), not done (+0xD0's 1), its second flag the lock's
            // +0x3E0 (+0xBC, 0x101CF320), opened in mode 5 on the door (0x102ACA00)
            f3E3_ = true;
            succeeded_ = false;
            if (DRCManager* m = DRCManager::instance()) {
                m->applicationOpen(DRCManager::kMashingApplication);
                if (DRCApplication* app = m->applicationAt(DRCManager::kMashingApplication)) {
                    app->resultPointerSet(&succeeded_);
                    app->doneClear();
                    app->closedPointerSet(&appClosed_);
                }

                m->mashingOpen(5, door_);
            }

            break;
        case 8:
            // A card lock: no application (+0x3E3 = 0); a locked one fails (+0x3D5 = 0), so its use only
            // ever shows m_Text_FailUnlock and the door's sound 10 (the update, 0x1016CC78)
            f3E3_ = false;
            if (on_) succeeded_ = false;

            break;
        case 10: {
            // A DRC hack, used with E: no application (+0x3E3 = 0), a use to finish (+0x3E1). It succeeds
            // only once the door's scanner pickable is analysed (0x1001B0F0, 0x101E0570) and the Prepper's
            // test (m_PrepperHack_trigTest, else the door's gate 0x10152680) passes; otherwise the update
            // shows m_Text_FailUnlock and plays the door's sound 10
            f3E3_ = false;
            used_ = true;
            const ScannerPickable* pickable = door_ ? instanceOf<ScannerPickable>(door_) : nullptr;
            if (pickable && pickable->analysed()) {
                if (!m_PrepperHack_trigTest.hasMethod()) {
                    const Door* d = door();
                    if (d && d->hackGateOk()) succeeded_ = true;
                } else if (m_PrepperHack_trigTest.run() != 0) {
                    succeeded_ = true;
                }
            }

            break;
        }
        case 0:
        case 5:
            succeeded_ = true;  // (the switch's default)
            f3E3_ = true;
            break;
        default:
            break;  // (the default of 0x1016D960 is the cases 0 and 5 above; 1 and 2 are the Wii U's)
    }

    callback_->promptShow(false);  // cb vt+0x58(0)
}

void DoorBlocker::barricadePlace() {
    // 0x1016C0C0 with +0x3E4 and m_IsEnable 1: the planks applied and rendered by m_IsOn, then at the
    // door's position plus m_Visual.m_Position in the planks' axes (OBJ_VecLocalToGlobal, vt+0x1C)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* b = blocker();
    if (!b || !door_) return;
    ai.OBJ_ControlApplySet(b, on_ ? 1 : 0);
    ai.OBJ_ControlRenderSet(b, on_ ? 1 : 0);
    Gear::Vec3 out;
    ai.OBJ_VecLocalToGlobal(b, &visualPosition_, &out);
    const Gear::Vec3 d = door_->posGet();
    const Gear::Vec3 at{out.x + d.x, d.y + out.y, d.z + out.z};
    b->posSet(&at);
}

void DoorBlocker::failShow(bool sound) {
    // 0x1016CC78 (a bar's, 0x1016C0C0's type 6 branch: the text alone)
    InteractiveCallback& cb = *callback_;
    if (!cb.user() && user_) {
        cb.userSet(user_);
        cb.timedTextShow(m_Text_FailUnlock, 1.5f);  // 0x1015DF70
        cb.userSet(nullptr);
    } else {
        cb.timedTextShow(m_Text_FailUnlock, 1.5f);
    }

    // The door's sound 10 (0x1003A180 on the helper of the door of 0x100F6650)
    if (!sound) return;
    if (Door* d = door()) d->sounds().playItem(10, false, nullptr, 0, false, i64(0xFFFFFFFFu));
}

void DoorBlocker::visualPlace() {
    // 0x1016C0C0 with +0x3E4 and m_IsEnable 1, the branch for the types but 4 and 5 with a visual (a
    // bar, its brackets): the visual applied and rendered by m_IsOn, at the door's position plus
    // m_Visual.m_Position in its own axes (OBJ_VecLocalToGlobal, vt+0x1C), its sight and banking the
    // door's Y and Z (vt+0x2C, vt+0x34; the visual's vt+0x30)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* b = blocker();
    if (!b || !door_) return;
    ai.OBJ_ControlApplySet(b, on_ ? 1 : 0);
    ai.OBJ_ControlRenderSet(b, on_ ? 1 : 0);
    Gear::Vec3 out;
    ai.OBJ_VecLocalToGlobal(b, &visualPosition_, &out);
    const Gear::Vec3 d = door_->posGet();
    const Gear::Vec3 at{out.x + d.x, d.y + out.y, d.z + out.z};
    b->posSet(&at);
    const Gear::Vec3 sight = door_->sightGet(), banking = door_->bankingGet();
    b->sightBankingSet(&sight, &banking);
}

void DoorBlocker::commodePlace() {
    // 0x1016C0C0 with +0x3E4 and m_IsEnable 1: the visual applied and rendered by m_IsOn, then for
    // a commode its places in the door's initial frame and the commode put at the one m_IsOn says
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* b = blocker();
    if (!b || !door_) return;
    ai.OBJ_ControlApplySet(b, on_ ? 1 : 0);
    ai.OBJ_ControlRenderSet(b, on_ ? 1 : 0);
    Door* d = door();  // 0x100A6800 (+0x434)
    if (!d) return;

    // The door's interaction point (its callback's vt+0x70, 0x100F65B0) in the door's axes
    const Gear::Vec3 doorPos = d->object->posGet();
    const Gear::Vec3 pt = d->callback().point();
    const Gear::Vec3 rel{pt.x - doorPos.x, pt.y - doorPos.y, pt.z - doorPos.z};
    Gear::Vec3 local;

    ai.OBJ_VecGlobalToLocal(d->object, &rel, &local);

    // The door's initial frame (0x102FF6F0 from D+0x5AC, D+0x5B8): the places on its floor
    Gear::Vec3 r[3];
    frameRows(d->initSight(), d->axis(), r);
    const Gear::Vec3 o = d->initPosition();  // D+0x5D0
    auto at = [&](f32 fx, f32 fy) {
        const f32 zero = 0.0f;
        return Gear::Vec3{o.x + ((r[0].x * fx + r[1].x * fy) + r[2].x * zero),
                          o.y + ((r[0].y * fx + r[1].y * fy) + r[2].y * zero),
                          o.z + ((r[0].z * fx + r[1].z * fy) + r[2].z * zero)};
    };

    const f32 fx = local.x + visualPosition_.x, fy = local.y + visualPosition_.y;
    onPosition_ = at(fx, fy);  // +0x418: in front of the door, m_Visual.m_Position out
    const Gear::Vec3 s = d->initSight(), axis = d->axis();
    const Gear::Vec3 facing{-s.x, -s.y, -s.z};  // facing the door
    OBJ* broken = restoredMoved_ ? destroyedBlocker() : nullptr;

    if (!broken) {
        ai.OBJ_ControlApplySet(b, 1);
        ai.OBJ_ControlRenderSet(b, 1);

        // +0x424: m_CommodeDistance along the door's X (side 0) or back (side 1)
        offPosition_ = at(m_CommodeSide == 0 ? m_CommodeDistance + fx : fx - m_CommodeDistance, fy);
        b->posSet(on_ ? &onPosition_ : &offPosition_);  // vt+0x1C
        b->sightBankingSet(&facing, &axis);              // vt+0x30
    } else {
        // Restored moved: the broken commode a quarter of a metre along the door's X from the place
        ai.OBJ_ControlApplySet(b, 0);
        ai.OBJ_ControlRenderSet(b, 0);
        ai.OBJ_ControlApplySet(broken, 1);
        ai.OBJ_ControlRenderSet(broken, 1);
        const Gear::Vec3 x = d->initX();
        const Gear::Vec3 p{x.x * 0.25f + onPosition_.x, onPosition_.y + x.y * 0.25f, onPosition_.z + x.z * 0.25f};
        broken->posSet(&p);
        broken->sightBankingSet(&facing, &axis);
    }
}

void DoorBlocker::lateUpdate() {
    // 0x1016E060: a commode's base follows its visual (its +0x38); every other type, whatever it is,
    // the door's object (+0x3D8). The base is that object's position and sight; the callback is
    // enabled while offered (+0x3D4), a hack lock not while it is armed and not done.
    OBJ* o = m_LockType == 5 ? blocker() : door_;
    if (!o) return;
    callback_->baseSet(o->posGet(), o->sightGet());  // +0x330 (cb+0x228), +0x324 (cb+0x21C)
    callback_->enable(offered_ && !(m_LockType == 10 && hackArmed_ && !hackDone_));  // +0x1A9 (cb+0xA1)
}

void DoorBlocker::hackArm() {
    // 0x1016D120
    if (m_LockType != 10) return;
    hackTime_ = 0.0f;  // +0x440
    hackWait_ = 5.0f;  // +0x438
    if (DialogManager* dm = DialogManager::instance())
        dm->ownerPlay(door_, 0, false, m_PrepperHack_dialogInit, 0, 3);  // 0x10298830
    hackArmed_ = true;  // +0x43C
    scannerLog(5, door_);  // (tools)

    // The lock written off for the door's save record (0x101BFB20 through 0x100A6800), then on again
    m_IsEnable = 0;
    on_ = false;
    if (Door* d = door()) d->saveRecord();
    m_IsEnable = 1;
    on_ = true;
}

void DoorBlocker::hackEnd() {
    // 0x1016D080
    if (m_LockType != 10) return;
    hackWait_ = -1.0f;
    if (DialogManager* dm = DialogManager::instance())
        dm->ownerPlay(door_, 0, false, m_PrepperHack_dialogEnd, 0, 3);  // 0x10298830
    hackDone_ = true;  // +0x43D
    scannerLog(6, door_);  // (tools)
    useEnd(true);      // 0x1016E110(1)

    // The door's sound 0x1A (0x1003A180(0x1A, 0, 0, 0, 0, -1, 0) on its helper)
    if (Door* d = door()) d->sounds().playItem(0x1A, false, nullptr, 0, false, i64(0xFFFFFFFFu));
}

void DoorBlocker::hackUpdate(f32 dt) {
    // 0x1016C0C0's end (0x1016CD65)
    if (!hackArmed_ || hackDone_) return;

    // The Prepper's test: m_PrepperHack_trigTest's run (0x102FE8D0) when it has a method (+0x98, the
    // trigger's +0x28), else the door's gate (0x10152680)
    bool ok = false;
    if (!m_PrepperHack_trigTest.hasMethod()) {
        Door* d = door();
        ok = d && d->hackGateOk();
    } else {
        ok = m_PrepperHack_trigTest.run() != 0;
    }

    if (hackWait_ <= 0.0f) {
        if (ok) hackEnd();
    } else {
        hackWait_ = hackWait_ - std::min(hackWait_, dt);  // MTH_FloatMin(wait, dt)
    }

    hackTime_ = hackTime_ + dt;  // +0x440
}

}  // namespace Rabbids
