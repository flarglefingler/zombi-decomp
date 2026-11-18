// What --drc, --score, --cctv, --macro-map, --workbench, --mouse, --displays, --fire-players and --inventory print: a
// line whenever the GamePad applications' state, the player's score, the views or the inventory change.
//   drcCheck        the GamePad applications' manager (quest items, tutorials, lockpick pin, keypad)
//   scoreCheck      game player 0's score, kills, deaths and experience
//   cctvCheck       the CCTV application (27)
//   macroMapCheck   the GamePad's macro map
//   workbenchCheck  the workbench: its weapons, kits and the weapon in hand
//   mouseCheck      the mouse hold, cursor recentring, touch and pointer, and the inventory screen's selection
//   displaysCheck   the views the TV shows
//   firePlayersCheck  FIRe's drawn players
//   inventoryCheck  the inventory's slots and items
// Each check keeps the line it printed last (HeadlessRun.h) and prints only when it changes.
// Was: the old headlessMain's drcCheck, scoreCheck, cctvCheck, macroMapCheck, workbenchCheck, mouseCheck,
// displaysCheck, firePlayersCheck and inventoryCheck.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

namespace {

constexpr int kDrcQuestSlots = 19;  // the GamePad manager's quest items' entries (DrcInfo::quest)
constexpr int kInventorySlots = 30;  // the Inventory's slots (InventoryInfo::slots)
constexpr u32 kViewCount = 4;  // the CAM_* viewports
constexpr u32 kViewNoDisplayFlag = 0x80;  // 0x63BD40: a view with this flag makes no display entry
constexpr u32 kViewGamePadFlags = 0x1800;  // 0x800 or 0x1000: the view renders to the GamePad's buffer
constexpr size_t kInventoryChunkSize = 96;  // the buffer one slot's or item's text is formatted into

}  // namespace

// --drc: a line whenever the GamePad applications' manager's state changes
void HeadlessRun::drcCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!drcLog) return;
    const DrcInfo drc = player.drc();
    std::string line = "none";
    if (drc.present) {
        line =
            Gear::format("ready %d current %d level %d set %d display %d backpack %d pad %d 0x43 %d events %X | quest",
                         int(drc.ready), drc.current, drc.level, drc.actionSet, int(drc.display), int(drc.backpack),
                         int(drc.prepperPad), int(drc.searching), drc.events);
        for (int i = 0; i < kDrcQuestSlots; i++) {
            if (drc.quest[i].type != -1) line += Gear::format(" %d:%d/%d", i, drc.quest[i].type, drc.quest[i].count);
        }
    }

    // The GamePad tutorials' states (+0x6C4..+0x6D4), when any isn't 0
    if (drc.present && (drc.tutorials[0] | drc.tutorials[1] | drc.tutorials[2] | drc.tutorials[3] | drc.tutorials[4])) {
        line += Gear::format(" | tutorials %d %d %d %d %d", drc.tutorials[0], drc.tutorials[1], drc.tutorials[2],
                             drc.tutorials[3], drc.tutorials[4]);
    }

    if (drc.pickingPin >= 0) {
        line += Gear::format(" | lockpick pin %d goal %.5f angle %.5f tol %.5f blend %.3f", drc.pickingPin,
                             drc.pickingGoal, drc.pickingAngle, drc.pickingTolerance, drc.pickingBlend);
    }

    if (drc.keypadDigits >= 0)
        line += Gear::format(" | keypad digits %d accepted %d", drc.keypadDigits, int(drc.keypadAccepted));

    if (line == drcLast) return;
    drcLast = line;
    std::printf("%6u %7.3f drc %s\n", frame, frame * dt, line.c_str());
}

// --score: a line whenever the game player 0's score, kills, deaths or weapon kills change
void HeadlessRun::scoreCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!scoreLog) return;
    const PlayerScore score = player.score();
    std::string line = "none";
    if (score.present) {
        line = Gear::format("score %u kills %u deaths %u xp %d %d %d %d %d %d", score.score, score.kills, score.deaths,
                            score.xp[0], score.xp[1], score.xp[2], score.xp[3], score.xp[4], score.xp[5]);
    }

    if (line == scoreLast) return;
    scoreLast = line;
    std::printf("%6u %7.3f player %s\n", frame, frame * dt, line.c_str());
}

// --cctv: a line whenever the CCTV application's (27) state changes: open, filter, ward, row, popup, and
// the pictos' frames (all, guns, ammunition, supplies, Letters of Dee; 1 lit, 2 off)
void HeadlessRun::cctvCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!cctvLog) return;
    const CctvInfo cctv = player.cctv();
    const std::string line =
        !cctv.present ? std::string("none")
                      : Gear::format("on %d letters %d | filter %d ward %d row %d popup %d | pictos %d %d %d %d %d",
                                     int(cctv.on), int(cctv.lettersUnlocked), cctv.category, cctv.ward, cctv.row,
                                     cctv.popup, cctv.pictoFrames[0], cctv.pictoFrames[1], cctv.pictoFrames[2],
                                     cctv.pictoFrames[3], cctv.pictoFrames[4]);

    if (line == cctvLast) return;
    cctvLast = line;
    std::printf("%6u %7.3f cctv %s\n", frame, frame * dt, line.c_str());
}

// --macro-map: a line whenever the GamePad's macro map's state changes
void HeadlessRun::macroMapCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!macroMapLog) return;
    const MacroMapInfo macroMap = player.macroMap();
    const std::string line =
        !macroMap.present
            ? std::string("none")
            : Gear::format("travel %d quick %d travelling %d popup %d choice %d | place %d sel %d dest %d | "
                           "visited %05X sewers %05X shelters %05X shelter %d | scroll %.1f %.1f",
                           int(macroMap.travel), int(macroMap.quickView), int(macroMap.travelling), int(macroMap.popup),
                           macroMap.popupChoice, macroMap.currentPlace, macroMap.selection, macroMap.destination,
                           macroMap.visited, macroMap.sewers, macroMap.shelters, macroMap.shelter, macroMap.scrollX,
                           macroMap.scrollY);

    if (line == macroMapLast) return;
    macroMapLast = line;
    std::printf("%6u %7.3f macro map %s\n", frame, frame * dt, line.c_str());
}

// --workbench: a line whenever the workbench's state changes
void HeadlessRun::workbenchCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (workbenchName.empty()) return;
    const WorkbenchInfo workbench = player.workbench(workbenchKey);
    std::string line =
        Gear::format("bench %d on %d ended %d prompt %d | app %d on %d close %d cur %d kit %d popup %d "
                     "choice %d strip %d | weapons",
                     int(workbench.bench), int(workbench.benchOn), int(workbench.benchEnded), int(workbench.prompt),
                     int(workbench.present), int(workbench.on), int(workbench.closeAsked), workbench.current,
                     workbench.kitSelected, int(workbench.popup), workbench.popupChoice, workbench.carousel);

    for (i32 i = 0; i < workbench.weapons; i++) {
        line +=
            Gear::format(" %d:%d%d%d%d", workbench.weapon[i].type, workbench.weapon[i].states[0],
                         workbench.weapon[i].states[1], workbench.weapon[i].states[2], workbench.weapon[i].states[3]);
    }

    line += " | kits";
    for (i32 i = 0; i < workbench.kits; i++) {
        line += Gear::format(" %d:%X %d %d", workbench.kit[i].index, workbench.kit[i].type, workbench.kit[i].count,
                             int(workbench.kit[i].available));
    }

    line += Gear::format(" | hand %d perks %02X damage %.1f timer %.3f angles %.2f %.2f capacity %d clip %d",
                         workbench.handType, workbench.handPerks, workbench.handDamage, workbench.handTimer,
                         workbench.handAngleIdle, workbench.handAngleMove, workbench.handCapacity, workbench.handClip);

    if (line == workbenchLast) return;
    workbenchLast = line;
    std::printf("%6u %7.3f workbench %s\n", frame, frame * dt, line.c_str());
}

// --mouse: a line whenever the keyboard input's mouse hold (+0x428), the cursor's recentring
// (0x10004500 this frame: the host's capture), the controller's touch and pointer, or the
// inventory screen's selection, dragged entry, trash and quick slots change (--mouse-zones adds the
// touch zones in use)
void HeadlessRun::mouseCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!mouseLog) return;
    const DrcInfo drc = player.drc();
    std::string line = Gear::format(
        "held %d centred %d touch %X down %d at %.3f %.3f pointer %d | sel %d drag %d%s trash %d hk %d %d %d %d",
        int(drc.mouseHeld), int(player.cursorCentredTake()), drc.touchFlags, int(drc.touchDown), drc.touchX, drc.touchY,
        int(drc.pointerShown), drc.selection, drc.dragged, drc.draggedLoot ? "L" : "", int(drc.trashShown),
        drc.hotkeys[0], drc.hotkeys[1], drc.hotkeys[2], drc.hotkeys[3]);

    // --mouse-zones: of 128 (all taken: no UI answers)
    if (mouseZones) line += Gear::format(" | zones %u", drc.zonesUsed);

    if (line == mouseLast) return;
    mouseLast = line;
    std::printf("%6u %7.3f mouse %s\n", frame, frame * dt, line.c_str());
}

// --displays: a line whenever the views the TV shows change (0x63BD40: a view without flag 0x80
// makes a display entry, one with 0x800 or 0x1000 renders to the GamePad's buffer): each shown
// view's index, rectangle and whether it has a camera
void HeadlessRun::displaysCheck(u32 frame) {
    const f32& dt = dt_;

    if (!displaysLog) return;
    std::string line;
    for (u32 index = 0; index < kViewCount; index++) {
        const LyN::Camera::View* view = LyN::Camera::view(index);
        if (!view || (view->flags & kViewNoDisplayFlag) || (view->flags & kViewGamePadFlags)) continue;

        line += Gear::format(" %u (%.4f %.4f %.4f %.4f) camera %d", index, view->rect[0], view->rect[1], view->rect[2],
                             view->rect[3], int(view->hasCamera));
    }

    if (line == displaysLast) return;
    displaysLast = line;
    std::printf("%6u %7.3f displays%s\n", frame, frame * dt, line.c_str());
}

// --fire-players: a line whenever FIRe's drawn players change
void HeadlessRun::firePlayersCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!firePlayersLog) return;
    const u32 mask = player.fireDrawnMask();
    if (mask == firePlayersLast) return;
    firePlayersLast = mask;
    std::printf("%6u %7.3f fire players %03X\n", frame, frame * dt, mask);
}

// --inventory: a line whenever the inventory changes
void HeadlessRun::inventoryCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!inventoryLog) return;
    const InventoryInfo inventory = player.inventory();
    std::string line;
    char chunk[kInventoryChunkSize];

    if (!inventory.present) {
        line = "none";
    } else {
        std::snprintf(chunk, sizeof chunk, "nb %d eq %d cur %d (%d) empty %d naked %d backpack %d |", inventory.nbSlot,
                      inventory.equipped, inventory.currentType, inventory.currentSlot, inventory.emptySlots,
                      int(inventory.naked), int(inventory.backpack));
        line = chunk;

        for (int i = 0; i < kInventorySlots; i++) {
            if (inventory.slots[i].type == -1) continue;

            std::snprintf(chunk, sizeof chunk, " %d:%d %d/%d", i, inventory.slots[i].type, inventory.slots[i].count,
                          inventory.slots[i].countMax);
            line += chunk;
        }

        line += " | items";
        for (int i = 0; i < inventory.itemCount; i++) {
            std::snprintf(chunk, sizeof chunk, " %d%s", inventory.items[i].type,
                          inventory.items[i].object ? "" : "(gone)");
            line += chunk;
        }
    }

    if (line == inventoryLast) return;
    inventoryLast = line;
    std::printf("%6u %7.3f inventory %s\n", frame, frame * dt, line.c_str());
}

}  // namespace Host::Tools
