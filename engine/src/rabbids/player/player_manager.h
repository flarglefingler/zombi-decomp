#pragma once

#include "rabbids/managers/shape_manager.h"
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "gear/math.h"
#include "rabbids/drc/app_inventory.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/sound/sound_kit_player.h"
#include "rabbids/reflx/reflection.h"

// rabbids::PlayerManager (Mng_Player.obj's AI, in the kit world _kit_fixe; registration
// 0x102DE340, size 0x11F0): the key bindings and the player's model objects. It makes the player
// (0x102D93A0's chain: the actor PC_Actor.obj, the camera CineCAM_mesh.obj, the first-person
// puppet) and places it; the controller reads the input through its bindings. docs/player.md.
namespace rabbids {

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
struct zd_SonarActor;
class SaveManager;
struct zd_View;

// Action ids (the key table's values; docs/player.md, PC controls).
namespace action {
constexpr u32 Run = 2, Scope = 5, Fire = 6, Aim = 7, Push = 9, InteractSecondary = 8, InteractPrimary = 10, Reload = 20,
              NextWeapon = 23, Scanner = 24, Inventory = 25, Forward = 26, Back = 27, Left = 28, Right = 29,
              PreviousWeapon = 30, Torch = 31, UTurn = 32;
constexpr u32 kCount = 64;  // gameplay actions are below this; 0x100+ are the menus'
}  // namespace action

// The option defaults (0x1018E490).
struct Options {
    int mouseSensitivity = 50;  // 5..100 in steps of 5
    int padSensitivity = 50;
    int fov = 60;               // degrees, vertical; the menu offers 40..60
    bool invertY = false;
    bool leftHanded = false;
    i32 controllerIcons = 0;
    bool invertMouse = false;

    // 0x1018E8F0: 1.5 · 1.235^((S + 50) / 5), integer division
    f32 mouseMul() const { return f32(std::pow(double(1.235f), double((mouseSensitivity + 50) / 5))) * 1.5f; }

    // (pad sensitivity - 50) · 0.012 + 1 (0x100EFA70)
    f32 padSensitivityCoef() const { return (f32(padSensitivity) - 50.0f) * 0.012f + 1.0f; }
};

class PlayerManager;

// A player: one of the PlayerManager's four slots (+0x10C8 + 8i, "active" +0x10C4 + 8i; its class
// isn't reflected, its methods are around 0x10199xxx–0x1019Axxx: zd_). What the interactions read
// of it [V]: +0x18 a state (1: the selection skips it), +0x34 its controller (the input), +0x38 its
// camera, +0x44 its actor, whose +0x328 points back; the HUD its +0x30, its controller's device
// type (0x101990B0 copies it from the controller's +0x2C54 with the pad's index into +0x2C); the
// weapons' holstered state its +0x48, the local players made before it (0x102D92C0 passes the
// manager's +0x10E8 to the constructor 0x10199AC0: 0 for the single player); its weapon handling
// experience +0x00..+0x14 (docs/gameplay/firearms.md 7.1).
struct zd_Player {
    // +0x00 + category × 4: the kills with each weapon handling category (0x1019AB40, from a hit's
    // kill credit, 0x1025FDE0, docs/gameplay/score.md); the save's player state's xp
    // (rabbids_save::PlayerXP's weaponsXP: written by 0x1019AA90, read by 0x1019AA30)
    std::array<i32, 6> weaponXp{};

    // 0x1019ABE0: the handling level in a category (the game manager's 0x10289C40 with this one's
    // experience), 0 past the categories or without the managers
    u32 weaponLevel(u32 category) const;

    // 0x1019AC20: the kills to the category's next level (one more each until the level changes,
    // 0 when the curve's last x is reached first), 0 at the last level (4), −1 past the categories
    i32 weaponProgress(u32 category) const;

    // 0x1019AB40(category, n): (0x101BB530, its result unused) the category's kills n more, and for
    // each level that gained (0x10289C40 before and after) the score's event 8 (0x10024280 ->
    // 0x102A80E0 with +0x1C). [I] The DLL doesn't bound the category (its callers pass 0..5): past
    // the six, nothing here
    void weaponXpAdd(u32 category, i32 n);
    i32 state = 0;                              // +0x18

    // +0x1C: its slot in the players list (0x102D92C0's index), which its views name (0x102DFF90)
    i32 index = 0;

    // +0x50: the items seen, 0x70 slots of 8 bytes {+0x50 the item, +0x54 seen, +0x55 a weapon's
    // perks' bits} by the item's slot (0x1019A2E0: the types' ranges packed); the save's
    // weaponProgression restores them (0x1019A460) and the snapshot writes them (0x1019A5C0)
    // (rabbids/player/player_items_seen.cpp)
    struct zd_SeenItem {
        i32 item = -1;
        bool seen = false;
        u8 perks = 0;
    };

    std::array<zd_SeenItem, 0x70> seenItems{};

    // 0x10199E40: a weapon's (1..0x16) perk (0..5) on (its entry's +0x55 bit; the save's 0x101BB530
    // first). [I] Its template's weapon instance (0x10169600) isn't made, so its 0x10054460 isn't run
    // (T71 (3): the statistics read the bits instead)
    void perkSet(i32 weapon, u32 perk);

    // 0x1019A240: a weapon's (1..0x16) perk (0..5) on
    bool perkIs(i32 weapon, u32 perk) const;

    // A rabbids_save::WeaponState: weaponType, known, perks {perkType, active}
    struct zd_WeaponState {
        i32 type = -1;
        bool known = false;
        std::vector<std::pair<i32, bool>> perks;
    };

    // 0x1019A460 (the save's player state, 0x101BE380, its weaponProgression): every slot cleared
    // ({−1, 0}); each known weapon state's slot seen with its type (a gun's ammunition seen too,
    // 0x10199D90 without the notice); a weapon's (1..0x16) active perks set (0x10199E40)
    void weaponProgressionRestore(const std::vector<zd_WeaponState>& states);

    // 0x1019A5C0 (the snapshot, 0x101BFD50): the 0x70 slots as weapon states {item, seen}, a weapon's
    // (1..0x16) with its six perks {0..5, its bit}
    std::vector<zd_WeaponState> weaponProgressionCapture() const;

    // 0x1019A2E0: an item type's slot in the table, −1 past 0x267
    static i32 seenSlot(i32 item);

    // 0x10199D90: the item seen (its slot's item and seen set); with `notice` and the first time,
    // the notice; an item 1..0x16 (a weapon) its ammunition's too (0x10053670), without the notice
    void itemSeen(i32 item, bool notice);

    // 0x1019A210: the item's slot seen
    bool itemIsSeen(i32 item) const;

    // +0x25: the request's flag (0x102DC630's last argument, 1 for the single player's), which the
    // game player takes with its pad and type when it's made (0x102D92C0); the game flow's set-up
    // gives the HUD its +0xDD from it (0x1019E370)
    bool drc = false;

    // +0x26: the GamePad's screen shown (0x1019A370), which the DRC applications' manager part sets
    // after a group-1 application's first second (0x1019A8E0: on a change, the views manager's
    // layout, 0x102DF440)
    bool drcDisplay = false;
    void drcDisplaySet(bool on);

    // +0x27 (0x1019A380): the minimap shown, which the views manager gives the GamePad's picture in
    // picture (view 1) display mode 5 with the game manager's HUD gauges (0x102DFBE0); the minimap's
    // update sets it (0x1019A900: on a change, the views manager's layout, 0x102DF440)
    bool minimapShown = false;
    void minimapShownSet(bool on);
    i32 pad = 0;                                // +0x2C
    i32 type = 0;                               // +0x30: 4 the GamePad (the HUD's isDRC)
    PlayerManager* controller = nullptr;        // +0x34: [I] the manager's input stands in for the controller

    // +0x38, +0x3C: the camera slots (0x1019A7C0): 0 the player's camera (the spawn's, 0x102DC1D0),
    // 1 an application's (the sniper's, 0x101D6CF0), which the views manager lays out (0x102DFD80)
    std::array<CAM_BaseCamera*, 2> cameras{};

    // 0x1019A7C0: the slot's camera; the one it held has its object's apply and render off (vt+0x6C,
    // vt+0x74), the new one on; then the views manager's layout (0x102DF440)
    void cameraSet(u32 slot, CAM_BaseCamera* camera);

    // Slot 0's, the player's camera (a CAM_PlayableActorCamera from the spawn), null without one
    CAM_PlayableActorCamera* camera() const;

    // +0x40: its main view among the views manager's (the one of the highest +0x10, 0x102DFF90)
    zd_View* view = nullptr;
    PlayableActor* actor = nullptr;             // +0x44
    i32 localIndex = 0;                         // +0x48

    // +0x3D0, 0x101BE800: this life owns a copy of the profile's PlayerDna.
    reflx::Node characterDna;
    void dnaSet(const reflx::View& source);
    reflx::View dna() const { return reflx::View({}, &characterDna, {}, nullptr); }

    // +0x3E8: the gender bit in CharacterIdInfos, used by the dialogue and quest screens.
    bool characterWoman() const { return dna().structField("idInfos").boolField("m_IsWoman").value_or(false); }

    // +0x45C: the Prepper pad's level (0..5; 0 until the pad is given: the DRC manager opens no
    // application without it, 0x102AA510), which the save's player DRC_Level restores (0x1019A420) and
    // the scripts' ExecDRCUpgrade sets (docs/gameplay/inventory.md 13)
    i32 drcLevel = 0;

    // 0x10199AC0 initialises these to zero; 0x100DB340 counts +0x448 while the
    // actor is alive, 0x1025FDE0 / 0x10255510 increment +0x450 on a credited
    // kill, and 0x1019A8D0 writes +0x458 after a score award. The player state's restore
    // (0x101BE380) gives +0x454 the profile's stats.deaths (the save manager's +0xBC4), which the
    // identity card shows + 1 (0x1021D4E0)
    double playTime = 0.0;                   // +0x448
    u32 kills = 0;                           // +0x450
    u32 deaths = 0;                          // +0x454
    u32 score = 0;                           // +0x458

    // 0x1019A820: the level set, the quest items' Prepper pad (0x208) given that count (0x10211820)
    // and the applications told (0x1019A390: [I] the quest items' 0x10210D90, the scanner's
    // 0x101DCFF0 and the minimap's 0x101EDA10 aren't mirrored)
    void drcLevelSet(i32 level);
};

class PlayerManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::PlayerManager";

    // Mng_Player's values: the bindings, the pads' tables and the model objects.
    explicit PlayerManager(const reflx::View& manager);
    ~PlayerManager() override;
    static void methodsRegister();  // 0x102DE340: Exec_GetPlayerObject

    // vt+0x10 (0x102DDC30): resets the minimap's elapsed time and the keyboard's action
    // table filled once (0x100016A0 for each slot's actions, +0x10B0) with the keyboard's layout
    // (0x10001C90), then the keys' names sent to FIRe's movies (0x10001E90)
    void zd_Reset() override;
    void zd_Init() override;

    // vt+0x1C (0x102DD4E0): each live slot's game player (+0x10C4, +0x10C8): its controller's
    // vt+0x9C(dt, 0) ([I] the controller is controlInput here, which the actor's explore runs), then
    // the minimap's part (0x102DBD20: minimapUpdate). [I] The online part (UbiServices' sign-in,
    // +0x1050..+0x1055) isn't mirrored
    void zd_Update(f32 dt) override;

    // vt+0x18 (0x102DD1E0), the first apply after each load: with the loaded state's mode 3 (the
    // universe's +0x8C, the loading manager's +0x34) and a new character in the save (0x101BD1A0,
    // +0xB00), its DNA from the name database (0x1007EE30, 0x102DA4C0) into the save's player state
    // and the flag cleared (0x101BFCC0), so the next death's rebirth replaces the state again. [I]
    // The DNA is picked by the rebirth here (SaveManager::rebirth, T88): only the flag is cleared;
    // the network players' part (0x102DBC80, 0x102D9470) isn't mirrored
    void zd_Start() override;

    // [I] How the gamecode reaches the manager isn't traced: the one in the world.
    static PlayerManager* instance();

    // --- The players, as the game flow makes and places them (rabbids/flow/game_flow.h) ---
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
    bool playersReady() const { return active_ && count_ != 0; }
    u32 playerCount() const { return count_; }  // +0x10E4

    // 0x102D93A0 (the set-up's enter): an active slot's actor asked of the entity manager (0x102A70A0:
    // a copy of the commander's model, +0x10C0, for a player of state 1, else of the playable model,
    // +0x10BC, when m_ForceUseNetworkPlayer, +0x44), made by the callback 0x102DC1D0. [I] Made at once
    // by createPlayer, which stands in for the request and its callback
    void playerSpawn(u32 index);

    // The host mirrors 0x601BC0's duplicate sweep before reinit. Its copy's destructor clears
    // the tool-side raw pointer that otherwise outlives the removed actor.
    void zd_ActorDestroyed(PlayableActor* actor);

    // 0x102DC6D0 (the start's enter, 0x1019D320): an active slot's actor placed at the matrix (its
    // network entity's vt+0x3C, else the actor's vt+0x58: spawn() stands in)
    void playerPlace(u32 index, const core::Mat4& m);

    // +0x44 m_ForceUseNetworkPlayer, which a rabbids::MapOverwriter's init sets
    bool forceUseNetworkPlayer() const { return forceUseNetworkPlayer_; }
    void forceUseNetworkPlayerSet(bool on) { forceUseNetworkPlayer_ = on; }

    // Tools only (abi/tools.h, zd_PlayerStartSet): player 0's place at the session's first start,
    // instead of the level manager's spawn (an area change's start is the level's); null the game's
    void zd_StartOverrideSet(const core::Mat4* m) {
        startOverride_ = m ? *m : core::Mat4::identity();
        hasStartOverride_ = m != nullptr;
        startOverrideUsed_ = false;
    }

    const core::Mat4* zd_StartOverride() const { return hasStartOverride_ ? &startOverride_ : nullptr; }

    // The player's objects, the part of the spawn (0x102D93A0 -> 0x102DC1D0, 0x100E2BD0) that
    // makes them: the actor and the camera copied from their models (OBJ_Duplicate), the camera
    // following the actor, and the first-person puppet (0x102BC930) on the actor. False (logged)
    // when something is missing.
    bool createPlayer();

    // Spawns the player with its feet at the matrix's position, facing its sight (Y).
    void spawn(const core::Mat4& start);

    // Viewer tool, not game behaviour: moves the spawned player to the matrix like spawn() and
    // stops its DYN (no fall speed carried over).
    void teleport(const core::Mat4& to);
    bool spawned() const { return spawned_; }

    // Tools only (docs/deviations.md T71): the save manager's current player state's inventory part,
    // which the actor's spawn applies (0x100E2BD0 → 0x101BE380 → Inventory 0x1024A7A0); none: the
    // inventory stays as its reset left it. [I] The save manager isn't mirrored (the game flow's)
    void zd_InventoryStateSet(const zd_InventoryLayout* layout) {
        hasInventoryState_ = layout != nullptr;
        if (layout) inventoryState_ = *layout;
    }

    // The controller's input this frame: the keyboard and m_PadMapping_Xbox360Pad bindings,
    // keys over the move stick, the right look stick, and the mouse with the options.
    ControlInput controlInput();

    // 0x100050A0 / 0x10196E70: action-17 axes without advancing the controller.
    bool zd_LookStick(core::Vec3* out) const;
    bool zd_LookMouse(core::Vec3* out) const;

    // 0x1000A7B0 (the set, the action): the action counts when the controller's set is the action's
    // group (below 0x100 group 0, 0x1xx group 1, ...) and its low byte's bit is in that set's mask
    // (the controller's +0x8 / +0xC per set, filled once by its constructor, 0x101997A0, and written
    // by nothing else): set 0 holds all 64 gameplay actions, set 1 the menus' but 0x10E, 0x10F and
    // 0x11F (and 0x120), set 2 the nine of group 2 (0x200..0x208), set 3 none
    static bool actionAllowed(i32 set, u32 action);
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
        const u32 i = action - 0x100;
        return i < 0x21 && actionOn(action) && menuHeld_[i] && menuChanged_[i] && !cinematicLocksInputs();
    }

    // A set-1 action's (0x100..0x120) binding held (its vt+0x1C) or changed (vt+0x20) while the
    // controller's set is 1 (0x1000A7B0): the scope's RMB 0x10A, LMB 0x10B, R 0x10C, T 0x10D
    // (0x100F1A90)
    bool menuHeld(u32 action) const {
        const u32 i = action - 0x100;
        return i < 0x21 && actionOn(action) && menuHeld_[i] && !cinematicLocksInputs();
    }

    bool menuChanged(u32 action) const {
        const u32 i = action - 0x100;
        return i < 0x21 && actionOn(action) && menuChanged_[i] && !cinematicLocksInputs();
    }

    // A set-1 action's keyboard source alone (its condition's vt+0x8 held and vt+0x10 changed) or its
    // pad source alone (vt+0x4, vt+0xC), as the mashing reads action 0x103's (0x1022FB10)
    bool menuKeyPressed(u32 action) const {
        const u32 i = action - 0x100;
        return i < 0x21 && actionOn(action) && menuKeyHeld_[i] && menuKeyChanged_[i] && !cinematicLocksInputs();
    }

    bool menuPadPressed(u32 action) const {
        const u32 i = action - 0x100;
        return i < 0x21 && actionOn(action) && menuPadHeld_[i] && menuPadChanged_[i] && !cinematicLocksInputs();
    }

    // Action 0x110's vector (its binding, the Xbox table's group 17, vt+0x18 0x10004EA0 →
    // 0x10004860) while the controller's set is its group, 1 (0x1000A7B0): the dead-zoned left
    // stick with the menus' keys over it (0x111 up, else 0x112 down; 0x114 right, else 0x113 left:
    // W / S / D / A). False in another set, or while a cinematic locks the inputs (0x10288D60).
    // ([I] The pad's slot (+4) passes, as for the move stick.)
    bool menuStick(core::Vec3* out) const;

    // Action 0x107's vector (the Xbox table's group 18 in the menus' set, vt+0x18) while the controller's
    // set is its group, 1: the right stick (the left one left-handed), dead-zoned as the move stick
    // ([I] its binding's own dead zone isn't traced). False in another set or while a cinematic locks
    // the inputs
    bool menuStickRight(core::Vec3* out) const;

    // A group-1 or group-2 action's binding held (vt+0x1C) or changed (vt+0x20) read straight off the
    // controller's table (its group's +0x2C + 4 × the low byte), in any set and through a cinematic's
    // lock, as the notebook reads 0x101, 0x103, 0x202 and 0x203 (0x1021B700). Group 2 is the
    // keyboard's W 0x202, S 0x203, D 0x204, A 0x207 and 0x200 and the Xbox table's groups listing
    // them (A 0x200, B 0x201, up 0x202, right 0x204, down 0x203, left 0x207, Start 0x208)
    bool bindingHeld(u32 action) const {
        if (action - 0x100 < 0x21) return menuHeld_[action - 0x100];
        if (action - 0x200 < 0x21) return group2Held_[action - 0x200];
        return false;
    }

    bool bindingChanged(u32 action) const {
        if (action - 0x100 < 0x21) return menuChanged_[action - 0x100];
        if (action - 0x200 < 0x21) return group2Changed_[action - 0x200];
        return false;
    }

    // The controller's action set (+0x250: 0 the gameplay's, 1 the menus', 3 the GamePad
    // applications'), which 0x10196A90 sets: on a change every binding is told (vt+0x24, whether its
    // group is the set); the base's does nothing, the double presses' (groups 23 and 24, 0x10005B40)
    // and the trigger's short and long presses' (groups 20 and 21, 0x10005B60) start their history
    // over (their timer and results cleared, whatever the argument)
    i32 actionSet() const { return actionSet_; }
    void actionSetSet(i32 set);

    // The keyboard input's +0x428 (DAT_1035C184's object, which this manager stands in for; its
    // constructor 0x10001250 leaves it set): the mouse held at the game window's centre. The DRC
    // manager's readiness sets it (0x102AB000), each GamePad application's on and off flips it
    // (0x101CF350, all but the minimap, 0x13, the sniper and the scanner): an open backpack lets go
    bool zd_MouseHeld() const { return mouseHeld_; }           // 0x10001BA0
    void zd_MouseHeldSet(bool held) { mouseHeld_ = held; }     // 0x100044E0

    // 0x10004500 (the player controller's update, 0x100F4380): while held and the game's window is
    // the active one (0x10001BD0's GetActiveWindow test), the cursor put at the window's centre
    // (GetWindowRect, SetCursorPos: io::Interface::zd_CursorCentre, docs/deviations.md T155)
    void zd_MouseRecentre() const;

    // --- the controller's touch (player_manager_touch.cpp; docs/gameplay/inventory.md 9.4): the
    // GamePad's on the Wii U, on PC the mouse's left button through the game flow (0x1019EFF0 ->
    // 0x10199460). Its flags (+0x33A8): the raw events 0x200 a press (with 0x400 held), 0x800 a
    // release, 0x100 a tap, 0x1000 / 0x20000 / 0x400 a move while pressed, 0x2000 a hover, which the
    // update (0x10197FE0) turns into the frame's: 8 pressed, 0x10 held, 0x20 released, 4 a tap,
    // 0x40 moved, 0x80 hovered, 0x10000 touching; 0x40 also a press that went past 0.05
    static constexpr u32 kZones = 0x80;  // the zones (+0x254, 0x54 bytes each); 0x80 none
    u32 touchFlags() const { return touch_.flags; }
    void zd_TouchFlagsAdd(u32 flags) { touch_.flags |= flags; }
    bool touching() const { return touch_.down; }               // +0x29

    // [diagnostic, not the exe's] the zones in use (+0x2A6 clear): all 0x80 taken is a mouse that
    // no longer reaches the GamePad applications (docs/known-bugs.md, ZD_MOUSE_LOG)
    u32 zonesUsed() const {
        u32 n = 0;
        for (const zd_TouchZone& z : touch_.zones) n += z.free ? 0 : 1;
        return n;
    }

    f32 touchTime() const { return touch_.time; }               // +0x3398: since the press
    bool zd_PointerShown() const { return touch_.cursor; }      // +0x33A4
    core::Vec3 zd_TouchPosition() const { return touch_.position; }  // +0x2C68
    core::Vec3 zd_TouchStart() const { return touch_.start; }        // +0x3374: the press's place
    core::Vec3 zd_TouchLast() const { return touch_.last; }          // +0x3380: the last move's place

    // 0x10199460: the PC's mouse as the touch, `event` 0 pressed, 1 released, 8 neither (a move);
    // x, y the pointer's window-normalised position (io::Interface vt+0xB8)
    void zd_TouchMouse(f32 x, f32 y, i32 event);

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
    core::Vec3 touchScreen() const;
    core::Vec3 touchScreenStart() const;
    core::Vec3 touchScreenLast() const;

    // Player slot i (0..3), null when empty: single player has slot 0 (0x102DBCF0: its +0x10C4
    // active byte)
    zd_Player* slot(int i) { return i == 0 && actor_ ? &player_ : nullptr; }

    // 0x102DBCF0: slot i (0..3) active (+0x10C4 + i * 8)
    bool slotActive(u32 i) const { return i == 0 && active_; }

    // +0x10C8 + i * 8: an active slot's game player (whether its actor is made or not)
    const zd_Player* player(u32 i) const { return slotActive(i) ? &player_ : nullptr; }
    zd_Player* player(u32 i) { return slotActive(i) ? &player_ : nullptr; }

    // 0x102DB6C0: the character kit (m_WogList's m_WogKey, a .wog) of a family (the m_Family enum's
    // value, 38D018F8), the null key for a family the list doesn't name
    u32 wogOf(i32 family) const;

    // 0x102D8FB0 / 0x1026E3A0: the next survivor in m_NameDatabase and its body table picks.
    struct Survivor {
        u32 index = 0;
        bool woman = false;
        std::array<i32, 11> spawn{}; // family, template, shape, head, skin set/color, materials/colors, voice
    };

    Survivor survivorNext(i32 current, std::vector<u8>& used);
    std::vector<u8> survivorUsed() const;
    void survivorUsedSet(const std::vector<u8>& used);

    // 0x102DA810: the profile name, or the gendered first-name and surname
    // indices from PlayerDna's CharacterIdInfos into Mng_Player's shipped name tables.
    std::string survivorName(const reflx::View& dna) const;

    // 0x102DA650: CharacterIdInfos' m_Age (the DNA's +0x14) as L"%d"
    static std::string survivorAge(const reflx::View& dna);

    // 0x102DA720: the job of the DNA's name database entry (its +0 index, "Unknown" past the
    // database): m_Job (+0x10) indexes the entry's m_SpawnData.m_cJobTabIdInTxd, whose id is the
    // entry's text in Mng_Player's own text file 1 (TextGet on its object, +0x1C); else
    // m_cJobTab's string; else the entry's m_cJob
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
        i32 firstName = 0, lastName = 0, job = 0, age = 0;
        bool woman = false;
    };

    Identity survivorIdentityDraw(u32 index, i32 templateId, Identity identity) const;

    // 0x102DB110: the player nearest to `pos` (of the active slots whose actor has an object,
    // 0x1019A080), by squared distance, the first of equals; its distance into `distance`
    // (3.402822e+38 and null without one)
    zd_Player* nearestPlayer(core::Vec3 pos, f32* distance);

    // +0x11E8 (of DAT_103952F4, the manager 0x102D75F0 makes): the HUD's flags, 2 from the start;
    // the player's death clears 2 and sets 4, which the controller's next update turns into the
    // d-pad inventory's reset (0x100EBD30); the inventory's changes set 2 | 4 ([I] no inventory)
    u32 hudFlags() const { return hudFlags_; }
    void hudFlagsSet(u32 f) { hudFlags_ = f; }

    // --- the controller's input map, which the manager stands in for ([I] docs/deviations.md T10)
    // +0x2C54: the device type that picks the pad table of the HUD's icons (0x1012F200): the game's
    // start (0x1019CF30 -> 0x1019CDE0) makes player 0 type 1 in the campaign
    i32 inputType() const { return inputType_; }

    // +0x1000 m_LocalizationMenuBank: the owner of the menus' and prompts' texts (the RELOAD
    // prompt's, 0x100E6330)
    u32 scoreToBite() const { return scoreToBite_; }  // +0x1020
    u32 localizationMenuBank() const { return localizationMenuBank_; }

    // 0x102DC330 (rabbids/player/player_manager_item_discovery.cpp): the Prepper's line for an item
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
    void doorAdd(Door* d) { doors_.push_back(d); }
    void doorRemove(Door* d) { std::erase(doors_, d); }
    const std::vector<Door*>& doors() const { return doors_; }

    // --- The minimap's lists (player_manager_minimap.cpp; docs/gameplay/minimap.md 2) ---
    // An objective's, a danger's and an area text's entry: the object's reference and its instance
    // (the objectives' 0xC bytes have a third word, 0)
    template <class T>
    struct zd_MinimapEntry {
        zd_OBJRef* object = nullptr;
        T* instance = nullptr;
        f32 time = 0;  // (the objectives' third word, +8: the minimap's new icon's time, 0x101E9F10)
    };

    // A floor of the minimap (+0x116C, 0x14 bytes): a rabbids::NavGeometryGhost's
    struct zd_MinimapFloor {
        zd_OBJRef* ghost = nullptr;         // +0x00: the ghost's object
        i32 layer = 0;                      // +0x04: its m_pathFindLayer
        i32 floor = 0;                      // +0x08: its m_FloorID
        zd_OBJRef* hub = nullptr;           // +0x0C: its m_CCTV_Hub's object
        NavGeometryGhost* instance = nullptr;  // +0x10
    };

    // 0x101E0630 / 0x101E11E0: an objective on the minimap's list (+0x1124, data +0x1128) unless
    // its object's there, and out of it (MiniMap_Objective's start and ApplyOn_CB / ApplyOff_CB)
    void minimapObjectiveAdd(zd_OBJ* object, MiniMap_Objective* objective);
    void minimapObjectiveRemove(zd_OBJ* object);
    const std::vector<zd_MinimapEntry<MiniMap_Objective>>& minimapObjectives() const { return objectives_; }

    // The minimap's new objective icon's time counted (its entry's +8, 0x101E9F10)
    void minimapObjectiveTimeAdd(u32 index, f32 dt) {
        if (index < objectives_.size()) objectives_[index].time += dt;
    }

    // 0x101F09F0 / 0x101F0AD0: a danger (+0x1134, data +0x1138)
    void minimapDangerAdd(zd_OBJ* object, MiniMap_Danger* danger);
    void minimapDangerRemove(zd_OBJ* object);
    const std::vector<zd_MinimapEntry<MiniMap_Danger>>& minimapDangers() const { return dangers_; }

    // 0x101F1BD0 / 0x101F1CD0: an area text (+0x1144, data +0x1148)
    void minimapAreaTextAdd(zd_OBJ* object, MiniMap_AreaText* text);
    void minimapAreaTextRemove(zd_OBJ* object);
    const std::vector<zd_MinimapEntry<MiniMap_AreaText>>& minimapAreaTexts() const { return areaTexts_; }

    // 0x101F0F60 / 0x101F1150: a sonar entry (+0x1154, data +0x1158) unless one of the same object
    // is there; out of it, the first of the same object
    bool sonarActorAdd(zd_SonarActor* actor);
    void sonarActorRemove(const zd_SonarActor* actor);

    // [I] An entry that goes while listed taken out by its address (zd_SonarActor::listedIn)
    void zd_SonarActorForget(const zd_SonarActor* actor);
    const std::vector<zd_SonarActor*>& sonarActors() const { return sonarActors_; }

    // 0x102DC3B0: a ghost's floor (+0x1168, data +0x116C), unless one of its floor and hub is there
    // (0x102DACF0), before the first of a higher floor; the floors changed (+0x1194), at the AI
    // manager's frame (+0x11A0, its +0x34)
    void minimapGhostAdd(zd_OBJ* object, NavGeometryGhost* ghost);

    // 0x102DCAD0: the ghost's floor out, the ghost out of the shown ones (+0x117C) and the current
    // (+0x1188) when it's that one; the floors changed
    void minimapGhostRemove(zd_OBJ* object);
    const std::vector<zd_MinimapFloor>& minimapFloors() const { return floors_; }

    // 0x102DAE30: the floor of a point, its index in the floors (0 for none, false): the first
    // whose ghost's volume holds it, its zone's (ZDE_OverlapBvPos) when its object has a zone and
    // no BV modifier (0x35), else its box (OBJ_BVMinGet / Max, around its position, strictly);
    // only the floors of the hub `hub` with one
    bool minimapFloorOf(const core::Vec3& point, u32* index, zd_OBJ* hub = nullptr) const;

    // 0x102DA990 / 0x102DA900: the lowest and the highest floor ID (666 / −666 without one; with a
    // hub, its floors')
    i32 minimapFloorMin(zd_OBJ* hub = nullptr) const;
    i32 minimapFloorMax(zd_OBJ* hub = nullptr) const;

    // 0x102DAA20: how many floor IDs (at least 1)
    i32 minimapFloorCount(zd_OBJ* hub = nullptr) const;

    // 0x102DAB00: the IDs' range, |max − min| + 1 (1 without floors)
    i32 minimapFloorRange(zd_OBJ* hub = nullptr) const;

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
    void minimapFloorsChangedSet(bool on) { floorsChanged_ = on; }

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
    void cinematicRemove(ActivatorEvent* event);
    void cinematicRefresh(ActivatorEvent* event);  // 0x102898F0

    // The game manager's world reset (0x10289080): the background list emptied (0x10289E70) and the
    // current event dropped without a cancel (+0x518 := 0)
    void cinematicReset();

    // A destroyed event (ActivatorEvent's destructor 0x1014D890): out of the background list
    // (0x102897D0); [I] the current slot cleared too, without a refresh
    void zd_CinematicForget(const ActivatorEvent* event);

    // +0x1024: the placed cinematic survivor (m_KeyRebirthCinePlayerModel, CinePj_Survivor.obj),
    // null when the level has none
    zd_OBJ* zd_CinePlayer() const;

    // 0x102DCDC0: the cinematic survivor's backpack (body part 8) shown at a size (0..2) or
    // hidden (-1); the cinematics' refresh (0x10288AD0), the backpack's change (0x10211BA0) and
    // the preview (0x102D9470) call it
    void cineBackpackShow(i32 level);
    i32 zd_CineBackpackLevel() const { return cineBackpackLevel_; }  // tools: the last size asked
    const ActivatorEvent* cinematicCurrent() const { return cinematicCurrent_; }

    // 0x10289910 (the game manager's update): while the current event can be skipped (its +0x94), a
    // press (a pad's button, any key) starts the skip prompt's timer (+0x52C) and shows the skip
    // button (0x101A4950(1)); for `promptDuration` (m_SkipRTCPromptDuration, GM+0xDC) only the skip
    // keys count (+0x530), and one pressed 0.2 s or more after the first cancels the event (0x10289730)
    void cinematicSkipUpdate(f32 promptDuration);
    bool cinematicLocksInputs() const;     // 0x10288D60
    bool cinematicLocksPlayers() const;    // 0x10288DF0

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
    zd_OBJ* puppetTemplate(i32 kind, i32 family, i32 outfit) const;

    // The actor's spawn data (+0xFB4): the save's player state's DNA's (the players list's +0x1058,
    // 0x1026DED0); without a save, the M01a survivor's shape 18 alone (docs/deviations.md T19)
    Shape_Manager::SpawnData survivorSpawnData() const;
    CAM_PlayableActorCamera* camera() const { return camera_; }

    // +0x11A4: the sound helper on m_LoadingSoundBank (SND_Menu_Music_Loading.obj), set by the
    // init (0x102DD2B0); the camera's death flag plays its item 10 (0x10191E10)
    zd_SoundKitPlayer& loadingSounds() { return loadingSounds_; }

    Options options;

private:
    // 0x102D9470: the cinematic survivor made of the survivor's third-person template
    void cinePreview(zd_OBJ* cinePlayer, SaveManager& saves);
    void readActions();
    void readPadActions(f32 dt);

    // The double presses' updates (0x10005B80), after their reads (player_manager_pad.cpp)
    void doublePressUpdate(f32 dt);

    // The keys (readActions) leave the actions whose binding is a short trigger press to its state
    bool keyBypassed(u32 action) const;

    std::vector<std::vector<u32>> bindings_;  // per key slot, the actions it drives

    // The pads' tables: per button group, the actions it drives (m_PadMapping_Xbox360Pad +0x8B0,
    // m_PadMapping_WiiUPaddle +0xE80, m_PadMapping_WiiUDRC +0xA70, m_PadMapping_WiiUMoteWithNunchuck
    // +0xD20)
    std::vector<std::vector<u32>> padXbox360_, padWiiUPaddle_, padWiiUDRC_, padWiiUMote_;

    // The keyboard's action table (+0x210: per action, the key slot, −1 unbound) and layout
    // (+0x42C), filled once (+0x10B0)
    std::vector<i32> keyTable_;
    std::vector<i32> defaultKeyTable_;
    i32 keyLayout_ = 0;
    bool keyTableFilled_ = false;
    i32 inputType_ = 1;          // the controller's +0x2C54
    i32 lastPlatform_ = -1;      // +0x2C5C
    i32 platformForced_ = -1;    // +0x2C60
    std::array<bool, action::kCount> held_{}, wasHeld_{}, changed_{};

    // The actions whose pad button (a group of the single-button kind, 0..16) is held: the binding's vt+4
    // (0x10005160), the pad's half of 0x10001A80's two outputs (the other is the key's), which 0x100EFA70 reads
    // for action 7 (the aim assist's snap)
    std::array<bool, action::kCount> padButtonHeld_{};

    // The menus' actions (0x100..0x120): held and changed by either source (each action's condition,
    // vt+0x1C / vt+0x20), and by its keyboard source (vt+0x8 / vt+0x10) and its pad source (vt+0x4 /
    // vt+0xC) apart
    std::array<bool, 0x21> menuHeld_{}, menuChanged_{};
    std::array<bool, 0x21> menuKeyHeld_{}, menuKeyChanged_{}, menuPadHeld_{}, menuPadChanged_{};
    std::array<bool, 0x21> group2Held_{}, group2Changed_{};
    i32 actionSet_ = 0;  // the controller's +0x250
    bool mouseHeld_ = true;  // the keyboard input's +0x428 (0x10001250)

    // The touch (+0x2C68..+0x33A8, +0x29) and its zones (+0x254)
    struct zd_TouchZone {
        u32 shape = 0;                // +0x254: 0 a rectangle (1 a circle, 2 a quad: none made on PC)
        core::Vec3 centre{};          // +0x258
        f32 x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // +0x270..+0x27C

        // +0x2A0..+0x2A7: touching, pressed, held, released, tapped, moved, free, +0x40000's
        bool touching = false, pressed = false, held = false, released = false, tapped = false, moved = false;
        bool free = true, flag18 = false;
    };

    struct zd_Touch {
        core::Vec3 position{};  // +0x2C68
        core::Vec3 start{};     // +0x3374
        core::Vec3 last{};      // +0x3380
        core::Vec3 delta{};     // +0x338C
        f32 time = 0;           // +0x3398
        f32 tapTime = 0;        // +0x33A0
        bool cursor = false;    // +0x33A4: the pointer shown since a hover or a move
        u32 flags = 0;          // +0x33A8
        bool down = false;      // +0x29
        std::array<zd_TouchZone, kZones> zones{};
    } touch_;

    // 0x10197FE0's touch part: the raw events turned into the frame's (none in the GamePad
    // applications' set 3), the pointer (vt+0x90: 0x101991C0 -> 0x10198190), the zones (0x10199200)
    void touchUpdate(f32 dt);
    void pointerUpdate(f32 dt);      // 0x10198190
    void zonesUpdate();              // 0x10199200
    bool pointerInputUsed() const;   // 0x10197080: a menu key, the stick or the pad's pointer used
    std::array<bool, 28> padGroupHeld_{};

    // Groups 20 and 21, the trigger presses: one binding per action of the group (0x102D90A0 makes
    // each action's binding by vt+0x94 of the first group listing it), the short press
    // (0x10004BA0, vtable 0x10319590: the trigger let go after at most 0.5 s) and the long press
    // (0x10004B40, vtable 0x103195C0: held past 0.5 s), each with its timer (+0x14) and result
    // (+0x18) as its update (vt+0x2C: 0x10005CC0, 0x10005C30, at the controller's update's end)
    // leaves them. Both are listeners (vt+0x28, 0x10254C80: true), like the double presses
    struct zd_TriggerPress {
        u32 group = 0;       // 20 short, 21 long
        u32 action = 0;
        f32 timer = 0;       // +0x14: the time the button is held
        bool result = false; // +0x18
    };

    std::vector<zd_TriggerPress> triggerPress_;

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
    struct zd_DoublePress {
        u32 mask = 0;              // +0x08: 0x2000 right, 0x8000 left
        f32 window = 0.5f;         // +0x10 (0x10005210: 0x3F000000)
        f32 timer = 0;             // +0x14: since the first press
        bool waiting = false;      // +0x18: a first press, the second awaited
        bool active = false;       // +0x19: pressed twice, until released
        bool justPressed = false;  // +0x1A: the mask just pressed at the last update
    };

    std::array<zd_DoublePress, 2> dpadDouble_{{{0x2000}, {0x8000}}};
    u32 actorModel_ = 0, cameraModel_ = 0;    // m_KeyPlayableModelObject, m_KeyCameraModelObject
    u32 rebirthCinePlayerModel_ = 0;         // m_KeyRebirthCinePlayerModel (+0x1024)
    i32 cineBackpackLevel_ = -1;              // tools: cineBackpackShow's last size
    zd_OBJ* preparedCinePlayer_ = nullptr;    // host guard for the extra createPlayer() start call
    u32 scoreToBite_ = 0;                    // m_Uplay_ScoreToBite (+0x1020)
    u32 loadingSoundBank_ = 0;                // m_LoadingSoundBank (+0x1018)
    u32 localizationMenuBank_ = 0;            // m_LocalizationMenuBank (+0x1000)
    struct ItemDiscoveryDialog {
        i32 itemType = 0;  // m_ItemType
        i32 txdRank = 0;   // m_TxdRank: PlayerItemDiscovery.txd's entry
    };

    std::vector<ItemDiscoveryDialog> itemDiscoveryDialogs_;  // m_ItemDiscoveryDialogs (+0x1008)
    zd_SoundKitPlayer loadingSounds_;         // +0x11A4
    PlayableActor* actor_ = nullptr;
    CAM_PlayableActorCamera* camera_ = nullptr;
    zd_Player player_;  // slot 0
    bool active_ = false;  // slot 0's +0x10C4
    u32 count_ = 0;        // +0x10E4
    bool forceUseNetworkPlayer_ = false;  // +0x44
    core::Mat4 startOverride_ = core::Mat4::identity();
    bool hasStartOverride_ = false;
    bool startOverrideUsed_ = false;  // tools: one override per session, across player replacements
    u32 hudFlags_ = 2;  // +0x11E8 (0x102D75F0: 0, then | 2)
    bool spawned_ = false;
    bool hasInventoryState_ = false;   // (tools: zd_InventoryStateSet)
    zd_InventoryLayout inventoryState_;
    std::vector<Door*> doors_;  // +0x1118

    // The minimap's lists (player_manager_minimap.cpp)
    f32 minimapTime_ = 0;                                      // +0x1110
    std::vector<zd_MinimapEntry<MiniMap_Objective>> objectives_;  // +0x1124
    std::vector<zd_MinimapEntry<MiniMap_Danger>> dangers_;        // +0x1134
    std::vector<zd_MinimapEntry<MiniMap_AreaText>> areaTexts_;    // +0x1144
    std::vector<zd_SonarActor*> sonarActors_;                     // +0x1154
    std::vector<zd_MinimapFloor> floors_;                         // +0x1168
    std::vector<zd_OBJRef*> shownGhosts_;                         // +0x1178
    zd_OBJRef* currentGhost_ = nullptr;                           // +0x1188
    u32 minimapFloorIndex_ = 0;                                   // +0x118C
    i32 minimapFloor_ = 0;                                        // +0x1190
    bool floorsChanged_ = false;                                  // +0x1194
    f32 revealTime_ = 0;                                          // +0x1198
    bool revealWaiting_ = false;                                  // +0x119C
    bool revealBlinking_ = false;                                 // +0x119D
    u32 floorsFrame_ = 0;                                         // +0x11A0
    u32 revealBlinkCurve_ = 0;                                    // m_crvMiniMapRevealBlink (+0xFF8)
    ActivatorEvent* cinematicCurrent_ = nullptr;  // +0x518
    f32 cinematicSkipStart_ = -1.0f;              // +0x52C: the first press's time, -1 none
    bool cinematicSkipArmed_ = false;             // +0x530: only the skip keys count
    std::vector<ActivatorEvent*> cinematicList_;  // +0x520, kind 0
    struct NameEntry {
        reflx::View spawn;
        bool reusable = false, used = false;
        bool woman = false;
        std::string job;  // +8 m_cJob
    };

    // +0x48..+0x54: m_YoungAgeMin, m_YoungAgeMax, m_OldAgeMin, m_OldAgeMax
    i32 youngAgeMin_ = 0, youngAgeMax_ = 0, oldAgeMin_ = 0, oldAgeMax_ = 0;
    std::vector<NameEntry> nameDatabase_;  // +0x8C m_NameDatabase, 29 shipped entries
    std::vector<std::string> femaleNames_, maleNames_, lastNames_;  // +0x58, +0x68, +0x78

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
bool zd_KeySlotJustPressed(i32 slot, bool force);

}  // namespace rabbids
