// rabbids::Weapon_Entity's reload: the reserve and the clip's state, the HUD's reload state and the
// owner's RELOAD prompt it refreshes, the reload's state 0xE and the transfer of rounds from the
// reserve into the clip. The debug menu's unlimited ammunition (DAT_10379DEC +0x40 with the
// universe's m_CheatMode_AmmoUnlimited, off in retail) is taken as off, as everywhere here.
// docs/gameplay/firearms.md 6; what isn't mirrored: docs/deviations.md T48 (6).
#include "rabbids/weapons/weapon_entity.h"

#include "rabbids/managers/game_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/weapons/weapon_puppet.h"

namespace rabbids {

namespace {
PlayableActor* playableOf(Entity* owner) {
    // The owner (+0x56C), its game player's (+0x328) actor (+0x44), the playable (vt+0x12C). [I]
    // The game player's actor is the owner itself here
    return owner ? dynamic_cast<PlayableActor*>(owner->zd_PlayableGet()) : nullptr;
}
}  // namespace

i32 Weapon_Entity::reserve() const {
    // 0x100533F0: −1 for an endless clip; 0 without an owner; else the owner's inventory's count of
    // its type's ammunition (Inventory 0x1024A590(m_WeaponType)). [I] The inventory isn't mirrored
    // (package 6): the tools' stand-in reserve (PlayableActor::zd_Reserve)
    if (clipCapacity_ == -1) return -1;
    const PlayableActor* pa = playableOf(owner_);
    return pa ? pa->zd_Reserve(weaponType_) : 0;
}

bool Weapon_Entity::clipFull() const {
    // 0x100541A0
    return clip_ == clipCapacity_;
}

bool Weapon_Entity::reloadWarning() const {
    // 0x10054210: a clip of one round empty; else a reserve and the clip's share at most
    // m_Reload_PercentRemainingForWarning (+0x288)
    if (clipCapacity_ < 2) return clipCapacity_ == 1 && clip_ == 0;
    if (clip_ < 0 || reserve() == 0) return false;
    return f32(ammunition()) / f32(clipCapacity_) <= reloadPercentWarning_;  // 0x100533B0
}

void Weapon_Entity::hudStateUpdate() {
    // 0x10053DB0: when it's its owner's game player's actor's weapon in use and the HUD exists, the
    // actor's blocking flags: 1 (no reserve) and 0x40 (the clip full) set or cleared, then the
    // RELOAD prompt refreshed (0x100E6330). (+0x18's reference test, and the versus mode's part:
    // [I] taken as passing / off)
    PlayableActor* pa = playableOf(owner_);
    if (!pa || !pa->player() || pa->weaponInUse() != this || !zd_GameHud()) return;
    const i32 r = reserve();
    u32 set = r == 0 ? 1u : 0u, clear = r != 0 ? 1u : 0u;
    if (clipFull())
        set |= 0x40;
    else
        clear |= 0x40;
    pa->weaponFlagsSet(set);      // 0x100594B0
    pa->weaponFlagsClear(clear);  // 0x100594F0
    pa->reloadPromptUpdate();     // 0x100E6330
}

void Weapon_Entity::transfer(bool rumble) {
    // 0x100560E0: (with `rumble`, the pad's m_Rumble_Reload: [I] no pad) an infinite reserve
    // (m_Projectile_ReserveCapacity −1) fills the clip; else the rounds missing, at most the
    // reserve's, when there's one; the owner's inventory loses what the clip gained (0x1024A630:
    // the tools' stand-in reserve here), its blocking flag 0x10 cleared (the prompt refreshed); with
    // `rumble`, the HUD's state
    const i32 before = clip_;
    if (reserveCapacity_ == -1) {
        if (clipCapacity_ != -1) clip_ = clipCapacity_;
    } else {
        i32 n = clipCapacity_ - clip_;
        const i32 r = reserve();
        if (r < n) n = r;
        if (0 < r && clipCapacity_ != -1) clip_ = clip_ + n < clipCapacity_ ? clip_ + n : clipCapacity_;
    }
    if (PlayableActor* pa = playableOf(owner_); pa && pa->player()) {
        pa->zd_ReserveTake(weaponType_, clip_ - before);
        pa->weaponFlagsClear(0x10);
    }
    if (rumble) hudStateUpdate();
}

AttackType& Weapon_Entity::currentAttack() {
    // +0x570: the attack the last shot took (the primary's for the fire-arms), which the reload
    // writes its length and speed into (as the DLL writes the weapon's own struct)
    return const_cast<AttackType&>(*attack_);
}

void Weapon_Entity::reloadEnter() {
    // 0x10056E20 (the state 0xE's enter): +0x4BA and +0x4BB cleared (and the shotguns' +0x6B0,
    // +0x6B4; their one-by-one branch for type 0xF: [I] not mirrored); the weapon puppet's action
    // (+0x47C) 3 Reload, 13 with the expert reload (the owner's vt+0x210 at its level), played
    // unless type 2 and when the puppet has it, at m_Reloading_AnimationSpeed (0x102735D0), which
    // also goes to the sound global 15 (SND_InstanceParamSet 0xA5); the timer (+0x618) 0; the
    // one-by-one count (+0x4C4) 0; then, not one by one, m_Reloading_Duration the weapon puppet's
    // (class 0x2EFD4EEB) action's length when it has one: its length in the data, not over the
    // speed just set (docs/known-bugs.md #72); the owner's blocking flag 0x10 (the prompt hidden)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    reloadTransferred_ = false;
    reloadTransferNow_ = false;
    PlayableActor* pa = playableOf(owner_);
    const u32 level = pa && pa->player() ? pa->player()->weaponLevel(u32(handlingCategory_)) : 0;
    puppetAction_ = pa && pa->expertReload(i32(level)) ? 0xD : 3;
    AttackType& attack = currentAttack();
    if (weaponType_ != 2 && puppet_ && puppet_->hasAction(puppetAction_, false)) {
        puppet_->playAction(puppetAction_, false, false, 0);
        puppet_->actions().speedSet(puppetAction_, attack.reloadingAnimationSpeed);
        ai.SND_InstanceParamSet(-1, 0xA5, attack.reloadingAnimationSpeed);
    }
    reloadTimer_ = 0.0f;
    reloadCount_ = 0;  // (m_Reload_OneByOne's count: [I] not mirrored, no such weapon here)
    if (!reloadOneByOne_ && 0 <= puppetAction_ && dynamic_cast<const Weapon_Puppet*>(puppet_) &&
        puppet_->hasAction(puppetAction_, false)) {
        const f32 d = puppet_->actionDuration(puppetAction_);  // 0x1025BD90
        if (0.0f < d) attack.reloadingDuration = d;
    }
    if (pa) pa->weaponFlagsSet(0x10);
}

void Weapon_Entity::reloadUpdate(f32 dt) {
    // 0x10056C60: the rounds moved once (+0x4BA) when the arms' list 1010 asked (+0x4BB), or the
    // weapon puppet's action has played, or the timer passed m_Reloading_Duration; then, played or
    // past it, back to ready (event 9), moving them first if they weren't; the timer + dt. (A
    // one-by-one reload's update, 0x10056570, and its count's rounds, +0x4C4: [I] not mirrored, no
    // such weapon here.)
    if (reloadOneByOne_) return;
    const AttackType& attack = *attack_;
    auto played = [&] { return !puppet_ || puppet_->actions().zd_NotPlaying(puppetAction_); };  // 0x1025BE80
    const bool transferNow = reloadTransferNow_ || played() || attack.reloadingDuration < reloadTimer_;
    if (transferNow && !reloadTransferred_ && reloadCount_ == 0) {
        transfer(true);
        if (PlayableActor* pa = playableOf(owner_)) pa->weaponFlagsClear(0x10);
        reloadTransferred_ = true;
    }
    if (reloadCount_ == 0 && (played() || attack.reloadingDuration < reloadTimer_)) {
        if (!reloadTransferred_) {
            transfer(true);
            if (PlayableActor* pa = playableOf(owner_)) pa->weaponFlagsClear(0x10);
        }
        reloadTransferred_ = false;
        machine_.dispatch(9);
    }
    reloadTimer_ = dt + reloadTimer_;
}

void Weapon_Entity::reloadExit() {
    // 0x10057220: +0x4BB and +0x4B9 cleared; the owner's blocking flag 0x10 cleared (the prompt
    // refreshed); (type 0xF's 0x1005E5E0: not these weapons)
    reloadTransferNow_ = false;
    autoRefireArmed_ = false;
    if (PlayableActor* pa = playableOf(owner_)) pa->weaponFlagsClear(0x10);
}

}  // namespace rabbids
