// Weapon_Entity (source): the core of rabbids::Weapon_Entity, a weapon in its holder's hand. It reads the weapon's data
// (the constructor, 0x1004F100), builds its state machine (0x100514A0: holstered, arming, ready, disarming, a shot with
// its charging and shooting children) and runs it: the draw and the holstering, the dry click and the shot (the weapon
// puppet's action, the hits' pafs, the rumble, the muzzle flash, the ejected cartridge, the stimuli), the critical hit,
// the weapon's sounds (the kit's items, the sound fields' binds, the continuous loop of the automatic guns) and the
// tables of the weapon types' bones. The reload is in WeaponEntityReload.cpp; the rest of the class lives in its
// sibling files.
// Was: weapon_entity.cpp
// docs/gameplay/inventory.md 4.1, 5.
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Coop/CoopLink.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "Abi/Physics.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Gameplay/Hazards/Traps.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Audio/SoundManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

namespace Rabbids {

namespace {

// The machine's states (0x100514A0)
enum : i32 {
    kRoot = 4,
    kHolstered = 6,
    kArming = 7,
    kDisarming = 8,
    kReady = 9,
    kShot = 10,
    kCharging = 0xB,
    kShooting = 0xC,
    kReloading = 0xD,
    kReloadWait = 0xE,
};

// The machine's events (the transitions 0x100514A0 adds): all but the last are the id of the state they lead to
enum : i32 {
    kEventHolster = 6,
    kEventArm = 7,
    kEventDisarm = 8,
    kEventReady = 9,
    kEventShot = 10,
    kEventCharge = 0xB,
    kEventShoot = 0xC,
    kEventReload = 0xD,
    kEventReloadWait = 0xE,
    kEventForceReady = 0xF,  // [I] named by use: only the root's transition to ready (0x100514A0) has it
};

using P = WeaponPerkForUpdagrade;

// The weapon types (m_WeaponType: the inventory's item types, docs/gameplay/inventory.md 4.1; 0x10053670, 0x10053510)
constexpr i32 kWeaponTypeShotgun = 2;
constexpr i32 kWeaponTypeCrossbow = 4;
constexpr i32 kWeaponTypeUmp45 = 0xB;
constexpr i32 kWeaponTypeMp5 = 0xC;
constexpr i32 kWeaponTypeDoubleBarrelShotgun = 0xF;
constexpr i32 kWeaponTypeLeeEnfield = 0x11;
constexpr i32 kWeaponTypeRemington = 0x12;  // the sniper the DRC's application mirrors
constexpr i32 kWeaponTypeAk47 = 0x13;
constexpr i32 kWeaponTypeSa80 = 0x14;
constexpr i32 kWeaponTypeEndOfPerkRange = 0x17;  // the perks' weapon types are 1..0x16 (init's loop)
constexpr i32 kWeaponTypeGrenade = 0x51;
constexpr i32 kWeaponTypeMolotov = 0x52;
constexpr i32 kWeaponTypeFlare = 0x55;
constexpr i32 kWeaponTypeTrapA = 0x12E;  // [I] 302 in the inventory (no pickup prefab); planted like the mine
constexpr i32 kWeaponTypeMineTrap = 0x12F;  // 303 in the inventory (docs/gameplay/inventory.md 4.1)

// The bone tables' size: one eight-byte entry per weapon type up to 0x55, the last (0x56) the fallback of any other
// type (0x1005ED50, 0x10059B80)
constexpr size_t kBoneTableEntries = 0x57;
constexpr u32 kFallbackBoneEntry = 0x56;

// The weapon puppet's actions the machine plays (0x10053F50, 0x10055620)
constexpr i32 kActionIdle = 0;
constexpr i32 kActionShoot = 1;
constexpr i32 kActionIdleEmpty = 5;  // the idle with an empty clip
constexpr i32 kActionLastShoot = 6;  // m_HaveLastShootAnimation: the clip's last round

// The sound kit's items a weapon plays (vt+0x94 / vt+0x98: the weapon puppet's kit), and what binds them
constexpr i32 kSoundItemShot = 0;
constexpr i32 kSoundItemShotFiringSpeed = 1;  // the shot's loop with the firing speed perk (0x100550F0)
constexpr i32 kSoundItemBindOther = 3;  // [I] the third item the binds take (0, 1, 3; 0x10053020): unnamed use
constexpr i32 kSoundItemSwapIn = 4;  // Wea_HandGun_Swap_In_Gen, Wea_Mel_Bat_SwapIn (0x10052CC0)
constexpr i32 kSoundItemSwapOut = 5;  // (0x100DD480)
constexpr i32 kSoundItemDryClick = 6;  // an empty clip's click (0x10059050)
constexpr i32 kSoundItemHeldFireLoop = 10;  // the held Molotov's flame loop (0x100502C0)
constexpr i32 kSoundItemHeldFireIgnition = 11;  // its ignition, and its end (0x10052CC0, 0x10051F40)
constexpr i32 kSoundItemBindBase = 11;  // + the sound field's area class: a bind's items (0x10053020)
constexpr i32 kSwitchVariableWeapon = 3;  // the switch variable the shot's item is played with (0x10274DE0)

// Smaller numbers of the code below
constexpr i64 kComponentMotion = 0x44;  // OBJ_MDFGet's component class of a MOTION modifier (0x1025C0A0)
constexpr int kPlayerSlots = 4;  // the players list's slots (0x102DB660)
constexpr size_t kPuppetContextKinds = 2;  // m_PuppetsContext's puppets, one per puppet kind (0x1004F100)
constexpr i64 kSignalListShotChain = 0x1773;  // the puppet's signal list 6003 (0x100510A0)
constexpr i64 kBindProgressionParameter = 0x73;  // instance parameter 5 (0x6E + 5): a bind's cross-fade (0x10053020)
constexpr u32 kDrawMaskDepthRangeBit = 8;  // VIS_DrawMaskGet's bit 8 (0x100541F0)
constexpr f32 kPafAimOriginRangeSquared = 1.0f;  // a record within 1 m of the shot's position starts at the aim
constexpr f32 kBulletDirectionEpsilon = 1e-3f;  // 0.001f: a direction whose components are all under it is "none"
constexpr f32 kCasingStopDelayFactor = 2.0f;  // the cartridge effect stops after twice its eject delay (0x1005D8F0)
constexpr f32 kCriticalBonus = 99999.9f;  // 0x47C34FF3: a critical hit's damage bonus (0x10053AA0)

// 0x1004D870's table (DAT_103627A8, made by rabbids_Library_start's 0x1000ED60: 0x57 entries of
// 8 bytes, by weapon type), their second words: the weapon puppet's bone a weapon's matrix is
// taken at (0x1005ED50), −1 none. A type past 0x55 takes entry 0x56 (0x10059B80).
u32 boneOfType(i32 type) {
    static const std::array<u32, kBoneTableEntries> table = [] {
        std::array<u32, kBoneTableEntries> bones;
        bones.fill(u32(-1));

        // The DLL's values: {weapon type, bone hash}
        const std::pair<i32, u32> entries[] = {
            {0x56, 0x862F0AC5}, {1, 0x862F0AC5},    {2, 0xABC31584},    {3, 0x3E00A515},    {0x54, 0x3E00A515},
            {4, 0x4A1DD3B3},    {0xB, 0xBFD00B75},  {9, 0x9B14362C},    {8, 0x3460392A},    {6, 0x9DD6FA31},
            {0x15, 0x9DD6FA31}, {0x16, 0x9DD6FA31}, {0x51, 0xA25ADB16}, {0x52, 0xDF294A6D}, {0x55, 0xDF294A6D},
            {0x13, 0xCC46D039}, {0x14, 0xC1B150C8}, {0xC, 0x7191803D},  {0x11, 0xE02ACC39}, {0x12, 0xCFA6C4BC},
            {0x10, 0xD89AE81B}, {0xF, 0x0282CC61},  {0xD, 0x31DBC234},  {0xE, 0xC33F20F9},
        };
        for (const auto& [weaponType, bone] : entries) bones[size_t(weaponType)] = bone;

        return bones;
    }();

    return u32(type) < kFallbackBoneEntry ? table[size_t(type)] : table[kFallbackBoneEntry];
}

u32 ejectBoneOfType(i32 type) {
    // 0x1004D870: first word of DAT_103627A8's 0x57 eight-byte entries.
    static const std::array<u32, kBoneTableEntries> table = [] {
        std::array<u32, kBoneTableEntries> bones;
        bones.fill(u32(-1));

        // The DLL's values: {weapon type, eject bone hash}
        const std::pair<i32, u32> entries[] = {
            {0x56, 0x70D628CC}, {1, 0x70D628CC},    {2, 0xAE003EB2},    {0xB, 0xBA132043},  {0xC, 0x7452AB0B},
            {0xD, 0xE8CE0546},  {0xE, 0xD89EDDF5},  {0xF, 0x47D98325},  {0x10, 0xDD59C32D}, {0x11, 0xE5E9E70F},
            {0x12, 0xCA65EF8A}, {0x13, 0xC985FB0F}, {0x14, 0xC4727BFE},
        };
        for (const auto& [weaponType, bone] : entries) bones[size_t(weaponType)] = bone;

        return bones;
    }();

    return u32(type) < kFallbackBoneEntry ? table[size_t(type)] : table[kFallbackBoneEntry];
}

// 0x102DB660(&player, 1) (the players list, PlayerManager): the first of its four slots with a
// player whose state (+0x18) is 0 and whose actor has its object (0x1019A080); null without
const Player* livePlayer() {
    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return nullptr;

    for (int slot = 0; slot < kPlayerSlots; slot++) {
        const Player* player = playerManager->slot(slot);
        if (player && player->state == 0 && player->actor && player->actor->object) return player;
    }

    return nullptr;
}

// 0x1025C0A0 (on the entity's handle): a body part's position: the MOTION component of the
// record's kind (bits 1-2) on the entity's puppet's object (vt+0x94(0)), else on the entity's,
// its body of the record's part (bits 3+, physics::Interface vt+0x2C -> vt+0x28), that body's
// position (vt+0x84), plus the record's position; the record's position alone without one
Gear::Vec3 bodyPartPosition(const Entity& entity, const DamageInfoBodyPart& part) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Puppet* mainPuppet = entity.puppet() ? entity.puppet()->puppetOfKind(0) : nullptr;
    OBJ* sourceObject = mainPuppet ? mainPuppet->object : entity.object;
    Gear::Vec3 position{};
    MDF* motion = sourceObject ? ai.OBJ_MDFGet(sourceObject, kComponentMotion, part.kind()) : nullptr;
    physics::Entity* physicsEntity = motion ? g_physics_Interface->entityGet(motion) : nullptr;
    physics::Body* body = physicsEntity ? physicsEntity->bodyGet(u32(part.part())) : nullptr;

    if (!body) return position;
    body->positionGet(&position);
    return {position.x + part.position.x, position.y + part.position.y, position.z + part.position.z};
}

std::vector<Weapon_Entity::Stimulus>& stimuliEmitted() {
    static std::vector<Weapon_Entity::Stimulus> emitted;
    return emitted;
}

// 0x10295490 (from 0x10055ED6): a stimulus posted to the interest manager at the weapon object's
// position: its timer as the life, its radius, its pathfinding radius, its priority, following
// (1) no emitter, its type, for everyone; also logged for the tools
void stimulusEmit(Gear::Vec3 position, const Weapon_Entity::Stimulus& stimulus) {
    Weapon_Entity::Stimulus logged = stimulus;
    logged.position = position;
    stimuliEmitted().push_back(logged);
    if (InterestManager* interestManager = InterestManager::instance())
        interestManager->emit(position, stimulus.timer, stimulus.radius, stimulus.pathfindRadius, stimulus.priority,
                              true, nullptr, u32(stimulus.type), nullptr);
}

}  // namespace

Weapon_Entity::Weapon_Entity(const reflx::View& values, const char* className)
    : Entity(values.base("rabbids::Entity"), className) {
    // 0x1004F100 (the fields 0x1005AD70 registers; the projectiles', the recoil's, the reload's and
    // the upgrades' visuals aren't read)
    Tuning tuning(values, className);
    m_HeadShot_Proba = curveGet(tuning.readKey("m_HeadShot_Proba"));
    attackPrimary_ = AttackType(values.structField("m_Attack_Primary"));
    rumbleShoot_ = PadRumbleDescriptor::read(values, "m_Rumble_Shoot");
    rumbleReload_ = PadRumbleDescriptor::read(values, "m_Rumble_Reload");
    rumblePaf_ = PadRumbleDescriptor::read(values, "m_Rumble_Paf");
    m_Projectile_ClipCapacity = tuning.readInt("m_Projectile_ClipCapacity");
    m_Projectile_ClipCapacity_Perk = tuning.readInt("m_Projectile_ClipCapacity_Perk");
    clipCapacity_ = m_Projectile_ClipCapacity;  // (+0x4B0: the init's)

    m_Projectile_Type = tuning.readUint("m_Projectile_Type");
    m_WeaponType = tuning.readInt("m_WeaponType");
    if (const reflx::View context = values.structField("m_PuppetsContext"); context.valid())
        for (size_t i = 0; i < kPuppetContextKinds; i++)
            puppetsContextKeys_[i] = context.keyElement("puppets", i).value_or(0);
    m_Weapon_AttachType = tuning.readInt("m_Weapon_AttachType");
    m_ComputePafOnShoot = tuning.readBool("m_ComputePafOnShoot");
    m_HaveReload_AfterShoot = tuning.readBool("m_HaveReload_AfterShoot");
    m_SignalAnimation_HaveShootSignal = tuning.readBool("m_SignalAnimation_HaveShootSignal");
    m_DRC_HaveAimApplication = tuning.readBool("m_DRC_HaveAimApplication");  // +0x286, 0x1005AD70
    aimRotationCoef_ = tuning.readFloat("m_AimRotationCoef");
    aimMoveCoef_ = tuning.readFloat("m_AimMoveCoef");
    m_Footkick_AnimSpeedRatioCurve = curveGet(tuning.readKey("m_Footkick_AnimSpeedRatioCurve"));

    // The handling's: the arms' IK coefficients, the aim's zoom curves, the recoil's curves and its
    // factors by handling level (rabbids::WeaponHandling_Upgrade)
    m_IKRotationCoef_ = tuning.readFloat("m_IKRotationCoef_Default");
    ikRotationCoefAiming_ = tuning.readFloat("m_IKRotationCoef_Aiming");
    m_IKStrafeCoef_ = tuning.readFloat("m_IKStrafeCoef_Default");
    ikStrafeCoefAiming_ = tuning.readFloat("m_IKStrafeCoef_Aiming");
    m_AimInCurve = curveGet(tuning.readKey("m_AimInCurve"));
    m_AimOutCurve = curveGet(tuning.readKey("m_AimOutCurve"));
    m_Recoil_VerticalOffsetCurve = curveGet(tuning.readKey("m_Recoil_VerticalOffsetCurve"));
    m_Recoil_GaugeCurve = curveGet(tuning.readKey("m_Recoil_GaugeCurve"));
    m_Recoil_VerticalAnimCurve = curveGet(tuning.readKey("m_Recoil_VerticalAnimCurve"));
    m_Recoil_VerticalAnimGaugeFactor = curveGet(tuning.readKey("m_Recoil_VerticalAnimGaugeFactor"));
    m_Recoil_VerticalRestoreSpeedCurve = curveGet(tuning.readKey("m_Recoil_VerticalRestoreSpeedCurve"));
    for (size_t i = 0; i < m_HandlingUpgrade.size(); i++) {
        Tuning upgradeTuning(values.element("m_HandlingUpgrade", i), "rabbids::WeaponHandling_Upgrade");
        WeaponHandlingUpgrade& upgrade = m_HandlingUpgrade[i];
        upgrade.recoilVerticalOffsetFactor = upgradeTuning.readFloat("m_RecoilVerticalOffsetFactor");
        upgrade.recoilHorizontalOffsetFactor = upgradeTuning.readFloat("m_RecoilHorizontalOffsetFactor");
        upgrade.recoilShootGaugeFactor = upgradeTuning.readFloat("m_RecoilShootGaugeFactor");
        upgrade.recoilShootVerticalAnimFactor = upgradeTuning.readFloat("m_RecoilShootVerticalAnimFactor");
    }

    m_Projectile_Obj = tuning.readKey("m_Projectile_Obj");
    m_Effect_Obj = tuning.readKey("m_Effect_Obj");
    m_ProjectileCount_ByShot = u8(tuning.readUint("m_ProjectileCount_ByShot"));
    m_Projectile_PenetratingPower = tuning.readFloat("m_Projectile_PenetratingPower");
    m_Projectile_PenetratingPowerPerk = tuning.readFloat("m_Projectile_PenetratingPowerPerk");
    m_HaveAutoReload_Allowed = tuning.readBool("m_HaveAutoReload_Allowed");
    m_Projectile_ReserveCapacity = tuning.readInt("m_Projectile_ReserveCapacity");
    m_Reload_PercentRemainingForWarning = tuning.readFloat("m_Reload_PercentRemainingForWarning");
    m_Reload_OneByOne = tuning.readBool("m_Reload_OneByOne");
    m_Reload_BlankShotBeforeForced = tuning.readBool("m_Reload_BlankShotBeforeForced");
    m_Prescision_OpeningAngle_Idle = tuning.readFloat("m_Prescision_OpeningAngle_Idle");
    m_Prescision_OpeningAngle_Idle_Perk = tuning.readFloat("m_Prescision_OpeningAngle_Idle_Perk");
    m_Prescision_OpeningAngle_Move = tuning.readFloat("m_Prescision_OpeningAngle_Move");
    m_Prescision_OpeningAngle_Move_Perk = tuning.readFloat("m_Prescision_OpeningAngle_Move_Perk");
    m_Precision_Automatic_ShootContinue = curveGet(tuning.readKey("m_Precision_Automatic_ShootContinue"));
    m_Dispersion_HitPoint_Offset = tuning.readFloat("m_Dispersion_HitPoint_Offset");
    m_Dispersion_Factor = tuning.readFloat("m_Dispersion_Factor");
    m_Dispersion_Factor_WithPerk = tuning.readFloat("m_Dispersion_Factor_WithPerk");
    for (size_t i = 0, n = values.arraySize("m_Dispersion_Offset"); i < n; i++)
        m_Dispersion_Offset.push_back(values.vec3Element("m_Dispersion_Offset", i).value_or(Gear::Vec3{}));
    m_Crosshair_RatioScreenPosition_X = tuning.readFloat("m_Crosshair_RatioScreenPosition_X");

    crosshairY_ = tuning.readFloat("m_Crosshair_RatioScreenPosition_Y");
    m_Crosshair_Id = tuning.readInt("m_Crosshair_Id");
    crosshairFrameScaleMin_ = tuning.readInt("m_Crosshair_FrameScaleMin");
    crosshairFrameScaleMax_ = tuning.readInt("m_Crosshair_FrameScaleMax");
    m_Crosshair_FrameScaleMin_WithPerk = tuning.readInt("m_Crosshair_FrameScaleMin_WithPerk");
    m_Crosshair_FrameScaleMax_WithPerk = tuning.readInt("m_Crosshair_FrameScaleMax_WithPerk");
    m_MyWeaponPerk = WeaponPerkForUpdagrade::read(values.structField("m_MyWeaponPerk"));  // +0x3D4
    m_Crosshair_Dispersion_SpeedBlendDown = tuning.readFloat("m_Crosshair_Dispersion_SpeedBlendDown");
    m_Crosshair_Dispersion_SpeedBlendUp = curveGet(tuning.readKey("m_Crosshair_Dispersion_SpeedBlendUp"));
    for (size_t i = 0, n = values.arraySize("m_ListStimulus_AtShoot"); i < n; i++) {
        // rabbids::InterestPoint_Stimuli (0x14 bytes)
        Tuning stimulusTuning(values.element("m_ListStimulus_AtShoot", i), "rabbids::InterestPoint_Stimuli");
        Stimulus stimulus;
        stimulus.type = stimulusTuning.readInt("m_Stimili_Type");
        stimulus.timer = stimulusTuning.readFloat("m_Stimuli_Timer");
        stimulus.radius = stimulusTuning.readFloat("m_Stimuli_Radius");
        stimulus.priority = stimulusTuning.readInt("m_Stimuli_Prio");
        stimulus.pathfindRadius = stimulusTuning.readFloat("m_Stimuli_PathfindRadius");
        m_ListStimulus_AtShoot.push_back(stimulus);
    }

    // vt+0xC (0x10059B70 -> 0x100514A0): the machine. [I] Where the engine calls vt+0xC isn't
    // traced: here, at the instance's creation. The states in the order added (a parent's first
    // child its default); the thunks 0x1005026D..0x100502AD reach vt slots
    auto none = StateMachine::Delegate{};
    machine_.stateAdd(kRoot, -1);
    machine_.stateAdd(
        kHolstered, kRoot, [this](f32) { holsteredEnter(); }, none, [this](f32 dt) { holsteredUpdate(dt); });
    machine_.stateAdd(
        kArming, kRoot, [this](f32) { armingEnter(); }, none, [this](f32) { machine_.post(kEventReady); });
    machine_.stateAdd(kReady, kRoot, [this](f32) { readyEnter(); }, none, [this](f32) { readyUpdate(); });
    machine_.stateAdd(kDisarming, kRoot, [this](f32) { disarmingEnter(); }, none, none);
    machine_.stateAdd(
        kReloadWait, kRoot, [this](f32) { reloadEnter(); }, [this](f32) { reloadExit(); },
        [this](f32 dt) { reloadUpdate(dt); });  // the reload (WeaponEntityReload.cpp)
    machine_.stateAdd(kShot, kRoot, [this](f32) { shotStarted_ = true; }, none, [this](f32) { shotUpdate(); });
    machine_.stateAdd(
        kCharging, kShot, [this](f32) { chargingTime_ = 0.0f; }, none, [this](f32 dt) { chargingUpdate(dt); });
    machine_.stateAdd(
        kShooting, kShot, [this](f32 dt) { shootingEnter(dt); }, [this](f32) { shootingExit(); },
        [this](f32 dt) { shootingUpdate(dt); });
    machine_.stateAdd(kReloading, kShot);  // (0x100507C0 / 0x10050790: the reload, [I] not mirrored)

    // The transitions (from, to, event), no guards
    const i32 transitions[][3] = {
        {kShot, kDisarming, kEventDisarm},
        {kShot, kCharging, kEventCharge},
        {kShot, kShooting, kEventShoot},
        {kShot, kCharging, kEventShot},
        {kCharging, kShooting, kEventShoot},
        {kShooting, kReloading, kEventReload},
        {kShooting, kReady, kEventReady},
        {kReloading, kReady, kEventReady},
        {kRoot, kHolstered, kEventHolster},
        {kRoot, kReady, kEventForceReady},
        {kHolstered, kArming, kEventArm},
        {kHolstered, kReloadWait, kEventReloadWait},
        {kArming, kReady, kEventReady},
        {kArming, kDisarming, kEventDisarm},
        {kReady, kShot, kEventShot},
        {kReady, kReloadWait, kEventReloadWait},
        {kReady, kDisarming, kEventDisarm},
        {kShot, kReady, kEventReady},
        {kShot, kReloadWait, kEventReloadWait},
        {kReloadWait, kReady, kEventReady},
        {kReloadWait, kDisarming, kEventDisarm},
        {kDisarming, kHolstered, kEventHolster},
    };
    for (const auto& transition : transitions) machine_.transitionAdd(transition[0], transition[1], transition[2]);
}

void Weapon_Entity::scopeSet(bool on) {
    // 0x100552C0: +0x5D8 and +0x5DC hold the pre-scope moving and idle cone angles.
    if (on) {
        openingAngleMoveBeforeScope_ = openingAngleMove_;
        openingAngleIdleBeforeScope_ = openingAngleIdle_;
        openingAngleMove_ = 0;
        openingAngleIdle_ = 0;
    } else {
        openingAngleMove_ = openingAngleMoveBeforeScope_;
        openingAngleIdle_ = openingAngleIdleBeforeScope_;
    }
}

void Weapon_Entity::init() {
    // 0x10059B80
    Entity::init();  // 0x1025CAA0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    aiming_ = false;  // +0x608
    crosshairAlpha_ = 0.0f;  // +0x60C
    shotDone_ = false;  // (+0x660 / +0x664, +0x690: the upgrades')
    clip_ = clipCapacity_;  // +0x4B4 = +0x4B0 = m_Projectile_ClipCapacity
    if (ai.OBJ_IsDuplicated(object) != 0) machine_.start();  // 0x100143D0

    // The handling category of its type: the game manager's (the AI manager's +0x44) 0x10059710
    const GameManager* gameManager = GameManager::instance();
    handlingCategory_ = gameManager ? gameManager->weaponCategory(m_WeaponType) : -1;
    attack_ = &attack(0);  // vt+0x110(0)
    attackIndex_ = 0;
    distanceMax_ = attack_->damageCoefByDistance ? ai.MTH_FloatCurveMaxXGet(attack_->damageCoefByDistance) : 1.0f;
    successfulShots_ = 0;
    moving_ = false;
    if (puppet_) {
        boneHash_ = boneOfType(m_WeaponType);  // 0x1005F110 (the weapon puppet's +0x360)
        ejectBoneHash_ = ejectBoneOfType(m_WeaponType);
        if (ai.OBJ_IsDuplicated(puppet_->object) != 0) {
            // 0x10059D28..0x10059D42: retain the initial copy in context +0x2F0
            // before setting its kind. SetupPuppets must return to this same puppet.
            puppetsContext_[0] = puppet_->object;
            if (Weapon_Puppet* heldPuppet = dynamic_cast<Weapon_Puppet*>(puppet_)) heldPuppet->kindSet(1);  // +0x288
        }
    }

    // (+0x692 = 1) The attack's copies (0x1004D570); the runtime values from the data: the capacity
    // (+0x4B0), the idle opening angle (+0x5D0), the penetration (+0x6B8), the move's angle (+0x5D4),
    // the crosshair's frames (+0x600 m_Crosshair_FrameScaleMax, +0x5FC _Min), the shot's stimuli
    // (+0x694 = +0x46C, 0x1004FF40); the perks' pass (0x10054F80) and the clip full (+0x4B4 = +0x4B0)
    attackPrimary_.copiesKeep();
    clipCapacity_ = m_Projectile_ClipCapacity;
    openingAngleIdle_ = m_Prescision_OpeningAngle_Idle;
    penetratingPower_ = m_Projectile_PenetratingPower;
    openingAngleMove_ = m_Prescision_OpeningAngle_Move;
    crosshairFrameMax_ = crosshairFrameScaleMax_;
    crosshairFrameMin_ = crosshairFrameScaleMin_;
    stimuliAtShootNow_ = m_ListStimulus_AtShoot;
    perksPass();
    clip_ = clipCapacity_;
    crosshairTargetRelease();  // +0x604 (0x10059DCB)

    // With a game player (0x102DB660(…, 1): the first live player's), each perk it can have
    // (0x100545C0) of a weapon type 1..0x16 as the player's bit says (0x1019A240 → 0x100543C0).
    // (Then the workbench's listed instance of its type (0x102AAB80(0x1A), 0x1021E680), its attack's
    // copies and the same bit: [I] the workbench's instances are the models' values with the player's
    // bits, Inventory::templatePerks: nothing to set here)
    if (const Player* gamePlayer = livePlayer())
        for (u32 perk = 0; perk < WeaponPerkForUpdagrade::kPerks; perk++)
            if (perkCanHave(perk) && m_WeaponType != 0 && u32(m_WeaponType) < u32(kWeaponTypeEndOfPerkRange))
                perkBitSet(perk, gamePlayer->perkIs(m_WeaponType, perk));

    // The automatic re-fire (+0x4B8, +0x4B9 = 0) of weapon types 2, 0x11, 0x12
    autoRefire_ = m_WeaponType == kWeaponTypeShotgun || m_WeaponType == kWeaponTypeLeeEnfield ||
                  m_WeaponType == kWeaponTypeRemington;
    autoRefireArmed_ = false;
}

void Weapon_Entity::holderObjectKeep() {
    // FUN_1000B810's reference into +0x4D0: the holder's puppet's kind-0 puppet's object (the
    // first-person one's for the player)
    Puppet* mainPuppet = owner_ && owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
    holderObject_ = mainPuppet ? mainPuppet->object : nullptr;
}

const AttackType& Weapon_Entity::attack(i32 index) const {
    // 0x10053480
    (void)index;
    return attackPrimary_;
}

void Weapon_Entity::armedBy(Entity* owner) {
    // 0x10051170
    owner_ = owner;
    machine_.dispatch(kEventArm);
}

void Weapon_Entity::disarmed() {
    // 0x10051480
    machine_.dispatch(kEventDisarm);
    owner_ = nullptr;
}

void Weapon_Entity::attachTo(Puppet* holder) {
    // 0x10059480
    followModeSet(holder ? 2 : 0);
}

i32 Weapon_Entity::attachIndex() const {
    // 0x10053460
    const auto* heldPuppet = dynamic_cast<const Weapon_Puppet*>(puppet_);
    if (heldPuppet && heldPuppet->attachType() != -1) return heldPuppet->attachType();

    return m_Weapon_AttachType;
}

Weapon_Puppet* Weapon_Entity::weaponPuppet(int kind) const {
    auto* heldPuppet = dynamic_cast<Weapon_Puppet*>(puppet_);
    return heldPuppet ? dynamic_cast<Weapon_Puppet*>(heldPuppet->puppetOfKind(kind)) : nullptr;
}

bool Weapon_Entity::hasDepthRange() const {
    // 0x100541F0: the byte it returns is bit 8 of VIS_DrawMaskGet (`>> 8 & 0xFFFF01`)
    const auto* heldPuppet = dynamic_cast<const Weapon_Puppet*>(puppet_);
    MDF* visual = heldPuppet ? heldPuppet->visual() : nullptr;
    if (!visual) return false;

    return (g_AIFunctionTable->VIS_DrawMaskGet(visual) >> kDrawMaskDepthRangeBit & 1) != 0;
}

f32 Weapon_Entity::footkickSpeed(f32 ratio, f32 strain) const {
    // 0x10052FC0
    if (!m_Footkick_AnimSpeedRatioCurve) return -1.0f;
    return (g_AIFunctionTable->MTH_FloatCurve(m_Footkick_AnimSpeedRatioCurve, ratio) - 1.0f) * strain + 1.0f;
}

void Weapon_Entity::update1(f32 dt) {
    // 0x100502C0
    entityUpdate(dt);  // 0x1025B790

    // 0x100502C0: begin the held Molotov loop after its ignition item finishes.
    if (m_WeaponType == kWeaponTypeMolotov && heldFireArmed_ && !heldFirePlaying_ && !soundListPlaying(heldFireTail_)) {
        Entity::playSound(kSoundItemHeldFireLoop, heldFireSound_, -1, -1, 0);
        heldFirePlaying_ = true;
    }

    if (m_WeaponType == kWeaponTypeGrenade || m_WeaponType == kWeaponTypeMolotov || m_WeaponType == kWeaponTypeFlare ||
        m_WeaponType == kWeaponTypeMineTrap) {
        // 0x100502C0: an interrupted, spent throwable's puppet is disabled.
        if (!throwableShown_ && puppet_ && clipEmpty())
            puppet_->controlSet(false, false);
        else
            throwableShown_ = true;
    }

    // 0x100502C0: the entity under the crosshair (+0x604) released
    crosshairTargetRelease();
    crosshairCheck(dt);
}

void Weapon_Entity::update2(f32 dt) {
    // 0x10050560: (0x1019F8A0: nothing) the machine's tick when started (its context's +0x24)
    machine_.tick(dt);
}

void Weapon_Entity::holsteredEnter() {
    // 0x10053C70: the crosshair's part (a later local player's), then
    crosshairHolstered();
    shotStarted_ = false;  // +0x4CD
    puppetAction_ = -1;  // +0x47C
}

void Weapon_Entity::armingEnter() {
    // vt+0xFC = 0x10052CC0: (+0x5A8 set) its puppets following its holder's (0x10059200); (the
    // reload's state, +0x608: [I] not mirrored) the automatic re-fire disarmed (+0x4B9); the continuous fire's sounds
    // forgotten, not stopped (+0x660 / +0x664 / +0x65C −1, +0x630 0); the holder's first-person puppet's object kept (+0x4D0) when the
    // owner is a player with a pad slot (its +0x328's +0x1C ≠ −1: the player always has one, T24),
    // else none; applied, and rendered without an owner or when it's the weapon its owner's playable
    // actor uses (vt+0x54 with vt+0x12C's +0xDE0 == this), after the HUD's crosshair
    // (crosshairArmed); before that the draw sound: vt+0x94 with item 4 (the weapon puppet's kit's
    // swap in: Wea_HandGun_Swap_In_Gen, Wea_Mel_Bat_SwapIn) into a list of its own, at the owner's
    // playable actor's object (vt+0x12C's +0x1C, none without an owner). Type 0x52 starts
    // its ignition item and arms its fire loop (+0x690). Then the HUD's reload state (0x10053DB0) and, with an
    // owner's game player, its actor's inventory's equipped slot (0x1024A7E0(m_WeaponType),
    // docs/gameplay/inventory.md 4.1). Type 0xF, last: its puppet's shells made (0x1005DA00(2)),
    // +0x380 set and +0x374 too unless the clip is full (0x1005D3E0), all hidden (0x1005E5E0(0))
    puppetsSetup();

    throwableShown_ = true;  // 0x10052CC0
    autoRefireArmed_ = false;
    continuousInstance_ = -1;
    bindInstances_[0] = bindInstances_[1] = -1;  // +0x660 / +0x664: forgotten, not stopped
    continuousSoundStarted_ = false;
    heldFireArmed_ = heldFirePlaying_ = false;
    const auto* playable = owner_ ? dynamic_cast<const PlayableActor*>(owner_->playableGet()) : nullptr;
    {
        SoundInstanceList list{{0}, 0};  // 0x1000EEA0
        soundPlayAt(kSoundItemSwapIn, list, playable ? playable->object : nullptr, 0);
    }

    if (playable && playable->manager())
        holderObjectKeep();
    else
        holderObject_ = nullptr;
    crosshairArmed();
    hudStateUpdate();  // 0x10053DB0
    if (playable && playable->player() && !playable->remoteBody())
        if (Inventory* inventory = playable->inventory()) inventory->equip(m_WeaponType);  // 0x1024A7E0
    controlSet(true, !owner_ || (playable && playable->weaponInUse() == this));
    if (m_WeaponType == kWeaponTypeMolotov) {
        Entity::playSound(kSoundItemHeldFireIgnition, heldFireTail_, -1, -1, 0);  // 0x10052CC0, before the loop
        heldFireArmed_ = true;
    }

    if (m_WeaponType == kWeaponTypeDoubleBarrelShotgun)
        if (Weapon_Puppet* cartridgeHolder = cartridgePuppet()) {
            cartridgeHolder->cartridges(2);
            cartridgeHolder->cartridgesShownSet(clip_ == clipCapacity_);
            cartridgeHolder->cartridgesRender(false);
        }
}

void Weapon_Entity::readyEnter() {
    // vt+0xF4 = 0x10053F50: the shot done (+0x610); the weapon puppet's action: 5 with an empty clip
    // when it has it, else 0, played when it has it (vt+0x128 with 0, 0, 0)
    shotDone_ = true;
    puppetAction_ = kActionIdle;
    Puppet* heldPuppet = puppet_;
    if (clipEmpty()) {
        puppetAction_ = kActionIdleEmpty;
        if (!(heldPuppet && heldPuppet->hasAction(kActionIdleEmpty, false))) puppetAction_ = kActionIdle;
    }

    if (heldPuppet && heldPuppet->hasAction(puppetAction_, false))
        heldPuppet->playAction(puppetAction_, false, false, 0);
}

void Weapon_Entity::readyUpdate() {
    // vt+0xF0 = 0x10053F10: with an empty clip and the auto reload (+0x281, +0x282), event 0xE.
    // [I] The reload isn't mirrored (the hand-to-hand weapons' clips are never empty)
}

void Weapon_Entity::disarmingEnter() {
    // vt+0xF8 = 0x10059120: the HUD's crosshair (crosshairDisarmed); +0x5A8 set (1, as the arming's
    // 0x10052CC0: only the interrupted throw's 0x1025E690 clears it); hidden and not applied (vt+0x54 with 0, 0); type 0xF: its puppet's shells
    // destroyed (0x1005DA00(3)); event 6 queued
    throwableShown_ = true;  // 0x10059120 (0x1005918C)
    crosshairDisarmed();
    controlSet(false, false);
    heldFireStop();
    if (m_WeaponType == kWeaponTypeDoubleBarrelShotgun)
        if (Weapon_Puppet* cartridgeHolder = cartridgePuppet()) cartridgeHolder->cartridges(3);
    machine_.post(kEventHolster);
}

void Weapon_Entity::heldFireStop() {
    // 0x10059120 / 0x10051F40: only a loop that was started takes this path.
    if (m_WeaponType != kWeaponTypeMolotov || !heldFirePlaying_) return;
    if (puppet_) soundListStop(heldFireSound_);  // 0x1025C080 -> 0x10274FF0
    Entity::playSound(kSoundItemHeldFireIgnition, heldFireTail_, -1, -1, 0);
    heldFireArmed_ = heldFirePlaying_ = false;
}

void Weapon_Entity::dryClick() {
    SoundInstanceList list{{0}, 0};
    soundPlay(kSoundItemDryClick, list, 0);
}

void Weapon_Entity::shotUpdate() {
    // 0x10059050: once after the shot's start (+0x4CD), with a clip: event 0xB when the attack
    // charges (m_Charging_Duration > 0), else 0xC. An empty clip: the dry click (vt+0x98 with the
    // weapon puppet's item 6, into a list of its own), then event 0xE (the reload's wait) with
    // m_HaveAutoReload_Allowed, else 9
    if (!shotStarted_) return;
    shotStarted_ = false;
    if (clipEmpty()) {
        dryClick();
        machine_.dispatch(m_HaveAutoReload_Allowed ? kEventReloadWait : kEventReady);
        return;
    }

    machine_.dispatch(0.0f < attack_->chargingDuration ? kEventCharge : kEventShoot);
}

void Weapon_Entity::chargingUpdate(f32 dt) {
    // 0x10051100: the charge's time (+0x614); past m_Charging_Duration, event 0xC queued
    chargingTime_ = chargingTime_ + dt;
    if (attack_->chargingDuration <= chargingTime_ && chargingTime_ != attack_->chargingDuration)
        machine_.post(kEventShoot);
}

bool Weapon_Entity::ownerRemote() const {
    const auto* playable = owner_ ? dynamic_cast<const PlayableActor*>(owner_->playableGet()) : nullptr;

    return playable && playable->remoteBody();
}

void Weapon_Entity::shoot(i32 index, Gear::Vec3 pos, Gear::Vec3 dir) {
    // 0x10051190
    attack_ = &attack(index);  // vt+0x110
    attackIndex_ = index;
    distanceMax_ =
        attack_->damageCoefByDistance ? g_AIFunctionTable->MTH_FloatCurveMaxXGet(attack_->damageCoefByDistance) : 1.0f;
    shotPos_ = pos;
    shotDir_ = dir;

    // (+0x5E8, m_Crosshair_Shoot's last x: no reader, not kept.) With an owner, its puppet's
    // kind-0 object kept (+0x4D0)
    if (owner_) holderObjectKeep();
    machine_.dispatch(kEventShot);
}

void Weapon_Entity::matrixUpdate() {
    // 0x10057500: with a weapon puppet, 0x1005ED50; else the entity's object's
    if (!puppet_) {
        object->matrixGetM44(&matrix_);
        return;
    }

    puppetMatrixGet(matrix_);
}

void Weapon_Entity::puppetMatrixGet(Gear::Mat4& matrix) const {
    // 0x1005ED50: without a skeleton, its object's matrix; with one and its type's bone (+0x360's),
    // that bone's world matrix (0x10273E30: SKL_GlobalGet, or the object's matrix without the bone)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* skeleton = puppet_->skeleton();
    if (!skeleton) {
        puppet_->object->matrixGetM44(&matrix);
        return;
    }

    if (boneHash_ == u32(-1) || ai.SKL_BoneExists(skeleton, boneHash_) == 0) return;
    ai.SKL_GlobalGet(skeleton, boneHash_, &matrix);
}

OBJ* Weapon_Entity::effectTemplate() const {
    // m_Effect_Obj's object. [I] The kit world _kit_projectiles_effects isn't loaded: its template
    // read on demand, as the weapons' (T37 (11))
    return m_Effect_Obj ? g_ai_EngineInterface->objectGet(m_Effect_Obj) : nullptr;
}

void Weapon_Entity::pafRecordsFrom(const WeaponHits& hits) {
    // 0x100508F0: the records emptied (room for 12 at least), the weapon object's position
    const Gear::Vec3 here = object->posGet();
    pafRecords_.clear();
    auto distance = [&](Gear::Vec3 point) {
        const f32 dx = here.x - point.x;
        const f32 dy = here.y - point.y;
        const f32 dz = here.z - point.z;

        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };

    for (const WeaponHit& hit : hits) {
        // Its environment's records (0x1004ED10 with no entity: the material's byte sign-extended,
        // the order its +0x1C)
        for (const HitEnvironment& environment : hit.environment) {
            WeaponPafRecord record;
            record.position = environment.position;
            record.normal = environment.normal;
            record.material = u32(i32(i8(environment.material)));
            record.distance = distance(environment.position);
            record.order = environment.order;
            pafRecords_.push_back(record);
        }

        // Its entity's body parts, each at its body's position plus its offset (0x1025C0A0), with
        // its material, normal and order (+0x20)
        Entity* entity = hit.entity.get();  // 0x1025C190
        if (!entity) continue;
        for (const DamageInfoBodyPart& part : hit.parts) {
            WeaponPafRecord record;
            record.entity = entity;
            record.part = part;
            record.material = part.material;
            record.normal = part.normal;
            record.position = bodyPartPosition(*entity, part);
            record.distance = distance(record.position);
            record.order = part.count;

            // +0x4C: its entity's object's reference (the object's vt+0x14)
            record.objectRef = entity->object ? g_AIFunctionTable->OBJ_ObjRefGet(entity->object) : nullptr;
            pafRecords_.push_back(record);
        }
    }
}

void Weapon_Entity::shootingEnter(f32 dt) {
    // 0x10055620: +0x610, +0x4C0 cleared; the shot's timer (+0x6A4) = fmod(the attack's skip timer)
    // + dt; (the DRC's part, [I] none); unless the primary attack is continuous (+0x1C8), the
    // weapon's sound item 0 (vt+0x98 into a list of its own: the fire-arms' shot; the hand-to-hand
    // weapons' kits have no item 0; a continuous gun's shot is its loop, 0x100550F0); then for every
    // shot, continuous or not, the pad's rumble m_Rumble_Shoot (0x100557AF); the weapon
    // puppet's action 1, or 6 (LastShoot) for the clip's last round with m_HaveLastShootAnimation
    // (+0x47C), played when it has it (0x10272F90, vt+0x128; with the firing speed perk at its
    // m_Firing_AnimationSpeed), the cartridge's timers (+0x4BC, +0x4C0) reset
    shotDone_ = false;

    // The DRC's part: a gun with the sniper's application of type 0x12 (the Remington) starts the
    // view's kick when the sniper is shown (application 7, 0x102AABF0; its +0xD0 bit 4, mode 1)
    if (m_DRC_HaveAimApplication && m_WeaponType == kWeaponTypeRemington && !ownerRemote())
        if (const DRCManager* drc = DRCManager::instance())
            if (APPAim* sniper = dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kSniper))) sniper->recoilStart();

    // ([I] _CIfmod's operands: the timer left, by the skip timer)
    shotTimer_ = std::fmod(shotTimer_, attack_->shootAnimTimerBeforeSkip) + dt;
    if (!attackPrimary_.shootIsContinue) {
        SoundInstanceList list{{0}, 0};
        soundPlay(kSoundItemShot, list, 0);
    }

    if (!ownerRemote())
        PadRumble::queue(rumbleShoot_);  // 0x10055620 -> 0x102BE6B0 (0x100557AF), outside the test above
    const auto* heldPuppet = dynamic_cast<const Weapon_Puppet*>(puppet_);
    puppetAction_ =
        ammunition() == 1 && heldPuppet && heldPuppet->haveLastShootAnimation() ? kActionLastShoot : kActionShoot;
    if (puppet_ && puppet_->hasAction(puppetAction_, false)) {
        puppet_->playAction(puppetAction_, false, false, 0);

        // The firing speed perk (+0x3F8 can be had, and +0x3FC on or +0x3D4 forced): the action's
        // speed m_Firing_AnimationSpeed (+0x1B8, 0x102735D0 on the puppet with +0x47C)
        const P::Entry& firingSpeed = m_MyWeaponPerk.perks[P::kFiringSpeed];
        if (firingSpeed.canHave != 0 && (firingSpeed.onWeapon || m_MyWeaponPerk.forceUpgrade))
            puppet_->actions().speedSet(puppetAction_, attackPrimary_.firingAnimationSpeed);
        cartridgeTimer_ = 0.0f;
    }

    cartridgeEjected_ = false;
    cartridgeStopped_ = false;

    // 0x10055620: planted traps use the ground ray, other weapons dispatch the press's pafs.
    if (m_WeaponType == kWeaponTypeTrapA || m_WeaponType == kWeaponTypeMineTrap) {
        trapPlace();
    } else {
        for (size_t i = 0; i < pafRecords_.size(); i++)
            if (pafSend(pafRecords_[i]) && i == 0) shotCounted();
    }

    if (m_ComputePafOnShoot) {
        press_.records = pafRecords_;  // (tools)
        press_.shot = true;
        pressRecord(press_);
    }

    if (autoRefire_) autoRefireArmed_ = true;  // +0x4B8 → +0x4B9
    shotEntities_.clear();  // +0x598

    // The crosshair's kick (+0x5F8 = 0, +0x5F9 = 1, 0x10055E5F); (the weapon puppet's
    // vt+0x1A0(0): the muzzle flash below)
    crosshairKickStarted_ = false;
    crosshairKick_ = true;
    if (Weapon_Puppet* flashPuppet = dynamic_cast<Weapon_Puppet*>(puppet_))
        flashPuppet->muzzleFlash(boneHash_, m_WeaponType);

    // The shot's stimuli (+0x694: the init's copy of m_ListStimulus_AtShoot, none for a weapon that
    // can have the silencer, 0x10054F80) at the weapon's object (0x10295490 with each)
    for (const Stimulus& stimulus : stimuliAtShootNow_) stimulusEmit(object->posGet(), stimulus);
    // (0x102E1170 / 0x102E1280: the statistics' shots, [I] not mirrored)
}

void Weapon_Entity::shootingUpdate(f32 dt) {
    // 0x10055320. vt+0x164 does nothing; the cartridge effect ejects at its puppet bone after
    // m_Cartridge_DelayBeforeEjecting (0x1005D7C0 / 0x1005D8F0).
    if (m_WeaponType != kWeaponTypeDoubleBarrelShotgun) {
        if (Weapon_Puppet* heldPuppet = dynamic_cast<Weapon_Puppet*>(puppet_)) {
            if (!cartridgeEjected_ && heldPuppet->casingDelay() <= cartridgeTimer_) {
                heldPuppet->casingEject(ejectBoneHash_, m_WeaponType);  // 0x1005D7C0
                cartridgeEjected_ = true;
            } else if (cartridgeEjected_ && !cartridgeStopped_ &&
                       heldPuppet->casingDelay() * kCasingStopDelayFactor <= cartridgeTimer_) {
                heldPuppet->casingStop();  // 0x1005D8F0
                cartridgeStopped_ = true;
            }
        }
    }

    cartridgeTimer_ = cartridgeTimer_ + dt;

    // The hits this update (vt+0x148): into the paf records (0x100508F0); each record whose entity
    // this shot hasn't reached yet gets its paf (vt+0x10C); the first record's counted paf counts
    // the shot (0x10058F90) and the rumble (m_Rumble_Paf); its entity joins the shot's
    WeaponHits hits;
    if (shotHits(hits)) {
        pafRecordsFrom(hits);
        for (size_t i = 0; i < pafRecords_.size(); i++) {
            const WeaponPafRecord& record = pafRecords_[i];
            if (std::find(shotEntities_.begin(), shotEntities_.end(), record.entity) != shotEntities_.end()) continue;
            if (pafSend(record) && i == 0) {
                shotCounted();
                if (!ownerRemote()) PadRumble::queue(rumblePaf_);  // 0x10055320 -> 0x102BE6B0
            }

            if (record.entity) shotEntities_.push_back(record.entity);
        }
    }

    // The shot's end: with a skip timer (m_ShootAnimTimer_BeforeSkip ≥ 0) once it passes, else once
    // the weapon puppet's action has played (0x10273350); event 0xD with m_HaveReload_AfterShoot,
    // else 9
    bool end = false;
    if (0.0f <= attack_->shootAnimTimerBeforeSkip) {
        shotTimer_ = dt + shotTimer_;
        end = !(shotTimer_ <= attack_->shootAnimTimerBeforeSkip);
    } else {
        end = !puppet_ || puppet_->actions().notPlaying(puppetAction_);
    }

    if (!end) return;
    shotDone_ = true;
    machine_.dispatch(m_HaveReload_AfterShoot ? kEventReload : kEventReady);
}

void Weapon_Entity::shootingExit() {
    // 0x10055F40: the planted object's AI_Trap, vt+0x134(0), then release the reference.
    if (OBJ* placed = placedTrap_ ? g_AIFunctionTable->SCR_ObjRefResolve(placedTrap_) : nullptr)
        if (auto* trap = instanceOf<AI_Trap>(placed)) trap->activate();
    placedTrap_ = nullptr;
}

void Weapon_Entity::shotCounted() {
    // 0x10058F90: +0x58C; a clip that isn't endless loses one (+0x4B4) and, when it's its owner's
    // game player's actor's weapon in use, the inventory's equipped slot too (0x1024A2E0,
    // docs/gameplay/inventory.md 5); the HUD's reload state (0x10053DB0)
    successfulShots_++;
    if (!ammoCheat() && clipCapacity_ != -1) {  // (no round is taken with the unlimited ammunition)
        clip_ = clip_ - 1 < 0 ? -1 : clip_ - 1;
        if (PlayableActor* playable = owner_ ? dynamic_cast<PlayableActor*>(owner_->playableGet()) : nullptr;
            playable && playable->player() && !playable->remoteBody() && playable->weaponInUse() == this)
            if (Inventory* inventory = playable->inventory()) inventory->shotTaken();
    }

    hudStateUpdate();
}

bool Weapon_Entity::pafSend(const WeaponPafRecord& record) {
    // 0x10051F40 (the shot's position +0x554, the record's): the start S, the aim's origin (+0x544)
    // when the record is within 1 m of the shot's position, else the weapon puppet's bone for its
    // type (0x1005ED50: the muzzle); the direction (+0x5BC) S → the record, normalised, or the
    // entity object's sight when every component is within 1e-3
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 from = shotPos_;
    const Gear::Vec3 to = record.position;
    const bool close =
        (to.y - from.y) * (to.y - from.y) + (to.x - from.x) * (to.x - from.x) + (to.z - from.z) * (to.z - from.z) <=
        kPafAimOriginRangeSquared;
    Gear::Vec3 start;

    if (close) {
        start = {aim_.m[12], aim_.m[13], aim_.m[14]};
    } else {
        Gear::Mat4 muzzleMatrix = Gear::Mat4::identity();  // ([I] the DLL's local is left unset without the bone)
        if (puppet_) puppetMatrixGet(muzzleMatrix);
        start = {muzzleMatrix.m[12], muzzleMatrix.m[13], muzzleMatrix.m[14]};
    }

    bulletDir_ = {to.x - start.x, to.y - start.y, to.z - start.z};
    if (kBulletDirectionEpsilon < std::fabs(bulletDir_.x) || kBulletDirectionEpsilon < std::fabs(bulletDir_.y) ||
        kBulletDirectionEpsilon < std::fabs(bulletDir_.z)) {
        const f32 inverseLength =
            1.0f / std::sqrt(bulletDir_.y * bulletDir_.y + bulletDir_.x * bulletDir_.x + bulletDir_.z * bulletDir_.z);
        bulletDir_ = {bulletDir_.x * inverseLength, bulletDir_.y * inverseLength, bulletDir_.z * inverseLength};
    } else {
        bulletDir_ = object->sightGet();
    }

    // With m_Projectile_Obj ([I] its template read on demand: T37 (11)): the template moved to S
    // (its vt+0x1C), a copy there (OBJ_DuplicatePosSet) given the entity object's sight and banking
    // (vt+0x30), applied, rendered unless close, and launched (its AI's vt+0x80, 0x10045260). (Type
    // 0x52 then stops its held fire loop, +0x691.)
    OBJ* projectileTemplate = m_Projectile_Obj ? g_ai_EngineInterface->objectGet(m_Projectile_Obj) : nullptr;
    if (projectileTemplate) {
        projectileTemplate->posSet(&start);
        OBJ* projectileObject = ai.OBJ_DuplicatePosSet(projectileTemplate, &start);
        if (projectileObject) {
            const Gear::Vec3 sight = object->sightGet();
            const Gear::Vec3 banking = object->bankingGet();
            projectileObject->sightBankingSet(&sight, &banking);
            Projectile_Base* projectile = instanceOf<Projectile_Base>(projectileObject);  // 0x1003B4F0
            ai.OBJ_ControlApplySet(projectileObject, 1);
            ai.OBJ_ControlRenderSet(projectileObject, close ? 0 : 1);
            if (projectile) projectile->launch(*this, record);
            heldFireStop();  // 0x10051F40: the flame belongs to the projectile now
            // Ours (co-op, docs/after-finishing/coop.md 12.23): a local player's throw is told to the other machines
            if (projectile) CoopLink::throwSend(*this, *projectile, start, record);
        }
    }

    return true;
}

OBJ* Weapon_Entity::coopProjectileLaunch(const Gear::Vec3& start, const Gear::Vec3& sight, const Gear::Vec3& banking,
                                         const Gear::Vec3& velocity, const WeaponPafRecord& record) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* projectileTemplate = m_Projectile_Obj ? g_ai_EngineInterface->objectGet(m_Projectile_Obj) : nullptr;
    if (!projectileTemplate) return nullptr;

    projectileTemplate->posSet(&start);
    OBJ* projectileObject = ai.OBJ_DuplicatePosSet(projectileTemplate, &start);
    if (!projectileObject) return nullptr;

    projectileObject->sightBankingSet(&sight, &banking);
    Projectile_Base* projectile = instanceOf<Projectile_Base>(projectileObject);
    ai.OBJ_ControlApplySet(projectileObject, 1);
    ai.OBJ_ControlRenderSet(projectileObject, 1);
    if (projectile) {
        projectile->launch(*this, record);
        projectile->launchVelocitySet(velocity);
    }
    heldFireStop();
    return projectileObject;
}

bool Weapon_Entity::chainReady() const {
    // 0x100510A0: an owner whose puppet's signal list 6003 is live (0x1025BE20: +0xBC vt+0x64), or
    // the primary attack's m_ShootAnimTimer_BeforeSkip (+0x1B0) ≥ 0 and the shot's timer past it
    if (owner_ && owner_->puppet() && owner_->puppet()->signalNow(kSignalListShotChain)) return true;
    if (0.0f <= attackPrimary_.shootAnimTimerBeforeSkip) return attackPrimary_.shootAnimTimerBeforeSkip <= shotTimer_;

    return false;
}

bool Weapon_Entity::bindSoundPlay(i32 item, SoundInstanceList& list, OBJ* at) {
    // 0x10053020 / 0x100531C0: items 0, 1 and 3 while the continuous loop (+0x630) isn't running
    if (!(item == kSoundItemShot || item == kSoundItemShotFiringSpeed || item == kSoundItemBindOther) ||
        continuousSoundStarted_)
        return false;
    const AIManager* aiManager = AIManager::instance();
    const SoundManager* sounds = aiManager ? aiManager->sound() : nullptr;
    auto* heldPuppet = dynamic_cast<Weapon_Puppet*>(puppet_);
    i32 first = 0;
    i32 second = 0;  // (the DLL's locals start 0)

    if (!sounds || !heldPuppet || sounds->weaponBindAreas(first, second) == -1) return false;
    const f32 progression = sounds->progression();  // the manager's +0x84
    const i32 secondItem = SoundManager::areaClass(second) + kSoundItemBindBase;
    const i32 firstItem = SoundManager::areaClass(first) + kSoundItemBindBase;

    auto play = [&](i32 bindItem) {
        // 0x1005EDB0 / 0x1005EDE0: the kit's play straight into the list, no switch value
        return at ? heldPuppet->playSoundDirectAt(bindItem, list, at, -1, -1, 0)
                  : heldPuppet->playSoundDirect(bindItem, list, -1, -1, 0);
    };

    bindInstances_[0] = play(secondItem);
    g_AIFunctionTable->SND_InstanceParamSet(bindInstances_[0], kBindProgressionParameter, progression);
    bindInstances_[1] = play(firstItem);
    g_AIFunctionTable->SND_InstanceParamSet(bindInstances_[1], kBindProgressionParameter, 1.0f - progression);

    return true;
}

void Weapon_Entity::soundPlay(i32 item, SoundInstanceList& list, i32 kitRank) {
    // vt+0x98 (0x10053020), with a weapon puppet (+0xBC): (items 0, 1 and 3, unless the continuous
    // loop +0x630: in a sound field's bind, the two sides' items 11 + class, bindSoundPlay)
    // the switch's value at the weapon's object (the sound manager's 0x102A46C0); not continuous
    // (the primary attack's m_ShootIsContinue, +0x1C8): the item on the puppet's kit with switch
    // variable 3 (0x10274DE0); continuous: the weapon puppet's direct play (0x1005EDB0), its
    // instance kept (+0x65C): a continuous gun's dry click (item 6, 0x10059050) plays here
    if (!puppet_) return;
    if (bindSoundPlay(item, list, nullptr)) return;
    const AIManager* aiManager = AIManager::instance();
    const SoundManager* sounds = aiManager ? aiManager->sound() : nullptr;
    const i32 switchValue = sounds ? sounds->weaponSwitchValue(object->posGet()) : 0;

    if (!attackPrimary_.shootIsContinue) {
        puppet_->playSound(item, list, kSwitchVariableWeapon, switchValue, kitRank);
        return;
    }

    if (auto* heldPuppet = dynamic_cast<Weapon_Puppet*>(puppet_))
        continuousInstance_ = heldPuppet->playSoundDirect(item, list, kSwitchVariableWeapon, switchValue, kitRank);
}

void Weapon_Entity::swapOutSound() {
    // 0x100DD480: vt+0x98(5, a list of its own (0x1000EEA0), −1, −1, 0)
    SoundInstanceList list{{0}, 0};
    soundPlay(kSoundItemSwapOut, list, 0);
}

void Weapon_Entity::soundPlayAt(i32 item, SoundInstanceList& list, OBJ* at, i32 kitRank) {
    // vt+0x94 (0x100531C0), with a weapon puppet (+0xBC): (items 0, 1 and 3 without +0x630: the
    // binds' cross-fade, 0x102A4800 → 0x1005EDE0 into +0x660 / +0x664, bindSoundPlay)
    // the switch's value at the weapon's object (0x102A46C0); a continuous primary attack (+0x1C8):
    // weapon types 0x13, 0xC, 0x14, 0xB with at most one round (0x100533B0) +0x65C = −1 and on to the
    // puppet's play at `at`, the others (and those with more) the direct play (0x1005EDB0) into
    // +0x65C; not continuous: the puppet's play at `at` (0x10274E90)
    if (!puppet_) return;
    if (bindSoundPlay(item, list, at)) return;
    const AIManager* aiManager = AIManager::instance();
    const SoundManager* sounds = aiManager ? aiManager->sound() : nullptr;
    const i32 switchValue = sounds ? sounds->weaponSwitchValue(object->posGet()) : 0;

    if (attackPrimary_.shootIsContinue) {
        // Weapon types 0x13, 0xC, 0x14, 0xB: the guns whose fire is a loop that needs more than one round (0x100533B0).
        // (Written out in both places: a shared helper compiles to other instructions.)
        const bool automatic = m_WeaponType == kWeaponTypeAk47 || m_WeaponType == kWeaponTypeMp5 ||
                               m_WeaponType == kWeaponTypeSa80 || m_WeaponType == kWeaponTypeUmp45;
        if (!automatic || 1 < ammunition()) {
            if (auto* heldPuppet = dynamic_cast<Weapon_Puppet*>(puppet_))
                continuousInstance_ =
                    heldPuppet->playSoundDirect(item, list, kSwitchVariableWeapon, switchValue, kitRank);
            return;
        }

        continuousInstance_ = -1;
    }

    puppet_->playSoundAt(item, list, at, kSwitchVariableWeapon, switchValue, kitRank);
}

void Weapon_Entity::continuousSound(bool start) {
    // 0x100550F0: weapon types 0x13, 0xC, 0x14, 0xB loop only with more than one round (0x100533B0),
    // and one round left sets +0x630 (so a start with it stops instead); a start (`start`, the clip
    // not empty) with +0x630 clear and the loop allowed sets it and plays item 0 (vt+0x94 into +0x648
    // at the weapon's object; item 1 with the firing speed perk, +0x3F8 can be had and +0x3FC on, or
    // +0x3D4 forced);
    // otherwise, with +0x630 set: cleared, +0x65C's instance stopped (SND_InstanceStop) and −1, the
    // loop's list stopped (0x1025C080 → the puppet's 0x10274FF0 → 0x1003A440), the binds' +0x660 /
    // +0x664 stopped ([I] never played here)
    bool loop = true;
    if (m_WeaponType == kWeaponTypeAk47 || m_WeaponType == kWeaponTypeMp5 || m_WeaponType == kWeaponTypeSa80 ||
        m_WeaponType == kWeaponTypeUmp45) {
        loop = 1 < ammunition();
        if (ammunition() == 1) continuousSoundStarted_ = true;
    }

    if (start && !clipEmpty() && !continuousSoundStarted_) {
        if (!loop) return;
        continuousSoundStarted_ = true;
        soundPlayAt(m_MyWeaponPerk.statActive(P::kFiringSpeed) ? kSoundItemShotFiringSpeed : kSoundItemShot,
                    continuousSound_, object, 0);

        return;
    }

    if (!continuousSoundStarted_) return;
    continuousSoundStarted_ = false;
    if (continuousInstance_ != -1) {
        g_AIFunctionTable->SND_InstanceStop(continuousInstance_);
        continuousInstance_ = -1;
    }

    if (puppet_) soundListStop(continuousSound_);
    for (i32& instance : bindInstances_) {  // +0x660, +0x664: a door's shot, if one is playing
        if (instance == -1) continue;
        g_AIFunctionTable->SND_InstanceStop(instance);
        instance = -1;
    }
}

void Weapon_Entity::critical(Gear::Vec3 pos, f32* bonus) const {
    // 0x10053AA0
    if (!m_HeadShot_Proba) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 origin{aim_.m[12], aim_.m[13], aim_.m[14]};
    const f32 dx = pos.x - origin.x;
    const f32 dy = pos.y - origin.y;
    const f32 dz = pos.z - origin.z;
    const f32 distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    const f32 percent = ai.MTH_FloatCurve(m_HeadShot_Proba, distance);

    if (!(distance <= ai.MTH_FloatCurveMaxXGet(m_HeadShot_Proba))) return;
    const f32 roll = g_zd_RandomTable.next() * 100.0f;
    if ((0.0f < roll && roll <= percent) || m_WeaponType == kWeaponTypeCrossbow || criticalRollForced)
        *bonus = kCriticalBonus;  // 0x47C34FF3
}

std::vector<Weapon_Entity::Stimulus> Weapon_Entity::stimuliTake() {
    std::vector<Stimulus> taken = std::move(stimuliEmitted());
    stimuliEmitted().clear();
    return taken;
}

}  // namespace Rabbids
