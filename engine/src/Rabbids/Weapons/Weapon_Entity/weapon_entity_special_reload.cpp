// rabbids::Weapon_Entity's special reload: the double-barrelled hunting shotgun's (weapon type 0xF,
// one by one, 2 rounds) in its reload's state 0xE. Its puppet plays begin, right barrel, left barrel
// and end (9..12; 14..17 at an expert level), the holder's arms the same four (73..75 after the
// behaviour's 72; 76..79 begun from the aim; 85..92 the expert's), each barrel's round goes in on
// the arms' list 1010, and the puppet's four shells are shown and hidden around them
// (Rabbids/Weapons/weapon_puppet_cartridges.cpp). docs/gameplay/firearms.md 6.7.
#include "Rabbids/Entity/entity.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Puppet/puppet.h"
#include "Rabbids/Audio/Sound/sound_kit_player.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"
#include "Rabbids/Weapons/weapon_puppet.h"

namespace rabbids {

namespace {
// The puppet's actions (+0x47C): begin, right, left, end; the expert's
constexpr i32 kBegin = 9, kRight = 0xA, kLeft = 0xB, kEnd = 0xC;
constexpr i32 kBeginExpert = 0xE, kRightExpert = 0xF, kLeftExpert = 0x10, kEndExpert = 0x11;

// The arms' 76, the begin from the aim (0x100E64C0 plays it after 48 AimToNeutre)
constexpr i32 kArmsBeginFromAim = 0x4C;

// The begin's time at which the fired shells are thrown out (0x10320594)
constexpr f32 kEjectTime = 0.58f;
}  // namespace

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
    if (owner_ && owner_->puppet() && owner_->puppet()->actions().action() == kArmsBeginFromAim) reloadFromAim_ = true;
    puppetAction_ = reloadExpert() ? kBeginExpert : kBegin;
    reloadCount_ = clipCapacity_ - ammunition();
    const auto* pa = owner_ ? dynamic_cast<const PlayableActor*>(owner_->playableGet()) : nullptr;
    if (pa && pa->player() && pa->weaponInUse() == this && pa->inventory() &&
        pa->inventory()->ammunitionCount(0x66) == 1)
        reloadCount_ = 1;
    Weapon_Puppet* p = cartridgePuppet();
    if (!p) return;
    if (reloadCount_ == clipCapacity_) {
        if (!p->cartridgesMade()) p->cartridges(2);
        p->cartridges(1);
    } else if (reloadCount_ == 1) {
        if (!p->cartridgesMade()) p->cartridges(2);
        p->cartridges(0);
    }
}

void Weapon_Entity::specialReloadPlay(i32 action, i32 arms, i32 armsFromAim, i32 armsExpert, i32 armsFromAimExpert) {
    // The puppet's next action (+0x47C) played (0x1025BF60 with 0, 0: vt+0x128), then the owner's
    // arms' (0x1025BF60 on the owner with 1, 0): from the aim (+0x6B1) or not, the expert's or not
    // (the owner's vt+0x210 at the handling level)
    puppetAction_ = action;
    if (puppet_) puppet_->playAction(action, false, false, 0);
    const bool expert = reloadExpert();
    const i32 a = reloadFromAim_ ? (expert ? armsFromAimExpert : armsFromAim) : (expert ? armsExpert : arms);
    if (owner_ && owner_->puppet()) owner_->puppet()->playAction(a, true, false, 0);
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
    const auto inBegin = [&] { return puppetAction_ == kBegin || puppetAction_ == kBeginExpert; };
    const auto inRight = [&] { return puppetAction_ == kRight || puppetAction_ == kRightExpert; };
    const auto inLeft = [&] { return puppetAction_ == kLeft || puppetAction_ == kLeftExpert; };
    Weapon_Puppet* p = cartridgePuppet();
    bool checkEnd = true;  // 0x1005683A, else straight to 0x1005685F

    if (inBegin() && !puppetActionPlayed(puppetAction_)) {
        if (0.0f <= reloadEjectTimer_ && kEjectTime <= reloadEjectTimer_) {
            if (p) p->cartridgesEject(reloadBothBarrels_ == 1);
            reloadEjectTimer_ = -1.0f;
        }

        reloadEjectTimer_ = reloadEjectTimer_ + dt;
    } else if (inBegin() && puppetActionPlayed(puppetAction_)) {
        const i32 a = expert ? kRightExpert : kRight;
        puppetAction_ = a;  // (+0x47C set before the shells)
        if (p) p->cartridgesShow(true, true);
        specialReloadPlay(a, 0x49, 0x4D, 0x56, 0x5A);
    } else if (inRight() && puppetActionPlayed(puppetAction_)) {
        if (reloadBothBarrels_ == 1) {
            reloadTransferNow_ = false;
            if (p) p->cartridgesShownSet(true);
            reloadBarrelRoundIn_ = false;
            specialReloadPlay(expert ? kLeftExpert : kLeft, 0x4A, 0x4E, 0x57, 0x5B);
        } else {
            checkEnd = false;
        }
    }

    const bool end = (checkEnd && reloadBothBarrels_ == 1 && inLeft() && puppetActionPlayed(puppetAction_)) ||
                     (reloadBothBarrels_ == 0 && inRight() && puppetActionPlayed(puppetAction_));
    if (end) {
        reloadTransferNow_ = false;
        reloadBarrelRoundIn_ = false;
        if (p) p->cartridgesShownSet(false);
        specialReloadPlay(expert ? kEndExpert : kEnd, 0x4B, 0x4F, 0x58, 0x5C);
        reloadFromAim_ = false;

        return;
    }

    if (reloadTransferNow_ && !reloadBarrelRoundIn_) {
        reloadRoundInsert();
        PadRumble::queue(rumbleReload_);  // 0x10056570 -> 0x102BE6B0, once per shell
        reloadBarrelRoundIn_ = true;
        SoundInstanceList l{{0}, 0};  // 0x1000D3F0(0, 0)
        soundPlay(2, l, 0);
        hudStateUpdate();

        return;
    }

    if ((puppetAction_ == kEnd || puppetAction_ == kEndExpert) && puppetActionPlayed(puppetAction_)) machine_.post(9);
}

}  // namespace rabbids
