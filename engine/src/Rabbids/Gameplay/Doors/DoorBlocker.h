#pragma once

#include <memory>

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::DoorBlocker (hash 0x649C41A8, size 0x448, registration 0x1016E730, constructor
// 0x1016BDC0, vtable 0x10332E28; base rabbids::AIBasic): a door's lock, one of its m_Locks
// (key-card readers, barricades, bars, padlocks, commodes, digicodes, DRC hacks). What the door's
// ordinary use reads is mirrored: whether a lock is active (0x1016CFE0) and on (m_IsOn), so blocks
// the door (0x10155680), the barricade rule the door's init applies, the side tests against its
// visual (the door's 0x101529D0 / 0x10155760), the switch-off of an opening door (0x1016D5A0,
// 0x1016DE80) and the switch after a use (0x1016E110), which the door's Exec_Lock and Exec_RealLock
// run too. The commode (type 5, docs/gpe/commodes.md) runs whole: its callback (Q, "PUSH"),
// the shelf it places in front of the door or aside (its update 0x1016C0C0, its late update
// 0x1016E060) and the switch once the player's push (behaviour 0x4C) is over. So does the key card
// (type 7): its callback ("USE KEYCARD") on the door, its activation (0x1016D960: the card taken from
// the inventory, the reader's sound) and, once the use is over, the switch that opens the door, or
// "Keycard Required" for 1.5 s. So does the barricade's nailing (type 4, off: Q, "NAIL BARRICADE"
// with the hammer and a plank, else "Need hammer" / "Need planks"; a plank taken, the planks shown,
// the door's sound 0x1E, every barricade of the door on), its planks' place, the zombies' strength it
// adds (m_Overtime) and the boards' damage and burst; and its removal (on, "REMOVE BARRICADE": the
// third-person removal through the GamePad's mashing application, rabbids::APPMashing, mode 4;
// succeeded, every barricade off). So does a bar (type 6: "REMOVE BAR" from its side, the mashing in
// mode 5, the bar hidden and switched off) and the placement of a bar's and its brackets' (type 0)
// visuals. So does every type's try: the callback of each lock, whatever its type, is updated, enabled
// while offered and used, and a use that fails shows m_Text_FailUnlock with the door's sound 10
// (a card lock, type 8, always fails; a DRC hack, type 10, succeeds once its door is analysed;
// docs/gpe/doors.md 11.1).
namespace Rabbids {

class Door;

class DoorBlocker {
public:
    // From the door's m_Locks element (the struct's values over rabbids_DoorBlocker's defaults)
    explicit DoorBlocker(const reflx::View& values);

    // 0x1000B810 on +0x3D8 (the door's init): the door's object
    void objectSet(OBJ* doorObject) { door_ = doorObject; }

    // vt+0x10 (0x1016E250): the callback set up on the door's object (its initial frame), its
    // delegates and text; the run-time flags cleared, the placement asked for (+0x3E4), the hack not
    // armed (+0x438 −1, +0x43C / +0x43D). A barricade (4): its damage cleared (+0x3FC; +0x3E8..+0x3F4
    // too, [I] what reads them isn't traced), of its planks' visual modifiers only the second
    // rendered, m_Visual.m_Position's height 1.5 and its y ±0.02, on: the removal's generic action
    // (0x1000035) in the third person; its planks out of the callback's collision tests (0x10161350);
    // its camera's default mode 0 and its mode −1 but 4. A bar (6): the camera's and the exclusion.
    // m_PrepperHack_trigTest is bound to the door's AI modifier `owner` here (the engine's load binds
    // a reflected trigger to the modifier being loaded, ai::Trigger)
    void init(MDF* owner);

    // vt+0x48 (0x1016C0C0, the door's update while the player is near): the callback's update, the
    // commode or the planks placed when asked (+0x3E4), and the switch once its use is over (a
    // barricade's generic action and third person then set again); at its end a DRC hack's wait
    // (hackUpdate). [I] Every type's part is mirrored (the exit actions of the planks and the bar, the
    // failure text); the GamePad applications' own screens are not this class's.
    void update(f32 dt);

    // 0x1016E060 (the door's late update, 0x10152040): the callback's base, the commode's position
    // and sight (the door's object's for the others), and its enable: offered (+0x3D4). [I] Every type's
    // callback is offered through it (a commode's, a key card's and a barricade's among them).
    void lateUpdate();

    // 0x1016CFE0: type 0 never; type 5 when enabled and not restored moved (+0x430); the others
    // when enabled
    bool active() const;
    bool on() const { return on_; }              // +0x34 m_IsOn
    i32 type() const { return m_LockType; }      // +0x54 m_LockType
    i32 enable() const { return m_IsEnable; }    // +0x30 m_IsEnable
    void enableSet(i32 enabled) { m_IsEnable = enabled; }

    // 0x1016DE20 / 0x1016D600: the bit the save captures and applies for this blocker.
    bool saveUnlocked() const;
    void saveUnlockedRestore(bool unlocked);
    i32 digicodeUnlockNumber() const { return digicodeUnlockNumber_; }  // +0x68
    void digicodeUnlockNumberSet(i32 number) { digicodeUnlockNumber_ = number; }
    bool useOneTime() const { return m_UseOneTime; }  // +0xFC m_UseOneTime
    void useOneTimeSet(bool oneTime) { m_UseOneTime = oneTime; }

    // +0x3E5: it was switched off once (0x1016DE80); with m_UseOneTime, no prompt any more
    bool usedOnce() const { return usedOnce_; }

    // +0x3D4: its prompt is offered (the door's update writes it, 0x10152090)
    void offeredSet(bool isOffered) { offered_ = isOffered; }
    bool offered() const { return offered_; }

    // +0x43C / +0x43D: a DRC hack armed and not done (the door's 0x10155DD0)
    bool hackArmed() const { return hackArmed_ && !hackDone_; }

    // --- The Prepper's hack (type 10; docs/gameplay/scanner.md 5) ---
    // 0x1016D120 (the scanner's analysis of the door, 0x101E05D0): a hack lock's 5 s wait (+0x438, the
    // time +0x440 0), the Prepper's m_PrepperHack_dialogInit line on the door's object (0x10298830(the
    // door, 0, 0, the line, 0, 3)), armed (+0x43C); then, the lock written off (m_IsEnable 0, m_IsOn
    // false), the door's save record (0x101BFB20) and the lock back on (1, true)
    void hackArm();

    // 0x1016D080: a hack lock's end: the wait −1, the Prepper's m_PrepperHack_dialogEnd line, done
    // (+0x43D), the switch of a use that succeeded (0x1016E110(1): off, the door opened) and the door's
    // sound 0x1A (0x1003A180)
    void hackEnd();

    // m_InventoryItem (+0x58): a card lock's card (type 7)
    i32 inventoryItem() const { return m_InventoryItem; }

    // --- The barricade (type 4) and the zombies (the door's 0x101524B0, 0x10152ED0, 0x10156000) ---
    f32 overtime() const { return m_Overtime; }        // +0x100 m_Overtime: a nailed one's strength
    f32 overtimeDrc() const { return m_OvertimeApplicationDRC; }  // +0x104 m_OvertimeApplicationDRC: while used
    bool used() const { return used_; }               // +0x3E1: a use to finish

    // 0x1016D1D0: the door's damage: off, kept as the base (+0x3FC); on, past the base, the boards'
    // stage (+0x3F8) 1 past a third of m_Overtime, 2 past two thirds, 3 past it (0x1016D2E0)
    void damage(f32 doorDamage);

    // 0x1016D010 (a locked door's burst): the planks neither applied nor rendered, the stage 3's
    // look and dust (0x1016D2E0(3)), off (0x1016DE80(0))
    void burst();

    // 0x1016D5A0: its visual's object (m_Visual.m_Blocker) no longer applied nor rendered
    void visualOff();

    // 0x1016CE60: a barricade's visual applied and rendered, of its object's visual modifiers
    // (class 3) only the second (index 1) rendered
    void barricadeShow();

    // 0x1016E110: the switch after a use that succeeded: m_IsOn flipped (0x1016DE80); then a
    // padlock, card, digicode or hack lock (types 3, 7, 8, 9, 10) sets its door's padlocks the same
    // (0x1016E020) and, switched off, opens the door for its user (+0x3DC, 0x10156000(user, 0, 1,
    // 0)), a card or digicode (7, 9) switching every lock off (0x10155F40); a barricade (4) sets its
    // door's barricades the same (0x1016DF50). The commode's use and the door's Exec_Lock and
    // Exec_RealLock (a lock that's off switched on) call it.
    void useEnd(bool succeeded);

    // +0x38C m_Text_FailUnlock: what a failed use shows for 1.5 s
    const StringStruct& failText() const { return m_Text_FailUnlock; }

    // +0x444: 2 at a begin, counting down by the updates (the door's Test_PlayerTryToOpen)
    u32 tries() const { return tries_; }

    // 0x1016DE80: m_IsOn; switched on, the callback's text m_Text_Unlock (and trig_exec_lock run),
    // switched off, +0x3E5 and m_Text_Lock (and trig_exec_unlock run); the visual placed again at
    // the next update (+0x3E4). [I] The trigger lists run when they have a method (ai::Trigger::hasMethod; the
    // DLL's own test is not traced).
    void onSet(bool on);

    // Ours (co-op, docs/after-finishing/coop.md 12.10): a lock's state as the other machine has it (its use's effect without the
    // use): m_IsEnable, m_IsOn (through onSet, so the text and the shelf follow) and whether it was ever used
    void coopSet(bool on, i32 enable, bool usedOnce);
    bool usedOnceValue() const { return usedOnce_; }

    // m_Visual.m_Blocker (+0x38): the bar, plank, padlock or commode object, null for none; the
    // level's object, which the world runs (ai::EngineInterface's levelObjectGet stand-in,
    // docs/deviations.md T9, T22).
    OBJ* blocker() const;

    // m_Visual.m_DestroyedBlocker (+0x4C): the broken commode shown in its place (+0x430)
    OBJ* destroyedBlocker() const;

    // +0x3D8: the door's object (0x100F6650)
    OBJ* doorObject() const { return door_; }

    // +0x1C, the lock's own object as an AIBasic: none for a door's lock (nothing sets it)
    OBJ* object() const { return nullptr; }

    // --- The commode (type 5), for the player's push (behaviour 0x4C) ---
    InteractiveCallback& callback() { return *callback_; }  // +0x108 m_LockUnlockCallback
    const InteractiveCallback& callback() const { return *callback_; }
    i32 commodeSide() const { return m_CommodeSide; }             // +0x5C m_CommodeSide
    f32 commodeDistance() const { return m_CommodeDistance; }     // +0x60 m_CommodeDistance
    f32 commodeSynchroOffset() const { return m_CommodeSynchroOffset; }  // +0x64 m_CommodeSynchroOffset

    // +0x418 / +0x424: the commode's place in front of the door and aside, as the last placement
    // computed them
    const Gear::Vec3& onPosition() const { return onPosition_; }
    const Gear::Vec3& offPosition() const { return offPosition_; }

    // What the push's end writes (0x10101A60, state 2): used (+0x3E1) and succeeded (+0x3D5), so
    // the update switches it once the use is over
    void pushDone() {
        used_ = true;
        succeeded_ = true;
    }

private:
    i32 m_templateID = 0;  // +0xF8, m_templateID
    i32 digicodeUnlockNumber_ = -1;

    // 0x1016D660 (cb+0x188): may the player use it; a commode's always (+0x444 = 2). [I] The
    // padlock's, barricade's and digicode's checks (types 3, 4, 9) are mirrored too, from the inventory's
    // quest items.
    bool beginCheck(Player* player);

    // 0x1016D960 (cb+0x198, the callback's use): the user kept (+0x3DC), a use to finish (+0x3E1;
    // +0x3E2 cleared); a key card (7) succeeds with the card in the inventory (the GamePad's
    // inventory's count, 0x101F6E30), which is taken off (0x101F94C0), and the reader's sound (the
    // door's 0x1016D2B0: item 0x14, 0x15 refused); the types without a use of their own (0, 5) succeed;
    // then the prompt hidden (cb vt+0x58(0)). [I] The other types' uses are mirrored below too
    // (the GamePad's applications 6, 0x10, 0x11, 0x1D, 0x1E, the barricade's planks, the hack's test); the
    // lockpick, keypad and mashing screens themselves are the applications', not this class's
    void activation();

    // 0x1016C0C0's failure (0x1016CC78): m_Text_FailUnlock shown 1.5 s to the user (the callback's
    // user, else the activation's for the while), the door's sound 10 unless `sound` is off (a bar's)
    void failShow(bool sound);

    // The commode's placement (0x1016C0C0's type 5 part, with +0x3E4)
    void commodePlace();

    // The planks' placement (0x1016C0C0's type 4 part, with +0x3E4): at the door's position plus
    // m_Visual.m_Position in the planks' own axes (OBJ_VecLocalToGlobal)
    void barricadePlace();

    // A bar's or an attachment's placement (0x1016C0C0's branch for the types but 4 and 5 with a
    // visual, +0x3E4): at the door's position plus m_Visual.m_Position in its axes, with the door's
    // sight and banking
    void visualPlace();

    // 0x1016D660's barricade: off (nailing), with the hammer (0x1FF) and a plank (0x207), else the
    // refusal; on (removing), with the hammer
    bool barricadeBegin(Player* player);

    // 0x1016D660's refusal: AITexts' entry `rank` (the players list's m_LocalizationMenuBank, its
    // file 7; 0x20 "Need planks", 0x21 "Need hammer") shown 1.5 s to the player (0x1015DF70)
    void refuse(Player* player, i32 rank);

    // 0x1016E1F0: the planks' visual modifier (class 3) `index` rendered or not
    void visualSet(i32 index, bool on);

    // 0x1016D2E0: the boards' stage: 1 and 2 the third visual, 3 the fourth; the stage's dust
    // (VFX_Dust_WoodPlank_Step1..3, 7A300179..7B, loaded once) copied at the planks
    // (OBJ_DuplicatePosSet), applied and rendered
    void damageShow(i32 stage);

    i32 m_IsEnable = 0;                // +0x30 m_IsEnable
    bool on_ = false;                  // +0x34 m_IsOn
    u32 blockerKey_ = 0;               // +0x38 m_Visual.m_Blocker
    Gear::Vec3 visualPosition_;        // +0x40 m_Visual.m_Position
    u32 destroyedKey_ = 0;             // +0x4C m_Visual.m_DestroyedBlocker
    i32 m_LockType = 0;                // +0x54 m_LockType
    i32 m_InventoryItem = 0;           // +0x58 m_InventoryItem
    i32 m_CommodeSide = 0;             // +0x5C m_CommodeSide
    f32 m_CommodeDistance = 0;         // +0x60 m_CommodeDistance
    f32 m_CommodeSynchroOffset = 0;    // +0x64 m_CommodeSynchroOffset
    bool m_UseOneTime = false;         // +0xFC m_UseOneTime
    f32 m_Overtime = 0;                // +0x100 m_Overtime
    f32 m_OvertimeApplicationDRC = 0;  // +0x104 m_OvertimeApplicationDRC

    // +0x108 m_LockUnlockCallback (its delegates point at this lock: the door's m_Locks isn't
    // resized after its constructor)
    std::unique_ptr<InteractiveCallback> callback_;
    StringStruct m_Text_Lock;        // +0x378 m_Text_Lock
    StringStruct m_Text_FailUnlock;  // +0x38C m_Text_FailUnlock (its rank +0x398)
    StringStruct m_Text_Unlock;      // +0x3A0 m_Text_Unlock
    OBJ* door_ = nullptr;            // +0x3D8

    // +0x3DC: the user its activation keeps (0x1016D960, the callback's +0xA8); a commode's push
    // doesn't activate it: null, so its switch-off's open (useEnd) is the door's own opener's
    Player* user_ = nullptr;
    bool offered_ = false;              // +0x3D4
    bool succeeded_ = false;            // +0x3D5: the last use succeeded
    bool used_ = false;                 // +0x3E1: a use to finish (the switch once the callback isn't in use)
    bool applicationStepDone_ = false;  // +0x3E2: the use's GamePad step done (types 3, 4, 6, 9's)
    bool appClosed_ = false;            // +0x3E0: the GamePad application's second flag (its +0xBC)
    bool applicationUsed_ = false;      // +0x3E3: the use went through a GamePad application (set by the activation)
    bool placePending_ = true;          // +0x3E4: the visual placed at the next update
    bool usedOnce_ = false;             // +0x3E5
    bool initialOn_ = false;            // +0x3E6: m_IsOn at init
    i32 damageStage_ = 0;               // +0x3F8: the boards' stage (not reset by the init)
    f32 damageBase_ = 0;                // +0x3FC: the door's damage when nailed
    i32 m_AnimToPlay = 0;               // +0x400: the callback's m_AnimToPlay at init (vt+0xB0)
    Gear::Vec3 onPosition_;             // +0x418
    Gear::Vec3 offPosition_;            // +0x424

    // +0x430: a type 5 a save restored as moved from its initial state (0x101BDFA0 -> 0x10156330 ->
    // 0x1016D600: not active, its m_DestroyedBlocker shown in its place), set by saveUnlockedRestore.
    bool restoredMoved_ = false;
    Door* door() const;  // +0x434: the door's AI (0x100A6800 on +0x3D8)
    u32 tries_ = 0;      // +0x444: 2 at a begin, counting down by the updates

    // 0x1016C0C0's end: an armed hack not done counts its wait down (by dt, at most what's left); at
    // its end the Prepper's test (m_PrepperHack_trigTest's run when it has a method, else the door's
    // gate 0x10152680) ends it (0x1016D080); the hack's time (+0x440) counted
    void hackUpdate(f32 dt);

    std::vector<ai::Trigger> lockExec_;    // +0x3B4 trig_exec_lock
    std::vector<ai::Trigger> unlockExec_;  // +0x3C4 trig_exec_unlock
    ai::Trigger m_PrepperHack_trigTest;    // +0x70 m_PrepperHack_trigTest
    i32 m_PrepperHack_dialogInit = -1;     // +0xF0 m_PrepperHack_dialogInit
    i32 m_PrepperHack_dialogEnd = -1;      // +0xF4 m_PrepperHack_dialogEnd
    f32 hackWait_ = -1.0f;                 // +0x438
    f32 hackTime_ = 0.0f;                  // +0x440
    bool hackArmed_ = false;               // +0x43C
    bool hackDone_ = false;                // +0x43D
    mutable OBJ* blocker_ = nullptr;       // m_Visual.m_Blocker's object, once resolved
    mutable OBJ* destroyed_ = nullptr;     // m_Visual.m_DestroyedBlocker's
    mutable bool blockerResolved_ = false;
    mutable bool destroyedResolved_ = false;
};

}  // namespace Rabbids
