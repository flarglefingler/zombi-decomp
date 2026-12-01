#pragma once

#include <array>
#include <cmath>
#include <vector>

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// The records of the player manager that are plain data: the action ids of the key table, the option defaults
// (0x1018E490) and `Player`, one of the manager's four player slots (weapon experience, items seen, cameras, the
// profile's DNA). Split off PlayerManager.h in wave 4 (4.3b); the manager itself is in PlayerManager.h.
// docs/player.md.
namespace Rabbids {

class CAM_BaseCamera;
class CAM_PlayableActorCamera;
class PlayableActor;
struct View;

// Action ids (the key table's values; docs/player.md, PC controls). The default keys are in the comments.
namespace action {
constexpr u32 Run = 2,       // hold Left Shift
    Scope = 5,               // Space
    Fire = 6,                // left mouse (one of the attack actions 6, 9, 22, 4)
    Aim = 7,                 // right mouse
    Push = 9,                // an attack action: the push
    InteractSecondary = 8,   // Q: a commode's PUSH
    InteractPrimary = 10,    // E: use, crouch-in, vault, ladder
    Reload = 20,             // R
    NextWeapon = 23,         // mouse wheel up
    Scanner = 24,            // C
    Inventory = 25,          // Tab
    Forward = 26,            // W
    Back = 27,               // S
    Left = 28,               // A
    Right = 29,              // D
    PreviousWeapon = 30,     // mouse wheel down
    Torch = 31,              // F
    UTurn = 32;              // V
constexpr u32 kCount = 64;  // gameplay actions are below this; 0x100+ are the menus'
}  // namespace action

// The option defaults (0x1018E490).
struct Options {
    int mouseSensitivity = 50;  // 5..100 in steps of 5
    int padSensitivity = 50;
    int fov = 60;  // degrees, vertical; the menu offers 40..60
    bool invertY = false;
    bool leftHanded = false;
    i32 controllerIcons = 0;
    bool invertMouse = false;

    // The mouse multiplier's constants (0x1018E8F0): each step of 5 in the sensitivity (offset by 50) multiplies by
    // 1.235, from a base of 1.5
    static constexpr f32 kMouseStepGrowth = 1.235f;
    static constexpr f32 kMouseBase = 1.5f;
    static constexpr int kMouseSensitivityOffset = 50;
    static constexpr int kMouseSensitivityStep = 5;

    // The pad coefficient's constants (0x100EFA70): the neutral sensitivity and the slope per point
    static constexpr f32 kPadNeutralSensitivity = 50.0f;
    static constexpr f32 kPadSensitivitySlope = 0.012f;

    // 0x1018E8F0: 1.5 · 1.235^((S + 50) / 5), integer division
    f32 mouseMul() const {
        return f32(std::pow(double(kMouseStepGrowth),
                            double((mouseSensitivity + kMouseSensitivityOffset) / kMouseSensitivityStep))) *
               kMouseBase;
    }

    // (pad sensitivity - 50) · 0.012 + 1 (0x100EFA70)
    f32 padSensitivityCoef() const {
        return (f32(padSensitivity) - kPadNeutralSensitivity) * kPadSensitivitySlope + 1.0f;
    }
};

class PlayerManager;

// A player: one of the PlayerManager's four slots (+0x10C8 + 8i, "active" +0x10C4 + 8i; its class
// isn't reflected, its methods are around 0x10199xxx–0x1019Axxx: the name is ours). What the interactions read
// of it [V]: +0x18 a state (1: the selection skips it), +0x34 its controller (the input), +0x38 its
// camera, +0x44 its actor, whose +0x328 points back; the HUD its +0x30, its controller's device
// type (0x101990B0 copies it from the controller's +0x2C54 with the pad's index into +0x2C); the
// weapons' holstered state its +0x48, the local players made before it (0x102D92C0 passes the
// manager's +0x10E8 to the constructor 0x10199AC0: 0 for the single player); its weapon handling
// experience +0x00..+0x14 (docs/gameplay/firearms.md 7.1).
struct Player {
    // The weapon handling categories 0..5 (0x1019AB40), the items-seen table's slots (0x1019A2E0) and the camera
    // slots (0x1019A7C0)
    static constexpr size_t kWeaponCategoryCount = 6;
    static constexpr size_t kSeenItemCount = 0x70;
    static constexpr size_t kCameraSlotCount = 2;

    // +0x00 + category × 4: the kills with each weapon handling category (0x1019AB40, from a hit's
    // kill credit, 0x1025FDE0, docs/gameplay/score.md); the save's player state's xp
    // (rabbids_save::PlayerXP's weaponsXP: written by 0x1019AA90, read by 0x1019AA30)
    std::array<i32, kWeaponCategoryCount> weaponXp{};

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
    void weaponXpAdd(u32 category, i32 kills);

    // +0x18: a state (1: the selection skips it)
    i32 state = 0;

    // +0x1C: its slot in the players list (0x102D92C0's index), which its views name (0x102DFF90)
    i32 index = 0;

    // +0x50: the items seen, 0x70 slots of 8 bytes {+0x50 the item, +0x54 seen, +0x55 a weapon's
    // perks' bits} by the item's slot (0x1019A2E0: the types' ranges packed); the save's
    // weaponProgression restores them (0x1019A460) and the snapshot writes them (0x1019A5C0)
    // (Rabbids/Player/PlayerManager/PlayerManagerLists.cpp)
    struct SeenItem {
        i32 item = -1;
        bool seen = false;
        u8 perks = 0;
    };

    std::array<SeenItem, kSeenItemCount> seenItems{};

    // 0x10199E40: a weapon's (1..0x16) perk (0..5) on (its entry's +0x55 bit; the save's 0x101BB530
    // first). [I] Its template's weapon instance (0x10169600) isn't made, so its 0x10054460 isn't run
    // (T71 (3): the statistics read the bits instead)
    void perkSet(i32 weapon, u32 perk);

    // 0x1019A240: a weapon's (1..0x16) perk (0..5) on
    bool perkIs(i32 weapon, u32 perk) const;

    // A rabbids_save::WeaponState: weaponType, known, perks {perkType, active}
    struct WeaponState {
        i32 type = -1;
        bool known = false;
        std::vector<std::pair<i32, bool>> perks;
    };

    // 0x1019A460 (the save's player state, 0x101BE380, its weaponProgression): every slot cleared
    // ({−1, 0}); each known weapon state's slot seen with its type (a gun's ammunition seen too,
    // 0x10199D90 without the notice); a weapon's (1..0x16) active perks set (0x10199E40)
    void weaponProgressionRestore(const std::vector<WeaponState>& states);

    // 0x1019A5C0 (the snapshot, 0x101BFD50): the 0x70 slots as weapon states {item, seen}, a weapon's
    // (1..0x16) with its six perks {0..5, its bit}
    std::vector<WeaponState> weaponProgressionCapture() const;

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

    // +0x2C: the pad's index
    i32 pad = 0;

    // +0x30: the device type, 4 the GamePad (the HUD's isDRC)
    i32 type = 0;

    // +0x34: [I] the manager's input stands in for the controller
    PlayerManager* controller = nullptr;

    // +0x38, +0x3C: the camera slots (0x1019A7C0): 0 the player's camera (the spawn's, 0x102DC1D0),
    // 1 an application's (the sniper's, 0x101D6CF0), which the views manager lays out (0x102DFD80)
    std::array<CAM_BaseCamera*, kCameraSlotCount> cameras{};

    // 0x1019A7C0: the slot's camera; the one it held has its object's apply and render off (vt+0x6C,
    // vt+0x74), the new one on; then the views manager's layout (0x102DF440)
    void cameraSet(u32 slot, CAM_BaseCamera* camera);

    // Slot 0's, the player's camera (a CAM_PlayableActorCamera from the spawn), null without one
    CAM_PlayableActorCamera* camera() const;

    // +0x40: its main view among the views manager's (the one of the highest +0x10, 0x102DFF90)
    View* view = nullptr;

    // +0x44: its actor (the actor's +0x328 points back)
    PlayableActor* actor = nullptr;

    // +0x48: see the comment above the struct (the weapons' holstered state; the local players made before it)
    i32 localIndex = 0;

    // [I, co-op] A player of another machine in the session (slots 1 to 3 of the manager): it has no controller
    // and no camera of its own, and its actor is the body the session feeds. False for the local player (slot 0)
    // and for every player when there is no session (docs/after-finishing/coop.md 4)
    bool remote = false;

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
    double playTime = 0.0;  // +0x448: counted while the actor is alive (0x100DB340)
    u32 kills = 0;          // +0x450
    u32 deaths = 0;         // +0x454
    u32 score = 0;          // +0x458

    // 0x1019A820: the level set, the quest items' Prepper pad (0x208) given that count (0x10211820)
    // and the applications told (0x1019A390: [I] the quest items' 0x10210D90, the scanner's
    // 0x101DCFF0 and the minimap's 0x101EDA10 aren't mirrored)
    void drcLevelSet(i32 level);
};

}  // namespace Rabbids
