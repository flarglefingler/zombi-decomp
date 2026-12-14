#pragma once

#include <array>
#include <vector>

#include "Gear/Math/Math.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Library/StateMachine.h"
#include "Rabbids/Weapons/WeaponUpgrades.h"
#include "Rabbids/Player/PadRumble.h"
#include "Rabbids/Audio/SoundPlayers.h"

// Weapon_Entity (header): the gamecode's weapon, rabbids::Weapon_Entity, and the two small records the tools take
// from it (Press: a shot's computed hits; Stimulus: a noise a shot made). The class holds the weapon's reflected
// fields, its state machine (holstered, arming, ready, shot, reload), the clip and ammunition, the perks' pass and the
// HUD crosshair. The hand-to-hand weapons (Weapon_Entity_HandToHand.h) and the disposable ones
// (Weapon_Entity_Disposable.h) derive from it; the behaviours, the HUD and the tools read it through the accessors.
// The members are laid out as in the DLL: each carries its +0x offset, and reflected fields keep the game's m_Name.
// Its parts are in the .cpp files of this folder: Weapon_Entity.cpp (the class), WeaponEntityHolder.cpp (the crosshair,
// the puppets), WeaponEntityShots.cpp (a press's hits), WeaponEntityReload.cpp and WeaponEntityReload.cpp.
// Specs: docs/gameplay/melee.md, docs/gameplay/firearms.md, docs/gameplay/workbench.md, docs/formats/fire.md 7.5.

// rabbids::Weapon_Entity (hash 0x43C9E1AA, size 0x6C0, registration 0x1005AD70, constructor
// 0x1004F100, vtable 0x1031F898; base rabbids::Entity): a weapon, an entity whose
// puppet (m_aiPuppetObject, a rabbids::Weapon_Puppet) is its body in the holder's hand. A copy
// (the player's weapons are copies of _kit_PC_weapons' templates) runs a machine (+0x480, built by
// vt+0xC = 0x100514A0, started by the init) with its states (ids as 0x100514A0 adds them):
//
//   4 the root; 6 holstered (its default child); 7 arming (event 7: an owner, vt+0x14C) then, on
//   its first update, 9 ready (the weapon puppet's idle, action 0); 8 disarming (event 8, vt+0x150:
//   hidden) then 6; 10 a shot (event 10, Shoot vt+0x154) with its children 0xB charging (its
//   default: m_Charging_Duration), 0xC shooting (the weapon puppet's action 1, the hits and their
//   pafs each update, until the action ends) and 0xD reloading; 0xE the reload
//   (WeaponEntityReload.cpp; the double-barrelled shotgun's, WeaponEntityReload.cpp).
//
// docs/gameplay/melee.md 3, 4; docs/gameplay/firearms.md 4. Mirrored: what the hand-to-hand weapons
// (the cricket bat, the player's boots) use, and the fire-arms' shot (the hits at the press with
// their dispersion and penetration, WeaponEntityShots.cpp; the click of an empty clip, the
// shot's sound, the last round's animation), and the perks (the workbench's upgrades,
// WeaponUpgrades.cpp; docs/gameplay/workbench.md 2); not the fire-arms' projectiles' impacts,
// recoil, reload, scope. Shot, paf and reload rumble are mirrored.
namespace Rabbids {

class Hud;
class Puppet;
class Weapon_Puppet;
struct SoundInstanceList;

class Weapon_Entity : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::Weapon_Entity";

    // The handling's upgrade levels (m_HandlingUpgrade's entries, +0x35C + level × 0x10): 0..4
    static constexpr u32 kHandlingLevels = 5;

    explicit Weapon_Entity(const reflx::View& values) : Weapon_Entity(values, kClassName) {}
    Weapon_Entity(const reflx::View& values, const char* className);

    // vt+0x14 (0x10059B80): the Entity's init (0x1025CAA0); a copy's machine started (0x100143D0);
    // the handling category (+0x5A4, 0x10059710: [I] the manager that holds the categories isn't
    // mirrored, so none: −1); the primary attack (+0x570, +0x574 = 0, +0x4AC its distance curve's
    // last x or 1); the shots' count (+0x58C) 0; the weapon puppet's bone (0x1005F110: the weapon
    // type's entry of the table 0x1004D870) and, a copy, its kind 1 (+0x288); the attack's copies
    // (0x1004D570), the runtime values from the data (the capacity +0x4B0, the opening angles, the
    // penetration, the crosshair's frames, the shot's stimuli +0x694), the perks' pass (0x10054F80),
    // the clip full (+0x4B4 = +0x4B0); then with a game player (0x102DB660) each perk it can have
    // of a weapon type 1..0x16 as the player's bit says (0x1019A240 → 0x100543C0: after the clip,
    // so a capacity perk leaves the first clip at the data's capacity). [I] The reload's, the
    // upgrades' visuals and the network's parts aren't mirrored.
    void init() override;

    // --- The holder (+0x56C) ---
    Entity* owner() const { return owner_; }

    // Ours (co-op, docs/after-finishing/coop.md 12.14): the holder is another machine's player's body: what the weapon does for the
    // local player (the pad's rumble, the HUD, the inventory, the sniper's view) it leaves alone
    bool ownerRemote() const;

    // 0x10059200 (SetupPuppets', 0x100E47B0, and the arming's, 0x10052CC0): its puppets follow its
    // holder's (+0x56C, the holder's puppet's vt+0x94(0)): the puppet of the holder's main puppet's
    // kind its own (the m_PuppetsContext puppet of that kind, copied the first time and kept in its
    // place, 0x10057440; its rabbids::Weapon_Puppet, 0x1004EB30, the entity's, 0x1025C780, of that
    // kind, with no other), the old one off (vt+0x84(0, 0)); the holder's other puppet's kind the
    // other one's (vt+0x9C), or none (the old other off); after a change, the puppet's actor this
    // (0x10274B00), on (vt+0x84(1, 1)), the holder's puppet's views (vt+0x150(vt+0x154(), −1)) and,
    // replacing one, what it takes over (vt+0xA0). [I] The type's attach entry (0x1005F110, the
    // puppets' +0x360) stays the init's
    void puppetsSetup();

    // vt+0x14C (0x10051170): armed by `owner` (+0x56C), event 7 at once
    virtual void armedBy(Entity* owner);

    // vt+0x150 (0x10051480): event 8 at once, no owner
    virtual void disarmed();

    // vt+0x12C (0x10059480): held by a puppet (Puppet::SetWeapon): follow mode 2; let go: vt+0xD4
    // (the follow mode back to its default, 0)
    virtual void attachTo(Puppet* holder);

    // vt+0xA0 (0x100574D0): the weapon puppet's vt+0x150 with the holder's vt+0x154(−1): [I] the
    // viewports' visibility masks aren't mirrored, nothing
    // 0x10053460: the attach type (m_Weapon_AttachType, +0x27C) unless the weapon puppet has its own
    i32 attachIndex() const;

    // vt+0xBC -> vt+0x94(kind): the weapon puppet of a kind (0x1005E880)
    Weapon_Puppet* weaponPuppet(int kind) const;

    // 0x100541F0: whether the weapon puppet's first visual (+0x354) has the depth range (draw mask
    // bit 0x100); none without a puppet or a visual
    bool hasDepthRange() const;

    // --- Shots ---
    // vt+0x110 (0x10053480): the attack of an index (0: m_Attack_Primary)
    virtual const AttackType& attack(i32 index) const;

    // vt+0x118 (0x1008F4E0): the holder's action for a shot of an attack (−1: the default)
    virtual i32 shootAction(i32 index) { return (void)index, -1; }

    // vt+0x11C (0x10059110): the speed of the holder's action at its ratio with this strain (−1:
    // unchanged)
    virtual f32 actionSpeed(i32 action, f32 ratio, f32 strain) {
        return (void)action, (void)ratio, (void)strain, -1.0f;
    }

    // vt+0x120: the hand-to-hand weapon (0x100DF6B0: itself), null for the others (0x1005E910)
    virtual Weapon_Entity* handToHand() { return nullptr; }

    // +0x286, m_DRC_HaveAimApplication (0x1005AD70); both the Crossbow and Remington 770 set it.
    bool drcHaveAimApplication() const { return m_DRC_HaveAimApplication; }

    // 0x100552C0: scope entry saves both opening angles and sets them to zero; scope exit
    // restores them. The scoped shot therefore has no idle or moving dispersion cone.
    void scopeSet(bool on);

    // vt+0x144 (0x100576E0, WeaponEntityShots.cpp): the hits of a shot computed at the
    // press (m_ComputePafOnShoot): the aim ray from the aim matrix's origin along its view, the
    // view turned at random inside the dispersion cone toward its point, then the bullet's ray
    // (several hits nearest first, penetrating by the game materials' coefficients), into `hits`
    virtual void pressHits(i32 index, WeaponHits& hits);

    // vt+0x148 (0x10059040: none / 0x100676D0): the shot's hits this update
    virtual bool shotHits(WeaponHits& hits) { return (void)hits, false; }

    // vt+0x10C (0x10051F40 / the hand-to-hand's 0x10065AF0): a paf record's paf; true when it
    // counts. A fire-arm's: the bullet (m_Projectile_Obj) launched toward the record from the
    // muzzle, or from the aim's origin when the record is within 1 m of the shot's position; its
    // impact sends the paf (Rabbids/Weapons/Projectiles/Projectile_Base.h); always true
    virtual bool pafSend(const WeaponPafRecord& record);

    // Ours (co-op, docs/after-finishing/coop.md 12.23): the projectile of a throw another machine's player made with this weapon (its
    // body's here), as pafSend makes it: the template's copy at `start` given the thrower's weapon's sight and banking, applied,
    // rendered, launched with the record and then given the thrower's launch velocity. The copy, or null
    OBJ* coopProjectileLaunch(const Gear::Vec3& start, const Gear::Vec3& sight, const Gear::Vec3& banking,
                              const Gear::Vec3& velocity, const WeaponPafRecord& record);

    // vt+0x134 (0x100510A0 / the hand-to-hand's 0x10065A80, false): a running shot may be followed
    // by the next (the controller's chain): with an owner whose puppet's signal list 6003 is live,
    // or the shot's timer (+0x6A4) past the attack's m_ShootAnimTimer_BeforeSkip (≥ 0)
    virtual bool chainReady() const;

    // 0x10072470: the automatic re-fire armed (+0x4B8, weapon types 2, 0x11, 0x12, and +0x4B9, a
    // shot made since the arming)
    bool autoRefireReady() const { return autoRefire_ && autoRefireArmed_; }

    // 0x10071D10's part (the holder's first-person puppet): +0x4B9 = +0x4B8 and not `signal`
    void autoRefireSignal(bool signal) { autoRefireArmed_ = autoRefire_ && !signal; }

    // +0x5E0: the automatic precision curve's x (the controller's, at the press)
    void automaticPrecisionSet(f32 x) { automaticPrecisionX_ = x; }

    // vt+0x98 (0x10053020): bank item `item` of the weapon puppet's sound kit (`kitRank`) into
    // `list`, following its object, with switch variable 3 (Weapon_Reverb_Switch) set to the sound
    // manager's value at the weapon (0x102A46C0): through the puppet's play (0x10274DE0), or for a
    // continuous primary attack its direct play (0x1005EDB0), the instance kept (+0x65C); nothing
    // without a weapon puppet
    void dryClick();
    void soundPlay(i32 item, SoundInstanceList& list, i32 kitRank);

    // The first part of vt+0x98 / vt+0x94 (0x10053020, 0x100531C0): items 0, 1 and 3 (not while the
    // continuous loop runs, +0x630), when the sound manager finds the listener in a sound field's bind
    // between two areas of layer 1 (0x102A4800), the items 11 + the class of each area, both at once,
    // cross-faded by the bind's progression (instance parameter 5, 0x73): the second side's item gets
    // it (kept at +0x660), the first side's 1 − it (+0x664). False: not in a bind, play as usual.
    // `at` null: following the weapon's object (vt+0x98); else the object `at` (vt+0x94)
    bool bindSoundPlay(i32 item, SoundInstanceList& list, OBJ* at);

    // vt+0x94 (0x100531C0): the same at the object `at` (the puppet's 0x10274E90); a continuous
    // primary attack's through 0x1005EDB0 (+0x65C) instead, but for weapon types 0xB, 0xC, 0x13,
    // 0x14 with at most one round (+0x65C −1, then the puppet's play at `at`)
    void soundPlayAt(i32 item, SoundInstanceList& list, OBJ* at, i32 kitRank);

    // 0x100DD480 (the switch's and the lowering's, 0x100E6890 / 0x100E5A40, on the weapon in use or
    // in hand): its vt+0x98 with item 5, the weapon puppet's kit's swap out (Wea_HandGun_Swap_Out_Gen,
    // Wea_Mel_Bat_SwapOut), into a list of its own
    void swapOutSound();

    // vt+0x154 (0x10051190): a shot of an attack from `pos` along `dir` (+0x554, +0x560): the attack
    // (+0x570, +0x574, +0x4AC), the crosshair's (+0x5E8, m_Crosshair_Shoot's last x), event 10 at
    // once (9 -> 10 -> 0xB). [I] The aim matrix's copy (FUN_10044650 when +0x514 is the identity)
    // and the network's hide of types 0x12E / 0x12F aren't mirrored.
    virtual void shoot(i32 index, Gear::Vec3 pos, Gear::Vec3 dir);

    // vt+0x124 (0x100538F0); disposable weapons override this with 0x1006B3F0.
    virtual Gear::Vec3 projectileVelocity() const { return {}; }
    void throwableShownClear() { throwableShown_ = false; }  // +0x5A8, 0x1025E690

    // 0x100508F0: the paf records (+0x580) made from a hits list: for each hit, its environment's
    // (no entity, their distance from the weapon's object) then, its entity resolved (0x1025C190),
    // its body parts' (each at its body's position, 0x1025C0A0)
    void pafRecordsFrom(const WeaponHits& hits);

    // vt+0x158 (0x10051430): the shot ended, event 9 at once (the game flags' bit 6, with a reload
    // waiting in state 0xE: only for m_Reload_OneByOne; [I] the flags are 0)
    void shotEnd() { machine_.dispatch(9); }
    i32 clip() const { return clip_; }  // +0x4B4

    // The unlimited ammunition (m_CheatMode_AmmoUnlimited, +0x1070: off in retail; DAT_10379DEC +0x40
    // present): the tests below read the clip as the capacity less 1, at least 1, and the writes to
    // it (a shot, a reload, rounds added) do nothing (docs/debug_features.md)
    static bool ammoCheat();

    // Tools only (docs/deviations.md 7, ZOMBI --headless --give NAME,clip): the clip set, at most its
    // capacity; nothing for an endless clip
    void clipSet(i32 n) {
        // (a nested ternary: the clamp to 0..capacity, kept in the original's shape)
        if (clipCapacity_ != -1) clip_ = n < 0 ? 0 : n < clipCapacity_ ? n : clipCapacity_;
    }

    // 0x10051000: n rounds into the clip, at most its capacity (nothing for an endless clip or with
    // the unlimited ammunition), then the HUD's state (0x10053DB0): the inventory's ammunition
    // dropped onto the weapon's slot (0x101F3EA0)
    void roundsAdd(i32 n) {
        n += clip_;
        if (!ammoCheat() && clipCapacity_ != -1) clip_ = n < clipCapacity_ ? n : clipCapacity_;

        hudStateUpdate();
    }

    // 0x100533B0: the ammunition the HUD shows, the clip (+0x4B4); with the unlimited ammunition the
    // capacity less 1, at least 1
    // (one expression: an if chain here compiles to other instructions in its inlined copies)
    i32 ammunition() const { return ammoCheat() ? (clipCapacity_ - 1 > 1 ? clipCapacity_ - 1 : 1) : clip_; }

    // +0x4B0: the clip's capacity, m_Projectile_ClipCapacity (_Perk with the capacity perk) from the
    // init's and the perks' pass (0x10059B80, 0x10054F80)
    i32 clipCapacityNow() const { return clipCapacity_; }

    // 0x10053A70: an endless clip (+0x4B0 −1; or the unlimited ammunition)
    bool clipEndless() const { return ammoCheat() || clipCapacity_ == -1; }

    // vt+0x130 (0x100510F0): state 9 active (ready)
    bool ready() const { return machine_.active(9); }

    // vt+0x138 (0x10054330): state 10 active (a shot)
    bool shotRunning() const { return machine_.active(10); }

    // 0x100574F0: +0x610 is set in readyEnter and cleared in shootingEnter.
    bool shotReadyForContinue() const { return shotDone_; }

    // 0x100550F0: a continuous gun's looped shot (item 0, vt+0x94 into +0x648) started (`start`, on
    // the burst's first shot) or stopped (the burst's end, the trigger's release); +0x630 says it
    // runs. Types 0xB, 0xC, 0x13, 0x14 start it only with more than one round left
    void continuousSound(bool start);

    // +0x634: the list the burst's tail (item 3, behaviour 0x20's stop 0x1025E690) plays into
    SoundInstanceList& tailSoundList() { return tailSound_; }

    // 0x100542C0: the clip is empty (no single-player cheat: +0x4B4 is 0 and the capacity isn't −1)
    bool clipEmpty() const { return ammunition() == 0 && !ammoCheat() && clipCapacity_ != -1; }  // 0x100542C0

    // 0x10057500: the weapon's matrix (+0x4D4): the weapon puppet's bone for its type (0x1005ED50)
    // or its object's matrix, else the entity's
    void matrixUpdate();

    // 0x1005ED50 on the weapon puppet: without a skeleton its object's matrix; with one and its
    // type's bone (+0x360's), that bone's world matrix (0x10273E30); else `m` is left as it was
    void puppetMatrixGet(Gear::Mat4& m) const;
    const Gear::Mat4& matrix() const { return matrix_; }

    // 0x100E4EC0: the aim matrix (+0x514), the holder's view
    void aimMatrixSet(const Gear::Mat4& m) { aim_ = m; }
    const Gear::Mat4& aimMatrix() const { return aim_; }

    // 0x10057320: aiming (+0x608), with the HUD's crosshair (WeaponEntityHolder.cpp)
    void aimingSet(bool on);

    // +0x5C8: the holder moved at the shot (Actor 0x10255FD0)
    void movingSet(bool on) { moving_ = on; }

    // Tools (ZOMBI --headless --melee): a press's hits (0x100576E0: the aim ray's origin, direction and
    // point +0x61C, the cone's half-angle +0x5CC in degrees, the two draws of the random table, the
    // bullet's direction and its ray's hit count, the critical's bonus +0x1F0, the hits list), then
    // its shot's paf records as the shooting enter sends them (`shot`), since the last take
    struct Press {
        Weapon_Entity* weapon = nullptr;
        Gear::Vec3 origin;
        Gear::Vec3 aim;
        Gear::Vec3 aimPoint;
        Gear::Vec3 dir;
        f32 angle = 0;
        f32 tilt = 0;
        f32 roll = 0;
        i32 rayHits = 0;
        f32 criticalBonus = 0;
        WeaponHits hits;
        bool shot = false;
        std::vector<WeaponPafRecord> records;
    };

    static std::vector<Press> pressesTake();
    const std::vector<WeaponPafRecord>& pafRecords() const { return pafRecords_; }
    // Ours (co-op, coop.md 12.58): another player's shot's records as its owner's machine made them
    void pafRecordsSet(std::vector<WeaponPafRecord> records) { pafRecords_ = std::move(records); }

    // --- The perks (WeaponUpgrades.cpp; docs/gameplay/workbench.md 2) ---
    // 0x10054460: the perk's bit (+0x3E0, +0x3FC, +0x418, +0x434, +0x450, +0x468) when the weapon
    // can have it (7: every one it can have), then the pass (0x10054F80), whatever
    void perkSet(u32 perk, bool on);

    // 0x100543C0: the perk's bit (0..5) whatever the weapon can have, then the pass
    void perkBitSet(u32 perk, bool on);

    // 0x100545C0: the weapon can have the perk (m_<perk>_CanHave); any other index true
    bool perkCanHave(u32 perk) const {
        return perk < WeaponPerkForUpdagrade::kPerks ? m_MyWeaponPerk.perks[perk].canHave != 0 : true;
    }

    // 0x10054CB0: the perk counts (WeaponPerkForUpdagrade::counts)
    bool perkCounts(u32 perk) const { return m_MyWeaponPerk.counts(perk); }

    // 0x10054F80: the perks' pass, the runtime values from the data by the perks: with the fire power
    // perk (can be had, and on or forced) the attack's damage (+0x1D4) m_Damage_Normal_Perk and the
    // penetration (+0x6B8) m_Projectile_PenetratingPowerPerk, else the attack's copy (+0x1EC) and
    // m_Projectile_PenetratingPower; the firing speed perk the attack's timer (+0x1B0)
    // m_ShootAnimTimer_BeforeSkip_WithPerk, else its copy (+0x1E8); the precision perk the opening
    // angles (+0x5D0, +0x5D4) and the crosshair's frames (+0x600, +0x5FC) their _Perk / _WithPerk
    // values, else the data's; the clip capacity perk the capacity (+0x4B0)
    // m_Projectile_ClipCapacity_Perk, else m_Projectile_ClipCapacity; m_DRC_HaveAimApplication
    // (+0x286) whether it can have the scope; without the silencer to have nor the upgrade forced,
    // the shot's stimuli (+0x694) m_ListStimulus_AtShoot, else none
    void perksPass();
    const WeaponPerkForUpdagrade& perks() const { return m_MyWeaponPerk; }  // +0x3D4 m_MyWeaponPerk

    // The primary attack's m_Firing_AnimationSpeed (+0x1B8), the shot's animation speed with the
    // firing speed perk (0x1025E4C0)
    f32 firingAnimationSpeed() const { return attackPrimary_.firingAnimationSpeed; }

    // The primary attack's damage (+0x1D4), the perks' pass's
    f32 damage() const { return attackPrimary_.damageNormal; }

    // The opening angles (+0x5D0 idle, +0x5D4 moving; tools)
    f32 openingAngleIdle() const { return openingAngleIdle_; }
    f32 openingAngleMove() const { return openingAngleMove_; }

    // --- Values ---
    // 0x10053510: an item or weapon type's ammunition item (the guns' rounds, the melee weapons and
    // the throwables themselves; −1 none); 0x10053500: the weapon's (m_WeaponType's)
    static i32 ammunitionOf(i32 type);
    i32 ammunitionType() const { return ammunitionOf(m_WeaponType); }
    i32 reserveCapacity() const { return m_Projectile_ReserveCapacity; }  // +0x25C m_Projectile_ReserveCapacity
    i32 weaponType() const { return m_WeaponType; }       // +0x278 m_WeaponType (6 the bat, 9 the boots)
    u32 projectileType() const { return m_Projectile_Type; }  // +0x264 m_Projectile_Type (the paf type)
    bool computePafOnShoot() const { return m_ComputePafOnShoot; }  // +0x280

    // +0x285 m_SignalAnimation_HaveShootSignal
    bool haveShootSignal() const { return m_SignalAnimation_HaveShootSignal; }
    i32 handlingCategory() const { return handlingCategory_; }                  // +0x5A4

    // The handling's fields, which the player's aim (0x100DC1F0) and its first-person puppet's IK
    // (0x10076760, 0x10078E90, 0x10079530) and SetWeapon (0x1007B350) read
    f32 ikRotationCoef(bool aiming) const { return aiming ? ikRotationCoefAiming_ : m_IKRotationCoef_; }
    f32 ikStrafeCoef(bool aiming) const { return aiming ? ikStrafeCoefAiming_ : m_IKStrafeCoef_; }
    MathCurve* aimInCurve() const { return m_AimInCurve; }
    MathCurve* aimOutCurve() const { return m_AimOutCurve; }

    // +0x35C + level × 0x10 (the IK doesn't check the level: 0..4 from 0x1019ABE0)
    const WeaponHandlingUpgrade& handlingUpgrade(u32 level) const {
        return m_HandlingUpgrade[level < kHandlingLevels ? level : kHandlingLevels - 1];
    }

    MathCurve* recoilVerticalOffset() const { return m_Recoil_VerticalOffsetCurve; }
    MathCurve* recoilGauge() const { return m_Recoil_GaugeCurve; }
    MathCurve* recoilVerticalAnim() const { return m_Recoil_VerticalAnimCurve; }
    MathCurve* recoilVerticalAnimGaugeFactor() const { return m_Recoil_VerticalAnimGaugeFactor; }
    MathCurve* recoilVerticalRestoreSpeed() const { return m_Recoil_VerticalRestoreSpeedCurve; }

    // --- The reload (WeaponEntityReload.cpp; docs/gameplay/firearms.md 6) ---
    i32 reserve() const;         // 0x100533F0: the rounds left to load, −1 for an endless clip
    bool clipFull() const;       // 0x100541A0
    bool reloadWarning() const;  // 0x10054210: the RELOAD prompt's test
    void hudStateUpdate();       // 0x10053DB0: the owner's blocking flags 1 and 0x40, its prompt
    void transfer(bool rumble);  // 0x100560E0: the rounds from the reserve into the clip
    void reloadTransferNowSet() { reloadTransferNow_ = true; }  // +0x4BB (behaviour 0x22's update)

    // 0x100DD410 (the Actor's 0x10255F50 on its weapon in hand): with a clip that isn't endless,
    // the reload's length (when positive) and speed in the current attack (m_Reloading_Duration,
    // m_Reloading_AnimationSpeed) and the event 0xE (the reload's state)
    void reloadStart(f32 length, f32 speed);

    // 0x10055FB0, a one-by-one reload's round (the owner's end callback 0x100E5F50): with a clip
    // that isn't endless, the length (when positive) and speed in the current attack, and the
    // weapon puppet's 3 Reload (13 at an expert level; 4 ReloadEnd with `end`) at that speed when
    // it has it (the sound global 15 too), made +0x47C
    void reloadRound(f32 length, f32 speed, bool end);
    bool reloadOneByOne() const { return m_Reload_OneByOne; }                            // +0x28C
    bool reloadBlankShotBeforeForced() const { return m_Reload_BlankShotBeforeForced; }  // +0x28D
    AttackType& currentAttack();  // +0x570, which the reload's start writes
    void readyAgain() { machine_.dispatch(9); }        // vt+0x160 (0x10051160)
    void machineDispatch(i32 event) { machine_.dispatch(event); }  // 0x100144F0 on its machine (+0x480)

    // 0x100539B0: the primary attack's m_ShootAnimTimer_BeforeSkip (+0x1B0)
    f32 shootAnimTimerBeforeSkip() const { return attackPrimary_.shootAnimTimerBeforeSkip; }
    f32 aimRotationCoef() const { return aimRotationCoef_; }       // +0x2E8 m_AimRotationCoef
    f32 aimMoveCoef() const { return aimMoveCoef_; }               // +0x2EC m_AimMoveCoef

    // 0x10052FC0: the push's speed with this weapon in hand: (m_Footkick_AnimSpeedRatioCurve(ratio)
    // − 1) × strain + 1, −1 without the curve
    f32 footkickSpeed(f32 ratio, f32 strain) const;

    // --- State, for the behaviours and the tools ---
    u32 successfulShots() const { return successfulShots_; }  // +0x58C (0x10058F90)
    i32 clipCapacity() const { return clipCapacity_; }        // +0x4B0

    // What a launched projectile reads (0x10045260): the attack of the shot (+0x570), the press's
    // critical bonus (WE+0x1F0, the primary attack's +0x40), the holder's first-person puppet's
    // object (+0x4D0), the bullet's direction (+0x5BC), the impact effect's template (m_Effect_Obj)
    const AttackType& shotAttack() const { return *attack_; }
    f32 criticalBonus() const { return criticalBonus_; }
    OBJ* holderObject() const { return holderObject_; }
    Gear::Vec3 bulletDir() const { return bulletDir_; }
    OBJ* effectTemplate() const;
    u32 entitiesHit() const { return u32(shotEntities_.size()); }  // +0x598: this shot's
    const StateMachine& machine() const { return machine_; }
    i32 puppetAction() const { return puppetAction_; }  // +0x47C

    // Tools: the stimuli the shots emitted (0x10295490's calls; the interest manager isn't
    // mirrored, docs/deviations.md T37), taken
    struct Stimulus {
        Gear::Vec3 position;
        i32 type = 0;
        f32 timer = 0;
        f32 radius = 0;
        i32 priority = 0;
        f32 pathfindRadius = 0;
    };

    static std::vector<Stimulus> stimuliTake();

    // Tools (ZOMBI --headless --crit-roll): the critical's roll (0x10053AA0) taken as a success, the
    // table's draw still made
    static inline bool criticalRollForced = false;

    // --- The HUD's crosshair (WeaponEntityHolder.cpp; docs/formats/fire.md 7.5) ---
    // 0x10052220: with an owner, the HUD's current crosshair: its alpha by the holder's speed,
    // shown at m_Crosshair_RatioScreenPosition, its frame by the speed (a shot's kick); the aim's
    // end finished
    void crosshairUpdate(f32 dt);

    // For the tools: the alpha (+0x60C) and the frame (+0x5F0) last set
    f32 crosshairAlpha() const { return crosshairAlpha_; }
    f32 crosshairFrame() const { return crosshairFrame_; }

protected:
    i32 rank() const override { return 12; }  // vt+0xC4 (0x100913E0)

    // vt+0x48 (0x100502C0): the Entity's update (0x1025B790), then the HUD's crosshair
    // (crosshairCheck). [I] The types 0x51/0x52/0x55/0x12F's parts, the weapon puppet's water test
    // (0x10273F90 into +0x6A8), the upgrades' visuals and the game flow's sequence aren't mirrored.
    void update1(f32 dt) override;

    // vt+0x4C (0x10050560): the machine's tick when started
    void update2(f32 dt) override;

    // vt+0x50 (0x1025B300): the command resolved
    void update3(f32 dt) override {
        (void)dt;
        commandResolve();
    }

    // The machine's states (0x100514A0)
    void holsteredEnter();              // 6's enter (0x10053C70; its exit 0x10053D30 isn't mirrored)
    void holsteredUpdate(f32 dt);       // 6's update (0x10053B80): the crosshair's
    virtual void armingEnter();         // 7's enter (vt+0xFC = 0x10052CC0)
    void reloadEnter();                 // 0xE's (0x10056E20, 0x10056C60, 0x10057220)
    void reloadUpdate(f32 dt);
    void reloadExit();
    void reloadOneByOneUpdate(f32 dt);  // 0x10056570: a one-by-one reload's update

    // The double-barrelled shotgun's special reload (type 0xF; WeaponEntityReload.cpp):
    // 0x10056E20's and 0x10056570's parts, and the arming's and the disarming's shells
    void specialReloadEnter();
    void specialReloadUpdate(f32 dt);
    void specialReloadPlay(i32 action, i32 arms, i32 armsFromAim, i32 armsExpert, i32 armsFromAimExpert);
    bool puppetActionPlayed(i32 action) const;  // 0x1025BE80: no puppet, or its action has played
    Weapon_Puppet* cartridgePuppet() const;
    void reloadRoundInsert();           // 0x10056400: one round into the clip
    f32 reloadRoundTime() const;        // 0x10056370: when a round goes in, into its cycle
    bool reloadExpert() const;          // the owner's vt+0x210 at the weapon's handling level
    void readyEnter();                  // 9's enter (vt+0xF4 = 0x10053F50)
    virtual void readyUpdate();         // 9's update (vt+0xF0 = 0x10053F10)
    void disarmingEnter();              // 8's enter (vt+0xF8 = 0x10059120)
    void shotUpdate();                  // 10's update (0x10059050)
    void chargingUpdate(f32 dt);        // 0xB's update (0x10051100)

    // 0xC's enter (vt+0xE4: 0x10055620, the hand-to-hand's 0x100660D0)
    virtual void shootingEnter(f32 dt);
    void shootingUpdate(f32 dt);        // 0xC's update (vt+0xE8 = 0x10055320)
    void shootingExit();                // 0xC's exit (vt+0xEC = 0x10055F40)

    // 0x10058F90: a shot that counted (+0x58C), the clip
    void shotCounted();

    // vt+0x140 (0x10052C60; the hand-to-hand's 0x10065E40): whether the aim ray's target is hostile, for the game
    // player's current crosshair (its second set of frames, the red ones)
    virtual void crosshairHostileSet(bool hostile);

    // The object under the crosshair (+0x604, its reference resolved: null once it is destroyed)
    OBJ* crosshairTargetObject() const;

    // WeaponEntityHolder.cpp: 0x100502C0's part (crosshairUpdate when the game manager allows
    // the crosshairs, 0x10288BC0, else the current one hidden), and the crosshair's parts of the
    // holstered state's enter (0x10053C70), the arming's (0x10052CC0) and the disarming's (0x10059120)
    void crosshairCheck(f32 dt);
    void crosshairHolstered();
    void crosshairArmed();
    void crosshairDisarmed();

    // crosshairUpdate's steps (0x10052220, WeaponEntityHolder.cpp), called in this order around the aim's end: the
    // alpha (false: the update ends, the DLL's call through a null playable actor), and the frame
    bool crosshairAlphaUpdate(Hud& hud);
    void crosshairFrameUpdate(Hud& hud);

    // 0x10052220's aim ray, while the sniper application is not in its shown phase: from the aim matrix's origin
    // (+0x544) along its view (+0x524) × 100, four hits at most, the first with a penetrating coefficient above 0
    // (or the last); what the crosshair says about it (vt+0x140, crosshairHostileSet) and the entity under the
    // crosshair kept (+0x604)
    void crosshairTargetUpdate();

    // The reference to the object under the crosshair (+0x604) released (the update and the init)
    void crosshairTargetRelease() { crosshairTarget_ = nullptr; }

    // 0x10053AA0: the critical: within m_HeadShot_Proba's last x of the aim's origin (+0x544), a
    // draw of the gamecode's random table (×100) in (0, the curve's percentage] (or weapon type 4):
    // *bonus = 99999.9; else left as it is
    void critical(Gear::Vec3 pos, f32* bonus) const;

    // 0x10057530: the dispersion of a press: the cone's half-angle (+0x5CC: the move or idle
    // opening angle, × m_Precision_Automatic_ShootContinue at +0x5E0), `dir` turned about `up` by a
    // draw of it, then about the first `dir` by a draw of a full turn (WeaponEntityShots.cpp)
    void dispersion(Gear::Vec3 point, Gear::Vec3& dir, Gear::Vec3 up);

    // The holder's first-person puppet's object, kept (+0x4D0) by the arming and the shot (the
    // object a fire-arm's rays ignore)
    void holderObjectKeep();
    static void pressRecord(const Press& press);  // (tools)

    // The reflected fields this code reads (0x1005AD70)
    MathCurve* m_HeadShot_Proba = nullptr;  // +0x1A8 m_HeadShot_Proba
    AttackType attackPrimary_;                  // +0x1B0 m_Attack_Primary
    PadRumbleDescriptor rumbleShoot_;                           // +0x308
    PadRumbleDescriptor rumbleReload_;                          // +0x324
    PadRumbleDescriptor rumblePaf_;                             // +0x340
    i32 clipCapacity_ = 0;                      // +0x4B0: the clip's capacity (the data's until the init)
    u32 m_Projectile_Type = 0;                    // +0x264 m_Projectile_Type
    i32 m_WeaponType = 0;                        // +0x278 m_WeaponType
    i32 m_Weapon_AttachType = 0;                        // +0x27C m_Weapon_AttachType
    bool m_ComputePafOnShoot = false;            // +0x280 m_ComputePafOnShoot
    bool m_HaveReload_AfterShoot = false;         // +0x283 m_HaveReload_AfterShoot
    bool m_SignalAnimation_HaveShootSignal = false;              // +0x285 m_SignalAnimation_HaveShootSignal
    bool m_DRC_HaveAimApplication = false;        // +0x286 m_DRC_HaveAimApplication
    f32 aimRotationCoef_ = 1;  // +0x2E8
    f32 aimMoveCoef_ = 1;      // +0x2EC
    MathCurve* m_Footkick_AnimSpeedRatioCurve = nullptr;  // +0x300 m_Footkick_AnimSpeedRatioCurve

    // The handling's (0x1005AD70)
    f32 m_IKRotationCoef_ = 1;      // +0x2C8 m_IKRotationCoef_*
    f32 ikRotationCoefAiming_ = 1;  // +0x2CC
    f32 m_IKStrafeCoef_ = 1;        // +0x2D0 m_IKStrafeCoef_*
    f32 ikStrafeCoefAiming_ = 1;    // +0x2D4
    MathCurve* m_AimInCurve = nullptr;                     // +0x2D8 m_AimInCurve
    MathCurve* m_AimOutCurve = nullptr;                    // +0x2E0 m_AimOutCurve
    std::array<WeaponHandlingUpgrade, kHandlingLevels> m_HandlingUpgrade;  // +0x35C m_HandlingUpgrade
    MathCurve* m_Recoil_VerticalOffsetCurve = nullptr;           // +0x3AC m_Recoil_VerticalOffsetCurve
    MathCurve* m_Recoil_GaugeCurve = nullptr;                    // +0x3B4 m_Recoil_GaugeCurve
    MathCurve* m_Recoil_VerticalAnimCurve = nullptr;             // +0x3BC m_Recoil_VerticalAnimCurve
    MathCurve* m_Recoil_VerticalAnimGaugeFactor = nullptr;  // +0x3C4 m_Recoil_VerticalAnimGaugeFactor
    MathCurve* m_Recoil_VerticalRestoreSpeedCurve = nullptr;     // +0x3CC m_Recoil_VerticalRestoreSpeedCurve

    // The fire-arms' (0x1005AD70)
    u32 m_Projectile_Obj = 0;                     // +0x244 m_Projectile_Obj (an object's key)
    u32 m_Effect_Obj = 0;                         // +0x24C m_Effect_Obj
    u8 m_ProjectileCount_ByShot = 0;              // +0x268 m_ProjectileCount_ByShot
    f32 m_Projectile_PenetratingPower = 0;              // +0x270 m_Projectile_PenetratingPower
    bool m_HaveAutoReload_Allowed = false;        // +0x281 m_HaveAutoReload_Allowed
    i32 m_Projectile_ReserveCapacity = -1;  // +0x25C m_Projectile_ReserveCapacity (−1: an infinite reserve)
    f32 m_Reload_PercentRemainingForWarning = 0.3f;  // +0x288 m_Reload_PercentRemainingForWarning
    bool m_Reload_OneByOne = false;  // +0x28C m_Reload_OneByOne
    bool m_Reload_BlankShotBeforeForced = false;  // +0x28D m_Reload_BlankShotBeforeForced

    // The reload's state (WeaponEntityReload.cpp)
    bool reloadTransferred_ = false;  // +0x4BA: the rounds moved
    bool reloadTransferNow_ = false;  // +0x4BB: the arms' list 1010 asked for them
    i32 reloadCount_ = 0;  // +0x4C4: the one-by-one reload's rounds
    bool reloadRoundIn_ = false;  // +0x4CC: this cycle's round went in
    f32 reloadTimer_ = 0;  // +0x618

    // The special reload's (type 0xF)
    i32 reloadBothBarrels_ = 0;  // +0x6AC: 1 both barrels, 0 one
    bool reloadBarrelRoundIn_ = false;  // +0x6B0: this barrel's round went in
    bool reloadFromAim_ = false;  // +0x6B1: begun from the aim (the arms' 76)
    f32 reloadEjectTimer_ = 0;  // +0x6B4: the begin's time, −1 once ejected

    // The precision's and the dispersion's (0x1005AD70)
    f32 m_Prescision_OpeningAngle_Idle = 0;  // +0x290 m_Prescision_OpeningAngle_Idle (degrees)
    f32 m_Prescision_OpeningAngle_Move = 0;  // +0x298 m_Prescision_OpeningAngle_Move
    MathCurve* m_Precision_Automatic_ShootContinue = nullptr;  // +0x2A0 m_Precision_Automatic_ShootContinue
    f32 m_Dispersion_HitPoint_Offset = 0;  // +0x2A8 m_Dispersion_HitPoint_Offset
    f32 m_Dispersion_Factor = 0;  // +0x2AC m_Dispersion_Factor
    std::vector<Gear::Vec3> m_Dispersion_Offset;  // +0x2B4 m_Dispersion_Offset (the pellets')

    // The crosshair's (the bat: crosshair 0 at (0.5, 0.5), frames 1..100, blend down 0.4, up
    // crv_Crosshair_BlendUpBySpeedPercentPlayer)
    f32 m_Crosshair_RatioScreenPosition_X = 0;  // +0x1F8 m_Crosshair_RatioScreenPosition_X
    f32 crosshairY_ = 0;                        // +0x1FC m_Crosshair_RatioScreenPosition_Y
    i32 m_Crosshair_Id = 0;  // +0x200 m_Crosshair_Id: the HUD's crosshair while aiming
    i32 crosshairFrameScaleMin_ = 0;  // +0x224 m_Crosshair_FrameScaleMin
    i32 crosshairFrameScaleMax_ = 0;  // +0x228 m_Crosshair_FrameScaleMax
    f32 m_Crosshair_Dispersion_SpeedBlendDown = 0;  // +0x238 m_Crosshair_Dispersion_SpeedBlendDown
    MathCurve* m_Crosshair_Dispersion_SpeedBlendUp = nullptr;  // +0x23C m_Crosshair_Dispersion_SpeedBlendUp
    std::vector<Stimulus> m_ListStimulus_AtShoot;  // +0x46C m_ListStimulus_AtShoot (position unused)

    // The perks' (0x1005AD70; WeaponUpgrades.cpp)
    i32 m_Projectile_ClipCapacity = 0;  // +0x254 m_Projectile_ClipCapacity
    i32 m_Projectile_ClipCapacity_Perk = 0;  // +0x258 m_Projectile_ClipCapacity_Perk
    f32 m_Projectile_PenetratingPowerPerk = 0;  // +0x274 m_Projectile_PenetratingPowerPerk
    f32 m_Prescision_OpeningAngle_Idle_Perk = 0;  // +0x294 m_Prescision_OpeningAngle_Idle_Perk
    f32 m_Prescision_OpeningAngle_Move_Perk = 0;  // +0x29C m_Prescision_OpeningAngle_Move_Perk
    f32 m_Dispersion_Factor_WithPerk = 0;  // +0x2B0 m_Dispersion_Factor_WithPerk
    i32 m_Crosshair_FrameScaleMin_WithPerk = 0;  // +0x22C m_Crosshair_FrameScaleMin_WithPerk
    i32 m_Crosshair_FrameScaleMax_WithPerk = 0;  // +0x230 m_Crosshair_FrameScaleMax_WithPerk
    WeaponPerkForUpdagrade m_MyWeaponPerk;  // +0x3D4 m_MyWeaponPerk
    std::vector<Stimulus> stimuliAtShootNow_;  // +0x694: the shot's stimuli (the init's copy, the silencer's none)

    // State
    StateMachine machine_;  // +0x480
    i32 puppetAction_ = -1;  // +0x47C: the weapon puppet's action of the state
    f32 distanceMax_ = 1;  // +0x4AC: the attack's distance curve's last x, 1 without one
    i32 clip_ = 0;  // +0x4B4
    bool shotStarted_ = false;  // +0x4CD: state 10 was entered (0x10059100)
    Gear::Mat4 matrix_ = Gear::Mat4::identity();  // +0x4D4: rows X +0x4D4, Y +0x4E4, Z +0x4F4, T +0x504
    Gear::Mat4 aim_ = Gear::Mat4::identity();  // +0x514: rows X, Y +0x524, Z, T +0x544
    Gear::Vec3 shotPos_;  // +0x554
    Gear::Vec3 shotDir_;  // +0x560
    Entity* owner_ = nullptr;  // +0x56C

    // +0x2F0 m_PuppetsContext (rabbids::PuppetsContextData): the puppets' objects, first person and
    // third person (the templates, then their copies)
    OBJ* puppetsContext_[2] = {};
    u32 puppetsContextKeys_[2] = {};
    OBJ* puppetOfContext(int kind);  // 0x10053960 (with the copy, 0x10057440)
    const AttackType* attack_ = nullptr;  // +0x570
    i32 attackIndex_ = 0;  // +0x574
    std::vector<WeaponPafRecord> pafRecords_;  // +0x580 (count +0x584)
    u32 successfulShots_ = 0;  // +0x58C
    std::vector<Entity*> shotEntities_;  // +0x594 (count +0x598): the entities this shot's pafs reached
    OBJRef* placedTrap_ = nullptr;  // +0x5A0, 0x10051DD0 / 0x10055F40
    void trapPlace();  // 0x10055620, types 0x12E / 0x12F
    i32 handlingCategory_ = -1;  // +0x5A4
    bool moving_ = false;  // +0x5C8

    // The crosshair (the constructor 0x1004F100 clears +0x5F0...+0x600; the init sets the frames'
    // range and clears +0x608, +0x60C)
    f32 crosshairFrame_ = 0;  // +0x5F0
    f32 crosshairRatio_ = 0;  // +0x5F4: the owner's speed ratio last update
    bool crosshairKickStarted_ = false;  // +0x5F8
    bool crosshairKick_ = false;  // +0x5F9: a shot's (0x10055620)
    bool crosshairLowering_ = false;  // +0x5FA: the aim's end
    i32 crosshairFrameMin_ = 0;  // +0x5FC (m_Crosshair_FrameScaleMin, _WithPerk with the precision perk)
    i32 crosshairFrameMax_ = 0;  // +0x600 (m_Crosshair_FrameScaleMax, _WithPerk)
    f32 crosshairAlpha_ = 0;  // +0x60C
    OBJRef* crosshairTarget_ =
        nullptr;  // +0x604: the object under the crosshair (0x1000B810 sets it); the update and the init release it
    bool aiming_ = false;  // +0x608
    bool shotDone_ = false;  // +0x610
    f32 chargingTime_ = 0;  // +0x614
    f32 shotTimer_ = 0;  // +0x6A4
    f32 cartridgeTimer_ = 0;  // +0x4BC
    bool cartridgeEjected_ = false;  // +0x4C0
    bool cartridgeStopped_ = false;
    u32 ejectBoneHash_ = u32(-1);  // first word of the 0x1004D870 type table

    // The continuous fire's sounds (the constructor 0x1004F100: the lists one slot 0, item 0; +0x65C −1)
    bool continuousSoundStarted_ = false;  // +0x630: the looped shot runs
    SoundInstanceList tailSound_{{0}, 0};  // +0x634: the burst's tail (item 3)
    SoundInstanceList continuousSound_{{0}, 0};  // +0x648: the looped shot (item 0)
    i32 continuousInstance_ = -1;  // +0x65C: the last continuous play's instance (0x1005EDB0)

    // +0x660 / +0x664: a shot in a door's bind, the second and the first side's
    i32 bindInstances_[2] = {-1, -1};
    SoundInstanceList heldFireSound_{{0}, 0};  // +0x668: Molotov's fire loop, item 10
    SoundInstanceList heldFireTail_{{0}, 0};  // +0x67C: ignition / extinguish, item 11
    bool heldFireArmed_ = false;  // +0x690
    bool heldFirePlaying_ = false;  // +0x691
    void heldFireStop();  // shared by 0x10059120 and 0x10051F40
    u32 boneHash_ = u32(-1);  // the weapon puppet's +0x360 entry: its type's bone (0x1004D870)

    // The fire-arms'
    f32 criticalBonus_ = 0;  // +0x1F0 (m_Attack_Primary's +0x40): the press's critical
    bool autoRefire_ = false;  // +0x4B8: weapon types 2, 0x11, 0x12 (the init)
    bool autoRefireArmed_ = false;  // +0x4B9
    OBJ* holderObject_ = nullptr;  // +0x4D0: a reference to the holder's first-person puppet object
    f32 openingAngle_ = 0;  // +0x5CC: the press's cone (degrees)
    f32 openingAngleIdle_ = 0;  // +0x5D0
    f32 openingAngleMove_ = 0;  // +0x5D4
    f32 openingAngleMoveBeforeScope_ = 0;  // +0x5D8
    f32 openingAngleIdleBeforeScope_ = 0;  // +0x5DC
    f32 automaticPrecisionX_ = 0;  // +0x5E0
    Gear::Vec3 bulletDir_;  // +0x5BC: the last bullet's direction
    bool throwableShown_ = false;  // +0x5A8, 0x100502C0 / 0x10052CC0 / 0x10059120
    Gear::Vec3 aimPoint_;  // +0x61C: the aim ray's point
    f32 penetratingPower_ = 0;  // +0x6B8
    Press press_;  // (tools: the last press, pressesTake)
};

}  // namespace Rabbids
