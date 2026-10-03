// rabbids::PlayableActor's weapons (docs/gameplay/melee.md 2.3, 3; docs/player.md, Interactions):
// the "front kick" weapon the push uses (+0xE18, made at the spawn), the weapon in hand (vt+0x1D4)
// and in use (+0xDE0), the switch (0x100E6890), the take-out (0x100E6170) and re-equip
// (0x100E5E00), the lowering and raising the interactions use (0x100E5A40, 0x100E5870), the shot
// (vt+0x1D8), the aim's state (0x100DC1F0) and the aim matrix's update (0x100E6DF0).

#include "rabbids/behaviours/player/behaviour_after_raise.h"
#include "rabbids/player/cam_playable_actor_camera.h"
#include "rabbids/class_registration.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/hud/hud.h"
#include "rabbids/hud/hud_crosshair.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

namespace {
constexpr i32 kTakeIn = 0x31, kStandToCrouch = 0x34, kTakeInFromAim = 0x36, kTakeOut = 0x1E;
constexpr i32 kAimChannel = 0x40;
bool lowerAction(i32 a) { return a == kTakeIn || a == kStandToCrouch || a == kTakeInFromAim; }

void loweredCallback(void* context, i32, i32) {
    // 0x100E62B0 (any end reason)
    static_cast<PlayableActor*>(context)->weaponLowered();
}

void takeOutCallback(void* context, i32 action, i32) {
    // 0x100E6170 as the switch's lowering's end callback (its second argument 0)
    static_cast<PlayableActor*>(context)->takeOut(action, 0);
}

// 0x100DF230: the puppet plays a swing or an aim action (40..43, 48, 55..60, 66)
bool swingOrAimAction(i32 a) {
    switch (a) {
        case 0x28: case 0x29: case 0x2A: case 0x2B: case 0x30: case 0x37: case 0x38: case 0x39: case 0x3A:
        case 0x3B: case 0x3C: case 0x42: return true;
        default: return false;
    }
}
}  // namespace

void PlayableActor::frontKickCreate() {
    // 0x100E2BD0's part: the front kick's weapon (m_Weapon_FrontKick_Template, +0x91C), a copy for
    // a copied actor (OBJ_Duplicate), +0xE10; its rabbids::Weapon_Entity (0x100D9140, class
    // 0x43C9E1AA) +0xE14 and +0xE18; +0xE1C = −1. (+0x914's backpack inventory, 0x100D8D80, and
    // 0x101BE380 aren't mirrored.)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* model = frontKickTemplate_ ? g_ai_EngineInterface->zd_ObjectGet(frontKickTemplate_) : nullptr;
    if (!model) {
        frontKickObject_ = nullptr;
        frontKick_ = nullptr;
        return;
    }
    frontKickObject_ = ai.OBJ_IsDuplicated(object) != 0 ? ai.OBJ_Duplicate(model) : model;
    frontKick_ = instanceOf<Weapon_Entity>(frontKickObject_);
}

Weapon_Entity* PlayableActor::weaponInHand() const {
    // vt+0x1D4 (0x100E5A00): the front kick while it's out (+0xE20), else the weapon selected
    // (+0xDD8), else the inventory's current one (+0xDB8 [+0xDC4])
    if (kickOut_) return frontKick_;
    if (weaponSelected_) return weaponSelected_;
    if (inventoryIndex_ != -1) return inventory_[size_t(inventoryIndex_)];
    return nullptr;
}

void PlayableActor::switchWeapon() {
    // 0x100E6890: the weapon in use lowered (49, or 54 from the aim or a swing's action), then the
    // take-out on the lowering's end; at once without a weapon in use. [I] The reload's guns' check
    // (types 0x51, 0x52, 0x55, 0x12E, 0x12F) isn't mirrored.
    const i32 a = (aiming_ || swingOrAimAction(puppet() ? puppet()->actions().action() : -1)) ? kTakeInFromAim : kTakeIn;
    if (!weaponInUse_) {
        takeOut(a, 0);
        return;
    }
    bool lower = true;
    HumanPuppetFPS* p = puppet();
    // A take-out that hasn't played a tenth of a second yet isn't lowered: the new weapon comes out
    // (0x102731E0 × 0x1025BDC0: [I] of the current action, their arguments aren't read)
    if (p && (p->actions().action() == kTakeOut || p->actions().action() == 0x33)) {
        const i32 cur = p->actions().action();
        if (p->actionDuration(cur) * p->actions().nodeRatio(cur) < 0.1f) lower = false;
    }
    weaponLowerSound();  // 0x100DD480
    if (lower) p->playAction(a, true, false, 0);  // 0x1025BF60
    // Its speed: 3 with the front kick out, else the weapon in use's handling modifiers' Switch_In
    // (+4; 1 without)
    f32 speed = 3.0f;
    if (!kickOut_) {
        const zd_WeaponModifiers* m = handlingModifiers(weaponInUse_);
        speed = m ? m->switchIn : 1.0f;
    }
    if (lower) {
        p->actions().speedSet(a, speed);  // 0x1025BF00
        p->actions().endCallbackSet(this, &takeOutCallback);  // 0x1025BC10
        return;
    }
    takeOut(-1, 0);
}

void PlayableActor::takeOut(i32 action, i32 how) {
    // 0x100E6170: the weapon in use put away (vt+0x150; +0xF89's 0x100E1EF0, [I] never set), the
    // puppet's weapon none (vt+0x188(0)), +0xE0C = 4; the weapon in hand in use (+0xDE0), re-equipped
    // (0x100E5E00); the puppet asked for the kit merge (vt+0x198(1)); unless `how` is 2, 30
    // Weapon_TakeOut at 1.75 when it's the front kick again, else the new weapon in use's handling
    // modifiers' Switch_Out (+8; 1 without)
    (void)action;
    if (weaponInUse_) weaponInUse_->disarmed();
    if (puppet_) puppet()->weaponSet(nullptr);
    weaponState_ = 4;
    const bool again = weaponInUse_ && weaponInUse_ == frontKick_;
    weaponInUse_ = weaponInHand();
    reEquip();
    if (puppet_) puppet()->kitMergeRequest(true);
    if (how == 2) return;
    puppet()->playAction(kTakeOut, true, false, 0);  // 0x1025BF60(0x1E, 1, 0)
    f32 speed = 1.75f;
    if (!again) {
        const zd_WeaponModifiers* m = handlingModifiers(weaponInUse_);
        speed = m ? m->switchOut : 1.0f;
    }
    puppet()->actions().speedSet(kTakeOut, speed);
}

void PlayableActor::reEquip() {
    // 0x100E5E00: the HUD's ammunition gauge (0x100E2860) unless the GamePad's application showed
    // it (+0xE0A), the weapon in use armed by the actor (vt+0x14C) and held by the puppet
    // (vt+0x188); with a handling category, its level into +0xE0C (0x1019ABE0 on +0x328)
    if (!weaponReEquipped_) ammoDisplay();
    weaponReEquipped_ = false;  // +0xE0A
    if (weaponInUse_) weaponInUse_->armedBy(this);
    if (puppet_) puppet()->weaponSet(weaponInUse_);
    if (weaponInUse_ && weaponInUse_->handlingCategory() != -1)
        weaponState_ = i32(player_ ? player_->weaponLevel(u32(weaponInUse_->handlingCategory())) : 0);
}

const zd_WeaponModifiers* PlayableActor::handlingModifiers(const Weapon_Entity* weapon) const {
    if (!weapon) return nullptr;
    const u32 category = u32(weapon->handlingCategory());
    const u32 level = player_ ? player_->weaponLevel(category) : 0;  // 0x1019ABE0
    const GameManager* g = GameManager::instance();
    return g ? g->weaponModifiers(category, i32(level)) : nullptr;  // 0x10289D90
}

f32 PlayableActor::zoomDone() const {
    // 0x100DCDC0
    return zoomCurve_ ? zoomT_ / g_AIFunctionTable->MTH_FloatCurveMaxXGet(zoomCurve_) : 1.0f;
}

void PlayableActor::weaponLowerSound() {
    // 0x100DD480: the effects kit's item 5, into a list of its own
    zd_SoundInstanceList l{{0}, 0};
    playSound(5, l, -1, -1, 0);
}

void PlayableActor::lowerWeapon(f32 speed) {
    // 0x100E5A40: 49 Weapon_TakeIn (54 from the aim, vt+0x1CC, or a swing's action, 0x100DF230), 52
    // Weapon_StandToCrouch in a crouch area (vt+0x134)
    const bool armed = weaponInHand() != nullptr;
    i32 a = (aiming_ || swingOrAimAction(puppet()->actions().action())) ? kTakeInFromAim : kTakeIn;
    if (inCrouchArea()) a = kStandToCrouch;
    if (0.0f < speed) {
        puppet()->playAction(a, true, false, 0);  // 0x1025BF60
        if (armed) weaponLowerSound();             // 0x100DD480
        if (kickOut_) speed = 3.0f;
        puppet()->actions().speedSet(a, speed);   // 0x1025BF00
        puppet()->actions().endCallbackSet(this, &loweredCallback);  // 0x1025BC10
        return;
    }
    loweredCallback(this, -1, 0);  // 0x100E62B0 at once
}

void PlayableActor::raiseWeapon(bool wait) {
    // 0x100E5870: the re-equip (0x100E5E00), the lowering cancelled when it's the action (pup
    // vt+0x130: its end callback isn't called), 30 Weapon_TakeOut (1.75× for the front kick), the
    // weapon's shapes shown (vt+0x14C(1, 0)), then with `wait` behaviour 0x48
    reEquip();
    if (lowerAction(puppet()->actions().action())) puppet()->actions().cancel();
    puppet()->playAction(kTakeOut, true, false, 0);
    if (weaponInUse_ && weaponInUse_ == frontKick_) puppet()->actions().speedSet(kTakeOut, 1.75f);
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
    // 0x100E62B0: the weapon in use put away (vt+0x150; +0xF89's 0x100E1EF0, [I] never set), the
    // puppet's weapon none (vt+0x188(0)), +0xE0C = 4, the first-person puppet's vt+0x14C(0, 0): the
    // body's depth range off
    if (weaponInUse_) weaponInUse_->disarmed();
    if (puppet_) puppet()->weaponSet(nullptr);
    weaponState_ = 4;
    if (puppet_) puppet()->depthRangeSet(false);
}

void PlayableActor::shoot(i32 attack, const zd_WeaponHits& hits) {
    // vt+0x1D8 (0x100E6760) -> the Actor's 0x10255FD0: the weapon in hand (or +0xE18's) moving or
    // not (+0x5C8, vt+0x6C > 1e-7), its matrix (0x10057500), Shoot from its translation along its Y
    // (vt+0x154), the hits into its paf records (0x100508F0)
    Weapon_Entity* w = weaponInHand();
    if (!w && !frontKick_) return;
    if (!w) return;  // (the DLL dereferences the null weapon here: never with the front kick)
    w->movingSet(1e-07f < speed());
    w->matrixUpdate();
    const core::Mat4& m = w->matrix();
    w->shoot(attack, {m.m[12], m.m[13], m.m[14]}, {m.m[4], m.m[5], m.m[6]});
    w->pafRecordsFrom(hits);
    // 0x100E6760's own: the empty clip's flag (+0xDEF), and with a shot the first-person puppet's
    // vt+0x184 (+0x75C, the shot's feedback); (the DRC's and the empty clip's: [I] not mirrored)
    emptyClip_ = w->clipEmpty();
    if (!emptyClip_ && puppet_) puppet()->shotFeedbackSet();
}

bool PlayableActor::aimWanted() const {
    // 0x100DC4B0: action 7 (aim) held (page 0, its condition +0x48), a weapon in hand, not in a
    // crouch area (vt+0x134), not in deep water (0x10273F60). [I] The pad's +4, the page and the
    // game flow's sequence check: the keyboard's held action
    if (!manager_ || !manager_->held(action::Aim)) return false;
    if (!weaponInHand() || inCrouchArea()) return false;
    return !(puppet_ && puppet()->zd_InDeepWater());
}

void PlayableActor::aimSet(bool on) {
    // 0x100DC1F0: the behaviours' channel 0x40 on (aiming) or off (0x1025DE10), the HUD's current
    // crosshair hidden either way unless m_Aiming_CrosshairActivate (+0x8C4: 0 for the player; off,
    // before the mask, on, after it); the sound global 22 (slib::ai vt+0x88 with 0xAC) 1 / 0; with
    // a weapon in use (+0xDE0) its m_AimInCurve / m_AimOutCurve (none for the melee weapons: their
    // aim empties the slot, as no weapon does), the zoom out's frac the AimIn curve's part not done
    // (1 − 0x100DCDC0) when it's still in the slot, and unless a melee type (6, 0x15, 0x16) its aim
    // sound item 0x14 / 0x15 (the actor's vt+0x90 with kit 1); the speed the weapon in hand's
    // handling modifiers' Aim_Out (+0x10) aiming, Aim_In (+0xC) not (their names swapped:
    // docs/known-bugs.md #58), 1 without; the curve into the running zoom's slot (+0xBB4, its time
    // 0, the speed +0xBBC) when it isn't already there, then its time the curve's last x × the frac
    // (0 aiming); the first-person puppet's vt+0x90 -> vt+0x1B0 (nothing)
    if (aiming_ == on) return;
    aiming_ = on;
    const u32 mask = behaviours_.mask();
    zd_MTH_tt_Curve* curve = nullptr;
    f32 frac = 0.0f;
    i32 sound = -1;
    auto melee = [](i32 type) { return type == 6 || type == 0x15 || type == 0x16; };
    if (!on) {
        if (!aimingCrosshairActivate_) crosshairHide();
        behaviourMaskSet(mask & ~u32(kAimChannel));
        g_slib_ai->zd_InstanceParamSet(0, 0xAC, 0.0f);
        if (weaponInUse_) {
            curve = weaponInUse_->aimOutCurve();
            if (zoomCurve_ == weaponInUse_->aimInCurve()) frac = 1.0f - zoomDone();
            if (!melee(weaponInUse_->weaponType())) sound = 0x15;
        }
    } else {
        behaviourMaskSet(mask | kAimChannel);
        if (!aimingCrosshairActivate_) crosshairHide();
        g_slib_ai->zd_InstanceParamSet(0, 0xAC, 1.0f);
        if (weaponInUse_) {
            curve = weaponInUse_->aimInCurve();
            if (!melee(weaponInUse_->weaponType())) sound = 0x14;
        }
    }
    if (sound != -1) playItem(sound, 1);  // vt+0x90 (0x1025C040)
    f32 speed = 1.0f;
    if (const zd_WeaponModifiers* m = handlingModifiers(weaponInHand())) speed = on ? m->aimOut : m->aimIn;
    if (curve != zoomCurve_) {
        zoomCurve_ = curve;
        zoomT_ = 0.0f;
        zoomRate_ = speed;
    }
    if (zoomCurve_) {
        if (frac < 0.0f) frac = 0.0f;
        if (1.0f - frac < 0.0f) frac = 1.0f;
        zoomT_ = g_AIFunctionTable->MTH_FloatCurveMaxXGet(zoomCurve_) * frac;
    }
}

void PlayableActor::crosshairHide() {
    // 0x100DC1F0's: the game manager's HUD's current crosshair, vt+0x14(0)
    if (zd_Hud* h = zd_GameHud())
        if (zd_Crosshair* c = h->crosshair()) c->visibleSet(false);
}

void PlayableActor::weaponAimUpdate(f32 dt) {
    // 0x100E6DF0: with a weapon in use, its aim matrix (0x100E4EC0) the view's (vt+0x200 =
    // 0x100E5BC0: the player's camera's object's matrix, 0x100DF330(4); the DRC's and the game
    // flags' bit 12's aim from the screen: [I] none); then the reload's part (+0xDE4, the automatic
    // request after a dry shot: playable_actor_reload.cpp)
    if (!weaponInUse_) return;
    core::Mat4 m = core::Mat4::identity();
    if (camera_) camera_->object->zd_MatrixGetM44(&m);
    weaponInUse_->aimMatrixSet(m);
    reloadRequestUpdate(dt);
}

f32 PlayableActor::footkickSpeed(f32 ratio, f32 strain) const {
    // 0x100DF1E0 (the curve isn't tested: PC_Actor's is PushBack_AnimSpeedRatio_Default)
    return (g_AIFunctionTable->MTH_FloatCurve(footkickCurve_, ratio) - 1.0f) * strain + 1.0f;
}

i32 PlayableActor::attackAction() const {
    // 0x100E5C30
    Weapon_Entity* w = weaponInHand();
    if (!w) return -1;
    const bool empty = w->clipEmpty();  // 0x100542C0
    i32 a = w->shootAction(0);          // vt+0x118
    if (a == -1) a = 0x28;
    if (empty) a = 0x29;
    return a;
}

bool PlayableActor::attackActionPlaying() const {
    // 0x100E0690
    const HumanPuppetFPS* p = puppet();
    const i32 current = p ? p->actions().action() : -1;  // +0xBC's +0xE8
    return current == attackAction();
}

bool PlayableActor::chainReady() const {
    // 0x10255E70
    const Weapon_Entity* w = weaponInHand();
    return !w || w->chainReady();
}

void PlayableActor::refireStart() {
    // 0x100E19E0: the ratio by the weapon in use's (+0xDE0) type: 0.15 for 0x11 / 0x12, 0.3 for 2,
    // else 0; the attack action played (0x1025BF60 with b1 1) and the puppet's pending ratio set
    // (vt+0x94(0), 0x10273610); the weapon in use's puppet's (+0xBC, vt+0x94(0)) 1 Shoot (vt+0x128
    // with b1 1) and the same ratio
    if (attackActionPlaying() || !weaponInUse_) return;
    const i32 type = weaponInUse_->weaponType();
    f32 r = 0.0f;
    if (type == 0x11 || type == 0x12)
        r = 0.15f;  // 0x3E19999A
    else if (type == 2)
        r = 0.3f;  // 0x3E99999A
    const i32 a = attackAction();
    HumanPuppetFPS* p = puppet();
    if (p) {
        p->playAction(a, true, false, 0);
        p->actions().ratioSet(r);
    }
    if (Puppet* wp = weaponInUse_->puppet()) {
        wp->playAction(1, true, false, 0);
        wp->actions().ratioSet(r);
    }
}

bool PlayableActor::zd_WeaponGive(u32 entityKey, i32 clip, i32 reserve) {
    // Tools only, not the game's (docs/deviations.md 7): a copy of the weapon's template selected
    // (+0xDD8) as the inventory's pick would (0x100E6BE0: [I] the inventory, the pickup and the save
    // aren't mirrored), then the switch (0x100E6890); its clip and the stand-in reserve of its type
    // as asked (the pickup's and the inventory's counts)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* model = g_ai_EngineInterface->zd_ObjectGet(entityKey);
    if (!model) return false;
    Weapon_Entity* w = instanceOf<Weapon_Entity>(ai.OBJ_Duplicate(model));
    if (!w) return false;
    if (0 <= clip) w->zd_ClipSet(clip);
    zd_ReserveSet(w->weaponType(), reserve < 0 ? 0 : reserve);
    weaponSelected_ = w;
    switchWeapon();
    return true;
}

}  // namespace rabbids
