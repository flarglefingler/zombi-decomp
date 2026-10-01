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
    // 0x100E62B0 (any end reason): the weapon put away (none here), the puppet's vt+0x188(0)
    // ([I] its meaning isn't traced: not mirrored), +0xE0C = 4, then the first-person puppet's
    // vt+0x14C(0, 0): the body's depth range off
    PlayableActor* a = static_cast<PlayableActor*>(context);
    a->weaponLowered();
}
}  // namespace

void PlayableActor::lowerWeapon(f32 speed) {
    // 0x100E5A40: 49 Weapon_TakeIn (54 from the aim, vt+0x1CC or 0x100DF230: no aim), 52
    // Weapon_StandToCrouch in a crouch area (vt+0x134)
    i32 a = kTakeIn;
    if (inCrouchArea()) a = kStandToCrouch;
    if (0.0f < speed) {
        puppet()->playAction(a, true, false, 0);  // 0x1025BF60
        // (the weapon's own lower sound, 0x100DD480: no weapon; +0xE20, a quick lower, takes 3.0)
        puppet()->actions().speedSet(a, speed);  // 0x1025BF00
        weaponState_ = 0;
        puppet()->actions().endCallbackSet(this, [](void* context, i32 action, i32 reason) {
            loweredCallback(context, action, reason);
        });  // 0x1025BC10
        return;
    }
    loweredCallback(this, -1, 0);  // 0x100E62B0 at once
}

void PlayableActor::raiseWeapon(bool wait) {
    // 0x100E5870: the re-equip (0x100E5E00: no weapon), the lowering cancelled when it's the
    // action (pup vt+0x130: its end callback isn't called), 30 Weapon_TakeOut (1.75× for the weapon
    // +0xE18: none), the weapon's shapes shown (vt+0x14C(1, 0)), then with `wait` behaviour 0x48
    if (lowerAction(puppet()->actions().action())) puppet()->actions().cancel();
    puppet()->playAction(kTakeOut, true, false, 0);
    puppet()->depthRangeSet(true);  // vt+0x14C(1, 0): the weapon's shapes shown, the body's depth range on
    if (wait) {
        zd_BehaviourHandle h;
        startDirect(h, std::make_unique<zd_BehaviourAfterRaise>());
    }
}

bool PlayableActor::lowerPending() const {
    // 0x100E6DC0
    const i32 a = puppet()->actions().action();
    return lowerAction(a) && puppet()->actions().pending(a);  // 0x1025BEC0
}

bool PlayableActor::lowering() const { return lowerAction(puppet()->actions().action()); }  // 0x100E6D90

bool PlayableActor::loweredOrNone() const {
    // 0x100E6D30
    const i32 a = puppet()->actions().action();
    if (!lowerAction(a)) return true;
    return !puppet()->actions().pending(a) && puppet()->actions().zd_NotPlaying(a);  // 0x1025BE80
}

void PlayableActor::weaponLowered() {
    // 0x100E62B0's state and the depth range
    weaponState_ = 4;
    if (puppet_) puppet()->depthRangeSet(false);
}

}  // namespace rabbids
