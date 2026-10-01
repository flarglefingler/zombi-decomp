// rabbids::PlayableActor's weapon lowering and raising (0x100E5A40, 0x100E5870) and their states,
// which the interactions use. No weapon is mirrored yet: the actor holds none (+0xDE0, vt+0x1D4),
// so only the puppet's actions and their speeds remain. docs/player.md, Interactions.

#include "rabbids/behaviour_after_raise.h"
#include "rabbids/human_puppet_fps.h"
#include "rabbids/playable_actor.h"

namespace rabbids {

namespace {
constexpr i32 kTakeIn = 0x31, kStandToCrouch = 0x34, kTakeInFromAim = 0x36, kTakeOut = 0x1E;
bool lowerAction(i32 a) { return a == kTakeIn || a == kStandToCrouch || a == kTakeInFromAim; }

void loweredCallback(void* context, i32, i32) {
    // 0x100E62B0 (any end reason): the weapon put away (none here), the puppet's item none (vt+0x188),
    // +0xE0C = 4, the weapon's shapes hidden (vt+0x14C(0, 0): none drawn yet)
    (void)context;
}
}  // namespace

void PlayableActor::lowerWeapon(f32 speed) {
    // 0x100E5A40: 49 Weapon_TakeIn (54 from the aim, vt+0x1CC or 0x100DF230: no aim), 52
    // Weapon_StandToCrouch in a crouch area (vt+0x134)
    i32 a = kTakeIn;
    if (inCrouchArea()) a = kStandToCrouch;
    if (0.0f < speed) {
        puppet_->playAction(a, true, false, 0);  // 0x1025BF60
        // (the weapon's own lower sound, 0x100DD480: no weapon; +0xE20, a quick lower, takes 3.0)
        puppet_->actions().speedSet(a, speed);  // 0x1025BF00
        weaponState_ = 0;
        puppet_->actions().endCallbackSet(this, [](void* context, i32 action, i32 reason) {
            static_cast<PlayableActor*>(context)->weaponState_ = 4;
            loweredCallback(context, action, reason);
        });  // 0x1025BC10
        return;
    }
    weaponState_ = 4;  // 0x100E62B0 at once
}

void PlayableActor::raiseWeapon(bool wait) {
    // 0x100E5870: the re-equip (0x100E5E00: no weapon), the lowering cancelled when it's the
    // action (pup vt+0x130: its end callback isn't called), 30 Weapon_TakeOut (1.75× for the weapon
    // +0xE18: none), the weapon's shapes shown (vt+0x14C(1, 0)), then with `wait` behaviour 0x48
    if (lowerAction(puppet_->actions().action())) puppet_->actions().cancel();
    puppet_->playAction(kTakeOut, true, false, 0);
    if (wait) {
        zd_BehaviourHandle h;
        startDirect(h, std::make_unique<zd_BehaviourAfterRaise>());
    }
}

bool PlayableActor::lowerPending() const {
    // 0x100E6DC0
    const i32 a = puppet_->actions().action();
    return lowerAction(a) && puppet_->actions().pending(a);  // 0x1025BEC0
}

bool PlayableActor::lowering() const { return lowerAction(puppet_->actions().action()); }  // 0x100E6D90

bool PlayableActor::loweredOrNone() const {
    // 0x100E6D30
    const i32 a = puppet_->actions().action();
    if (!lowerAction(a)) return true;
    return !puppet_->actions().pending(a) && puppet_->actions().zd_NotPlaying(a);  // 0x1025BE80
}

}  // namespace rabbids
