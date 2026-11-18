// What --drc, --score, --cctv, --macro-map, --workbench, --mouse, --displays, --fire-players and --inventory print: a line
// whenever the GamePad applications' state, the player's score, the views or the inventory change.
// Was: the old headlessMain's drcCheck, scoreCheck, cctvCheck, macroMapCheck, workbenchCheck, mouseCheck, displaysCheck,
// firePlayersCheck and inventoryCheck.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

// --drc: a line whenever the GamePad applications' manager's state changes
void HeadlessRun::drcCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!drcLog) return;
    const DrcInfo d = player.drc();
    std::string line = "none";
    if (d.present) {
        line =
            Gear::format("ready %d current %d level %d set %d display %d backpack %d pad %d 0x43 %d events %X | quest",
                         int(d.ready), d.current, d.level, d.actionSet, int(d.display), int(d.backpack),
                         int(d.prepperPad), int(d.searching), d.events);
        for (int i = 0; i < 19; i++)
            if (d.quest[i].type != -1) line += Gear::format(" %d:%d/%d", i, d.quest[i].type, d.quest[i].count);
    }

    // The GamePad tutorials' states (+0x6C4..+0x6D4), when any isn't 0
    if (d.present && (d.tutorials[0] | d.tutorials[1] | d.tutorials[2] | d.tutorials[3] | d.tutorials[4]))
        line += Gear::format(" | tutorials %d %d %d %d %d", d.tutorials[0], d.tutorials[1], d.tutorials[2],
                             d.tutorials[3], d.tutorials[4]);
    if (d.pickingPin >= 0)
        line += Gear::format(" | lockpick pin %d goal %.5f angle %.5f tol %.5f blend %.3f", d.pickingPin, d.pickingGoal,
                             d.pickingAngle, d.pickingTolerance, d.pickingBlend);
    if (d.keypadDigits >= 0)
        line += Gear::format(" | keypad digits %d accepted %d", d.keypadDigits, int(d.keypadAccepted));
    if (line == drcLast) return;
    drcLast = line;
    std::printf("%6u %7.3f drc %s\n", frame, frame * dt, line.c_str());
}

// --score: a line whenever the game player 0's score, kills, deaths or weapon kills change
void HeadlessRun::scoreCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!scoreLog) return;
    const PlayerScore p = player.score();
    std::string line = "none";
    if (p.present)
        line = Gear::format("score %u kills %u deaths %u xp %d %d %d %d %d %d", p.score, p.kills, p.deaths, p.xp[0],
                            p.xp[1], p.xp[2], p.xp[3], p.xp[4], p.xp[5]);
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
    const CctvInfo c = player.cctv();
    const std::string line =
        !c.present
            ? std::string("none")
            : Gear::format("on %d letters %d | filter %d ward %d row %d popup %d | pictos %d %d %d %d %d", int(c.on),
                           int(c.lettersUnlocked), c.category, c.ward, c.row, c.popup, c.pictoFrames[0],
                           c.pictoFrames[1], c.pictoFrames[2], c.pictoFrames[3], c.pictoFrames[4]);

    if (line == cctvLast) return;
    cctvLast = line;
    std::printf("%6u %7.3f cctv %s\n", frame, frame * dt, line.c_str());
}

// --macro-map: a line whenever the GamePad's macro map's state changes
void HeadlessRun::macroMapCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!macroMapLog) return;
    const MacroMapInfo m = player.macroMap();
    const std::string line =
        !m.present ? std::string("none")
                   : Gear::format("travel %d quick %d travelling %d popup %d choice %d | place %d sel %d dest %d | "
                                  "visited %05X sewers %05X shelters %05X shelter %d | scroll %.1f %.1f",
                                  int(m.travel), int(m.quickView), int(m.travelling), int(m.popup), m.popupChoice,
                                  m.currentPlace, m.selection, m.destination, m.visited, m.sewers, m.shelters,
                                  m.shelter, m.scrollX, m.scrollY);

    if (line == macroMapLast) return;
    macroMapLast = line;
    std::printf("%6u %7.3f macro map %s\n", frame, frame * dt, line.c_str());
}

// --workbench: a line whenever the workbench's state changes
void HeadlessRun::workbenchCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (workbenchName.empty()) return;
    const WorkbenchInfo w = player.workbench(workbenchKey);
    std::string line =
        Gear::format("bench %d on %d ended %d prompt %d | app %d on %d close %d cur %d kit %d popup %d "
                     "choice %d strip %d | weapons",
                     int(w.bench), int(w.benchOn), int(w.benchEnded), int(w.prompt), int(w.present), int(w.on),
                     int(w.closeAsked), w.current, w.kitSelected, int(w.popup), w.popupChoice, w.carousel);

    for (i32 i = 0; i < w.weapons; i++)
        line += Gear::format(" %d:%d%d%d%d", w.weapon[i].type, w.weapon[i].states[0], w.weapon[i].states[1],
                             w.weapon[i].states[2], w.weapon[i].states[3]);
    line += " | kits";
    for (i32 i = 0; i < w.kits; i++)
        line += Gear::format(" %d:%X %d %d", w.kit[i].index, w.kit[i].type, w.kit[i].count, int(w.kit[i].available));
    line += Gear::format(" | hand %d perks %02X damage %.1f timer %.3f angles %.2f %.2f capacity %d clip %d",
                         w.handType, w.handPerks, w.handDamage, w.handTimer, w.handAngleIdle, w.handAngleMove,
                         w.handCapacity, w.handClip);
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
    const DrcInfo d = player.drc();
    std::string line = Gear::format(
        "held %d centred %d touch %X down %d at %.3f %.3f pointer %d | sel %d drag %d%s trash %d hk %d %d %d %d",
        int(d.mouseHeld), int(player.cursorCentredTake()), d.touchFlags, int(d.touchDown), d.touchX, d.touchY,
        int(d.pointerShown), d.selection, d.dragged, d.draggedLoot ? "L" : "", int(d.trashShown), d.hotkeys[0],
        d.hotkeys[1], d.hotkeys[2], d.hotkeys[3]);

    // --mouse-zones: of 128 (all taken: no UI answers)
    if (mouseZones) line += Gear::format(" | zones %u", d.zonesUsed);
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
    for (u32 v = 0; v < 4; v++) {
        const LyN::Camera::View* view = LyN::Camera::view(v);
        if (!view || (view->flags & 0x80) || (view->flags & 0x1800)) continue;
        line += Gear::format(" %u (%.4f %.4f %.4f %.4f) camera %d", v, view->rect[0], view->rect[1], view->rect[2],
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
    const InventoryInfo inv = player.inventory();
    std::string line;
    char buf[96];

    if (!inv.present) {
        line = "none";
    } else {
        std::snprintf(buf, sizeof buf, "nb %d eq %d cur %d (%d) empty %d naked %d backpack %d |", inv.nbSlot,
                      inv.equipped, inv.currentType, inv.currentSlot, inv.emptySlots, int(inv.naked),
                      int(inv.backpack));
        line = buf;
        for (int i = 0; i < 30; i++) {
            if (inv.slots[i].type == -1) continue;
            std::snprintf(buf, sizeof buf, " %d:%d %d/%d", i, inv.slots[i].type, inv.slots[i].count,
                          inv.slots[i].countMax);
            line += buf;
        }

        line += " | items";
        for (int i = 0; i < inv.itemCount; i++) {
            std::snprintf(buf, sizeof buf, " %d%s", inv.items[i].type, inv.items[i].object ? "" : "(gone)");
            line += buf;
        }
    }

    if (line == inventoryLast) return;
    inventoryLast = line;
    std::printf("%6u %7.3f inventory %s\n", frame, frame * dt, line.c_str());
}

}  // namespace Host::Tools
