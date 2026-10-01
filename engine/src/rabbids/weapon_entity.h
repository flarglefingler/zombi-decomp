#pragma once

#include <vector>

#include "core/math.h"
#include "rabbids/attack_type.h"
#include "rabbids/entity.h"
#include "rabbids/state_machine.h"
#include "rabbids/weapon_hits.h"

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
//   pafs each update, until the action ends) and 0xD reloading; 0xE (the reload's, not mirrored).
//
// docs/gameplay/melee.md 3, 4. Mirrored: what the hand-to-hand weapons (the cricket bat, the
// player's boots) use; the fire-arms' parts (the projectiles, recoil, reload, scope, upgrades,
// crosshair, HUD, rumble) aren't.
namespace rabbids {

class Puppet;
class Weapon_Puppet;

class Weapon_Entity : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::Weapon_Entity";

    explicit Weapon_Entity(const reflx::View& values) : Weapon_Entity(values, kClassName) {}
    Weapon_Entity(const reflx::View& values, const char* className);

    // vt+0x14 (0x10059B80): the Entity's init (0x1025CAA0); a copy's machine started (0x100143D0);
    // the handling category (+0x5A4, 0x10059710: [I] the manager that holds the categories isn't
    // mirrored, so none: −1); the primary attack (+0x570, +0x574 = 0, +0x4AC its distance curve's
    // last x or 1); the shots' count (+0x58C) 0; the weapon puppet's bone (0x1005F110: the weapon
    // type's entry of the table 0x1004D870) and, a copy, its kind 1 (+0x288); the clip full (+0x4B4
    // = m_Projectile_ClipCapacity). [I] The reload's, the upgrades', the perks' and the network's
    // parts aren't mirrored.
    void zd_Init() override;

    // --- The holder (+0x56C) ---
    Entity* owner() const { return owner_; }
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

    // --- Shots ---
    // vt+0x110 (0x10053480): the attack of an index (0: m_Attack_Primary)
    virtual const AttackType& attack(i32 index) const;
    // vt+0x118 (0x1008F4E0): the holder's action for a shot of an attack (−1: the default)
    virtual i32 shootAction(i32 index) { return (void)index, -1; }
    // vt+0x11C (0x10059110): the speed of the holder's action at its ratio with this strain (−1:
    // unchanged)
    virtual f32 actionSpeed(i32 action, f32 ratio, f32 strain) { return (void)action, (void)ratio, (void)strain, -1.0f; }
    // vt+0x120: the hand-to-hand weapon (0x100DF6B0: itself), null for the others (0x1005E910)
    virtual Weapon_Entity* handToHand() { return nullptr; }
    // vt+0x144 (0x100576E0 / the hand-to-hand's 0x10066100): the hits of a shot computed at the
    // press (m_ComputePafOnShoot). [I] Not mirrored: neither the bat nor the push uses it
    virtual void pressHits(i32 index, zd_WeaponHits& hits) { (void)index, (void)hits; }
    // vt+0x148 (0x10059040: none / 0x100676D0): the shot's hits this update
    virtual bool shotHits(zd_WeaponHits& hits) { return (void)hits, false; }
    // vt+0x10C (0x10051F40 / 0x10065AF0): a paf record's paf; true when it counts
    virtual bool pafSend(const zd_WeaponPafRecord& record) { return (void)record, false; }
    // vt+0x154 (0x10051190): a shot of an attack from `pos` along `dir` (+0x554, +0x560): the attack
    // (+0x570, +0x574, +0x4AC), the crosshair's (+0x5E8, m_Crosshair_Shoot's last x), event 10 at
    // once (9 -> 10 -> 0xB). [I] The aim matrix's copy (FUN_10044650 when +0x514 is the identity)
    // and the network's hide of types 0x12E / 0x12F aren't mirrored.
    void shoot(i32 index, core::Vec3 pos, core::Vec3 dir);
    // 0x100508F0: the paf records (+0x580) made from a hits list: for each hit, its environment's
    // (no entity, their distance from the weapon's object) then, its entity resolved (0x1025C190),
    // its body parts' (each at its body's position, 0x1025C0A0)
    void pafRecordsFrom(const zd_WeaponHits& hits);
    // vt+0x158 (0x10051430): the shot ended, event 9 at once (the game flags' bit 6, with a reload
    // waiting in state 0xE: only for m_Reload_OneByOne; [I] the flags are 0)
    void shotEnd() { machine_.dispatch(9); }
    i32 clip() const { return clip_; }  // +0x4B4
    // 0x100533B0: the ammunition the HUD shows, the clip (+0x4B4). [I] The unlimited ammunition
    // (DAT_10379DEC +0x40 with the universe's +0x1070: the capacity − 1, at least 1) is off
    i32 ammunition() const { return clip_; }
    // +0x4B0: the clip's capacity, m_Projectile_ClipCapacity from the init (0x10059B80; the perks'
    // capacity, 0x10054F80, isn't mirrored)
    i32 clipCapacityNow() const { return clipCapacity_; }
    // 0x10053A70: an endless clip (+0x4B0 −1; or the unlimited ammunition, [I] off)
    bool clipEndless() const { return clipCapacity_ == -1; }
    // vt+0x130 (0x100510F0): state 9 active (ready)
    bool ready() const { return machine_.active(9); }
    // vt+0x138 (0x10054330): state 10 active (a shot)
    bool shotRunning() const { return machine_.active(10); }
    // 0x100542C0: the clip is empty (no single-player cheat: +0x4B4 is 0 and the capacity isn't −1)
    bool clipEmpty() const { return clip_ == 0 && clipCapacity_ != -1; }
    // 0x10057500: the weapon's matrix (+0x4D4): the weapon puppet's bone for its type (0x1005ED50)
    // or its object's matrix, else the entity's
    void matrixUpdate();
    const core::Mat4& matrix() const { return matrix_; }
    // 0x100E4EC0: the aim matrix (+0x514), the holder's view
    void aimMatrixSet(const core::Mat4& m) { aim_ = m; }
    const core::Mat4& aimMatrix() const { return aim_; }
    // 0x10057320: aiming (+0x608), with the HUD's crosshair (weapon_entity_crosshair.cpp)
    void aimingSet(bool on);
    // +0x5C8: the holder moved at the shot (Actor 0x10255FD0)
    void movingSet(bool on) { moving_ = on; }

    // --- Values ---
    i32 weaponType() const { return weaponType_; }       // +0x278 m_WeaponType (6 the bat, 9 the boots)
    u32 projectileType() const { return projectileType_; }  // +0x264 m_Projectile_Type (the paf type)
    bool computePafOnShoot() const { return computePafOnShoot_; }  // +0x280
    bool haveShootSignal() const { return haveShootSignal_; }      // +0x285 m_SignalAnimation_HaveShootSignal
    i32 handlingCategory() const { return handlingCategory_; }     // +0x5A4
    f32 aimRotationCoef() const { return aimRotationCoef_; }       // +0x2E8 m_AimRotationCoef
    f32 aimMoveCoef() const { return aimMoveCoef_; }               // +0x2EC m_AimMoveCoef
    // 0x10052FC0: the push's speed with this weapon in hand: (m_Footkick_AnimSpeedRatioCurve(ratio)
    // − 1) × strain + 1, −1 without the curve
    f32 footkickSpeed(f32 ratio, f32 strain) const;

    // --- State, for the behaviours and the tools ---
    u32 successfulShots() const { return successfulShots_; }  // +0x58C (0x10058F90)
    u32 entitiesHit() const { return u32(shotEntities_.size()); }  // +0x598: this shot's
    const zd_StateMachine& machine() const { return machine_; }
    i32 puppetAction() const { return puppetAction_; }  // +0x47C
    // Tools: the stimuli the shots emitted (0x10295490's calls; the interest manager isn't
    // mirrored, docs/deviations.md T37), taken
    struct zd_Stimulus {
        core::Vec3 position;
        i32 type = 0;
        f32 timer = 0, radius = 0;
        i32 priority = 0;
        f32 pathfindRadius = 0;
    };
    static std::vector<zd_Stimulus> zd_StimuliTake();

    // --- The HUD's crosshair (weapon_entity_crosshair.cpp; docs/formats/fire.md 7.5) ---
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
    void zd_Update1(f32 dt) override;
    // vt+0x4C (0x10050560): the machine's tick when started
    void zd_Update2(f32 dt) override;
    // vt+0x50 (0x1025B300): the command resolved
    void zd_Update3(f32 dt) override {
        (void)dt;
        commandResolve();
    }

    // The machine's states (0x100514A0)
    void holsteredEnter();              // 6's enter (0x10053C70; its exit 0x10053D30 isn't mirrored)
    void holsteredUpdate(f32 dt);       // 6's update (0x10053B80): the crosshair's
    void armingEnter();                 // 7's enter (vt+0xFC = 0x10052CC0)
    void readyEnter();                  // 9's enter (vt+0xF4 = 0x10053F50)
    void readyUpdate();                 // 9's update (vt+0xF0 = 0x10053F10)
    void disarmingEnter();              // 8's enter (vt+0xF8 = 0x10059120)
    void shotUpdate();                  // 10's update (0x10059050)
    void chargingUpdate(f32 dt);        // 0xB's update (0x10051100)
    // 0xC's enter (vt+0xE4: 0x10055620, the hand-to-hand's 0x100660D0)
    virtual void shootingEnter(f32 dt);
    void shootingUpdate(f32 dt);        // 0xC's update (vt+0xE8 = 0x10055320)
    void shootingExit();                // 0xC's exit (vt+0xEC = 0x10055F40)
    // 0x10058F90: a shot that counted (+0x58C), the clip
    void shotCounted();
    // weapon_entity_crosshair.cpp: 0x100502C0's part (crosshairUpdate when the game manager allows
    // the crosshairs, 0x10288BC0, else the current one hidden), and the crosshair's parts of the
    // holstered state's enter (0x10053C70), the arming's (0x10052CC0) and the disarming's (0x10059120)
    void crosshairCheck(f32 dt);
    void crosshairHolstered();
    void crosshairArmed();
    void crosshairDisarmed();

    // The reflected fields this code reads (0x1005AD70)
    zd_MTH_tt_Curve* headShotProba_ = nullptr;  // +0x1A8 m_HeadShot_Proba
    AttackType attackPrimary_;                  // +0x1B0 m_Attack_Primary
    i32 clipCapacity_ = 0;                      // +0x254 m_Projectile_ClipCapacity
    u32 projectileType_ = 0;                    // +0x264 m_Projectile_Type
    i32 weaponType_ = 0;                        // +0x278 m_WeaponType
    i32 attachType_ = 0;                        // +0x27C m_Weapon_AttachType
    bool computePafOnShoot_ = false;            // +0x280 m_ComputePafOnShoot
    bool haveReloadAfterShoot_ = false;         // +0x283 m_HaveReload_AfterShoot
    bool haveShootSignal_ = false;              // +0x285 m_SignalAnimation_HaveShootSignal
    f32 aimRotationCoef_ = 1, aimMoveCoef_ = 1; // +0x2E8, +0x2EC
    zd_MTH_tt_Curve* footkickSpeedCurve_ = nullptr;  // +0x300 m_Footkick_AnimSpeedRatioCurve
    // The crosshair's (the bat: crosshair 0 at (0.5, 0.5), frames 1..100, blend down 0.4, up
    // crv_Crosshair_BlendUpBySpeedPercentPlayer)
    f32 crosshairX_ = 0, crosshairY_ = 0;       // +0x1F8, +0x1FC m_Crosshair_RatioScreenPosition_X / _Y
    i32 crosshairId_ = 0;                       // +0x200 m_Crosshair_Id: the HUD's crosshair while aiming
    i32 crosshairFrameScaleMin_ = 0;            // +0x224 m_Crosshair_FrameScaleMin
    i32 crosshairFrameScaleMax_ = 0;            // +0x228 m_Crosshair_FrameScaleMax
    f32 crosshairBlendDown_ = 0;                // +0x238 m_Crosshair_Dispersion_SpeedBlendDown
    zd_MTH_tt_Curve* crosshairBlendUp_ = nullptr;  // +0x23C m_Crosshair_Dispersion_SpeedBlendUp
    std::vector<zd_Stimulus> stimuliAtShoot_;   // +0x46C m_ListStimulus_AtShoot (position unused)

    // State
    zd_StateMachine machine_;          // +0x480
    i32 puppetAction_ = -1;            // +0x47C: the weapon puppet's action of the state
    f32 distanceMax_ = 1;              // +0x4AC: the attack's distance curve's last x, 1 without one
    i32 clip_ = 0;                     // +0x4B4
    bool shotStarted_ = false;         // +0x4CD: state 10 was entered (0x10059100)
    core::Mat4 matrix_ = core::Mat4::identity();  // +0x4D4: rows X +0x4D4, Y +0x4E4, Z +0x4F4, T +0x504
    core::Mat4 aim_ = core::Mat4::identity();     // +0x514: rows X, Y +0x524, Z, T +0x544
    core::Vec3 shotPos_, shotDir_;     // +0x554, +0x560
    Entity* owner_ = nullptr;          // +0x56C
    const AttackType* attack_ = nullptr;  // +0x570
    i32 attackIndex_ = 0;              // +0x574
    std::vector<zd_WeaponPafRecord> pafRecords_;  // +0x580 (count +0x584)
    u32 successfulShots_ = 0;          // +0x58C
    std::vector<Entity*> shotEntities_;  // +0x594 (count +0x598): the entities this shot's pafs reached
    i32 handlingCategory_ = -1;        // +0x5A4
    bool moving_ = false;             // +0x5C8
    // The crosshair (the constructor 0x1004F100 clears +0x5F0...+0x600; the init sets the frames'
    // range and clears +0x608, +0x60C)
    f32 crosshairFrame_ = 0;           // +0x5F0
    f32 crosshairRatio_ = 0;           // +0x5F4: the owner's speed ratio last update
    bool crosshairKickStarted_ = false;  // +0x5F8
    bool crosshairKick_ = false;       // +0x5F9: a shot's (0x10055620)
    bool crosshairLowering_ = false;   // +0x5FA: the aim's end
    i32 crosshairFrameMin_ = 0;        // +0x5FC (m_Crosshair_FrameScaleMin; the perks', 0x10054F80: [I] none)
    i32 crosshairFrameMax_ = 0;        // +0x600 (m_Crosshair_FrameScaleMax)
    f32 crosshairAlpha_ = 0;           // +0x60C
    bool aiming_ = false;              // +0x608
    bool shotDone_ = false;            // +0x610
    f32 chargingTime_ = 0;             // +0x614
    f32 shotTimer_ = 0;                // +0x6A4
    f32 cartridgeTimer_ = 0;           // +0x4BC
    u32 boneHash_ = u32(-1);           // the weapon puppet's +0x360 entry: its type's bone (0x1004D870)
};

}  // namespace rabbids
