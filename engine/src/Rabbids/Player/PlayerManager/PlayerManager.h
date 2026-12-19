#pragma once

// PlayerManager (header): the class of the gamecode's player manager, rabbids::PlayerManager (Mng_Player.obj's
// AI, registration 0x102DE340, size 0x11F0). It holds the key bindings and the pads' tables, the controller's
// input of the frame (actions held / changed, the menus' sets, the touch and its zones), the player's model
// objects and the player (actor, camera, first-person puppet), the survivor name database, the minimap's lists
// (objectives, dangers, area texts, sonar actors, floors) and the cinematics' registration. The members are
// defined in PlayerManager.cpp, PlayerManagerInput.cpp, PlayerManagerLists.cpp and PlayerManagerMiniMap.cpp;
// the records the manager hands out (Player, ControlInput, Options, InventoryLayout, the action ids) are in
// PlayerManagerState.h. Almost every gamecode file includes this header. docs/player.md.

#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManagerState.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::PlayerManager (Mng_Player.obj's AI, in the kit world _kit_fixe; registration
// 0x102DE340, size 0x11F0): the key bindings and the player's model objects. It makes the player
// (0x102D93A0's chain: the actor PC_Actor.obj, the camera CineCAM_mesh.obj, the first-person
// puppet) and places it; the controller reads the input through its bindings. docs/player.md.
namespace Rabbids {

class HumanPuppet;
class HumanPuppetFPS;
class CAM_BaseCamera;
class CAM_PlayableActorCamera;
class Door;
class ActivatorEvent;
class MiniMap_Objective;
class MiniMap_Danger;
class MiniMap_AreaText;
class NavGeometryGhost;
struct SonarActor;
class SaveManager;
struct View;

// Ours (co-op, docs/after-finishing/coop.md 7.1, 12.19): a session's pick draws uniformly among the accepted entries of the whole
// database (`uniform`; the original walks on from the dead survivor's), leaves one entry out (the host's) and, when `families` is not
// empty, takes only entries of the families whose character kits the session has loaded
struct SurvivorRestrict {
    i32 chosenEntry = -1;
    i32 chosenTemplate = -1;
    bool uniform = false;
    i32 excluded = -1;
    std::vector<i32> families;
};


class PlayerManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::PlayerManager";

    // The controller's action ids are grouped by their high byte: 0x1xx the menus' group (group 1), 0x2xx
    // the group 2; each group's actions are the low byte, in a table of 0x21 entries (0x1000A7B0, 0x100016A0).
    static constexpr u32 kMenuActionBase = 0x100;    // the first action of group 1 (the menus')
    static constexpr u32 kGroup2ActionBase = 0x200;  // the first action of group 2
    static constexpr u32 kGroupActionCount = 0x21;   // the entries of a group's table (0x100..0x120)

    // The pads' double presses (groups 23 and 24, 0x10004AC0): the button masks (+0x08)
    static constexpr u32 kDpadRightMask = 0x2000;  // the d-pad's right
    static constexpr u32 kDpadLeftMask = 0x8000;   // the d-pad's left

    // The Xbox table's button groups held (padGroupHeld_)
    static constexpr size_t kPadGroupCount = 28;

    // The fields of a survivor's body-table picks (Survivor::spawn)
    static constexpr size_t kSurvivorSpawnFields = 11;

    // Mng_Player's values: the bindings, the pads' tables and the model objects.
    explicit PlayerManager(const reflx::View& manager);
    ~PlayerManager() override;
    static void methodsRegister();  // 0x102DE340: Exec_GetPlayerObject

    // vt+0x10 (0x102DDC30): resets the minimap's elapsed time and the keyboard's action
    // table filled once (0x100016A0 for each slot's actions, +0x10B0) with the keyboard's layout
    // (0x10001C90), then the keys' names sent to FIRe's movies (0x10001E90)
    void reset() override;
    void init() override;

    // vt+0x1C (0x102DD4E0): each live slot's game player (+0x10C4, +0x10C8): its controller's
    // vt+0x9C(dt, 0) ([I] the controller is controlInput here, which the actor's explore runs), then
    // the minimap's part (0x102DBD20: minimapUpdate). [I] The online part (UbiServices' sign-in,
    // +0x1050..+0x1055) isn't mirrored
    void update(f32 dt) override;

    // vt+0x18 (0x102DD1E0), the first apply after each load: with the loaded state's mode 3 (the
    // universe's +0x8C, the loading manager's +0x34) and a new character in the save (0x101BD1A0,
    // +0xB00), its DNA from the name database (0x1007EE30, 0x102DA4C0) into the save's player state
    // and the flag cleared (0x101BFCC0), so the next death's rebirth replaces the state again. [I]
    // The DNA is picked by the rebirth here (SaveManager::rebirth, T88): only the flag is cleared.
    // (0x102DBC80 and 0x102D9470, which this runs, are the new-character preview, not network code:
    // docs/after-finishing/coop/original-hooks.md 2.1)
    void start() override;
    // The identity of a new survivor settled and its flag cleared (the part of start() that does it, 0x101BD1A0; ours, co-op: a session's pick does it
    // too, before the level's kits, so the game does not play the rebirth for a survivor that only just began)
    void newCharacterSettle(SaveManager& saves);

    // [I] How the gamecode reaches the manager isn't traced: the one in the world.
    static PlayerManager* instance();

    // --- The players, as the game flow makes and places them (Rabbids/Flow/GameFlow/GameFlow.h) ---
    // 0x102DC5B0 (the direct start's enter): every active slot's player deleted and the counts
    // (+0x10E4, +0x10E8) taken down, the slots inactive (+0x10C4), the requests (+0x10F4) dropped.
    // [I] Slot 0's record is kept (its actor isn't made yet in a direct start)
    void playersRemove();

    // 0x102DC630(index, pad, type, flag) (0x1019CDE0): unless a player or a request has that pad and
    // while there's room, the request {pad, type, flag} queued (+0x10F0, 0x1026B9C0) and the game
    // player made (0x102D92C0), which takes the request's pad (+0x2C), type (+0x30) and flag (+0x25).
    // [I] Single player's slot 0 made active at once, the count (+0x10E4) one more
    void playerAdd(u32 index, i32 pad, i32 type, bool flag);

    // 0x102DC390: no player waiting to be made (+0x110C) and one at least (+0x10E4)
    bool playersReady() const { return slotActive_[kLocalSlot] && count_ != 0; }
    u32 playerCount() const { return count_; }  // +0x10E4
    // Ours (co-op): the count less a session's other players (Player::remote): the players of this machine
    u32 localPlayerCount() const {
        u32 count = count_;
        for (u32 index = 0; index < kSlotCount; index++)
            if (slotActive_[index] && players_[index].remote && count > 0) count--;
        return count;
    }

    // 0x102D93A0 (the set-up's enter): an active slot's actor asked of the entity manager (0x102A70A0:
    // a copy of the commander's model, +0x10C0, for a player of state 1, else of the playable model,
    // +0x10BC, when m_ForceUseNetworkPlayer, +0x44), made by the callback 0x102DC1D0. [I] Made at once
    // by createPlayer, which stands in for the request and its callback
    void playerSpawn(u32 index);

    // The host mirrors 0x601BC0's duplicate sweep before reinit. Its copy's destructor clears
    // the tool-side raw pointer that otherwise outlives the removed actor.
    void actorDestroyed(PlayableActor* actor);

    // 0x102DC6D0 (the start's enter, 0x1019D320): an active slot's actor placed at the matrix (its
    // network entity's vt+0x3C, else the actor's vt+0x58: spawn() stands in)
    void playerPlace(u32 index, const Gear::Mat4& matrix);

    // +0x44 m_ForceUseNetworkPlayer, which a rabbids::MapOverwriter's init sets: not a network switch, it makes
    // the survivor through the entity manager's request of the playable model (+0x10BC), 0x102D93A0
    bool forceUseNetworkPlayer() const { return forceUseNetworkPlayer_; }
    void forceUseNetworkPlayerSet(bool enabled) { forceUseNetworkPlayer_ = enabled; }

    // Tools only (Abi/Inspection.h, playerStartSet): player 0's place at the session's first start,
    // instead of the level manager's spawn (an area change's start is the level's); null the game's
    void startOverrideSet(const Gear::Mat4* matrix) {
        startOverride_ = matrix ? *matrix : Gear::Mat4::identity();
        hasStartOverride_ = matrix != nullptr;
        startOverrideUsed_ = false;
    }

    const Gear::Mat4* startOverride() const { return hasStartOverride_ ? &startOverride_ : nullptr; }

    // The player's objects, the part of the spawn (0x102D93A0 -> 0x102DC1D0, 0x100E2BD0) that
    // makes them: the actor and the camera copied from their models (OBJ_Duplicate), the camera
    // following the actor, and the first-person puppet (0x102BC930) on the actor. False (logged)
    // when something is missing.
    bool createPlayer();

    // Spawns the player with its feet at the matrix's position, facing its sight (Y).
    void spawn(const Gear::Mat4& startMatrix);

    // Ours (co-op, docs/after-finishing/coop.md 4; PlayerManagerRemote.cpp): the body of another machine's player in
    // slot `index` (1 to 3): the slot made active with no pad, `Player::remote` set and an actor made as a copy of the
    // playable model, as 0x102D93A0 asks of the entity manager for any slot. It has no controller, camera or puppet
    // (PlayableActor::update does nothing without them) and the session places it. The actor, null when it cannot be
    // made (no local player yet, no model).
    PlayableActor* remotePlayerMake(u32 index);

    // Ours (co-op): that player left: its body destroyed, its slot free for the next to join
    void remotePlayerRemove(u32 index);
    // ... and the body gone by itself (the level it was made in is dropped): its slot is free, and the session's link
    // makes it again when its player is next heard of
    void remoteActorDestroyed(const PlayableActor* actor);

    // Viewer tool, not game behaviour: moves the spawned player to the matrix like spawn() and
    // stops its DYN (no fall speed carried over).
    void teleport(const Gear::Mat4& destination);
    bool spawned() const { return spawned_; }

    // Tools only (docs/deviations.md T71): the save manager's current player state's inventory part,
    // which the actor's spawn applies (0x100E2BD0 → 0x101BE380 → Inventory 0x1024A7A0); none: the
    // inventory stays as its reset left it. [I] The save manager isn't mirrored (the game flow's)
    void inventoryStateSet(const InventoryLayout* layout) {
        hasInventoryState_ = layout != nullptr;
        if (layout) inventoryState_ = *layout;
    }

    // The controller's input this frame: the keyboard and m_PadMapping_Xbox360Pad bindings,
    // keys over the move stick, the right look stick, and the mouse with the options.
    ControlInput controlInput();

    // 0x100050A0 / 0x10196E70: action-17 axes without advancing the controller.
    bool lookStick(Gear::Vec3* outLook) const;
    bool lookMouse(Gear::Vec3* outLook) const;

    // 0x1000A7B0 (the set, the action): the action counts when the controller's set is the action's
    // group (below 0x100 group 0, 0x1xx group 1, ...) and its low byte's bit is in that set's mask
    // (the controller's +0x8 / +0xC per set, filled once by its constructor, 0x101997A0, and written
    // by nothing else): set 0 holds all 64 gameplay actions, set 1 the menus' but 0x10E, 0x10F and
    // 0x11F (and 0x120), set 2 the nine of group 2 (0x200..0x208), set 3 none
    static bool actionAllowed(i32 controllerSet, u32 action);
    bool actionOn(u32 action) const { return actionAllowed(actionSet_, action); }

    // The actions' states from the last controlInput(): the gameplay's (below 0x100) count only
    // while the controller's action set is 0 (0x1000A7B0: the action's group is the set and its bit
    // is in the set's mask).
    // None counts while a cinematic locks the inputs: the action reads (0x10006980 with its check
    // argument, which every caller passes, and their inline copies such as 0x10197080's) return
    // nothing unless 0x10288D60 allows input
    bool held(u32 action) const {
        return action < action::kCount && actionOn(action) && held_[action] && !cinematicLocksInputs();
    }

    // The binding's vt+4 on the pad's side (see padButtonHeld_), whatever the controller's set and the inputs' lock
    bool padButtonHeld(u32 action) const { return action < action::kCount && padButtonHeld_[action]; }

    // A gameplay action's binding read as the torch's own code reads it (the end of 0x100E36F0 calls
    // the action's condition, the controller's +0x2C + 4 × 31, vt+0x1C held / vt+0x20 changed, itself,
    // not through 0x10006980): neither the controller's set (0x1000A7B0) nor the sequence check
    // (0x10288D60, the cinematics' LockInputs) is asked, so the Torch key works in a cutscene that
    // locks the inputs. Only the just-pressed test asks the set itself: the controller's +0x250 is 0
    // and bit 31 of that set's low mask word (+0x8 + 8 × set) is set. docs/player.md, Flashlight
    bool bindingHeldGameplay(u32 action) const { return action < action::kCount && held_[action]; }
    bool bindingChangedGameplay(u32 action) const { return action < action::kCount && changed_[action]; }
    bool torchPressAllowed() const { return actionSet_ == 0 && actionAllowed(0, action::Torch); }
    bool pressed(u32 action) const { return held(action) && !wasHeld_[action]; }
    bool released(u32 action) const {
        return action < action::kCount && actionOn(action) && !held_[action] && wasHeld_[action] &&
               !cinematicLocksInputs();
    }

    // The condition's "changed" (its vt+0x20: 0x10001840 | 0x10001960): a key of the action went
    // down or up since the last frame (IO_KeyboardKeyJustPressed / JustReleased,
    // IO_MouseButtonJustPressed / JustReleased), not Tab with a Shift held
    bool changed(u32 action) const {
        return action < action::kCount && actionOn(action) && changed_[action] && !cinematicLocksInputs();
    }

    // 0x10007220(action, 1) for a menu action (0x100..0x120, the keyboard's group 1: Tab 0x11A, Q
    // 0x119, …): the controller's set is 1 (0x1000A7B0) and its key held and changed (just pressed)
    bool menuPressed(u32 action) const {
        const u32 index = action - kMenuActionBase;
        return index < kGroupActionCount && actionOn(action) && menuHeld_[index] && menuChanged_[index] &&
               !cinematicLocksInputs();
    }

    // A set-1 action's (0x100..0x120) binding held (its vt+0x1C) or changed (vt+0x20) while the
    // controller's set is 1 (0x1000A7B0): the scope's RMB 0x10A, LMB 0x10B, R 0x10C, T 0x10D
    // (0x100F1A90)
    bool menuHeld(u32 action) const {
        const u32 index = action - kMenuActionBase;
        return index < kGroupActionCount && actionOn(action) && menuHeld_[index] && !cinematicLocksInputs();
    }

    bool menuChanged(u32 action) const {
        const u32 index = action - kMenuActionBase;
        return index < kGroupActionCount && actionOn(action) && menuChanged_[index] && !cinematicLocksInputs();
    }

    // A set-1 action's keyboard source alone (its condition's vt+0x8 held and vt+0x10 changed) or its
    // pad source alone (vt+0x4, vt+0xC), as the mashing reads action 0x103's (0x1022FB10)
    bool menuKeyPressed(u32 action) const {
        const u32 index = action - kMenuActionBase;
        return index < kGroupActionCount && actionOn(action) && menuKeyHeld_[index] && menuKeyChanged_[index] &&
               !cinematicLocksInputs();
    }

    bool menuPadPressed(u32 action) const {
        const u32 index = action - kMenuActionBase;
        return index < kGroupActionCount && actionOn(action) && menuPadHeld_[index] && menuPadChanged_[index] &&
               !cinematicLocksInputs();
    }

    // Action 0x110's vector (its binding, the Xbox table's group 17, vt+0x18 0x10004EA0 →
    // 0x10004860) while the controller's set is its group, 1 (0x1000A7B0): the dead-zoned left
    // stick with the menus' keys over it (0x111 up, else 0x112 down; 0x114 right, else 0x113 left:
    // W / S / D / A). False in another set, or while a cinematic locks the inputs (0x10288D60).
    // ([I] The pad's slot (+4) passes, as for the move stick.)
    bool menuStick(Gear::Vec3* outStick) const;

    // Action 0x107's vector (the Xbox table's group 18 in the menus' set, vt+0x18) while the controller's
    // set is its group, 1: the right stick (the left one left-handed), dead-zoned as the move stick
    // ([I] its binding's own dead zone isn't traced). False in another set or while a cinematic locks
    // the inputs
    bool menuStickRight(Gear::Vec3* outStick) const;

    // A group-1 or group-2 action's binding held (vt+0x1C) or changed (vt+0x20) read straight off the
    // controller's table (its group's +0x2C + 4 × the low byte), in any set and through a cinematic's
    // lock, as the notebook reads 0x101, 0x103, 0x202 and 0x203 (0x1021B700). Group 2 is the
    // keyboard's W 0x202, S 0x203, D 0x204, A 0x207 and 0x200 and the Xbox table's groups listing
    // them (A 0x200, B 0x201, up 0x202, right 0x204, down 0x203, left 0x207, Start 0x208)
    bool bindingHeld(u32 action) const {
        if (action - kMenuActionBase < kGroupActionCount) return menuHeld_[action - kMenuActionBase];
        if (action - kGroup2ActionBase < kGroupActionCount) return group2Held_[action - kGroup2ActionBase];
        return false;
    }

    bool bindingChanged(u32 action) const {
        if (action - kMenuActionBase < kGroupActionCount) return menuChanged_[action - kMenuActionBase];
        if (action - kGroup2ActionBase < kGroupActionCount) return group2Changed_[action - kGroup2ActionBase];
        return false;
    }

    // The controller's action set (+0x250: 0 the gameplay's, 1 the menus', 3 the GamePad
    // applications'), which 0x10196A90 sets: on a change every binding is told (vt+0x24, whether its
    // group is the set); the base's does nothing, the double presses' (groups 23 and 24, 0x10005B40)
    // and the trigger's short and long presses' (groups 20 and 21, 0x10005B60) start their history
    // over (their timer and results cleared, whatever the argument)
    i32 actionSet() const { return actionSet_; }
    void actionSetSet(i32 newSet);

    // The keyboard input's +0x428 (DAT_1035C184's object, which this manager stands in for; its
    // constructor 0x10001250 leaves it set): the mouse held at the game window's centre. The DRC
    // manager's readiness sets it (0x102AB000), each GamePad application's on and off flips it
    // (0x101CF350, all but the minimap, 0x13, the sniper and the scanner): an open backpack lets go
    bool mouseHeld() const { return mouseHeld_; }        // 0x10001BA0
    void mouseHeldSet(bool held) { mouseHeld_ = held; }  // 0x100044E0

    // 0x10004500 (the player controller's update, 0x100F4380): while held and the game's window is
    // the active one (0x10001BD0's GetActiveWindow test), the cursor put at the window's centre
    // (GetWindowRect, SetCursorPos: io::Interface::cursorCentre, docs/deviations.md T155)
    void mouseRecentre() const;

    // --- the controller's touch (PlayerManagerInput.cpp; docs/gameplay/inventory.md 9.4): the
    // GamePad's on the Wii U, on PC the mouse's left button through the game flow (0x1019EFF0 ->
    // 0x10199460). Its flags (+0x33A8): the raw events 0x200 a press (with 0x400 held), 0x800 a
    // release, 0x100 a tap, 0x1000 / 0x20000 / 0x400 a move while pressed, 0x2000 a hover, which the
    // update (0x10197FE0) turns into the frame's: 8 pressed, 0x10 held, 0x20 released, 4 a tap,
    // 0x40 moved, 0x80 hovered, 0x10000 touching; 0x40 also a press that went past 0.05
    static constexpr u32 kZones = 0x80;  // the zones (+0x254, 0x54 bytes each); 0x80 none
    u32 touchFlags() const { return touch_.flags; }
    void touchFlagsAdd(u32 flags) { touch_.flags |= flags; }
    bool touching() const { return touch_.down; }  // +0x29

    // [diagnostic, not the exe's] the zones in use (+0x2A6 clear): all 0x80 taken is a mouse that
    // no longer reaches the GamePad applications (docs/known-bugs.md, ZD_MOUSE_LOG)
    u32 zonesUsed() const {
        u32 count = 0;
        for (const TouchZone& zone : touch_.zones) count += zone.free ? 0 : 1;
        return count;
    }

    f32 touchTime() const { return touch_.time; }        // +0x3398: since the press
    bool pointerShown() const { return touch_.cursor; }  // +0x33A4
    Gear::Vec3 touchPosition() const { return touch_.position; }  // +0x2C68
    Gear::Vec3 touchStart() const { return touch_.start; }        // +0x3374: the press's place
    Gear::Vec3 touchLast() const { return touch_.last; }          // +0x3380: the last move's place

    // 0x10199460: the PC's mouse as the touch, `event` 0 pressed, 1 released, 8 neither (a move);
    // x, y the pointer's window-normalised position (io::Interface vt+0xB8)
    void touchMouse(f32 x, f32 y, i32 event);

    // 0x10196AF0: a rectangle zone (x0, y0)-(x1, y1) in the window, its index (0xFFFF all taken)
    u32 zoneAdd(f32 x0, f32 y0, f32 x1, f32 y1);
    void zoneRemove(u32 zone);         // 0x10196BE0

    // 0x102D90A0 + 0x1019A870 (the actor's making): the controller's touch and zones made again
    void controllerRenew();

    // 0x10197DE0: a zone's rectangle and centre moved (no free test)
    void zoneMove(u32 zone, f32 x0, f32 y0, f32 x1, f32 y1);

    // The zone's state this frame (0x10199200), false for a free one or while a cinematic locks the
    // inputs (the game manager's 0x10288D60): the touch pressed in it (+0x2A1, 0x101CEFE0), held
    // (+0x2A2, 0x10196F30), released (+0x2A3, 0x101D3560)
    bool zonePressed(u32 zone) const;
    bool zoneHeld(u32 zone) const;
    bool zoneReleased(u32 zone) const;

    // 0x10196CC0: the touch's press (+0x3374) strictly inside the zone's rectangle (its index unchecked:
    // [I] an invalid one reads none here)
    bool zoneStartInside(u32 zone) const;

    // 0x10196D20 / 0x10196D90 / 0x10196E00: the touch's position (+0x2C68), its press's (+0x3374)
    // and its last move's (+0x3380) on the GamePad's screen (the views manager's main view: less its
    // origin +0x44 / +0x48, over its scale +0x38)
    Gear::Vec3 touchScreen() const;
    Gear::Vec3 touchScreenStart() const;
    Gear::Vec3 touchScreenLast() const;

    // The slots of the DLL's player manager (0x102DBCF0: `slot < 4`): +0x10C4 + 8i the active byte, +0x10C8 + 8i
    // the player. [I, co-op] Slot 0 is always the player of the machine the game runs on (its controller, camera,
    // HUD, GamePad, inventory and save are the single player's code); a session's other players are the slots 1 to 3
    // (Player::remote), made by the session and never by the game flow. With no session only slot 0 is ever active.
    static constexpr u32 kSlotCount = 4;
    static constexpr u32 kLocalSlot = 0;

    // Player slot i (0..3), null when it has no actor
    Player* slot(int slotIndex) {
        return slotIndex >= 0 && u32(slotIndex) < kSlotCount && players_[slotIndex].actor ? &players_[slotIndex]
                                                                                          : nullptr;
    }

    // 0x102DBCF0: slot i (0..3) active (+0x10C4 + i * 8)
    bool slotActive(u32 slotIndex) const { return slotIndex < kSlotCount && slotActive_[slotIndex]; }

    // +0x10C8 + i * 8: an active slot's game player (whether its actor is made or not)
    const Player* player(u32 slotIndex) const { return slotActive(slotIndex) ? &players_[slotIndex] : nullptr; }
    Player* player(u32 slotIndex) { return slotActive(slotIndex) ? &players_[slotIndex] : nullptr; }

    // 0x102DB6C0: the character kit (m_WogList's m_WogKey, a .wog) of a family (the m_Family enum's
    // value, 38D018F8), the null key for a family the list doesn't name
    u32 wogOf(i32 family) const;
    std::vector<i32> survivorFamilies() const;

    // 0x102D8FB0 / 0x1026E3A0: the next survivor in m_NameDatabase and its body table picks.
    struct Survivor {
        u32 index = 0;
        bool woman = false;
        std::array<i32, kSurvivorSpawnFields>
            spawn{};  // family, template, shape, head, skin set/color, materials/colors, voice
    };

    Survivor survivorNext(i32 current, std::vector<u8>& used) {
        return survivorNext(current, used, SurvivorRestrict{});
    }
    Survivor survivorNext(i32 current, std::vector<u8>& used, const SurvivorRestrict& restrict);
    std::vector<u8> survivorUsed() const;
    void survivorUsedSet(const std::vector<u8>& used);
    void survivorUsedReset();  // [I] T-newgame: the flags back to the data's

    // 0x102DA810: the profile name, or the gendered first-name and surname
    // indices from PlayerDna's CharacterIdInfos into Mng_Player's shipped name tables.
    std::string survivorName(const reflx::View& dna) const;

    // 0x102DA650: CharacterIdInfos' m_Age (the DNA's +0x14) as L"%d"
    static std::string survivorAge(const reflx::View& dna);

    // 0x102DA720: the job of the DNA's name database entry (its +0 index, "Unknown" past the
    // database): m_Job (+0x10) indexes the entry's m_SpawnData.m_cJobTabIdInTxd, whose id is the
    // entry's text in Mng_Player's own text file 1 (TextGet on its object, +0x1C); else
    // m_cJobTab's string; else the entry's m_cJob
    struct Profession {
        i32 entry, model, job;
        std::string label;
    };
    std::vector<Profession> professions(bool woman) const;
    std::string survivorJob(u32 index, u32 job) const;
    std::string survivorJob(const reflx::View& dna) const;

    // 0x102DA680: the DNA's sex, Mng_Player's own text file 1 entry 6 for a woman (CharacterIdInfos'
    // m_IsWoman, the record's +0x18), else 5
    std::string survivorSex(const reflx::View& dna) const;

    // 0x102DA4C0(entry's spawn tables, resolved spawn data, identity): the new survivor's
    // CharacterIdInfos: m_IsWoman from the template (1 and 3 a man, 2 and 4 a woman), then one
    // gamecode generator draw each (DAT_1035C010) for the first name (modulo its gendered table's
    // size), the last name, the job (modulo m_cJobTabIdInTxd's size, else m_cJobTab's; no draw
    // with neither) and the age (m_Age 1: m_OldAgeMin..Max, else m_YoungAgeMin..Max)
    struct Identity {
        i32 firstName = 0;
        i32 lastName = 0;
        i32 job = 0;
        i32 age = 0;
        bool woman = false;
    };

    Identity survivorIdentityDraw(u32 index, i32 templateId, Identity identity) const;

    // 0x102DB110: the player nearest to `pos` (of the active slots whose actor has an object,
    // 0x1019A080), by squared distance, the first of equals; its distance into `distance`
    // (3.402822e+38 and null without one)
    Player* nearestPlayer(Gear::Vec3 position, f32* distance);

    // +0x11E8 (of DAT_103952F4, the manager 0x102D75F0 makes): the HUD's flags, 2 from the start;
    // the player's death clears 2 and sets 4, which the controller's next update turns into the
    // d-pad inventory's reset (0x100EBD30); the inventory's changes set 2 | 4 ([I] no inventory)
    u32 hudFlags() const { return hudFlags_; }
    void hudFlagsSet(u32 flags) { hudFlags_ = flags; }

    // --- the controller's input map, which the manager stands in for ([I] docs/deviations.md T10)
    // +0x2C54: the device type that picks the pad table of the HUD's icons (0x1012F200): the game's
    // start (0x1019CF30 -> 0x1019CDE0) makes player 0 type 1 in the campaign
    i32 inputType() const { return inputType_; }

    // +0x1000 m_LocalizationMenuBank: the owner of the menus' and prompts' texts (the RELOAD
    // prompt's, 0x100E6330)
    u32 scoreToBite() const { return m_Uplay_ScoreToBite; }  // +0x1020
    u32 localizationMenuBank() const { return m_LocalizationMenuBank; }

    // 0x102DC330 (Rabbids/Player/PlayerManager/PlayerManagerLists.cpp): the Prepper's line for an item
    // seen for the first time. The first row of m_ItemDiscoveryDialogs (+0x1008: the data in the
    // list's +0x100C, its count +0x1010) with that item type gives the rank of a line of this
    // object's own text modifier, file 0 (PlayerItemDiscovery.txd), which the dialogue manager
    // plays at priority 1 (0x10298830(object, 0, 0, rank, 0, 1)); no row, no line
    void itemDiscoveryPlay(i32 item);

    // The group of the device type's pad table holding the action (0x1012C800 / 0x1012C770 for
    // types 1, 2, 3, 0x1012F490 for 4, 0x1012F4E0 for 5: the groups in order, each one's actions
    // from its last), −1 for none
    i32 padGroup(i32 type, i32 action) const;

    // 0x100017C0: the name of the key the action is bound to on the keyboard, in the layout's
    // table (DLL 0x10355200, 128 a layout): "NONE" when unbound, "~TBL~" for a slot without a name
    const char* keyName(i32 action) const;
    i32 keySlot(i32 action) const;
    i32 keyDefaultSlot(i32 action) const;
    const char* keySlotName(i32 slot) const;
    bool keyRemap(i32 action, i32 slot);  // 0x10001640
    void keyBindingsLoad(const std::vector<i32>& slots);  // 0x10001C30
    std::vector<i32> keyBindingsSave() const;  // 0x10001E60
    i32 keySlotJustPressed() const;  // 0x100013D0

    // 0x10001E90: the keys' names to the movies that show them (setKeyMappingEvent to players 2,
    // 8, 1 and 4, setGuideKeyMappingEvent to 1, setTuteKeyMappingEvent to 4)
    void keyMappingSend() const;

    // The controller's update (vt+0x3C, 0x10197FE0) starts with 0x101990B0: the platform the
    // movies' buttons are drawn for, sent to the ten players with setInitalizeEvent when it
    // changed (+0x2C5C, −1 at first) or is forced (+0x2C60): 0 for the keyboard; a pad's glyph set
    // + 1 while a pad is used, [I] and the last device used (docs/deviations.md T356). The menu's
    // controller calls it too (MainMenu: as the start screen is entered, and each update)
    void initializeEventSend();

    // +0x2C5C: the platform the movies' buttons were last drawn for (0 the keyboard)
    i32 platform() const { return lastPlatform_; }

    // The doors list (+0x1118, count +0x111C): the doors register on their first update (flag 0x20,
    // 0x10152090) and leave it when destroyed (0x101546C0)
    void doorAdd(Door* door) { doors_.push_back(door); }
    void doorRemove(Door* door) { std::erase(doors_, door); }
    const std::vector<Door*>& doors() const { return doors_; }

    // --- The minimap's lists (PlayerManagerMiniMap.cpp; docs/gameplay/minimap.md 2) ---
    // An objective's, a danger's and an area text's entry: the object's reference and its instance
    // (the objectives' 0xC bytes have a third word, 0)
    template <class T>
    struct MinimapEntry {
        OBJRef* object = nullptr;
        T* instance = nullptr;
        f32 time = 0;  // (the objectives' third word, +8: the minimap's new icon's time, 0x101E9F10)
    };

    // A floor of the minimap (+0x116C, 0x14 bytes): a rabbids::NavGeometryGhost's
    struct MinimapFloor {
        OBJRef* ghost = nullptr;               // +0x00: the ghost's object
        i32 layer = 0;                         // +0x04: its m_pathFindLayer
        i32 floor = 0;                         // +0x08: its m_FloorID
        OBJRef* hub = nullptr;                 // +0x0C: its m_CCTV_Hub's object
        NavGeometryGhost* instance = nullptr;  // +0x10
    };

    // 0x101E0630 / 0x101E11E0: an objective on the minimap's list (+0x1124, data +0x1128) unless
    // its object's there, and out of it (MiniMap_Objective's start and ApplyOn_CB / ApplyOff_CB)
    void minimapObjectiveAdd(OBJ* object, MiniMap_Objective* objective);
    void minimapObjectiveRemove(OBJ* object);
    const std::vector<MinimapEntry<MiniMap_Objective>>& minimapObjectives() const { return objectives_; }

    // The minimap's new objective icon's time counted (its entry's +8, 0x101E9F10)
    void minimapObjectiveTimeAdd(u32 index, f32 dt) {
        if (index < objectives_.size()) objectives_[index].time += dt;
    }

    // 0x101F09F0 / 0x101F0AD0: a danger (+0x1134, data +0x1138)
    void minimapDangerAdd(OBJ* object, MiniMap_Danger* danger);
    void minimapDangerRemove(OBJ* object);
    const std::vector<MinimapEntry<MiniMap_Danger>>& minimapDangers() const { return dangers_; }

    // 0x101F1BD0 / 0x101F1CD0: an area text (+0x1144, data +0x1148)
    void minimapAreaTextAdd(OBJ* object, MiniMap_AreaText* text);
    void minimapAreaTextRemove(OBJ* object);
    const std::vector<MinimapEntry<MiniMap_AreaText>>& minimapAreaTexts() const { return areaTexts_; }

    // 0x101F0F60 / 0x101F1150: a sonar entry (+0x1154, data +0x1158) unless one of the same object
    // is there; out of it, the first of the same object
    bool sonarActorAdd(SonarActor* actor);
    void sonarActorRemove(const SonarActor* actor);

    // [I] An entry that goes while listed taken out by its address (SonarActor::listedIn)
    void sonarActorForget(const SonarActor* actor);
    const std::vector<SonarActor*>& sonarActors() const { return sonarActors_; }

    // 0x102DC3B0: a ghost's floor (+0x1168, data +0x116C), unless one of its floor and hub is there
    // (0x102DACF0), before the first of a higher floor; the floors changed (+0x1194), at the AI
    // manager's frame (+0x11A0, its +0x34)
    void minimapGhostAdd(OBJ* object, NavGeometryGhost* ghost);

    // 0x102DCAD0: the ghost's floor out, the ghost out of the shown ones (+0x117C) and the current
    // (+0x1188) when it's that one; the floors changed
    void minimapGhostRemove(OBJ* object);
    const std::vector<MinimapFloor>& minimapFloors() const { return floors_; }

    // 0x102DAE30: the floor of a point, its index in the floors (0 for none, false): the first
    // whose ghost's volume holds it, its zone's (ZDE_OverlapBvPos) when its object has a zone and
    // no BV modifier (0x35), else its box (OBJ_BVMinGet / Max, around its position, strictly);
    // only the floors of the hub `hub` with one
    bool minimapFloorOf(const Gear::Vec3& point, u32* index, OBJ* hub = nullptr) const;

    // 0x102DA990 / 0x102DA900: the lowest and the highest floor ID (666 / −666 without one; with a
    // hub, its floors')
    i32 minimapFloorMin(OBJ* hub = nullptr) const;
    i32 minimapFloorMax(OBJ* hub = nullptr) const;

    // 0x102DAA20: how many floor IDs (at least 1)
    i32 minimapFloorCount(OBJ* hub = nullptr) const;

    // 0x102DAB00: the IDs' range, |max − min| + 1 (1 without floors)
    i32 minimapFloorRange(OBJ* hub = nullptr) const;

    // 0x102D9040: a floor ID's rank among the IDs from the lowest (0 for one that isn't there)
    i32 minimapFloorRank(i32 floor) const;

    // 0x102DABC0: the floor IDs, each once, then 666 up to six
    std::vector<i32> minimapFloorList() const;

    // 0x102DC050: the shown ghosts hidden (0x102DC140), then every ghost of the floor that's
    // visible (its mb_Visible) shown (its object's vt+0x74(1)) and kept (+0x117C); `blink`: the
    // reveal's blink from its start (+0x1198 0, +0x119C)
    u32 minimapFloorShow(i32 floor, bool blink);

    // 0x102DC030 (a CCTV hub's analysis, 0x101E04B0): the current floor (+0x1190) shown again,
    // with the blink or not
    void minimapFloorReveal(bool blink) { minimapFloorShow(minimapFloor_, blink); }

    // +0x1194: the floors or what's on them changed, which the minimap's floor events read
    bool minimapFloorsChanged() const { return floorsChanged_; }
    void minimapFloorsChangedSet(bool changed) { floorsChanged_ = changed; }

    // +0x11A0: the AI manager's frame of the floors' last change (−1 without it), which a door's kept
    // floor is checked against (0x10155D00)
    u32 minimapFloorsFrame() const { return floorsFrame_; }

    // 0x102DBD20 (each live player's, from the update 0x102DD4E0): after the first second (+0x1110),
    // the player's floor: another ghost than the current (+0x1188) one is current (+0x118C its
    // index, +0x1190 its floor); of the same floor, it shown as its mb_Visible says, else that
    // floor's shown (0x102DC050(floor, 0)) and, unless the new ghost is hidden, kept with the shown
    // ones. Then, with m_crvMiniMapRevealBlink (+0xFF8): the reveal's blink: its start (+0x119C)
    // waits for the scanner (application 18) to be off, then (+0x119D) the shown visible ghosts
    // rendered while the curve at the blink's time (+0x1198) rounds to non-zero, to its end
    void minimapUpdate(f32 dt);

    // +0x1110: the time since the start, which a CCTV hub's analysis waits on (above 1)
    f32 minimapTime() const { return minimapTime_; }

    // 0x10289660/0x102896C0/0x10289730/0x102897D0: cinematic
    // registration. Kind 0 events share the list; other kinds own the current
    // cinematic slot, subject to priority (0x10288E40).
    bool cinematicCanStart(const ActivatorEvent* candidate) const;
    void cinematicAdd(ActivatorEvent* event);
    void cinematicSet(ActivatorEvent* event);
    void cinematicArmsLightReset(const ActivatorEvent* event);  // [I] T360, docs/deviations.md
    void cinematicRemove(ActivatorEvent* event);
    void cinematicRefresh(ActivatorEvent* event);  // 0x102898F0

    // The game manager's world reset (0x10289080): the background list emptied (0x10289E70) and the
    // current event dropped without a cancel (+0x518 := 0)
    void cinematicReset();

    // A destroyed event (ActivatorEvent's destructor 0x1014D890): out of the background list
    // (0x102897D0); [I] the current slot cleared too, without a refresh
    void cinematicForget(const ActivatorEvent* event);

    // +0x1024: the placed cinematic survivor (m_KeyRebirthCinePlayerModel, CinePj_Survivor.obj),
    // null when the level has none
    OBJ* cinePlayerObject() const;

    // 0x102DCDC0: the cinematic survivor's backpack (body part 8) shown at a size (0..2) or
    // hidden (-1); the cinematics' refresh (0x10288AD0), the backpack's change (0x10211BA0) and
    // the preview (0x102D9470) call it
    void cineBackpackShow(i32 level);
    i32 cineBackpackLevel() const { return cineBackpackLevel_; }  // tools: the last size asked
    const ActivatorEvent* cinematicCurrent() const { return cinematicCurrent_; }

    // 0x10289910 (the game manager's update): while the current event can be skipped (its +0x94), a
    // press (a pad's button, any key) starts the skip prompt's timer (+0x52C) and shows the skip
    // button (0x101A4950(1)); for `promptDuration` (m_SkipRTCPromptDuration, GM+0xDC) only the skip
    // keys count (+0x530), and one pressed 0.2 s or more after the first cancels the event (0x10289730)
    void cinematicSkipUpdate(f32 promptDuration);
    bool cinematicLocksInputs() const;   // 0x10288D60
    bool cinematicLocksPlayers() const;  // 0x10288DF0

    // 0x10288D00: the pause may come: in multiplayer (the flow's bit 0x40) always, else with neither
    // lock (0x10288DF0, 0x10288D60) and no current event playing (+0x518's +0xF5)
    bool cinematicAllowsPause() const;
    bool cinematicHidesPlayers() const;    // 0x10288CB0
    bool cinematicLocksNPCs() const;       // 0x10288DA0
    bool cinematicHidesNPCs() const;       // 0x10288C60
    bool cinematicHidesHUD() const;        // 0x10288C10
    bool cinematicHidesCrosshair() const;  // 0x10288BC0

    PlayableActor* actor() const { return actor_; }

    // The actor's puppet (+0xBC: the first person's, or the third person's swapped in)
    HumanPuppet* puppet() const;

    // 0x102DB3C0's stand-in: the survivor's template of a puppet kind (1, 2), null for another
    OBJ* puppetTemplate(i32 kind, i32 family, i32 outfit) const;

    // The actor's spawn data (+0xFB4): the save's player state's DNA's (the players list's +0x1058,
    // 0x1026DED0); without a save, the M01a survivor's shape 18 alone (docs/deviations.md T19)
    Shape_Manager::SpawnData survivorSpawnData() const;
    CAM_PlayableActorCamera* camera() const { return camera_; }

    // +0x11A4: the sound helper on m_LoadingSoundBank (SND_Menu_Music_Loading.obj), set by the
    // init (0x102DD2B0); the camera's death flag plays its item 10 (0x10191E10)
    SoundKitPlayer& loadingSounds() { return loadingSounds_; }

    Options options;

private:
    // 0x102D9470: the cinematic survivor made of the survivor's third-person template
    void cinePreview(OBJ* cinePlayer, SaveManager& saves);
    void readActions();
    void readPadActions(f32 dt);

    // The double presses' updates (0x10005B80), after their reads (PlayerManagerInput.cpp)
    void doublePressUpdate(f32 dt);

    // The keys (readActions) leave the actions whose binding is a short trigger press to its state
    bool keyBypassed(u32 action) const;

    std::vector<std::vector<u32>> bindings_;  // per key slot, the actions it drives

    // The pads' tables: per button group, the actions it drives (m_PadMapping_Xbox360Pad +0x8B0,
    // m_PadMapping_WiiUPaddle +0xE80, m_PadMapping_WiiUDRC +0xA70, m_PadMapping_WiiUMoteWithNunchuck
    // +0xD20)
    std::vector<std::vector<u32>> padXbox360_;
    std::vector<std::vector<u32>> padWiiUPaddle_;
    std::vector<std::vector<u32>> padWiiUDRC_;
    std::vector<std::vector<u32>> padWiiUMote_;

    // The keyboard's action table (+0x210: per action, the key slot, −1 unbound) and layout
    // (+0x42C), filled once (+0x10B0)
    std::vector<i32> keyTable_;
    std::vector<i32> defaultKeyTable_;
    i32 keyLayout_ = 0;
    bool keyTableFilled_ = false;
    i32 inputType_ = 1;        // the controller's +0x2C54
    i32 lastPlatform_ = -1;    // +0x2C5C
    i32 platformForced_ = -1;  // +0x2C60

    // The gameplay actions' state: held now, held at the last frame, changed since the last frame
    std::array<bool, action::kCount> held_{};
    std::array<bool, action::kCount> wasHeld_{};
    std::array<bool, action::kCount> changed_{};

    // The actions whose pad button (a group of the single-button kind, 0..16) is held: the binding's vt+4
    // (0x10005160), the pad's half of 0x10001A80's two outputs (the other is the key's), which 0x100EFA70 reads
    // for action 7 (the aim assist's snap)
    std::array<bool, action::kCount> padButtonHeld_{};

    // The menus' actions (0x100..0x120): held and changed by either source (each action's condition,
    // vt+0x1C / vt+0x20), and by its keyboard source (vt+0x8 / vt+0x10) and its pad source (vt+0x4 /
    // vt+0xC) apart
    std::array<bool, kGroupActionCount> menuHeld_{};
    std::array<bool, kGroupActionCount> menuChanged_{};
    std::array<bool, kGroupActionCount> menuKeyHeld_{};
    std::array<bool, kGroupActionCount> menuKeyChanged_{};
    std::array<bool, kGroupActionCount> menuPadHeld_{};
    std::array<bool, kGroupActionCount> menuPadChanged_{};
    std::array<bool, kGroupActionCount> group2Held_{};
    std::array<bool, kGroupActionCount> group2Changed_{};

    i32 actionSet_ = 0;      // the controller's +0x250
    bool mouseHeld_ = true;  // the keyboard input's +0x428 (0x10001250)

    // The touch (+0x2C68..+0x33A8, +0x29) and its zones (+0x254)
    struct TouchZone {
        u32 shape = 0;        // +0x254: 0 a rectangle (1 a circle, 2 a quad: none made on PC)
        Gear::Vec3 centre{};  // +0x258

        // +0x270..+0x27C: the rectangle's corners
        f32 x0 = 0;
        f32 y0 = 0;
        f32 x1 = 0;
        f32 y1 = 0;

        // +0x2A0..+0x2A7: touching, pressed, held, released, tapped, moved, free, +0x40000's
        bool touching = false;
        bool pressed = false;
        bool held = false;
        bool released = false;
        bool tapped = false;
        bool moved = false;
        bool free = true;
        bool flag18 = false;
    };

    struct Touch {
        Gear::Vec3 position{};  // +0x2C68
        Gear::Vec3 start{};     // +0x3374
        Gear::Vec3 last{};      // +0x3380
        Gear::Vec3 delta{};     // +0x338C
        f32 time = 0;           // +0x3398
        f32 tapTime = 0;        // +0x33A0
        bool cursor = false;    // +0x33A4: the pointer shown since a hover or a move
        u32 flags = 0;          // +0x33A8
        bool down = false;      // +0x29
        std::array<TouchZone, kZones> zones{};
    } touch_;

    // 0x10197FE0's touch part: the raw events turned into the frame's (none in the GamePad
    // applications' set 3), the pointer (vt+0x90: 0x101991C0 -> 0x10198190), the zones (0x10199200)
    void touchUpdate(f32 dt);
    void pointerUpdate(f32 dt);     // 0x10198190
    void zonesUpdate();             // 0x10199200
    bool pointerInputUsed() const;  // 0x10197080: a menu key, the stick or the pad's pointer used

    std::array<bool, kPadGroupCount> padGroupHeld_{};

    // Groups 20 and 21, the trigger presses: one binding per action of the group (0x102D90A0 makes
    // each action's binding by vt+0x94 of the first group listing it), the short press
    // (0x10004BA0, vtable 0x10319590: the trigger let go after at most 0.5 s) and the long press
    // (0x10004B40, vtable 0x103195C0: held past 0.5 s), each with its timer (+0x14) and result
    // (+0x18) as its update (vt+0x2C: 0x10005CC0, 0x10005C30, at the controller's update's end)
    // leaves them. Both are listeners (vt+0x28, 0x10254C80: true), like the double presses
    struct TriggerPress {
        u32 group = 0;  // 20 short, 21 long
        u32 action = 0;
        f32 timer = 0;         // +0x14: the time the button is held
        bool result = false;   // +0x18
    };

    std::vector<TriggerPress> triggerPress_;

    // The controller's listeners (+0x240, 0x10197FE0's end: each one's vt+0x2C): the trigger presses'
    // and the double presses' updates
    void listenersUpdate(f32 dt);
    void triggerPressUpdate(f32 dt);

    // The trigger presses of the pad's table (0x102D90A0), made at the first read
    void triggerPressMake();

    // Their reads into the actions' held and changed (the pad's groups 20 and 21)
    void triggerPressApply();

    // 0x10001A80's key half for an action (its key by 0x10001710 through IO) and the changed test's
    // (0x10001840 | 0x10001960)
    bool actionKeyHeld(u32 action) const;
    bool actionKeyChanged(u32 action) const;

    // The group of the Xbox table whose binding the action got (0x102D90A0: the first group listing
    // it), −1 for none
    i32 padBindingGroup(u32 action) const;

    // Groups 23 (right twice) and 24 (left twice): the double press's binding (0x10004AC0, vtable
    // 0x103195F0, 0x1C bytes; its button part at +4 with the mask at +8), its state as its update
    // (vt+0x2C, 0x10005B80, at the controller's update's end) leaves it
    struct DoublePress {
        u32 mask = 0;              // +0x08: 0x2000 right, 0x8000 left
        f32 window = 0.5f;         // +0x10 (0x10005210: 0x3F000000)
        f32 timer = 0;             // +0x14: since the first press
        bool waiting = false;      // +0x18: a first press, the second awaited
        bool active = false;       // +0x19: pressed twice, until released
        bool justPressed = false;  // +0x1A: the mask just pressed at the last update
    };

    std::array<DoublePress, 2> dpadDouble_{{{kDpadRightMask}, {kDpadLeftMask}}};

    u32 m_KeyPlayableModelObject = 0;  // m_KeyPlayableModelObject
    u32 cameraModel_ = 0;              // m_KeyCameraModelObject
    u32 m_KeyRebirthCinePlayerModel = 0;  // m_KeyRebirthCinePlayerModel (+0x1024)
    i32 cineBackpackLevel_ = -1;          // tools: cineBackpackShow's last size
    OBJ* preparedCinePlayer_ = nullptr;   // host guard for the extra createPlayer() start call
    u32 m_Uplay_ScoreToBite = 0;          // m_Uplay_ScoreToBite (+0x1020)
    u32 m_LoadingSoundBank = 0;           // m_LoadingSoundBank (+0x1018)
    u32 m_LocalizationMenuBank = 0;       // m_LocalizationMenuBank (+0x1000)

    struct ItemDiscoveryDialog {
        i32 itemType = 0;  // m_ItemType
        i32 txdRank = 0;   // m_TxdRank: PlayerItemDiscovery.txd's entry
    };

    std::vector<ItemDiscoveryDialog> m_ItemDiscoveryDialogs;  // m_ItemDiscoveryDialogs (+0x1008)
    SoundKitPlayer loadingSounds_;                            // +0x11A4

    // The local player's actor and camera (slot 0's, the machine's own survivor)
    PlayableActor* actor_ = nullptr;
    CAM_PlayableActorCamera* camera_ = nullptr;

    // The four slots (+0x10C8 + 8i the player, +0x10C4 + 8i its active byte)
    std::array<Player, kSlotCount> players_;
    std::array<bool, kSlotCount> slotActive_{};
    u32 count_ = 0;  // +0x10E4
    bool forceUseNetworkPlayer_ = false;  // +0x44

    Gear::Mat4 startOverride_ = Gear::Mat4::identity();
    bool hasStartOverride_ = false;
    bool startOverrideUsed_ = false;  // tools: one override per session, across player replacements

    u32 hudFlags_ = 2;  // +0x11E8 (0x102D75F0: 0, then | 2)
    bool spawned_ = false;
    bool hasInventoryState_ = false;  // (tools: inventoryStateSet)
    InventoryLayout inventoryState_;
    std::vector<Door*> doors_;  // +0x1118

    // The minimap's lists (PlayerManagerMiniMap.cpp)
    f32 minimapTime_ = 0;                                      // +0x1110
    std::vector<MinimapEntry<MiniMap_Objective>> objectives_;  // +0x1124
    std::vector<MinimapEntry<MiniMap_Danger>> dangers_;        // +0x1134
    std::vector<MinimapEntry<MiniMap_AreaText>> areaTexts_;    // +0x1144
    std::vector<SonarActor*> sonarActors_;                     // +0x1154
    std::vector<MinimapFloor> floors_;                         // +0x1168
    std::vector<OBJRef*> shownGhosts_;                         // +0x1178
    OBJRef* currentGhost_ = nullptr;                           // +0x1188
    u32 minimapFloorIndex_ = 0;                                // +0x118C
    i32 minimapFloor_ = 0;                                     // +0x1190
    bool floorsChanged_ = false;                               // +0x1194
    f32 revealTime_ = 0;                                       // +0x1198
    bool revealWaiting_ = false;                               // +0x119C
    bool revealBlinking_ = false;                              // +0x119D
    u32 floorsFrame_ = 0;                                      // +0x11A0
    u32 m_crvMiniMapRevealBlink = 0;                           // m_crvMiniMapRevealBlink (+0xFF8)

    // The cinematics' registration (0x10289660 and the following)
    ActivatorEvent* cinematicCurrent_ = nullptr;  // +0x518
    f32 cinematicSkipStart_ = -1.0f;              // +0x52C: the first press's time, -1 none
    bool cinematicSkipArmed_ = false;             // +0x530: only the skip keys count
    std::vector<ActivatorEvent*> cinematicList_;  // +0x520, kind 0

    struct NameEntry {
        reflx::View spawn;
        bool reusable = false;
        bool used = false;
        bool woman = false;
        std::string job;  // +8 m_cJob
        bool usedInData = false;  // m_HasBeenUsed as the data ships it (a new game starts from these)
    };

    // +0x48..+0x54: m_YoungAgeMin, m_YoungAgeMax, m_OldAgeMin, m_OldAgeMax
    i32 m_YoungAgeMin = 0;
    i32 youngAgeMax_ = 0;
    i32 oldAgeMin_ = 0;
    i32 oldAgeMax_ = 0;

    std::vector<NameEntry> m_NameDatabase;  // +0x8C m_NameDatabase, 29 shipped entries
    std::vector<std::string> femaleNames_;  // +0x58
    std::vector<std::string> maleNames_;    // +0x68
    std::vector<std::string> lastNames_;    // +0x78

    // +0xA0 m_WogList (rabbids::PlayerManager::WogData, 0xC bytes: m_Family's value +0, m_WogKey +8)
    struct WogData {
        i32 family = 0;
        u32 wog = 0;
    };

    std::vector<WogData> wogList_;
};

// 0x100015C0(slot, force): the keyboard table's key of a slot (DLL 0x10355000; a negative entry a mouse
// button's mask) went down since the last frame (IO_KeyboardKeyJustPressed, IO_MouseButtonJustPressed);
// unless `force`, only while the game's display is the active window. False for a slot past the table
bool slotKeyJustPressed(i32 slot, bool force);

}  // namespace Rabbids
