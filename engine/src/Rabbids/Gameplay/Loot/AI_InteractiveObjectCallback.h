#pragma once

#include <memory>
#include <vector>

#include "Gear/Math/Math.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Gameplay/Loot/LootSpawners.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Gear/Types.h"

// The loot container, and the diagnostic that follows its use. rabbids::AI_InteractiveObjectCallback
// (registered name `rabbids::AI_InteractiveObjectCallback`, hash 0x3788BB4A, registration 0x10178970) is the
// object the player searches: the lockers, boxes, cupboards, suitcases, the Safe House's chest and the zombies'
// bodies. It holds the items, the animated parts of its doors and drawers, the enter and exit callbacks and the
// dialogues. The namespace `Rabbids::loot_trace` at the end is ours, not the game's: the ZD_LOOT_TRACE diagnostic.
// Was: ai_interactive_object_callback.h (the class), loot_trace.h (the diagnostic's three functions).
// Specified by docs/gameplay/loot.md (the class: sections 1 to 5; the trace: section 9) and docs/engine.md
// (the debug variables).

namespace Rabbids {

struct Player;

// rabbids::AI_InteractiveObjectCallback (hash 0x3788BB4A, size 0x620, registration 0x10178970,
// vtable 0x10333AF0; base rabbids::RessourceSpawner): a loot container. The lockers, cupboards,
// boxes, suitcases and medical boxes the levels place, the Safe House's chest (type 6), and the
// zombies' bodies (Zombie_Actor_Loot, type 2; the previous survivor's, type 9) are ones. It holds
// its items (m_itemsToLoot, drawn at its reset), an enter callback whose use opens it (its animated
// parts, its sounds) and hands it to the GamePad's inventory for the looting (the DRC manager's
// 0x102AC8C0), and an exit callback whose use closes it. docs/gameplay/loot.md.
class AI_InteractiveObjectCallback final : public RessourceSpawner {
public:
    static constexpr const char* kClassName = "rabbids::AI_InteractiveObjectCallback";

    // rabbids::ItemLootStruct (0xC): an item, its count and the chance in percent it stays at the
    // reset's draw (an item added at run time takes 100)
    struct Item {
        i32 type = -1;           // +0 m_type
        i32 count = 0;           // +4 m_nbItem
        i32 randomPercent = 100; // +8 m_randomPercent
    };

    explicit AI_InteractiveObjectCallback(const reflx::View& values);
    ~AI_InteractiveObjectCallback() override;
    static const std::vector<AI_InteractiveObjectCallback*>& allInstances();  // tools only

    // vt+0x10 (0x10178660): the base's reset (0x10238FB0), the two callbacks on the object with
    // their delegates, the animated parts still and closed, the dialogs' index 0; then, with a hub
    // (0x10238F60), the items emptied for the resources manager, else with m_isRandomGenerated each
    // item drawn (DAT_1035C010: kept when (s >> 8 ^ s) % 100 < m_randomPercent, never 0x219)
    void reset() override;

    // InteractiveApplyOff_CB (0x10176830 -> 0x101779B0), hooked by the reset on the AI modifier's
    // apply-off event (0x15FFFF): the enter and the exit callbacks off (+0x109, +0x379)
    static void callbackApplyOff(ai::Model* instance);

    // vt+0x14 (0x10178540): the locks' reset (none in the data); with m_Save, the saved items and
    // dialogs' index (0x101BE180, savedRead); an empty container of the types 1, 3, 4, 5, 7, 8 and 13 shown open
    // (0x10177E90); the empty text's latch cleared (+0x5AD)
    void init() override;

    // vt+0x18 (0x101784E0): its sound helper (+0x5B4) on the object, its list +0x5F8 untracked
    void start() override;

    // vt+0x1C -> vt+0x48 (0x10176DC0): the callbacks enabled (the enter while closed and still, for
    // a body or with a backpack; the exit while open and still, with items or for the chest), their
    // updates, their bases at the object, the animated parts; vt+0x50 (0x10176D80): the locks' late
    // update (none)
    void update(f32 dt) override;

    // --- The items (AI_InteractiveObjectCallback.cpp) ---
    i32 lootType() const { return m_lootType; }   // +0x58 m_lootType

    // 0x10177860: its animated parts' objects (m_animatedParts' m_obj) appended to `out` (the scanner's
    // sight ray leaves them out, 0x101D8B20)
    void partObjectsGet(std::vector<OBJ*>& out) const;
    i32 lootPicto() const { return m_lootPicto; } // +0x5C m_lootPicto
    void lootTypeSet(i32 type) { m_lootType = type; }   // (the previous survivor's spawner: 9, 0x102373B0)

    // vt+0x58 (0x10177910): the entries
    i32 entryCount() const { return i32(m_itemsToLoot.size()); }
    bool emptyShown() const { return emptyShown_; }  // +0x5AD

    // vt+0x5C (0x10177920): their counts added up
    i32 itemTotal() const override;

    // vt+0x60 (0x101778F0): the screen's entries: the chest's (type 6) at least 30, the others' the
    // entries
    i32 slotCount() const;

    // vt+0x6C (0x10177960): the entries whose type isn't −1
    i32 typedCount() const;
    const Item& item(i32 index) const { return m_itemsToLoot[size_t(index)]; }

    // vt+0x54 (0x10177000): `count` of `type` in: added to its entry (removed when it reaches 0; above
    // the type's m_Pickable_CapacityCount from the inventory, 0x1024A450, the rest a new entry), or a
    // new entry; nothing for 0
    bool add(i32 type, i32 count) override;

    // vt+0x64 (0x1000B910): never full
    bool full() const override { return false; }

    // vt+0x68 (0x101775F0): the entries emptied (+0x574 0)
    void emptied() override { m_itemsToLoot.clear(); }

    // 0x10178060: entry i out (a body's bolt (0x68) out of its body too, 0x100985A0); false past the
    // entries; with a hub's container (0x10169670) the resources manager told (0x102C4D80)
    bool remove(i32 index);

    // 0x101F9550 (the inventory application's stack onto a slot from the loot, 0x101F3EA0, on the
    // container): entry i's count less n, at least 0 (no bound test, as the DLL)
    void countTake(i32 index, i32 amount);

    // 0x10177100: the chest's (type 6) put-in from the inventory's slot: ammunition (100..110) tops
    // up the chest's stacks of it below `countMax` first (with a game player's actor that has
    // +0xDB0); what's left a new entry while fewer than 30 are typed. `placed` whether all went in;
    // what's left. Another type: `count` back, nothing placed
    i32 putIn(i32 type, i32 count, i32 countMax, bool* placed);

    // vt+0x68 (0x101775F0): the entries emptied
    void clear() { m_itemsToLoot.clear(); }

    // 0x101BFBD0 (the close's, 0x10177610): with m_Save, the items into the save's lootInventories
    // record (0x10178310); also the co-op's when another player's take empties this copy (coop.md 12.54)
    void recordWrite();

    // 0x10178170: the entries replaced by saved {type, count} pairs (each 100%), m_isRandomGenerated
    // cleared. With a game player (`player` 0..3, not `noPlayer`), only the types that player may hold
    // (0x1019A210: [I] every type); with `weaponsCounted`, a weapon only with an ammunition type
    // (0x10053670) and a count
    struct Saved {
        i32 type = -1;
        i32 count = 0;
    };

    void load(const std::vector<Saved>& items, i32 player, bool noPlayer, bool weaponsCounted);

    // --- The use (AI_InteractiveObjectCallback.cpp) ---
    // 0x10177710: the inventory's looting ended with it (0x101FA320(0)): closed when it isn't
    // closing (with no items and not the chest, its scanner's tag marked, 0x101E0720; else the
    // closing sound, item 1, and the parts' close), a body's search sound stopped (0x1008DA10) or
    // its own (+0x60C), then the exit callback's use by `player` unless it's in use (0x10161CC0)
    void closeByApp(Player* player);

    // Ours (co-op, coop.md 12.63): another player's loot of this container, heard on this machine's copy: at its open the open's
    // sound and the search's (enterActivate's, 0x10177D70; a body's own on its puppet), at its close the search stopped and the
    // closing sound (exitActivate's, 0x10177610)
    void coopLootShow(bool open);

    // Ours (co-op, coop.md 12.63): the items the other player left in it at its close, this copy's now (its record written)
    void coopItemsSet(const std::vector<Item>& items);
    const InteractiveCallback& enterCallback() const { return *m_enterCallback; }
    const InteractiveCallback& exitCallback() const { return *m_exitCallback; }
    void bodyDetached();  // 0x10096850: restore ordinary body-search generics after decapitation

    // 0x100994A0 (a zombie hung by a rope): both callbacks' saved action (vt+0xFC) the water search's
    // pair, 0x1000027 (the enter's, +0x68) and 0x1000028 (the exit's, +0x2D8)
    void hangedBodySet() {
        m_enterCallback->savedActionSet(kWaterSearchEnterAction);
        m_exitCallback->savedActionSet(kWaterSearchExitAction);
    }

    // 0x10098800 (a body's, every update): both callbacks' bases (+0x228, +0x21C) set, no longer
    // the object's (+0x5AC cleared)
    void basesSet(Gear::Vec3 position, Gear::Vec3 direction) {
        m_enterCallback->baseSet(position, direction);
        m_exitCallback->baseSet(position, direction);
        basesFollow_ = false;
    }

    // 0x100986E0 (a corpse's): both callbacks' m_PositionGlobal (+0x114)
    void pointOffsetSet(Gear::Vec3 offset) {
        m_enterCallback->globalPositionSet(offset);
        m_exitCallback->globalPositionSet(offset);
    }

    // +0x5A4: the parts' motion (0 still, 1 opening, 2 closing); +0x5A8: open
    i32 partsState() const { return partsState_; }
    bool open() const { return open_; }

    // Tools: the dialogues' entries, index (+0x5B0) and latch (+0x5A0)
    i32 dialogCount() const { return i32(m_DialogByMission.size()); }
    i32 dialogIndex() const { return dialogIndex_; }
    bool noMoreDialog() const { return m_NoMoreDialogByMission; }

    // --- The script methods (0x10178970's) ---
    static void methodsRegister();

    // Exec_AddItem (0x101767D0 -> 0x10177800) {m_item, m_quantity}: add (vt+0x54) when m_quantity > 0
    bool execAddItem(i32 item, i32 quantity);

    // Exec_NoDialogByMission (0x10176800 -> 0x10177850): +0x5A0 set
    void execNoDialogByMission() { m_NoMoreDialogByMission = true; }

private:
    // The generic actions the callbacks' saved action (vt+0xFC) is set to: the water search's pair
    // (0x100994A0, and 0x10177B70 in deep water) and the pair of a body whose head is cut off (0x10096850)
    static constexpr i32 kWaterSearchEnterAction = 0x1000027;   // the enter callback's (+0x68)
    static constexpr i32 kWaterSearchExitAction = 0x1000028;    // the exit callback's (+0x2D8)
    static constexpr i32 kDetachedBodyEnterAction = 0x1000008;  // 0x10096850: the enter callback's
    static constexpr i32 kDetachedBodyExitAction = 0x1000009;   // 0x10096850: the exit callback's

    // rabbids::AI_InteractiveObjectCallback::s_animatedPart (0x3C): a door or a drawer the
    // container's open and close move
    struct Part {
        u32 key = 0;            // +0 m_obj
        OBJ* object = nullptr;
        i32 type = 0;           // +8 m_animationType: 0 its sight turned about its X axis, 1 its X
                                // axis about its sight, 2 its sight about its banking, 3..5 moved
                                // along its X axis, sight or banking
        f32 value = 0;          // +0xC m_animationValue (degrees, or metres for 3..5)
        f32 duration = 0;       // +0x10 m_animationDuration
        f32 progress = 0;       // +0x14 m_animationProgress
        Gear::Vec3 initSight;   // +0x18 m_initSight
        Gear::Vec3 initX;       // +0x24 m_initHorizon
        Gear::Vec3 initPosition;  // +0x30 m_initPosition
    };

    // rabbids::AI_InteractiveObjectCallback::DialogByMission (0x14)
    struct DialogByMission {
        i32 fromMission = 0;    // +0 m_FromMission (a data::EnumRef)
        i32 fromObjective = 0;  // +8 m_FromObjective (a data::EnumRef)
        i32 txdRank = -1;       // +0x10 m_TxdRank
    };

    // The enter callback's delegates (0x10178660's)
    bool enterTest(Player* player);       // +0x168: 0x101774D0
    bool enterLastTest(Player* player);   // +0x178: 0x101779D0
    bool enterBegin(Player* player);      // +0x188: 0x10177B70
    void enterActivate();                    // +0x198: 0x10177D70
    void enterEnd(bool aborted);             // +0x1A8: 0x10178400

    // The exit callback's activation (+0x2D8's +0x198: 0x10177610)
    void exitActivate();

    // 0x101BE180: with a record in the save's world, the items replaced by it (0x10178170(record, 4,
    // 0, 0): no player filter, weapons kept) and the dialogues' index set (0x10178150)
    void savedRead();

    // 0x10178420 (the enter's activation, unless m_NoMoreDialogByMission): while the index is below
    // the entries, the latest entry whose mission is reached (dialogPick); when there is one at or
    // past the index, the index's entry's line played on the object through the dialogue manager
    // (0x10298830(object, 0, 0, m_TxdRank, -1, 0)), the index advanced and written to the save
    // (0x101BFAF0, with or without m_Save)
    void dialogPlay();

    // 0x101B1B70(m_DialogByMission, the object's vt+0xC (unused), 0): the last entry whose
    // m_FromMission is active or validated and whose m_FromObjective is none or active or validated
    // (the first entry also when its mission is none); -1 without the mission manager or a match
    i32 dialogPick() const;

    // --- The animated parts (AI_InteractiveObjectCallback.cpp) ---
    // 0x10177E90: still: the parts' motion opening (+0x5A4 1), each part's progress 0 and its
    // object's sight, X axis and position kept
    void partsOpen();

    // 0x10176DC0's part: each part toward its end, the motion over once all are (open: +0x5A8 1)
    void partsUpdate(f32 dt);

    // 0x10177250: part i at `ratio` of its motion from its kept frame
    void partSet(i32 index, f32 ratio);

    // 0x10177F70: part i back to its kept frame
    void partReset(i32 index);

    // 0x10177710 / 0x10177610's close: the closing sound (item 1 on +0x5F8), the motion closing,
    // each part's progress 0
    void partsClose();

    i32 m_lootType = 0;            // +0x58 m_lootType
    i32 m_lootPicto = 0;           // +0x5C m_lootPicto
    bool m_isRandomGenerated = false;  // +0x60 m_isRandomGenerated
    std::unique_ptr<InteractiveCallback> m_enterCallback;  // +0x68 m_enterCallback
    std::unique_ptr<InteractiveCallback> m_exitCallback;   // +0x2D8 m_exitCallback
    StringStruct m_Text_Empty;      // +0x548 m_Text_Empty
    std::vector<Item> m_itemsToLoot;     // +0x56C m_itemsToLoot (+0x570 / +0x574)
    bool m_Save = false;           // +0x57C m_Save
    std::vector<Part> m_animatedParts;     // +0x580 m_animatedParts (+0x584 / +0x588)
    std::vector<DialogByMission> m_DialogByMission;  // +0x590 m_DialogByMission
    bool m_NoMoreDialogByMission = false;   // +0x5A0 m_NoMoreDialogByMission
    i32 partsState_ = 0;          // +0x5A4
    bool open_ = false;           // +0x5A8
    bool basesFollow_ = true;     // +0x5AC: the callbacks' bases at the object each update
    bool emptyShown_ = false;     // +0x5AD: the empty text shown (the begin check's latch)
    i32 dialogIndex_ = 0;         // +0x5B0
    SoundKitPlayer sounds_;    // +0x5B4
    SoundInstanceList partsSound_{{-1}, -1};  // +0x5F8 (untracked)
    SoundInstanceList searchSound_;           // +0x60C
};

}  // namespace Rabbids

// A diagnostic of ours, not the game's (docs/gameplay/loot.md 9, docs/engine.md debug variables):
// ZD_LOOT_TRACE=1 prints to stdout, with the frame and the clocks, each step of a container's or
// a body's loot: the prompt, the begin, the interaction behaviour (0x34), the screen's request and
// its fate in the DRC manager and the inventory application, the body's lootable state. It changes
// nothing: every call is a read.
namespace Rabbids::loot_trace {

// ZD_LOOT_TRACE is set (and not "0")
bool on();

// Once a frame (the DRC manager's update): the frame counter the lines carry
void tick();

// "loot-trace f=<frame> t=<game clock> dt=<ms> wall=<s> <text>"
void line(const char* format, ...) __attribute__((format(printf, 1, 2)));

}  // namespace Rabbids::loot_trace
