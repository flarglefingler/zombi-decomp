// DoorBlocker (source): rabbids::DoorBlocker (hash 0x649C41A8), a door's lock, one element of its m_Locks. The class
// holds every kind of lock a door has (m_LockType: bar brackets, padlocks, barricades, commodes, bars, key cards, card
// locks, digicodes and the Prepper's DRC hack): the reflected values, the callback that offers the lock's prompt, the
// switch on and off, the use of each type (its begin, its activation and what follows once it is over), the visuals'
// placement, the barricade's boards and the hack's wait. The door (Door.cpp, DoorStates.cpp) reads the locks through
// the accessors of DoorBlocker.h.
// Docs: docs/gpe/doors.md 11.1 (the locks), docs/gpe/commodes.md (the commode), docs/gameplay/scanner.md 5 (the hack).

#include "Rabbids/Gameplay/Doors/DoorBlocker.h"
#include "Rabbids/Coop/CoopLink.h"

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

namespace {

// The lock types, m_LockType (docs/gpe/doors.md 11.1). Type 0 is a visual alone (a bar's brackets), 1 and 2 are the
// Wii U's and never appear in the PC data.
constexpr i32 kLockTypeAttachment = 0;  // never active (0x1016CFE0): the visual only
constexpr i32 kLockTypePadlock = 3;     // the lockpick's padlock
constexpr i32 kLockTypeBarricade = 4;   // planks nailed across the door
constexpr i32 kLockTypeCommode = 5;     // a shelf pushed in front of the door
constexpr i32 kLockTypeBar = 6;         // a bar across the door
constexpr i32 kLockTypeKeyCard = 7;     // a reader that takes a card of the inventory
constexpr i32 kLockTypeCardLock = 8;    // a reader that always fails
constexpr i32 kLockTypeDigicode = 9;    // the keypad
constexpr i32 kLockTypeDrcHack = 10;    // the Prepper's hack, once the door is analysed

// The inventory's items the locks use (AppInventory types; docs/gpe/doors.md 11.1).
constexpr i32 kItemLockpick = 0x1F8;  // 504, the quest item the padlock's begin checks (0x1016D660)
constexpr i32 kItemHammer = 0x1FF;    // 511, never used up (0x1016D660)
constexpr i32 kItemPlank = 0x207;     // 519, one is taken by a nailing (0x101F4450)

// The generic actions the locks give their callback (docs/gpe/doors.md 11.1).
constexpr i32 kGenericActionLockpickBegin = 0x1000001;      // the padlock's entry action (0x1016D660)
constexpr i32 kGenericActionLockpickEnd = 0x1000002;        // the padlock's exit action once its application is done
constexpr i32 kGenericActionRemovePlanksBegin = 0x1000035;  // Interaction_RemovePlanks_Begin
constexpr i32 kGenericActionRemovePlanksUp = 0x1000036;     // the removal succeeded (_Up)
constexpr i32 kGenericActionRemovePlanksEnd = 0x1000037;    // the removal failed (_End)
constexpr i32 kGenericActionBarSucceeded = 0x1000039;       // the bar's removal succeeded
constexpr i32 kGenericActionBarFailed = 0x100003A;          // the bar's removal failed
constexpr i32 kGenericActionDigicodeBegin = 0x100003D;      // the keypad's entry action
constexpr i32 kGenericActionDigicodeEnd = 0x100003E;        // the keypad's exit action
constexpr i32 kGenericActionNail = 0x1000013;               // [I] named by use: a barricade's next use while off
constexpr i32 kGenericActionInteractionEnd = 0x10000;       // the interaction's end (0x1016D960)

// The GamePad's applications (DRCManager's types) the use goes through, and the mashing's modes on the door.
constexpr i32 kApplicationDoorInteraction = 0xE;  // DRC_AppDoorInteraction, which the table's init never fills
constexpr i32 kApplicationSlider = 16;            // 0x10, AppSlider: the other types' (named by use, [I])
constexpr i32 kApplicationLockpick = 17;          // 0x11: the padlock's picking screen (DRCManager's type 17)
constexpr i32 kApplicationDigicode = 29;          // 0x1D: rabbids::APPDigicode
constexpr i32 kMashingModeBarricade = 4;          // 0x102ACA00's mode for a barricade's removal
constexpr i32 kMashingModeBar = 5;                // 0x102ACA00's mode for a bar's removal

// The door's sound items (sounds().playItem; the kit's cues), and the flags of the helper's call (0x1003A180's -1, 0).
constexpr i32 kItemKeyCardAccepted = 0x14;  // the reader's sound when the card is taken (0x1016D2B0)
constexpr i32 kItemKeyCardRefused = 0x15;   // the reader's sound without the card
constexpr i32 kItemBarricadeOn = 0x1E;      // GPE_Door_BarricadeOn_Gen (0x1016D290)
constexpr i32 kItemHandleShake = 10;        // Handle_Shake: a failed use's rattle (0x1016CC78)
constexpr i32 kItemHackDone = 0x1A;         // [I] named by use: the end of a hack (0x1016D080)

// The texts of a refusal: AITexts' file 7 of the players list's bank, and its lines (0x1016D660); the failure's rank.
constexpr i32 kAiTextsFile = 7;                  // the file of AITexts the refusals read
constexpr i32 kTextNeedPlanks = 0x20;            // "Need planks"
constexpr i32 kTextNeedHammer = 0x21;            // "Need hammer"
constexpr i32 kTextHackingDeviceFailure = 0x4C;  // the failure's text rank with the scanner's door hacking device
constexpr f32 kFailTextSeconds = 1.5f;           // how long a refusal or a failure shows (0x1015DF70)

// The planks' visual modifiers (class 3 of the blocker's object): of the four only one is rendered at a time, the
// nailed look (1) or a damaged one (2 for the first two stages, 3 for the third).
constexpr i64 kModifierClassVisual = 3;  // OBJ_MDFGet's class of a visual
constexpr i64 kPlankVisualCount = 4;     // the planks' visual modifiers
constexpr i32 kPlankVisualBase = 0;      // [I] named by use: rendered by no stage
constexpr i32 kPlankVisualNailed = 1;    // the nailed look
constexpr i32 kPlankVisualDamaged = 2;   // the third visual: the stages 1 and 2
constexpr i32 kPlankVisualBroken = 3;    // the fourth visual: the stage 3

// The barricade's damage (0x1016D1D0): its stages, and the fractions of m_Overtime above the damage it was nailed at
// where the stages 1 and 2 begin (the stage 3 begins past m_Overtime itself).
constexpr i32 kDamageStageOne = 1;
constexpr i32 kDamageStageTwo = 2;
constexpr i32 kDamageStageThree = 3;
constexpr f32 kStageTwoFraction = 0.66f;  // two thirds (the code's 0.66)
constexpr f32 kStageOneFraction = 0.33f;  // a third (the code's 0.33)

// Where the init puts m_Visual.m_Position of a barricade (0x1016E250): 1.5 high and 0.02 across.
constexpr f32 kBarricadeVisualHeight = 1.5f;
constexpr f32 kBarricadeVisualAcross = 0.02f;

// The dust of each stage of the boards' damage: VFX_Dust_WoodPlank_Step1..3 (0x1016D2E0), loaded once.
constexpr int kDustCount = 3;
constexpr u32 kDustKeys[kDustCount] = {0x7A300179u, 0x7A30017Au, 0x7A30017Bu};

// The camera mode a callback keeps: the init gives every other one -1 (0x1016E250).
constexpr i32 kCameraModeKept = 4;

constexpr f32 kBrokenCommodeOffset = 0.25f;  // the broken commode, along the door's X from the place it stood
constexpr f32 kHackWaitSeconds = 5.0f;       // a DRC hack's wait (0x1016D120)
constexpr i32 kHackDialogPriority = 3;       // the priority of the Prepper's lines (0x10298830)
constexpr i32 kScannerLogHackArmed = 5;      // the tools' event of the analysis (0x1016D120)
constexpr i32 kScannerLogHackDone = 6;       // the tools' event of the hack's end (0x1016D080)

}  // namespace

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

    for (size_t i = 0, n = values.arraySize("trig_exec_lock"); i < n; ++i) {
        lockExec_.emplace_back(values.element("trig_exec_lock", i));
    }

    for (size_t i = 0, n = values.arraySize("trig_exec_unlock"); i < n; ++i) {
        unlockExec_.emplace_back(values.element("trig_exec_unlock", i));
    }

    m_PrepperHack_trigTest = ai::Trigger(values.structField("m_PrepperHack_trigTest"));
    m_PrepperHack_dialogInit = tuning.readInt("m_PrepperHack_dialogInit");
    m_PrepperHack_dialogEnd = tuning.readInt("m_PrepperHack_dialogEnd");
}

void DoorBlocker::init(MDF* owner) {
    // 0x1016E250
    m_PrepperHack_trigTest.bind(owner);
    for (ai::Trigger& trigger : lockExec_) trigger.bind(owner);
    for (ai::Trigger& trigger : unlockExec_) trigger.bind(owner);
    InteractiveCallback& callback = *callback_;

    // The callback on the door's object: its AI modifier none (+0x128), its object and initial
    // frame the door's (0x1015E270), its reset (vt+0x10); the begin and activation delegates
    // (+0x290 0x1016D660, +0x2A0 0x1016D960). (The commode's push never activates it: behaviour 0x4C
    // ends the use itself)
    callback.objectSet(door_, nullptr);
    callback.reset();
    callback.beginCheckSet([this](Player* player) { return beginCheck(player); });
    callback.activationSet([this] { activation(); });
    initialOn_ = on_;  // +0x3E6
    tries_ = 0;        // +0x444
    callback.textSet(on_ ? m_Text_Unlock : m_Text_Lock);  // 0x10098A10
    succeeded_ = false;                                    // +0x3D5
    used_ = false;                                         // +0x3E0 (u16, with +0x3E1)
    applicationUsed_ = false;                              // +0x3E3 (u16 0x100: +0x3E4 set)

    placePending_ = true;
    usedOnce_ = false;  // +0x3E5
    onPosition_ = offPosition_ = Gear::Vec3{};  // (the chain: two statements compile to other stores)
    restoredMoved_ = false;
    m_AnimToPlay = callback.genericAction();  // vt+0xB0

    if (m_LockType == kLockTypeBarricade) {
        // The damage cleared (+0x3FC; +0x3E8..+0x3F4 too: [I] what reads them isn't traced); of the
        // planks' visual modifiers only the second rendered
        damageBase_ = 0.0f;
        visualSet(kPlankVisualBase, false);
        visualSet(kPlankVisualNailed, true);
        visualSet(kPlankVisualDamaged, false);
        visualSet(kPlankVisualBroken, false);

        // m_Visual.m_Position: 1.5 high, ±0.02 across by its sign
        visualPosition_.z = kBarricadeVisualHeight;
        visualPosition_.y = (visualPosition_.y < 0.0f ? -1.0f : 1.0f) * kBarricadeVisualAcross;

        // On: the removal's generic action in the third person (cb vt+0xF8, +0x34)
        if (on_) {
            callback.genericActionSet(kGenericActionRemovePlanksBegin);
            callback.needToUseThirdPersonViewSet(true);
        } else {
            callback.needToUseThirdPersonViewSet(false);
        }

        callback.exclusionAdd(blocker());  // 0x10161350
        callback.cameraModeDefaultSet(0);  // +0x48 (cb+0x48)
        if (callback.camera().mode != kCameraModeKept) callback.cameraModeSet(-1);  // +0x6C
    } else if (m_LockType == kLockTypeBar) {
        callback.cameraModeDefaultSet(0);
        if (callback.camera().mode != kCameraModeKept) callback.cameraModeSet(-1);
        if (OBJ* barObject = blocker()) callback.exclusionAdd(barObject);
    }

    hackWait_ = -1.0f;   // +0x438
    hackArmed_ = false;  // +0x43C (u16)
    hackDone_ = false;   // +0x43D
}

bool DoorBlocker::active() const {
    // 0x1016CFE0
    if (m_LockType == kLockTypeAttachment) return false;
    if (m_LockType == kLockTypeCommode) return m_IsEnable != 0 && !restoredMoved_;
    return m_IsEnable != 0;
}

bool DoorBlocker::saveUnlocked() const {
    // 0x1016DE20: the saved bit is derived from the blocker type and its current state.
    if (m_LockType != kLockTypeCommode) return m_LockType == kLockTypeAttachment || m_IsEnable == 0 || !on_;
    if ((m_IsEnable == 0 || restoredMoved_) && !restoredMoved_) return false;
    return initialOn_ != on_;
}

void DoorBlocker::saveUnlockedRestore(bool unlocked) {
    // 0x1016D600: zero is a no-op; one releases a blocker, with the commode's moved state.
    if (!unlocked) return;

    if (m_LockType != kLockTypeBarricade) {
        if (m_LockType == kLockTypeCommode) {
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
    if (OBJ* blockerObject = blocker()) {
        g_AIFunctionTable->OBJ_ControlApplySet(blockerObject, 0);
        g_AIFunctionTable->OBJ_ControlRenderSet(blockerObject, 0);
    }
}

void DoorBlocker::onSet(bool on) {
    // Ours (co-op): a guest's own use of a lock (a card, a lockpick, a shelf pulled) is told to the host, which owns the door's state;
    // not a change the host's own word made here (its replayed exec, coop.md 12.67), which the host made already
    if (on_ != on && !CoopLink::applying() && !CoopLink::replaying()) CoopLink::lockChanged(door_, *this, on);

    // 0x1016DE80: the changed state runs its trigger list before storing m_IsOn.
    if (on_ != on) {
        if (!on_) {
            callback_->textSet(m_Text_Unlock);
            for (const ai::Trigger& trigger : lockExec_) {
                if (trigger.hasMethod()) trigger.run();
            }
        } else {
            usedOnce_ = true;  // +0x3E5
            callback_->textSet(m_Text_Lock);
            for (const ai::Trigger& trigger : unlockExec_) {
                if (trigger.hasMethod()) trigger.run();
            }
        }
    }

    on_ = on;
    placePending_ = true;  // +0x3E4
}

bool DoorBlocker::unlockOpensDoor() const {
    return m_LockType == kLockTypePadlock || m_LockType == kLockTypeKeyCard || m_LockType == kLockTypeCardLock ||
           m_LockType == kLockTypeDigicode || m_LockType == kLockTypeDrcHack;
}

void DoorBlocker::coopSet(bool on, i32 enable, bool usedOnce) {
    const bool applyingBefore = CoopLink::applying();
    CoopLink::applyingSet(true);
    m_IsEnable = enable;
    usedOnce_ = usedOnce;
    onSet(on);
    placePending_ = true;
    // Ours (co-op, coop.md 12.41): unlocked by the other machine, a hack armed here is over (its end would toggle the lock on again,
    // useEnd's onSet(!on_), and keep the door's prompt off until this machine's own test passes)
    if (!on && hackArmed_) {
        hackDone_ = true;
        hackWait_ = -1.0f;
    }
    CoopLink::applyingSet(applyingBefore);
}

bool DoorBlocker::beginCheck(Player* player) {
    // 0x1016D660: the tool check selects the entry action and whether to walk into third person.
    tries_ = 2;
    CoopLink::doorTried(door_);  // ours: every machine's copy of the door is tried (coop.md 12.66)
    if (m_LockType == kLockTypeBarricade) return barricadeBegin(player);

    if (m_LockType == kLockTypePadlock || m_LockType == kLockTypeDigicode) {
        const DRCManager* drcManager = DRCManager::instance();
        const AppInventory* inventory = drcManager ? drcManager->inventory() : nullptr;
        const bool available = m_LockType == kLockTypeDigicode || (inventory && inventory->countOf(kItemLockpick) > 0);
        const u32 action = available ? (m_LockType == kLockTypePadlock ? u32(kGenericActionLockpickBegin)
                                                                       : u32(kGenericActionDigicodeBegin))
                                     : 0;  // (a nested ternary: an if chain compiled to other instructions)

        callback_->genericActionSet(action);
        callback_->savedActionSet(action);
        callback_->needToUseThirdPersonViewSet(available);
        callback_->reachPositionSet(available);
    }

    return true;
}

bool DoorBlocker::barricadeBegin(Player* player) {
    // 0x1016D660's type 4
    InteractiveCallback& callback = *callback_;
    const DRCManager* drcManager = DRCManager::instance();
    AppInventory* inventory = drcManager ? drcManager->inventory() : nullptr;  // 0x102AABF0(0xC)

    if (!on_) {
        // Nailing: no generic action (vt+0xF8, vt+0xFC), first person, not walked to (cb+0xE0);
        // the hammer, then a plank
        callback.genericActionSet(0);
        callback.savedActionSet(0);
        callback.needToUseThirdPersonViewSet(false);
        callback.reachPositionSet(false);
        if (!inventory || inventory->countOf(kItemHammer) < 1) {  // 0x101F6E30
            refuse(player, kTextNeedHammer);
            return false;
        }

        if (0 < inventory->countOf(kItemPlank)) return true;
        refuse(player, kTextNeedPlanks);
        return false;
    }

    // Removing: with the hammer, the removal's generic action (0x1000035) in the third person,
    // walked to
    if (inventory && 0 < inventory->countOf(kItemHammer)) {
        callback.genericActionSet(kGenericActionRemovePlanksBegin);
        callback.savedActionSet(kGenericActionRemovePlanksBegin);
        callback.needToUseThirdPersonViewSet(true);
        callback.reachPositionSet(true);

        return true;
    }

    callback.genericActionSet(0);
    callback.savedActionSet(0);
    callback.needToUseThirdPersonViewSet(false);
    callback.reachPositionSet(false);
    refuse(player, kTextNeedHammer);

    return false;
}

void DoorBlocker::refuse(Player* player, i32 rank) {
    // 0x1016D660's text: {the players list's +0x1000, file 7, rank, 0} shown 1.5 s with the player as
    // the callback's user (+0xA8) for the while
    const PlayerManager* playerManager = PlayerManager::instance();
    StringStruct text;
    text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    text.txtRank = kAiTextsFile;
    text.txdRank = rank;
    text.subRank = 0;

    InteractiveCallback& callback = *callback_;
    callback.userSet(player);
    callback.timedTextShow(text, kFailTextSeconds);  // 0x1015DF70
    callback.userSet(nullptr);
}

void DoorBlocker::visualSet(i32 index, bool on) {
    // 0x1016E1F0
    OBJ* blockerObject = blocker();
    if (!blockerObject) return;

    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    if (MDF* visual = aiFunctions.OBJ_MDFGet(blockerObject, kModifierClassVisual, i64(index))) {
        aiFunctions.MDF_ControlRenderSet(visual, on ? 1 : 0);
    }
}

void DoorBlocker::damage(f32 doorDamage) {
    // 0x1016D1D0
    if (m_LockType != kLockTypeBarricade) return;

    if (!on_) {
        damageBase_ = doorDamage;
        return;
    }

    const f32 damageSinceNailed = doorDamage - damageBase_;
    if (m_Overtime < damageSinceNailed && damageStage_ == kDamageStageTwo) {
        damageStage_ = kDamageStageThree;
        damageShow(kDamageStageThree);
    } else if (m_Overtime * kStageTwoFraction < damageSinceNailed && damageStage_ == kDamageStageOne) {
        damageStage_ = kDamageStageTwo;
        damageShow(kDamageStageTwo);
    } else if (m_Overtime * kStageOneFraction < damageSinceNailed && damageStage_ == 0) {
        damageStage_ = kDamageStageOne;
        damageShow(kDamageStageOne);
    }
}

void DoorBlocker::damageShow(i32 stage) {
    // 0x1016D2E0: the dusts' objects loaded once (DAT_103769B8..C0, ai::EngineInterface vt+0x18:
    // [I] through its stand-in, docs/deviations.md T9)
    static OBJ* dustObjects[kDustCount] = {};
    for (int i = 0; i < kDustCount; i++) {
        if (!dustObjects[i]) dustObjects[i] = g_ai_EngineInterface->objectGet(kDustKeys[i]);
    }

    OBJ* dustTemplate = nullptr;
    if (stage == kDamageStageOne || stage == kDamageStageTwo) {
        dustTemplate = dustObjects[stage - 1];
        visualSet(kPlankVisualBase, false);
        visualSet(kPlankVisualNailed, false);
        visualSet(kPlankVisualDamaged, true);
        visualSet(kPlankVisualBroken, false);
    } else if (stage == kDamageStageThree) {
        dustTemplate = dustObjects[2];
        visualSet(kPlankVisualBase, false);
        visualSet(kPlankVisualNailed, false);
        visualSet(kPlankVisualDamaged, false);
        visualSet(kPlankVisualBroken, true);
    }

    OBJ* blockerObject = blocker();
    if (!blockerObject || !dustTemplate) return;

    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    const Gear::Vec3 planksPosition = blockerObject->posGet();
    OBJ* dustCopy = aiFunctions.OBJ_DuplicatePosSet(dustTemplate, &planksPosition);

    aiFunctions.OBJ_ControlApplySet(dustCopy, 1);
    aiFunctions.OBJ_ControlRenderSet(dustCopy, 1);
}

void DoorBlocker::burst() {
    // 0x1016D010
    if (OBJ* blockerObject = blocker()) {
        g_AIFunctionTable->OBJ_ControlApplySet(blockerObject, 0);
        g_AIFunctionTable->OBJ_ControlRenderSet(blockerObject, 0);
    }

    damageShow(kDamageStageThree);
    onSet(false);  // 0x1016DE80
}

void DoorBlocker::barricadeShow() {
    // 0x1016CE60
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    OBJ* blockerObject = blocker();
    if (!blockerObject) return;

    aiFunctions.OBJ_ControlApplySet(blockerObject, 1);
    aiFunctions.OBJ_ControlRenderSet(blockerObject, 1);
    for (i64 i = 0; i < kPlankVisualCount; i++) {
        if (MDF* visual = aiFunctions.OBJ_MDFGet(blockerObject, kModifierClassVisual, i)) {
            aiFunctions.MDF_ControlRenderSet(visual, i == kPlankVisualNailed ? 1 : 0);
        }
    }
}

void DoorBlocker::useEnd(bool succeeded) {
    // 0x1016E110
    if (!succeeded) return;

    onSet(!on_);  // 0x1016DE80
    switch (m_LockType) {
        case kLockTypePadlock:
        case kLockTypeKeyCard:
        case kLockTypeCardLock:
        case kLockTypeDigicode:
        case kLockTypeDrcHack: {
            Door* doorAi = door_ ? instanceOf<Door>(door_) : nullptr;  // 0x100A6800 on +0x3D8
            if (!doorAi) return;

            doorAi->padlocksSet(on_);  // 0x1016E020
            if (!on_) {
                doorAi->lockOpen(user_);  // 0x10156000(+0x3DC, 0, 1, 0)
                user_ = nullptr;
            }

            if (m_LockType == kLockTypeKeyCard || m_LockType == kLockTypeDigicode) doorAi->locksOff();  // 0x10155F40
            return;
        }
        case kLockTypeBarricade:
            if (Door* doorAi = door_ ? instanceOf<Door>(door_) : nullptr) doorAi->barricadesSet(on_);  // 0x1016DF50
            return;
        default:
            return;
    }
}

void DoorBlocker::update(f32 dt) {
    // 0x1016C0C0 (vt+0x48): every type runs the callback's update, the visual's placement, the
    // minigame results, the use's end and its failure text; the hack's wait runs at the end. (Types 8
    // and 10 run it too: their callbacks are updated, registered and offered, so a door they lock
    // can be tried.)
    tries_ = tries_ < 2 ? 0 : tries_ - 1;
    callback_->callbackUpdate(dt);  // cb vt+0x48 (0x1015D790)
    if (placePending_ && m_IsEnable == 1) {
        placePending_ = false;
        if (m_LockType == kLockTypeCommode)
            commodePlace();
        else if (m_LockType == kLockTypeBarricade)
            barricadePlace();
        else
            visualPlace();  // (the others: nothing without a visual object)
    }

    // The GamePad application's second flag (+0x3E0): cleared (the callback's +0xAC cleared with
    // it is a word nothing reads, T158). The GamePad's application the use went through (0x102AABF0): 0xE
    // (DRC_AppDoorInteraction, which the table's init never fills), else the type's: 0x1E for a
    // barricade or a bar (APPMashing), 0x10 for the others (AppSlider)
    if (appClosed_) appClosed_ = false;

    DRCManager* drcManager = DRCManager::instance();

    // (a nested ternary: an if chain compiled to other instructions, a branch where the original selects)
    const i32 appType = m_LockType == kLockTypePadlock    ? kApplicationLockpick
                        : m_LockType == kLockTypeDigicode ? kApplicationDigicode
                        : (m_LockType == kLockTypeBarricade || m_LockType == kLockTypeBar)
                            ? i32(DRCManager::kMashingApplication)
                            : kApplicationSlider;

    const DRCApplication* application = drcManager ? drcManager->applicationAt(kApplicationDoorInteraction) : nullptr;
    if (!application && drcManager) application = drcManager->applicationAt(appType);

    // Its step once it's done (+0xD0's 1), with a use (+0x3E1) through it (+0x3E3), once
    // (+0x3E2): a bar plays the removal's end (0x1000039 succeeded, its bar then neither applied
    // nor rendered; else 0x100003A); a barricade being removed plays the removal's end
    // (0x1000036 succeeded, else 0x1000037) with only its planks' second visual rendered
    if (application && application->done() && used_ && applicationUsed_ && !applicationStepDone_) {
        if (m_LockType == kLockTypePadlock) {
            callback_->genericActionSet(kGenericActionLockpickEnd);
        } else if (m_LockType == kLockTypeDigicode) {
            callback_->genericActionSet(kGenericActionDigicodeEnd);
        } else if (m_LockType == kLockTypeBar) {
            callback_->genericActionSet(succeeded_ ? kGenericActionBarSucceeded : kGenericActionBarFailed);
            if (succeeded_) visualOff();  // (OBJ_ControlApplySet / RenderSet(m_Blocker, 0))
        } else if (m_LockType == kLockTypeBarricade && on_) {
            callback_->genericActionSet(succeeded_ ? kGenericActionRemovePlanksUp : kGenericActionRemovePlanksEnd);
            visualSet(kPlankVisualBase, false);
            visualSet(kPlankVisualNailed, true);
            visualSet(kPlankVisualDamaged, false);
            visualSet(kPlankVisualBroken, false);
        }

        applicationStepDone_ = true;
    }

    if (!callback_->inUse() && used_) {  // 0x10161CB0: +0xA0
        // The switch with that application, or for a commode, a bar, a hack, a card lock or a
        // barricade (0x1016C0C0's test: the application, or types 5, 6, 10, 8, 4)
        if (application || m_LockType == kLockTypeCommode || m_LockType == kLockTypeBar ||
            m_LockType == kLockTypeDrcHack || m_LockType == kLockTypeCardLock || m_LockType == kLockTypeBarricade) {
            useEnd(succeeded_);  // 0x1016E110

            // (0x102ACBE0(the application, 1): none current when it is, the callback's +0xAC
            // cleared: a word nothing reads, T158)
            if (drcManager) drcManager->currentClear(appType);

            // A use that failed shows m_Text_FailUnlock for 1.5 s (0x1016CC78). Padlocks only
            // without a lockpick (0x1016D570); a bar without the door's sound (its "Blocked
            // Door"); a digicode has its own screen and shows none; every other type (a key
            // card, a card lock, a hack, a barricade, a commode) shows it with the door's sound
            // 10 (Handle_Shake)
            if (m_Text_FailUnlock.txdRank != -1 && !succeeded_) {
                if (m_LockType == kLockTypePadlock) {
                    const AppInventory* inventory = drcManager ? drcManager->inventory() : nullptr;
                    if (!inventory || inventory->countOf(kItemLockpick) == 0) failShow(true);
                } else if (m_LockType == kLockTypeBar) {
                    failShow(false);
                } else if (m_LockType != kLockTypeDigicode) {
                    // A card lock, or a code card with the scanner's door hacking device
                    // (0x101E0520, 0x101D8200 on the GamePad's application 0x12): the failure's
                    // text rank 0x4C from now on
                    const bool cardReader =
                        m_LockType == kLockTypeCardLock ||
                        (m_LockType == kLockTypeKeyCard && ScannerPickable::cardCode(m_InventoryItem));

                    if (cardReader) {
                        APPAim* aim =
                            drcManager ? dynamic_cast<APPAim*>(drcManager->applicationAt(DRCManager::kAim)) : nullptr;
                        if (aim && aim->hackingDevice()) m_Text_FailUnlock.txdRank = kTextHackingDeviceFailure;
                    }

                    failShow(true);
                }
            }

            succeeded_ = false;
        }

        used_ = false;
        applicationUsed_ = false;
        callback_->genericActionSet(m_AnimToPlay);  // vt+0xF8(+0x400)
        if (m_LockType == kLockTypeBarricade) {
            // A barricade's next use: off 0x1000013, on the removal's 0x1000035, in the third
            // person. (Off with the application 0xE current, its off, vt+0x70(0): none)
            callback_->genericActionSet(on_ ? kGenericActionRemovePlanksBegin : kGenericActionNail);
            callback_->needToUseThirdPersonViewSet(true);
        }
    }

    if (m_LockType == kLockTypeDrcHack) hackUpdate(dt);
}

void DoorBlocker::activation() {
    // 0x1016D960
    user_ = callback_->user();  // +0x3DC = the callback's +0xA8
    used_ = true;               // (u16 +0x3E1 = 1)
    applicationStepDone_ = false;

    switch (m_LockType) {
        case kLockTypePadlock:
        case kLockTypeDigicode: {
            DRCManager* drcManager = DRCManager::instance();
            const AppInventory* inventory = drcManager ? drcManager->inventory() : nullptr;
            applicationUsed_ = false;
            succeeded_ = false;
            const bool available =
                m_LockType == kLockTypePadlock ? inventory && inventory->countOf(kItemLockpick) > 0 : on_;
            if (available && drcManager) {
                applicationUsed_ = true;
                const i32 type = m_LockType == kLockTypePadlock ? kApplicationLockpick : kApplicationDigicode;
                drcManager->applicationOpen(type);
                if (DRCApplication* application = drcManager->applicationAt(type)) {
                    application->resultPointerSet(&succeeded_);
                    application->doneClear();
                    application->closedPointerSet(&appClosed_);
                    if (m_LockType == kLockTypePadlock)
                        application->fieldC0Set(m_templateID);
                    else if (auto* keypad = dynamic_cast<APPDigicode*>(application))
                        keypad->codeSet(digicodeUnlockNumber_);
                }
            }

            break;
        }
        case kLockTypeKeyCard: {
            applicationUsed_ = true;
            Door* doorAi = door();  // 0x100A6800 on +0x3D8
            const DRCManager* drcManager = DRCManager::instance();
            if (AppInventory* inventory = drcManager ? drcManager->inventory() : nullptr;
                inventory && 0 < inventory->countOf(m_InventoryItem)) {
                succeeded_ = true;
                inventory->itemRemove(m_InventoryItem);  // 0x101F94C0
            }

            // The door's 0x1016D2B0: item 0x14 accepted, 0x15 refused (0x1003A180 on its helper)
            if (doorAi) {
                doorAi->sharedSoundPlay(succeeded_ ? kItemKeyCardAccepted : kItemKeyCardRefused, false);
            }

            break;
        }
        case kLockTypeBarricade: {
            callback_->cancelledSet(false);  // cb+0xA3
            const DRCManager* drcManager = DRCManager::instance();
            AppInventory* inventory = drcManager ? drcManager->inventory() : nullptr;  // 0x102AABF0(0xC)

            if (!on_) {
                // Nailing: (the AI director's statistic 0x102E1280(0x18): [I] not mirrored) a plank taken
                // (0x101F4450(0x207, 1)), the planks shown (0x1016CE60), succeeded, the generic action
                // 0x10000 (the interaction's end), the door's zombie damage cleared (D+0x644) and its
                // sound 0x1E (GPE_Door_BarricadeOn_Gen, 0x1016D290)
                if (inventory) inventory->take(kItemPlank, 1);
                barricadeShow();
                succeeded_ = true;
                applicationUsed_ = false;
                callback_->genericActionSet(kGenericActionInteractionEnd);
                if (Door* doorAi = door()) {
                    doorAi->damageSet(0.0f);
                    doorAi->sharedSoundPlay(kItemBarricadeOn, false);
                }
            } else if (!inventory || inventory->countOf(kItemHammer) < 1) {
                // Removing without the hammer any more (0x1016D540): the use cancelled
                callback_->cancelledSet(true);
                used_ = false;
                succeeded_ = false;
                applicationUsed_ = false;
            } else {
                // Removing: the mashing application asked (0x102AC4B0(0x1E, 1)), its result into the
                // lock's succeeded (+0xB8 = +0x3D5, 0x101CF340), not done (+0xD0's 1), its second flag
                // the lock's +0x3E0 (+0xBC, 0x101CF320), opened in mode 4 on the door (0x102ACA00)
                applicationUsed_ = true;
                succeeded_ = false;
                if (DRCManager* manager = DRCManager::instance()) {
                    manager->applicationOpen(DRCManager::kMashingApplication);
                    if (DRCApplication* application = manager->applicationAt(DRCManager::kMashingApplication)) {
                        application->resultPointerSet(&succeeded_);
                        application->doneClear();
                        application->closedPointerSet(&appClosed_);
                    }

                    manager->mashingOpen(kMashingModeBarricade, door_);
                }
            }

            break;
        }
        case kLockTypeBar:
            // A bar: the mashing application asked (0x102AC4B0(0x1E, 1)), its result into the lock's
            // succeeded (+0xB8 = +0x3D5, 0x101CF340), not done (+0xD0's 1), its second flag the lock's
            // +0x3E0 (+0xBC, 0x101CF320), opened in mode 5 on the door (0x102ACA00)
            applicationUsed_ = true;
            succeeded_ = false;
            if (DRCManager* manager = DRCManager::instance()) {
                manager->applicationOpen(DRCManager::kMashingApplication);
                if (DRCApplication* application = manager->applicationAt(DRCManager::kMashingApplication)) {
                    application->resultPointerSet(&succeeded_);
                    application->doneClear();
                    application->closedPointerSet(&appClosed_);
                }

                manager->mashingOpen(kMashingModeBar, door_);
            }

            break;
        case kLockTypeCardLock:
            // A card lock: no application (+0x3E3 = 0); a locked one fails (+0x3D5 = 0), so its use only
            // ever shows m_Text_FailUnlock and the door's sound 10 (the update, 0x1016CC78)
            applicationUsed_ = false;
            if (on_) succeeded_ = false;

            break;
        case kLockTypeDrcHack: {
            // A DRC hack, used with E: no application (+0x3E3 = 0), a use to finish (+0x3E1). It succeeds
            // only once the door's scanner pickable is analysed (0x1001B0F0, 0x101E0570) and the Prepper's
            // test (m_PrepperHack_trigTest, else the door's gate 0x10152680) passes; otherwise the update
            // shows m_Text_FailUnlock and plays the door's sound 10
            applicationUsed_ = false;
            used_ = true;
            const ScannerPickable* pickable = door_ ? instanceOf<ScannerPickable>(door_) : nullptr;
            if (pickable && pickable->analysed()) {
                if (!m_PrepperHack_trigTest.hasMethod()) {
                    const Door* doorAi = door();
                    if (doorAi && doorAi->hackGateOk()) succeeded_ = true;
                } else if (m_PrepperHack_trigTest.run() != 0) {
                    succeeded_ = true;
                }
            }

            break;
        }
        case kLockTypeAttachment:
        case kLockTypeCommode:
            succeeded_ = true;  // (the switch's default)
            applicationUsed_ = true;
            break;
        default:
            break;  // (the default of 0x1016D960 is the cases 0 and 5 above; 1 and 2 are the Wii U's)
    }

    callback_->promptShow(false);  // cb vt+0x58(0)
}

void DoorBlocker::barricadePlace() {
    // 0x1016C0C0 with +0x3E4 and m_IsEnable 1: the planks applied and rendered by m_IsOn, then at the
    // door's position plus m_Visual.m_Position in the planks' axes (OBJ_VecLocalToGlobal, vt+0x1C)
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    OBJ* blockerObject = blocker();
    if (!blockerObject || !door_) return;

    aiFunctions.OBJ_ControlApplySet(blockerObject, on_ ? 1 : 0);
    aiFunctions.OBJ_ControlRenderSet(blockerObject, on_ ? 1 : 0);

    Gear::Vec3 offsetInWorld;
    aiFunctions.OBJ_VecLocalToGlobal(blockerObject, &visualPosition_, &offsetInWorld);

    const Gear::Vec3 doorPosition = door_->posGet();
    const Gear::Vec3 position{offsetInWorld.x + doorPosition.x, doorPosition.y + offsetInWorld.y,
                              doorPosition.z + offsetInWorld.z};

    blockerObject->posSet(&position);
}

void DoorBlocker::failShow(bool sound) {
    // 0x1016CC78 (a bar's, 0x1016C0C0's type 6 branch: the text alone)
    InteractiveCallback& callback = *callback_;
    if (!callback.user() && user_) {
        callback.userSet(user_);
        callback.timedTextShow(m_Text_FailUnlock, kFailTextSeconds);  // 0x1015DF70
        callback.userSet(nullptr);
    } else {
        callback.timedTextShow(m_Text_FailUnlock, kFailTextSeconds);
    }

    // The door's sound 10 (0x1003A180 on the helper of the door of 0x100F6650)
    if (!sound) return;
    if (Door* doorAi = door()) doorAi->sharedSoundPlay(kItemHandleShake, false);
}

void DoorBlocker::visualPlace() {
    // 0x1016C0C0 with +0x3E4 and m_IsEnable 1, the branch for the types but 4 and 5 with a visual (a
    // bar, its brackets): the visual applied and rendered by m_IsOn, at the door's position plus
    // m_Visual.m_Position in its own axes (OBJ_VecLocalToGlobal, vt+0x1C), its sight and banking the
    // door's Y and Z (vt+0x2C, vt+0x34; the visual's vt+0x30)
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    OBJ* blockerObject = blocker();
    if (!blockerObject || !door_) return;

    aiFunctions.OBJ_ControlApplySet(blockerObject, on_ ? 1 : 0);
    aiFunctions.OBJ_ControlRenderSet(blockerObject, on_ ? 1 : 0);

    Gear::Vec3 offsetInWorld;
    aiFunctions.OBJ_VecLocalToGlobal(blockerObject, &visualPosition_, &offsetInWorld);

    const Gear::Vec3 doorPosition = door_->posGet();
    const Gear::Vec3 position{offsetInWorld.x + doorPosition.x, doorPosition.y + offsetInWorld.y,
                              doorPosition.z + offsetInWorld.z};

    blockerObject->posSet(&position);

    const Gear::Vec3 sight = door_->sightGet();
    const Gear::Vec3 banking = door_->bankingGet();
    blockerObject->sightBankingSet(&sight, &banking);
}

void DoorBlocker::commodePlace() {
    // 0x1016C0C0 with +0x3E4 and m_IsEnable 1: the visual applied and rendered by m_IsOn, then for
    // a commode its places in the door's initial frame and the commode put at the one m_IsOn says
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    OBJ* blockerObject = blocker();
    if (!blockerObject || !door_) return;

    aiFunctions.OBJ_ControlApplySet(blockerObject, on_ ? 1 : 0);
    aiFunctions.OBJ_ControlRenderSet(blockerObject, on_ ? 1 : 0);
    Door* doorAi = door();  // 0x100A6800 (+0x434)
    if (!doorAi) return;

    // The door's interaction point (its callback's vt+0x70, 0x100F65B0) in the door's axes
    const Gear::Vec3 doorPosition = doorAi->object->posGet();
    const Gear::Vec3 interactionPoint = doorAi->callback().point();
    const Gear::Vec3 relative{interactionPoint.x - doorPosition.x, interactionPoint.y - doorPosition.y,
                              interactionPoint.z - doorPosition.z};
    Gear::Vec3 local;

    aiFunctions.OBJ_VecGlobalToLocal(doorAi->object, &relative, &local);

    // The door's initial frame (0x102FF6F0 from D+0x5AC, D+0x5B8): the places on its floor
    Gear::Vec3 rows[3];
    frameRows(doorAi->initSight(), doorAi->axis(), rows);
    const Gear::Vec3 floorOrigin = doorAi->initPosition();  // D+0x5D0
    auto placeOnFloor = [&](f32 along, f32 across) {
        const f32 zero = 0.0f;
        return Gear::Vec3{floorOrigin.x + ((rows[0].x * along + rows[1].x * across) + rows[2].x * zero),
                          floorOrigin.y + ((rows[0].y * along + rows[1].y * across) + rows[2].y * zero),
                          floorOrigin.z + ((rows[0].z * along + rows[1].z * across) + rows[2].z * zero)};
    };

    const f32 along = local.x + visualPosition_.x;
    const f32 across = local.y + visualPosition_.y;
    onPosition_ = placeOnFloor(along, across);  // +0x418: in front of the door, m_Visual.m_Position out
    const Gear::Vec3 initSight = doorAi->initSight();
    const Gear::Vec3 axis = doorAi->axis();
    const Gear::Vec3 facing{-initSight.x, -initSight.y, -initSight.z};  // facing the door
    OBJ* brokenCommode = restoredMoved_ ? destroyedBlocker() : nullptr;

    if (!brokenCommode) {
        aiFunctions.OBJ_ControlApplySet(blockerObject, 1);
        aiFunctions.OBJ_ControlRenderSet(blockerObject, 1);

        // +0x424: m_CommodeDistance along the door's X (side 0) or back (side 1)
        offPosition_ = placeOnFloor(m_CommodeSide == 0 ? m_CommodeDistance + along : along - m_CommodeDistance, across);
        blockerObject->posSet(on_ ? &onPosition_ : &offPosition_);  // vt+0x1C
        blockerObject->sightBankingSet(&facing, &axis);              // vt+0x30
    } else {
        // Restored moved: the broken commode a quarter of a metre along the door's X from the place
        aiFunctions.OBJ_ControlApplySet(blockerObject, 0);
        aiFunctions.OBJ_ControlRenderSet(blockerObject, 0);
        aiFunctions.OBJ_ControlApplySet(brokenCommode, 1);
        aiFunctions.OBJ_ControlRenderSet(brokenCommode, 1);

        const Gear::Vec3 doorX = doorAi->initX();
        const Gear::Vec3 brokenPosition{doorX.x * kBrokenCommodeOffset + onPosition_.x,
                                        onPosition_.y + doorX.y * kBrokenCommodeOffset,
                                        onPosition_.z + doorX.z * kBrokenCommodeOffset};

        brokenCommode->posSet(&brokenPosition);
        brokenCommode->sightBankingSet(&facing, &axis);
    }
}

void DoorBlocker::lateUpdate() {
    // 0x1016E060: a commode's base follows its visual (its +0x38); every other type, whatever it is,
    // the door's object (+0x3D8). The base is that object's position and sight; the callback is
    // enabled while offered (+0x3D4), a hack lock not while it is armed and not done.
    OBJ* baseObject = m_LockType == kLockTypeCommode ? blocker() : door_;
    if (!baseObject) return;

    callback_->baseSet(baseObject->posGet(), baseObject->sightGet());  // +0x330 (cb+0x228), +0x324 (cb+0x21C)
    callback_->enable(offered_ && !(m_LockType == kLockTypeDrcHack && hackArmed_ && !hackDone_));  // +0x1A9 (cb+0xA1)
}

void DoorBlocker::hackArm() {
    // 0x1016D120
    if (m_LockType != kLockTypeDrcHack) return;

    hackTime_ = 0.0f;  // +0x440
    hackWait_ = kHackWaitSeconds;  // +0x438
    if (DialogManager* dialogManager = DialogManager::instance()) {
        dialogManager->ownerPlay(door_, 0, false, m_PrepperHack_dialogInit, 0, kHackDialogPriority);  // 0x10298830
    }

    hackArmed_ = true;  // +0x43C
    scannerLog(kScannerLogHackArmed, door_);  // (tools)

    // The lock written off for the door's save record (0x101BFB20 through 0x100A6800), then on again
    m_IsEnable = 0;
    on_ = false;
    if (Door* doorAi = door()) doorAi->saveRecord();
    m_IsEnable = 1;
    on_ = true;
}

void DoorBlocker::hackEnd() {
    // 0x1016D080
    if (m_LockType != kLockTypeDrcHack) return;

    hackWait_ = -1.0f;
    if (DialogManager* dialogManager = DialogManager::instance()) {
        dialogManager->ownerPlay(door_, 0, false, m_PrepperHack_dialogEnd, 0, kHackDialogPriority);  // 0x10298830
    }

    hackDone_ = true;  // +0x43D
    scannerLog(kScannerLogHackDone, door_);  // (tools)
    useEnd(true);  // 0x1016E110(1)

    // The door's sound 0x1A (0x1003A180(0x1A, 0, 0, 0, 0, -1, 0) on its helper)
    if (Door* doorAi = door()) doorAi->sharedSoundPlay(kItemHackDone, false);
}

void DoorBlocker::hackUpdate(f32 dt) {
    // 0x1016C0C0's end (0x1016CD65)
    if (!hackArmed_ || hackDone_) return;

    // The Prepper's test: m_PrepperHack_trigTest's run (0x102FE8D0) when it has a method (+0x98, the
    // trigger's +0x28), else the door's gate (0x10152680)
    bool testPassed = false;
    if (!m_PrepperHack_trigTest.hasMethod()) {
        Door* doorAi = door();
        testPassed = doorAi && doorAi->hackGateOk();
    } else {
        testPassed = m_PrepperHack_trigTest.run() != 0;
    }

    if (hackWait_ <= 0.0f) {
        if (testPassed) hackEnd();
    } else {
        hackWait_ = hackWait_ - std::min(hackWait_, dt);  // MTH_FloatMin(wait, dt)
    }

    hackTime_ = hackTime_ + dt;  // +0x440
}

}  // namespace Rabbids
