#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Flow/Cheats.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Audio/SoundPlayers.h"

// The reload of rabbids::Weapon_Entity: the reserve (the inventory's rounds of the weapon's ammunition type) and the
// clip, the transfer of rounds from the reserve into the clip, the HUD's reload state and the owner's RELOAD prompt,
// and the reload's state 0xE (enter, update, exit): the reload of a whole clip at once, the one-by-one reload
// (m_Reload_OneByOne: a round per cycle) and the special reload of the double-barrelled hunting shotgun (weapon type
// 0xF, a barrel at a time, with its shells shown and thrown out).
// Was: weapon_entity_reload.cpp, weapon_entity_special_reload.cpp.
// Specified by docs/gameplay/firearms.md 6 and 6.7, docs/gameplay/inventory.md 5, docs/deviations.md T48 (6) and
// docs/known-bugs.md #72, #78, #79.

namespace Rabbids {

// rabbids::Weapon_Entity's reload: the reserve and the clip's state, the HUD's reload state and the
// owner's RELOAD prompt it refreshes, the reload's state 0xE and the transfer of rounds from the
// reserve into the clip. The debug menu's unlimited ammunition (DAT_10379DEC +0x40 with the
// universe's m_CheatMode_AmmoUnlimited, off in retail and switched by the developer menus or
// ZD_CHEATS=ammo) reads the clip as the capacity less 1 (at least 1), the reserve as -1 and does not
// write the clip.
// docs/gameplay/firearms.md 6; what isn't mirrored: docs/deviations.md T48 (6).
namespace {

// The events of the weapon's machine (0x100514A0), as Weapon_Entity.cpp names them
constexpr i32 kEventReady = 9;
constexpr i32 kEventReloadWait = 0xE;  // the reload's state 0xE

// The weapon types (m_WeaponType: the inventory's item types, docs/gameplay/inventory.md 4.1; 0x10053510)
constexpr i32 kWeaponTypeHandgun = 1;
constexpr i32 kWeaponTypeShotgun = 2;
constexpr i32 kWeaponTypeSniper = 3;
constexpr i32 kWeaponTypeCrossbow = 4;
constexpr i32 kWeaponTypeCricketBat = 6;
constexpr i32 kWeaponTypeUnnamed8 = 8;  // [I] named by use: 0x10053510 returns it unchanged, the data names no prefab

// [I] named by its ammunition: 110, the turret's (docs/gameplay/inventory.md 4.1)
constexpr i32 kWeaponTypeTurret = 10;
constexpr i32 kWeaponTypeUmp45 = 0xB;
constexpr i32 kWeaponTypeMp5 = 0xC;
constexpr i32 kWeaponTypeDesertEagle = 0xD;
constexpr i32 kWeaponTypeP226 = 0xE;
constexpr i32 kWeaponTypeDoubleBarrelShotgun = 0xF;
constexpr i32 kWeaponTypeBenelli = 0x10;
constexpr i32 kWeaponTypeLeeEnfield = 0x11;
constexpr i32 kWeaponTypeRemington = 0x12;
constexpr i32 kWeaponTypeAk47 = 0x13;
constexpr i32 kWeaponTypeSa80 = 0x14;
constexpr i32 kWeaponTypeNailedBat = 0x15;
constexpr i32 kWeaponTypeShovel = 0x16;
constexpr i32 kWeaponTypeGrenade = 0x51;
constexpr i32 kWeaponTypeMolotov = 0x52;
constexpr i32 kWeaponTypeUnnamed53 = 0x53;  // [I] named by use: its own ammunition type (0x10053510)
constexpr i32 kWeaponTypeSniperVariant54 = 0x54;  // [I] named by its ammunition: 103, the sniper's (inventory.md 4.1)
constexpr i32 kWeaponTypeFlare = 0x55;
constexpr i32 kWeaponTypeTrapA = 0x12E;  // [I] 302 in the inventory (no pickup prefab); planted like the mine
constexpr i32 kWeaponTypeMineTrap = 0x12F;  // 303 in the inventory (docs/gameplay/inventory.md 4.1)

// The ammunition item types (101..110, docs/gameplay/inventory.md 4.1) that 0x10053510 returns
constexpr i32 kAmmunitionHandgun = 0x65;
constexpr i32 kAmmunitionShotgun = 0x66;
constexpr i32 kAmmunitionSniper = 0x67;
constexpr i32 kAmmunitionCrossbow = 0x68;
constexpr i32 kAmmunitionSubmachineGun = 0x6A;
constexpr i32 kAmmunitionAssaultRifle = 0x6B;
constexpr i32 kAmmunitionMagnum = 0x6C;
constexpr i32 kAmmunitionCarbine = 0x6D;
constexpr i32 kAmmunitionTurret = 0x6E;

// The reasons the weapon blocks its owner (PlayableActor's +0xDE8, docs/gameplay/firearms.md 6.5)
constexpr u32 kBlockNoReserve = 1;
constexpr u32 kBlockReloading = 0x10;
constexpr u32 kBlockClipFull = 0x40;

// The weapon puppet's actions (+0x47C) of a reload
constexpr i32 kActionIdle = 0;
constexpr i32 kActionReload = 3;
constexpr i32 kActionReloadEnd = 4;  // ReloadEnd, which the owner's callback plays (type 2)
constexpr i32 kActionReloadExpert = 0xD;  // 13: the reload at an expert level
constexpr i32 kActionReloadEndExpert = 0xD;  // the end's id at an expert level: the same 13 (0x10056570 tests it)

// The sound global (SND_InstanceParamSet 0x96 + 15) the reload's animation speed goes to
constexpr i64 kReloadSpeedSoundGlobal = 0xA5;

// The weapon's sound item played when a round goes into the clip (vt+0x98 into a list of its own)
constexpr i32 kSoundItemRoundIn = 2;  // [I] named by use

// A cycle of the one-by-one reload: the time into it at which the round goes in (0x10056370)
constexpr f32 kRoundInTimePump = 0.24f;  // types 2 and 0x10: the pump shotgun, the Benelli
constexpr f32 kRoundInTimeExpertAdvance = 0.05f;  // earlier by this much at an expert level

// The special reload's puppet actions (+0x47C): begin, right barrel, left barrel, end; the expert's
constexpr i32 kSpecialBegin = 9;
constexpr i32 kSpecialRight = 0xA;
constexpr i32 kSpecialLeft = 0xB;
constexpr i32 kSpecialEnd = 0xC;
constexpr i32 kSpecialBeginExpert = 0xE;
constexpr i32 kSpecialRightExpert = 0xF;
constexpr i32 kSpecialLeftExpert = 0x10;
constexpr i32 kSpecialEndExpert = 0x11;

// The holder's arms' puppet actions of the special reload, each as: the arms' own, begun from the aim, the expert's,
// the expert's from the aim (73..75 after the behaviour's 72; 76..79 from the aim; 85..92 the expert's)
struct ArmsActions {
    i32 normal;
    i32 fromAim;
    i32 expert;
    i32 fromAimExpert;
};

constexpr ArmsActions kArmsRight = {0x49, 0x4D, 0x56, 0x5A};
constexpr ArmsActions kArmsLeft = {0x4A, 0x4E, 0x57, 0x5B};
constexpr ArmsActions kArmsEnd = {0x4B, 0x4F, 0x58, 0x5C};

// The arms' 76, the begin from the aim (0x100E64C0 plays it after 48 AimToNeutre)
constexpr i32 kArmsBeginFromAim = 0x4C;

// The begin's time at which the fired shells are thrown out (0x10320594)
constexpr f32 kEjectTime = 0.58f;

// The modes of Weapon_Puppet::cartridges (0x1005DA00), as WeaponPuppetCartridges.cpp names them
constexpr i32 kCartridgesOneBarrel = 0;
constexpr i32 kCartridgesBothBarrels = 1;
constexpr i32 kCartridgesMake = 2;

PlayableActor* playableOf(Entity* owner) {
    // The owner (+0x56C), its game player's (+0x328) actor (+0x44), the playable (vt+0x12C). [I]
    // The game player's actor is the owner itself here
    return owner ? dynamic_cast<PlayableActor*>(owner->playableGet()) : nullptr;
}
}  // namespace

i32 Weapon_Entity::reserve() const {
    // 0x100533F0: −1 for an endless clip; 0 without an owner; else the owner's inventory's count of
    // its type's ammunition (Inventory 0x1024A590(m_WeaponType), docs/gameplay/inventory.md 5); -1
    // with the unlimited ammunition
    if (ammoCheat() || clipCapacity_ == -1) return -1;

    const PlayableActor* playable = playableOf(owner_);
    if (!playable) return 0;

    const Inventory* inventory = playable->inventory();

    return inventory ? inventory->ammunitionOf(m_WeaponType) : 0;
}

i32 Weapon_Entity::ammunitionOf(i32 type) {
    // 0x10053510
    switch (type) {
        case kWeaponTypeHandgun:
        case kWeaponTypeP226:
            return kAmmunitionHandgun;

        case kWeaponTypeShotgun:
        case kWeaponTypeDoubleBarrelShotgun:
        case kWeaponTypeBenelli:
            return kAmmunitionShotgun;

        case kWeaponTypeSniper:
        case kWeaponTypeSniperVariant54:
            return kAmmunitionSniper;

        case kWeaponTypeCrossbow:
            return kAmmunitionCrossbow;

        case kWeaponTypeCricketBat:
            return kWeaponTypeCricketBat;

        case kWeaponTypeUnnamed8:
            return kWeaponTypeUnnamed8;

        case kWeaponTypeTurret:
            return kAmmunitionTurret;

        case kWeaponTypeUmp45:
        case kWeaponTypeMp5:
            return kAmmunitionSubmachineGun;

        case kWeaponTypeDesertEagle:
            return kAmmunitionMagnum;

        case kWeaponTypeLeeEnfield:
        case kWeaponTypeRemington:
            return kAmmunitionCarbine;

        case kWeaponTypeAk47:
        case kWeaponTypeSa80:
            return kAmmunitionAssaultRifle;

        case kWeaponTypeNailedBat:
            return kWeaponTypeNailedBat;

        case kWeaponTypeShovel:
            return kWeaponTypeShovel;

        case kWeaponTypeGrenade:
            return kWeaponTypeGrenade;

        case kWeaponTypeMolotov:
            return kWeaponTypeMolotov;

        case kWeaponTypeUnnamed53:
            return kWeaponTypeUnnamed53;

        case kWeaponTypeFlare:
            return kWeaponTypeFlare;

        case kWeaponTypeTrapA:
            return kWeaponTypeTrapA;

        case kWeaponTypeMineTrap:
            return kWeaponTypeMineTrap;

        default:
            return -1;
    }
}

bool Weapon_Entity::ammoCheat() { return cheatAmmoUnlimited(); }

bool Weapon_Entity::clipFull() const {
    // 0x100541A0 (with the unlimited ammunition the capacity less 1, at least 1, against the capacity)
    return ammunition() == clipCapacity_;
}

bool Weapon_Entity::reloadWarning() const {
    // 0x10054210: a clip of one round empty; else a reserve and the clip's share at most
    // m_Reload_PercentRemainingForWarning (+0x288)
    if (clipCapacity_ < 2) return clipCapacity_ == 1 && ammunition() == 0 && !ammoCheat();
    if (ammunition() < 0 || reserve() == 0) return false;

    return f32(ammunition()) / f32(clipCapacity_) <= m_Reload_PercentRemainingForWarning;  // 0x100533B0
}

void Weapon_Entity::hudStateUpdate() {
    // 0x10053DB0: when it's its owner's game player's actor's weapon in use and the HUD exists, the
    // actor's blocking flags: 1 (no reserve) and 0x40 (the clip full) set or cleared, then the
    // RELOAD prompt refreshed (0x100E6330). (+0x18's reference test, and the versus mode's part:
    // [I] taken as passing / off)
    PlayableActor* playable = playableOf(owner_);
    if (!playable || !playable->player() || playable->remoteBody() || playable->weaponInUse() != this || !gameHud())
        return;

    const i32 reserveCount = reserve();
    u32 setBits = reserveCount == 0 ? kBlockNoReserve : 0u;
    u32 clearBits = reserveCount != 0 ? kBlockNoReserve : 0u;

    if (clipFull())
        setBits |= kBlockClipFull;
    else
        clearBits |= kBlockClipFull;

    playable->weaponFlagsSet(setBits);  // 0x100594B0
    playable->weaponFlagsClear(clearBits);  // 0x100594F0
    playable->reloadPromptUpdate();  // 0x100E6330
}

void Weapon_Entity::transfer(bool rumble) {
    // 0x100560E0: with `rumble`, the pad's m_Rumble_Reload; an infinite reserve
    // (m_Projectile_ReserveCapacity −1) fills the clip; else the rounds missing, at most the
    // reserve's, when there's one; the owner's inventory moves what the clip gained into the weapon's
    // slot (0x1024A630, docs/gameplay/inventory.md 5), its blocking flag 0x10 cleared (the prompt
    // refreshed); with `rumble`, the HUD's state
    const i32 before = clip_;

    if (ammoCheat()) {
        // 0x100560E0 writes the clip only without the unlimited ammunition
    } else if (m_Projectile_ReserveCapacity == -1) {
        if (clipCapacity_ != -1) clip_ = clipCapacity_;
    } else {
        i32 missing = clipCapacity_ - clip_;
        const i32 reserveCount = reserve();
        if (reserveCount < missing) missing = reserveCount;

        if (0 < reserveCount && clipCapacity_ != -1) {
            clip_ = clip_ + missing < clipCapacity_ ? clip_ + missing : clipCapacity_;
        }
    }

    if (PlayableActor* playable = playableOf(owner_); playable && playable->player()) {
        if (Inventory* inventory = playable->inventory()) inventory->transfer(clip_ - before);

        playable->weaponFlagsClear(kBlockReloading);
    }

    if (rumble) {
        if (!ownerRemote()) PadRumble::queue(rumbleReload_);
        hudStateUpdate();
    }
}

AttackType& Weapon_Entity::currentAttack() {
    // +0x570: the attack the last shot took (the primary's for the fire-arms), which the reload
    // writes its length and speed into (as the DLL writes the weapon's own struct)
    return const_cast<AttackType&>(*attack_);
}

bool Weapon_Entity::reloadExpert() const {
    // vt+0x210 (0x100E5C90) of the owner's playable actor at the handling level (0x1019ABE0)
    const PlayableActor* playable = playableOf(owner_);
    const u32 level = playable && playable->player() ? playable->player()->weaponLevel(u32(handlingCategory_)) : 0;

    return playable && playable->expertReload(i32(level));
}

void Weapon_Entity::reloadStart(f32 length, f32 speed) {
    // 0x100DD410 (nothing with the unlimited ammunition)
    if (ammoCheat() || clipCapacity_ == -1) return;

    AttackType& attack = currentAttack();
    if (0.0f < length) attack.reloadingDuration = length;
    attack.reloadingAnimationSpeed = speed;
    machine_.dispatch(kEventReloadWait);  // 0x100144F0
}

void Weapon_Entity::reloadRound(f32 length, f32 speed, bool end) {
    // 0x10055FB0 (nothing with the unlimited ammunition)
    if (ammoCheat() || clipCapacity_ == -1) return;

    AttackType& attack = currentAttack();
    if (0.0f < length) attack.reloadingDuration = length;
    attack.reloadingAnimationSpeed = speed;

    i32 action = reloadExpert() ? kActionReloadExpert : kActionReload;
    if (end) action = kActionReloadEnd;

    if (puppet_ && puppet_->hasAction(action, false)) {  // 0x10272F90
        puppet_->playAction(action, false, false, 0);  // vt+0x128
        puppet_->actions().speedSet(action, attack.reloadingAnimationSpeed);  // 0x102735D0
        g_AIFunctionTable->SND_InstanceParamSet(-1, kReloadSpeedSoundGlobal, attack.reloadingAnimationSpeed);
        puppetAction_ = action;  // +0x47C
    }
}

void Weapon_Entity::reloadEnter() {
    // 0x10056E20 (the state 0xE's enter): +0x4BA and +0x4BB cleared, the special reload's +0x6B0,
    // +0x6B1 and +0x6B4 too; for type 0xF its part (specialReloadEnter: the action 9, its shells),
    // else the weapon puppet's action (+0x47C) 3 Reload, 13 with the expert reload (the owner's
    // vt+0x210 at its level); played unless type 2 and when the puppet has it, at
    // m_Reloading_AnimationSpeed (0x102735D0), which also goes to the sound global 15
    // (SND_InstanceParamSet 0xA5); the timer (+0x618) 0; the one-by-one count (+0x4C4): 0, or, one
    // by one (m_Reload_OneByOne), +0x4CC cleared and the rounds missing, at most the reserve's
    // (type 0xF: the special part's count, and +0x6AC 1 when it's the clip's capacity, 0 when 1);
    // then, not one by one, m_Reloading_Duration the weapon puppet's (class 0x2EFD4EEB) action's
    // length when it has one: its length in the data, not over the speed just set
    // (docs/known-bugs.md #72); the owner's blocking flag 0x10 (the prompt hidden)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    reloadTransferred_ = false;
    reloadTransferNow_ = false;

    reloadBarrelRoundIn_ = false;
    reloadFromAim_ = false;
    reloadEjectTimer_ = 0.0f;

    PlayableActor* playable = playableOf(owner_);

    if (m_WeaponType == kWeaponTypeDoubleBarrelShotgun)
        specialReloadEnter();
    else
        puppetAction_ = reloadExpert() ? kActionReloadExpert : kActionReload;

    AttackType& attack = currentAttack();

    if (m_WeaponType != kWeaponTypeShotgun && puppet_ && puppet_->hasAction(puppetAction_, false)) {
        puppet_->playAction(puppetAction_, false, false, 0);
        puppet_->actions().speedSet(puppetAction_, attack.reloadingAnimationSpeed);
        ai.SND_InstanceParamSet(-1, kReloadSpeedSoundGlobal, attack.reloadingAnimationSpeed);
    }

    reloadTimer_ = 0.0f;

    if (!m_Reload_OneByOne) {
        reloadCount_ = 0;
    } else {
        reloadRoundIn_ = false;

        if (m_WeaponType != kWeaponTypeDoubleBarrelShotgun) {
            reloadCount_ = clipCapacity_ - ammunition();

            const i32 reserveCount = reserve();  // 0x100533F0
            if (reserveCount < reloadCount_) reloadCount_ = reserveCount;
        } else if (reloadCount_ == clipCapacity_) {
            reloadBothBarrels_ = 1;
        } else if (reloadCount_ == 1) {
            reloadBothBarrels_ = 0;
        }
    }

    if (!m_Reload_OneByOne && 0 <= puppetAction_ && dynamic_cast<const Weapon_Puppet*>(puppet_) &&
        puppet_->hasAction(puppetAction_, false)) {
        const f32 length = puppet_->actionDuration(puppetAction_);  // 0x1025BD90
        if (0.0f < length) attack.reloadingDuration = length;
    }

    if (playable) playable->weaponFlagsSet(kBlockReloading);
}

void Weapon_Entity::reloadUpdate(f32 dt) {
    // 0x10056C60: one by one, 0x10056570; else the rounds moved once (+0x4BA) when the arms' list
    // 1010 asked (+0x4BB), or the weapon puppet's action has played, or the timer passed
    // m_Reloading_Duration; then, played or past it, back to ready (event 9), moving them first if
    // they weren't; the timer + dt. (Its count's branch, +0x4C4 ≠ 0, is type 0xF's: not mirrored.)
    if (m_Reload_OneByOne) {
        reloadOneByOneUpdate(dt);
        return;
    }

    const AttackType& attack = *attack_;
    auto played = [&] { return !puppet_ || puppet_->actions().notPlaying(puppetAction_); };  // 0x1025BE80
    const bool transferNow = reloadTransferNow_ || played() || attack.reloadingDuration < reloadTimer_;

    if (transferNow && !reloadTransferred_ && reloadCount_ == 0) {
        transfer(true);
        if (PlayableActor* playable = playableOf(owner_)) playable->weaponFlagsClear(kBlockReloading);

        reloadTransferred_ = true;
    }

    if (reloadCount_ == 0 && (played() || attack.reloadingDuration < reloadTimer_)) {
        if (!reloadTransferred_) {
            transfer(true);
            if (PlayableActor* playable = playableOf(owner_)) playable->weaponFlagsClear(kBlockReloading);
        }

        reloadTransferred_ = false;
        machine_.dispatch(kEventReady);
    }

    reloadTimer_ = dt + reloadTimer_;
}

f32 Weapon_Entity::reloadRoundTime() const {
    // 0x10056370: 0.24 s into the cycle for types 2 and 0x10 (the pump shotgun, the Benelli), else
    // 0; 0.05 s earlier at an expert level
    f32 time = 0.0f;
    if (m_WeaponType == kWeaponTypeShotgun || m_WeaponType == kWeaponTypeBenelli) time = kRoundInTimePump;
    if (reloadExpert()) time = time - kRoundInTimeExpertAdvance;

    return time;
}

void Weapon_Entity::reloadRoundInsert() {
    // 0x10056400: the count less one; a round into the clip (at most its capacity); the inventory's
    // rounds the clip gained moved into the weapon's slot (0x1024A630); the HUD's state (0x10053DB0);
    // +0x4CC set; the weapon's sound item 2 (vt+0x98, into a list of its own). (The unlimited
    // ammunition: [I] off.)
    const i32 before = clip_;

    reloadCount_ = reloadCount_ - 1;
    if (!ammoCheat() && clipCapacity_ != -1) clip_ = clip_ + 1 < clipCapacity_ ? clip_ + 1 : clipCapacity_;

    if (PlayableActor* playable = playableOf(owner_); playable && playable->player()) {
        if (Inventory* inventory = playable->inventory()) inventory->transfer(clip_ - before);
    }

    hudStateUpdate();
    reloadRoundIn_ = true;

    SoundInstanceList soundList{{0}, 0};  // 0x1000EEA0
    soundPlay(kSoundItemRoundIn, soundList, 0);
}

void Weapon_Entity::reloadOneByOneUpdate(f32 dt) {
    // 0x10056570. Type 0xF: its special reload (specialReloadUpdate). The others: while rounds are
    // missing, a cycle of m_Reloading_Duration (the owner's end callback 0x100E5F50 sets it to its
    // 35 / 83's length over the speed) puts a round in (0x10056400) once its timer passes 0x10056370's
    // time (+0x4CC; the pad's m_Rumble_Reload), then starts again; with none missing or
    // no reserve left, the end: the weapon puppet's current action, once it has played, stopped
    // (vt+0x12C, then 0) while it has 4 ReloadEnd (13 expert) to wait for, which the owner's
    // callback plays (type 2); without it, stopped and event 9 queued at once; with it played, event
    // 9 queued (0x100144C0)
    if (m_WeaponType == kWeaponTypeDoubleBarrelShotgun) {
        specialReloadUpdate(dt);
        return;
    }

    if (0 < reloadCount_) {
        if (currentAttack().reloadingDuration <= reloadTimer_) {
            reloadRoundIn_ = false;
            reloadTimer_ = 0.0f;
        } else {
            if (reloadRoundTime() <= reloadTimer_ && !reloadRoundIn_) {
                reloadRoundInsert();
                if (!ownerRemote()) PadRumble::queue(rumbleReload_);  // 0x10056570 -> 0x102BE6B0
                reloadRoundIn_ = true;
            }

            reloadTimer_ = reloadTimer_ + dt;
        }

        if (0 < reloadCount_ && reserve() != 0) return;
    }

    const i32 endAction = reloadExpert() ? kActionReloadEndExpert : kActionReloadEnd;
    auto played = [&](i32 action) { return !puppet_ || puppet_->actions().notPlaying(action); };  // 0x1025BE80
    const bool hasEnd = puppet_ && puppet_->hasAction(endAction, false);  // 0x10272F90

    if (played(puppetAction_) && puppetAction_ != endAction && hasEnd) {
        puppet_->stopAction(puppetAction_);  // vt+0x12C
        puppet_->stopAction(kActionIdle);

        return;
    }

    if (!hasEnd) {
        if (puppet_) {
            puppet_->stopAction(puppetAction_);
            puppet_->stopAction(kActionIdle);
        }

        machine_.post(kEventReady);

        return;
    }

    if (puppetAction_ == endAction && puppet_->actions().notPlaying(endAction)) {
        machine_.post(kEventReady);  // 0x10273350
    }
}

void Weapon_Entity::reloadExit() {
    // 0x10057220: +0x4BB and +0x4B9 cleared; the owner's blocking flag 0x10 cleared (the prompt
    // refreshed); type 0xF: its puppet's shells hidden (0x1005E5E0(0))
    reloadTransferNow_ = false;
    autoRefireArmed_ = false;

    if (PlayableActor* playable = playableOf(owner_)) playable->weaponFlagsClear(kBlockReloading);

    if (m_WeaponType == kWeaponTypeDoubleBarrelShotgun) {
        if (Weapon_Puppet* weaponPuppet = cartridgePuppet()) weaponPuppet->cartridgesRender(false);
    }
}

// rabbids::Weapon_Entity's special reload: the double-barrelled hunting shotgun's (weapon type 0xF,
// one by one, 2 rounds) in its reload's state 0xE. Its puppet plays begin, right barrel, left barrel
// and end (9..12; 14..17 at an expert level), the holder's arms the same four (73..75 after the
// behaviour's 72; 76..79 begun from the aim; 85..92 the expert's), each barrel's round goes in on
// the arms' list 1010, and the puppet's four shells are shown and hidden around them
// (Rabbids/Weapons/WeaponPuppetCartridges.cpp). docs/gameplay/firearms.md 6.7.

Weapon_Puppet* Weapon_Entity::cartridgePuppet() const {
    // +0xBC, which the DLL takes as a Weapon_Puppet here
    return dynamic_cast<Weapon_Puppet*>(puppet_);
}

bool Weapon_Entity::puppetActionPlayed(i32 action) const {
    // 0x1025BE80: true without a puppet, else 0x10273350
    return !puppet_ || puppet_->actions().notPlaying(action);
}

void Weapon_Entity::specialReloadEnter() {
    // 0x10056E20's type-0xF part. +0x6B1 set when the owner's puppet (+0x56C's +0xBC) plays 76, the
    // begin from the aim (not its expert 89: known-bugs.md #78); the puppet's action (+0x47C) 9
    // Begin, 14 at an expert level; the count (+0x4C4) the rounds missing, or 1 when it's the weapon
    // its owner's game player's actor uses and the inventory holds one shell (0x1024A300(0x66),
    // ammunition 0x66 the shotguns');
    // with both missing the shells made where they aren't (0x1005D9A0, 0x1005DA00(2)) and set for
    // both barrels (0x1005DA00(1)), with one for one (0x1005DA00(0))
    if (owner_ && owner_->puppet() && owner_->puppet()->actions().action() == kArmsBeginFromAim) {
        reloadFromAim_ = true;
    }

    puppetAction_ = reloadExpert() ? kSpecialBeginExpert : kSpecialBegin;
    reloadCount_ = clipCapacity_ - ammunition();

    const auto* playable = owner_ ? dynamic_cast<const PlayableActor*>(owner_->playableGet()) : nullptr;
    if (playable && playable->player() && playable->weaponInUse() == this && playable->inventory() &&
        playable->inventory()->ammunitionCount(kAmmunitionShotgun) == 1) {
        reloadCount_ = 1;
    }

    Weapon_Puppet* weaponPuppet = cartridgePuppet();
    if (!weaponPuppet) return;

    if (reloadCount_ == clipCapacity_) {
        if (!weaponPuppet->cartridgesMade()) weaponPuppet->cartridges(kCartridgesMake);

        weaponPuppet->cartridges(kCartridgesBothBarrels);
    } else if (reloadCount_ == 1) {
        if (!weaponPuppet->cartridgesMade()) weaponPuppet->cartridges(kCartridgesMake);

        weaponPuppet->cartridges(kCartridgesOneBarrel);
    }
}

void Weapon_Entity::specialReloadPlay(i32 action, i32 arms, i32 armsFromAim, i32 armsExpert, i32 armsFromAimExpert) {
    // The puppet's next action (+0x47C) played (0x1025BF60 with 0, 0: vt+0x128), then the owner's
    // arms' (0x1025BF60 on the owner with 1, 0): from the aim (+0x6B1) or not, the expert's or not
    // (the owner's vt+0x210 at the handling level)
    puppetAction_ = action;
    if (puppet_) puppet_->playAction(action, false, false, 0);

    const bool expert = reloadExpert();

    // (a nested ternary: an if chain compiles to other instructions)
    const i32 armsAction = reloadFromAim_ ? (expert ? armsFromAimExpert : armsFromAim) : (expert ? armsExpert : arms);
    if (owner_ && owner_->puppet()) owner_->puppet()->playAction(armsAction, true, false, 0);
    // The double-barrel bypasses PlayableActor::reloadRoundEnded. Relay its
    // actual insert and close clips from the same clock that drives the shells.
    if (auto* player = playableOf(owner_); player && !player->remoteBody() && player->weaponInUse() == this)
        CoopLink::bodyEventSend(u8(PlayableActor::RemoteBodyEvent::ReloadRound), m_WeaponType, armsAction);
}

void Weapon_Entity::specialReloadUpdate(f32 dt) {
    // 0x10056570's type-0xF branch, each frame of the state 0xE (dt 0 when the machine's update has
    // none). While the begin plays, at 0.58 s of it the fired shells thrown out (0x1005D4C0, both
    // with +0x6AC), its timer then −1. Once it has played: the right barrel's (10 / 15), the shells
    // in hand shown (0x1005D370(1, 1)), the arms' 73 (77 from the aim; 86 / 90). Once that has
    // played with both barrels to load: +0x4BB and +0x6B0 cleared, +0x380 set (0x1005D3E0(1)), the
    // left barrel's (11 / 16), the arms' 74 (78; 87 / 91). Then once the last barrel's has played:
    // the end (12 / 17), +0x4BB and +0x6B0 cleared, +0x380 and +0x374 set (0x1005D3E0(0)), the
    // arms' 75 (79; 88 / 92), +0x6B1 cleared; nothing more that frame. Otherwise, when the arms'
    // list 1010 asked (+0x4BB) and this barrel's round isn't in (+0x6B0): a round in (0x10056400,
    // which plays the weapon's sound item 2 and refreshes the HUD's state), (the pad's
    // m_Rumble_Reload) +0x6B0 set, the sound item 2 again (vt+0x98 into a list of its
    // own: the same sound twice, known-bugs.md #79) and the HUD's state again (0x10053DB0). Else,
    // the end played: event 9 queued (0x100144C0)
    const bool expert = reloadExpert();
    const auto inBegin = [&] { return puppetAction_ == kSpecialBegin || puppetAction_ == kSpecialBeginExpert; };
    const auto inRight = [&] { return puppetAction_ == kSpecialRight || puppetAction_ == kSpecialRightExpert; };
    const auto inLeft = [&] { return puppetAction_ == kSpecialLeft || puppetAction_ == kSpecialLeftExpert; };
    Weapon_Puppet* weaponPuppet = cartridgePuppet();
    bool checkEnd = true;  // 0x1005683A, else straight to 0x1005685F

    if (inBegin() && !puppetActionPlayed(puppetAction_)) {
        if (0.0f <= reloadEjectTimer_ && kEjectTime <= reloadEjectTimer_) {
            if (weaponPuppet) weaponPuppet->cartridgesEject(reloadBothBarrels_ == 1);

            reloadEjectTimer_ = -1.0f;
        }

        reloadEjectTimer_ = reloadEjectTimer_ + dt;
    } else if (inBegin() && puppetActionPlayed(puppetAction_)) {
        const i32 action = expert ? kSpecialRightExpert : kSpecialRight;
        puppetAction_ = action;  // (+0x47C set before the shells)
        if (weaponPuppet) weaponPuppet->cartridgesShow(true, true);

        specialReloadPlay(action, kArmsRight.normal, kArmsRight.fromAim, kArmsRight.expert, kArmsRight.fromAimExpert);
    } else if (inRight() && puppetActionPlayed(puppetAction_)) {
        if (reloadBothBarrels_ == 1) {
            reloadTransferNow_ = false;
            if (weaponPuppet) weaponPuppet->cartridgesShownSet(true);

            reloadBarrelRoundIn_ = false;
            specialReloadPlay(expert ? kSpecialLeftExpert : kSpecialLeft, kArmsLeft.normal, kArmsLeft.fromAim,
                              kArmsLeft.expert, kArmsLeft.fromAimExpert);
        } else {
            checkEnd = false;
        }
    }

    const bool finished = (checkEnd && reloadBothBarrels_ == 1 && inLeft() && puppetActionPlayed(puppetAction_)) ||
                          (reloadBothBarrels_ == 0 && inRight() && puppetActionPlayed(puppetAction_));
    if (finished) {
        reloadTransferNow_ = false;
        reloadBarrelRoundIn_ = false;
        if (weaponPuppet) weaponPuppet->cartridgesShownSet(false);

        specialReloadPlay(expert ? kSpecialEndExpert : kSpecialEnd, kArmsEnd.normal, kArmsEnd.fromAim, kArmsEnd.expert,
                          kArmsEnd.fromAimExpert);
        reloadFromAim_ = false;

        return;
    }

    if (reloadTransferNow_ && !reloadBarrelRoundIn_) {
        reloadRoundInsert();
        if (!ownerRemote()) PadRumble::queue(rumbleReload_);  // 0x10056570 -> 0x102BE6B0, once per shell
        reloadBarrelRoundIn_ = true;

        SoundInstanceList soundList{{0}, 0};  // 0x1000D3F0(0, 0)
        soundPlay(kSoundItemRoundIn, soundList, 0);
        hudStateUpdate();

        return;
    }

    if ((puppetAction_ == kSpecialEnd || puppetAction_ == kSpecialEndExpert) && puppetActionPlayed(puppetAction_)) {
        machine_.post(kEventReady);
    }
}

}  // namespace Rabbids
