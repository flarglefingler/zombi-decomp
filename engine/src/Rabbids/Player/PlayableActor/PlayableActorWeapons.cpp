#include <bit>

#include "Rabbids/Behaviours/Player/PlayerArms.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudCrosshair.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"
#include "Abi/Physics.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/Random.h"

// PlayableActorWeapons (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayableActorWeapons.cpp          (no class of its own)
//   PlayableActorWeapons.cpp            (no class of its own)

namespace Rabbids {

// rabbids::PlayableActor's weapons (docs/gameplay/melee.md 2.3, 3; docs/player.md, Interactions):
// the "front kick" weapon the push uses (+0xE18, made at the spawn), the weapon in hand (vt+0x1D4)
// and in use (+0xDE0), the switch (0x100E6890), the take-out (0x100E6170) and re-equip
// (0x100E5E00), the lowering and raising the interactions use (0x100E5A40, 0x100E5870), the shot
// (vt+0x1D8), the aim's state (0x100DC1F0) and the aim matrix's update (0x100E6DF0).
void PlayableActor::weaponRenderFollow() {
    // 0x100DB340, after the spoolable timers: with a weapon in use (+0xDE0) that has a puppet (+0xBC)
    // and a holder (+0x56C), its puppet's object (a reference made from it, 0x10006150) hidden while
    // +0xE58 is set (list 1013, the throw's and the mine's release windows) and shown again once it's
    // clear; nothing is set when it already is as asked
    Weapon_Entity* weapon = weaponInUse_;
    if (!weapon || !weapon->puppet() || !weapon->owner()) return;
    OBJ* o = weapon->puppet()->object;
    if (!o) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const bool rendered = ai.OBJ_IsRender(o) != 0;
    if (rendered && weaponHidden_) {
        ai.OBJ_ControlRenderSet(o, 0);
    } else if (!rendered && !weaponHidden_) {
        ai.OBJ_ControlRenderSet(o, 1);
    }
}

void PlayableActor::armsDepthRangeFollow() {
    // 0x100DB340, from 0x100DBFC7 (after weaponRenderFollow, before the corpse loot's frame): the
    // actor's puppet of kind 0 (vt+0x94(0)) takes the weapon in use's depth range every frame, so the
    // arms are ranged exactly while the weapon they hold is. It runs only with a first-person puppet
    // among the actor's (vt+0x94(1)), a weapon in use (+0xDE0) whose own puppet has one of kind 1 and
    // is rendered (the object's vt+0x70); the call is vt+0x14C(wanted, 0), made only on a difference
    // (0x10275210 against 0x100541F0). This is what puts the range back on the first-person puppet
    // after the take-out of a weapon, a puppet swap or a lowering with no raise (the capture
    // cinematic's), where SetupPuppets (0x100E47B0) found no weapon in use.
    if (!puppet_ || !puppet()->puppetOfKind(1)) return;
    Weapon_Entity* weapon = weaponInUse_;
    if (!weapon || !weapon->puppet() || !weapon->puppet()->puppetOfKind(1)) return;  // +0xBC, vt+0x94(1)
    Puppet* weaponPuppet = weapon->puppet()->puppetOfKind(0);
    if (!weaponPuppet->object->controlRenderGet()) return;  // object vt+0x70
    Puppet* main = puppet()->puppetOfKind(0);
    const bool wanted = weapon->hasDepthRange();
    if (main->hasDepthRange() != wanted) main->depthRangeSet(wanted, false);  // vt+0x14C
}

void PlayableActor::weatherWeaponSet(bool exposed, i32 weatherState) {
    // 0x100E1EC0 stores +0xF89/+0xF8C and calls 0x100E1EF0 only on a
    // change. Without a weapon puppet it clears +0xF89 so the next one can
    // receive the state. 0x10010E20 switches the exact material group 1/2.
    if (weatherWeaponOn_ == exposed && weatherWeaponState_ == weatherState) return;
    weatherWeaponOn_ = exposed;
    weatherWeaponState_ = weatherState;
    weatherWeaponApply(exposed);
}

void PlayableActor::weatherWeaponApply(bool exposed) {
    // 0x100E1EF0: the held weapon's puppet (+0xDE0's, kind 0) without one clears +0xF89 when asked to
    // set it; else the exact material group 1/2 and the emitters of ID 1/2 on when the weapon is
    // exposed to the weather of that state (+0xF8C)
    const i32 weatherState = weatherWeaponState_;
    Weapon_Puppet* puppet = weaponInUse_ ? weaponInUse_->weaponPuppet(0) : nullptr;
    if (!puppet || !puppet->object) {
        if (exposed) weatherWeaponOn_ = false;
        return;
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* weapon = puppet->object;

    // 0x10010E20(object, 0, 1, on) then (.., 2, on): the first visual's group 1 (light) and group 2
    // (heavy) levels, each on only while the weapon is exposed to that state. [I] One pass over the
    // entries for both groups: the DLL walks them twice, and its second MATANIM_CreateInstanceAnim
    // of a never-wetted weapon (before the first instance's registration, the render's next start)
    // makes a second instance, which the render never draws (docs/deviations.md T348)
    if (MDF* visual = ai.OBJ_MDFGet(weapon, 3, 0)) {
        if (MAT* material = ai.VIS_MaterialGet(visual)) {
            const i64 subs = ai.MAT_SubCountGet(material);
            for (i64 sub = 0; sub < subs; ++sub) {
                const i64 inst = ai.MATANIM_CreateInstanceAnim(visual, sub);
                if (!inst) continue;
                const i64 levels = ai.MATANIM_GetInt(inst, 0, 0x10000002);
                for (i64 level = 0; level < levels; ++level) {
                    const i64 group = ai.MATANIM_CustomBitsGet(visual, sub, level);
                    if (group == 1 || group == 2)
                        ai.MATANIM_SetInt(inst, i32(level), 0x10000001, exposed && weatherState == group ? 1 : 0);
                }
            }
        }
    }

    if (MDF* par = ai.OBJ_MDFGet(weapon, 10, 0)) {
        const i64 count = ai.MDF_Geti(par, 0x32, 0);
        for (i64 i = 0; i < count; ++i) {
            const i64 sub = ai.MDF_Geti(par, 0x33, i);
            const i64 id = ai.PAR_SubFX_Geti(sub, 0x3F, 0);
            if (id == 1 || id == 2) ai.PAR_SubFX_Seti(sub, 0x3A, 0, exposed && weatherState == id ? 1 : 0);
        }
    }
}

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
        case 0x28:
        case 0x29:
        case 0x2A:
        case 0x2B:
        case 0x30:
        case 0x37:
        case 0x38:
        case 0x39:
        case 0x3A:
        case 0x3B:
        case 0x3C:
        case 0x42:
            return true;
        default:
            return false;
    }
}
}  // namespace

void PlayableActor::frontKickCreate() {
    // 0x100E2BD0's part: the front kick's weapon (m_Weapon_FrontKick_Template, +0x91C), a copy for
    // a copied actor (OBJ_Duplicate), +0xE10; its rabbids::Weapon_Entity (0x100D9140, class
    // 0x43C9E1AA) +0xE14 and +0xE18; +0xE1C = −1. (+0x914's backpack inventory, 0x100D8D80, and
    // 0x101BE380 aren't mirrored.)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model = m_Weapon_FrontKick_Template ? g_ai_EngineInterface->objectGet(m_Weapon_FrontKick_Template) : nullptr;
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
    // (+0xDD8), else the respawn's list's current one (+0xDB8 [+0xDC4])
    if (kickOut_) return frontKick_;
    if (weaponSelected_) return weaponSelected_;
    if (weaponListIndex_ != -1) return weaponList_[size_t(weaponListIndex_)];

    return nullptr;
}

void PlayableActor::switchWeapon() {
    // 0x100E6890: the weapon in use lowered (49, or 54 from the aim or a swing's action), then the
    // take-out on the lowering's end; at once without a weapon in use or after throwing it.
    const i32 a =
        (aiming_ || swingOrAimAction(puppet() ? puppet()->actions().action() : -1)) ? kTakeInFromAim : kTakeIn;
    if (!weaponInUse_) {
        takeOut(a, 0);
        return;
    }

    bool lower = true;
    const i32 type = weaponInUse_->weaponType();
    if (type == 0x51 || type == 0x52 || type == 0x55 || type == 0x12E || type == 0x12F) {
        lower = weaponInUse_->clip() >= 1 && !throwableReplacing_;
        throwableReplacing_ = false;
    }

    HumanPuppet* p = puppet();

    // A take-out that hasn't played a tenth of a second yet isn't lowered: the new weapon comes out
    // (0x102731E0 × 0x1025BDC0: [I] of the current action, their arguments aren't read)
    if (p && (p->actions().action() == kTakeOut || p->actions().action() == 0x33)) {
        const i32 cur = p->actions().action();
        if (p->actionDuration(cur) * p->actions().nodeRatio(cur) < 0.1f) lower = false;
    }

    weaponInUse_->swapOutSound();  // 0x100DD480 on the weapon in use (+0xDE0)
    if (lower) p->playAction(a, true, false, 0);  // 0x1025BF60

    // Its speed: 3 with the front kick out, else the weapon in use's handling modifiers' Switch_In
    // (+4; 1 without)
    f32 speed = 3.0f;
    if (!kickOut_) {
        const WeaponModifiers* m = handlingModifiers(weaponInUse_);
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
    // 0x100E6170: the weapon in use put away (while +0xF89 is set, 0x100E1EF0(0) dries it first, so a
    // weapon never stays wet in the holster; vt+0x150), the
    // puppet's weapon none (vt+0x188(0)), +0xE0C = 4; the weapon in hand in use (+0xDE0), re-equipped
    // (0x100E5E00, which wets it again while +0xF89 is set); the puppet asked for the kit merge
    // (vt+0x198(1)); unless `how` is 2, 30
    // Weapon_TakeOut at 1.75 when it's the front kick again, else the new weapon in use's handling
    // modifiers' Switch_Out (+8; 1 without)
    (void)action;
    if (weaponInUse_) {
        if (weatherWeaponOn_) weatherWeaponApply(false);  // 0x100E618B
        weaponInUse_->disarmed();
    }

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
        const WeaponModifiers* m = handlingModifiers(weaponInUse_);
        speed = m ? m->switchOut : 1.0f;
    }

    puppet()->actions().speedSet(kTakeOut, speed);
}

void PlayableActor::throwableFinished(i32 type, i32 count, bool forced) {
    // 0x100E5060: no switch until the current item is spent. With nothing to take out (no other
    // stack, holster, bat or Browning) the spent item stays in use: docs/known-bugs.md #201.
    if (count != 0 || !(type == 0x51 || type == 0x52 || type == 0x53 || type == 0x55 || type == 0x12E || type == 0x12F))
        return;
    const DRCManager* drc = DRCManager::instance();
    if (AppInventory* inv = drc ? drc->inventory() : nullptr)
        throwableReplacing_ = inv->replaceSpentThrowable(type, forced);
}

void PlayableActor::reEquip() {
    // 0x100E5E00: the HUD's ammunition gauge (0x100E2860) unless the GamePad's application showed
    // it (+0xE0A), the weapon in use armed by the actor (vt+0x14C) and held by the puppet
    // (vt+0x188); while +0xF89 is set the weather's wet state on the new weapon's puppet
    // (0x100E1EF0(1), 0x100E5E6B); with a handling category, its level into +0xE0C (0x1019ABE0 on
    // +0x328)
    if (!weaponReEquipped_) ammoDisplay();
    weaponReEquipped_ = false;  // +0xE0A
    if (weaponInUse_) weaponInUse_->armedBy(this);
    if (puppet_) puppet()->weaponSet(weaponInUse_);
    if (weaponInUse_ && weatherWeaponOn_) weatherWeaponApply(true);
    if (weaponInUse_ && weaponInUse_->handlingCategory() != -1)
        weaponState_ = i32(player_ ? player_->weaponLevel(u32(weaponInUse_->handlingCategory())) : 0);
}

const WeaponModifiers* PlayableActor::handlingModifiers(const Weapon_Entity* weapon) const {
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

void PlayableActor::lowerWeapon(f32 speed) {
    // 0x100E5A40: 49 Weapon_TakeIn (54 from the aim, vt+0x1CC, or a swing's action, 0x100DF230), 52
    // Weapon_StandToCrouch in a crouch area (vt+0x134)
    Weapon_Entity* inHand = weaponInHand();  // vt+0x1D4
    i32 a = (aiming_ || swingOrAimAction(puppet()->actions().action())) ? kTakeInFromAim : kTakeIn;
    if (inCrouchArea()) a = kStandToCrouch;
    if (0.0f < speed) {
        puppet()->playAction(a, true, false, 0);  // 0x1025BF60
        if (inHand) inHand->swapOutSound();       // 0x100DD480 on the weapon in hand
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
    puppet()->depthRangeSet(true, false);  // vt+0x14C(1, 0): the weapon's shapes shown, the body's depth range on
    if (wait) {
        BehaviourHandle h;
        startDirect(h, std::make_unique<BehaviourAfterRaise>());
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
    return !puppet()->actions().pending(a) && puppet()->actions().notPlaying(a);  // 0x1025BE80
}

void PlayableActor::weaponLowered() {
    // 0x100E62B0: the weapon in use put away (while +0xF89 is set, 0x100E1EF0(0) dries it first,
    // 0x100E62C7; vt+0x150), the
    // puppet's weapon none (vt+0x188(0)), +0xE0C = 4, the first-person puppet's vt+0x14C(0, 0): the
    // body's depth range off
    if (weaponInUse_) {
        if (weatherWeaponOn_) weatherWeaponApply(false);
        weaponInUse_->disarmed();
    }

    if (puppet_) puppet()->weaponSet(nullptr);
    weaponState_ = 4;
    if (puppet_) puppet()->depthRangeSet(false, false);
}

void PlayableActor::shoot(i32 attack, const WeaponHits& hits) {
    // vt+0x1D8 (0x100E6760) -> the Actor's 0x10255FD0: the weapon in hand (or +0xE18's) moving or
    // not (+0x5C8, vt+0x6C > 1e-7), its matrix (0x10057500), Shoot from its translation along its Y
    // (vt+0x154), the hits into its paf records (0x100508F0)
    Weapon_Entity* w = weaponInHand();
    if (!w && !frontKick_) return;
    if (!w) return;  // (the DLL dereferences the null weapon here: never with the front kick)
    w->movingSet(1e-07f < speed());
    w->matrixUpdate();
    const Gear::Mat4& m = w->matrix();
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

    return !(puppet_ && puppet()->inDeepWater());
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
    MathCurve* curve = nullptr;
    f32 frac = 0.0f;
    i32 sound = -1;
    auto melee = [](i32 type) { return type == 6 || type == 0x15 || type == 0x16; };

    if (!on) {
        if (!m_Aiming_CrosshairActivate) crosshairHide();
        behaviourMaskSet(mask & ~u32(kAimChannel));
        g_slib_ai->instanceParamSet(0, 0xAC, 0.0f);
        if (weaponInUse_) {
            curve = weaponInUse_->aimOutCurve();
            if (zoomCurve_ == weaponInUse_->aimInCurve()) frac = 1.0f - zoomDone();
            if (!melee(weaponInUse_->weaponType())) sound = 0x15;
        }
    } else {
        behaviourMaskSet(mask | kAimChannel);
        if (!m_Aiming_CrosshairActivate) crosshairHide();
        g_slib_ai->instanceParamSet(0, 0xAC, 1.0f);
        if (weaponInUse_) {
            curve = weaponInUse_->aimInCurve();
            if (!melee(weaponInUse_->weaponType())) sound = 0x14;
        }
    }

    if (sound != -1) playItem(sound, 1);  // vt+0x90 (0x1025C040)
    f32 speed = 1.0f;
    if (const WeaponModifiers* m = handlingModifiers(weaponInHand())) speed = on ? m->aimOut : m->aimIn;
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
    if (Hud* h = gameHud())
        if (Crosshair* c = h->crosshair()) c->visibleSet(false);
}

void PlayableActor::weaponAimUpdate(f32 dt) {
    // 0x100E6DF0: with a weapon in use, its aim matrix (0x100E4EC0) the view's (vt+0x200 =
    // 0x100E5BC0: the player's camera's object's matrix, 0x100DF330(4); the DRC's and the game
    // flags' bit 12's aim from the screen: [I] none); then the reload's part (+0xDE4, the automatic
    // request after a dry shot: PlayableActorInventory.cpp)
    if (!weaponInUse_) return;
    Gear::Mat4 m = Gear::Mat4::identity();

    // The sniper the GamePad's current application (0x102ABD10(7)): its view's matrix (0x101D7F00,
    // copied by 0x10044650)
    const DRCManager* drc = DRCManager::instance();
    const APPAim* sniper = drc && drc->current() == DRCManager::kSniper
                               ? dynamic_cast<const APPAim*>(drc->applicationAt(DRCManager::kSniper))
                               : nullptr;

    if (sniper)
        m = sniper->viewMatrix();
    else if (camera_)
        camera_->object->matrixGetM44(&m);
    weaponInUse_->aimMatrixSet(m);
    reloadRequestUpdate(dt);
}

f32 PlayableActor::footkickSpeed(f32 ratio, f32 strain) const {
    // 0x100DF1E0 (the curve isn't tested: PC_Actor's is PushBack_AnimSpeedRatio_Default)
    return (g_AIFunctionTable->MTH_FloatCurve(m_Footkick_AnimSpeedRatioCurve, ratio) - 1.0f) * strain + 1.0f;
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
    const HumanPuppet* p = puppet();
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
    HumanPuppet* p = puppet();
    if (p) {
        p->playAction(a, true, false, 0);
        p->actions().ratioSet(r);
    }

    if (Puppet* wp = weaponInUse_->puppet()) {
        wp->playAction(1, true, false, 0);
        wp->actions().ratioSet(r);
    }
}

// rabbids::PlayableActor's dropped items: an item put on the ground as its pickup (0x100DEA90,
// 0x100DECD0, 0x100DEFC0). docs/gameplay/inventory.md 7.3.
OBJ* PlayableActor::itemDrop(i32 type, i32 count, i32 countMax) {
    // 0x100DEA90
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Vec3 along{0.0f, 0.0f, -1.0f};
    Gear::Vec3 from = object->posGet();  // vt+0x18
    Puppet* p = puppet();                    // +0xBC

    if (MDF* dyn = p ? p->dyn() : nullptr) {  // its +0x1F8
        (void)ai.DYN_ZDMSizeGet(dyn, 0);  // (read, unused)
        ai.DYN_ZDMGlobalPosGet(dyn, 0, &from);
        const OBJ* o = p ? p->object : object;
        Gear::Vec3 v = o->sightGet();                                          // vt+0x2C
        v = turnAbout(v, std::bit_cast<f32>(0x3F490FDBu), object->xAxisGet());  // 0x10301500, π/4
        const f32 r = g_zd_RandomTable.next();
        v = turnAbout(v, r * 6.2831855f, object->bankingGet());  // vt+0x34
        along = {v.x * 2.0f, v.y * 2.0f, v.z * 2.0f};
    }

    return itemThrow(from, along, type, count, countMax);  // 0x100DECD0
}

OBJ* PlayableActor::itemThrow(const Gear::Vec3& from, const Gear::Vec3& along, i32 type, i32 count, i32 countMax) {
    // 0x100DECD0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model = inventory_ ? inventory_->itemTemplate(type) : nullptr;  // +0xDB0, 0x1024A530
    if (!model) return nullptr;
    (void)ai.OBJ_IsDuplicated(model);  // (asked, unused)

    // 0x100D9000: the model's PickableObject. [I] The templates' instances aren't made, their
    // values are read off the models' reflection (Inventory::templatePickable, docs/deviations.md
    // T71 (3))
    if (!inventory_->templatePickable(type, nullptr, nullptr, nullptr, nullptr)) return nullptr;
    Gear::Vec3 at{along.x + from.x, along.y + from.y, along.z + from.z};

    // A ray from `from` along `along` (the physics' new ray and query parameters, vt+0xF4 / +0xBC),
    // the puppet's bodies ignored (its vt+0x94(0)'s object), the mask's bits 0x2000, 0x4000 and
    // 0x40000 off (+0x10 &= 0xFFFB9FFF, the default 0x52801), world 0, one hit
    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* params = physics.queryParamsNew();
    physics::Ray* ray = physics.rayNew();

    ray->set(&from, &along);
    if (Puppet* p = puppet())
        if (Puppet* k = p->puppetOfKind(0)) params->ignoreObject(k->object);
    params->queryMaskSet(0x52801u & 0xFFFB9FFFu, 0);
    physics::World* world = physics.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* result = physics.castRayWorld(0, world, ray, 1, params);
    physics.queriesRun(0);
    Gear::Vec3 normal{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8
    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->hitGet(0);

        // The hit's position (+0x1C), 1 cm back along the throw (0.01, 0x103199F4), and its normal
        // (+0x28)
        at = {hit->position.x - along.x * 0.01f, hit->position.y - along.y * 0.01f, hit->position.z - along.z * 0.01f};
        normal = hit->normal;
    }

    OBJ* copy = ai.OBJ_DuplicatePosSet(model, &at);
    itemLay(type, normal, copy);  // 0x100DEFC0
    if (PickableObject* pick = copy ? instanceOf<PickableObject>(copy) : nullptr) {
        pick->capacitySet(count);                       // +0x434
        if (0 <= countMax) pick->capacityMaxSet(countMax);  // +0x438
        pick->dropSound();                              // vt+0xF0
    }

    ai.OBJ_ControlApplySet(copy, 1);
    ai.OBJ_ControlRenderSet(copy, 1);

    // (0x1003C1F0: the result, the ray and the parameters released)
    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.rayRelease(ray);

    return copy;
}

OBJ* PlayableActor::itemLeftover(i32 type, i32 count, i32 countMax, const Gear::Mat4& matrix) {
    // 0x100DEC20
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model = inventory_ ? inventory_->itemTemplate(type) : nullptr;  // 0x1024A530
    if (!model) return nullptr;
    (void)ai.OBJ_IsDuplicated(model);

    // 0x100D9000 [I] the template's reflection (as itemThrow)
    if (!inventory_->templatePickable(type, nullptr, nullptr, nullptr, nullptr)) return nullptr;
    OBJ* copy = ai.OBJ_Duplicate(model);
    copy->matrixSetM44(&matrix);  // vt+0x40
    if (PickableObject* pick = instanceOf<PickableObject>(copy)) {
        pick->capacitySet(count);
        if (0 <= countMax) pick->capacityMaxSet(countMax);
        pick->dropSound();  // vt+0xF0
    }

    ai.OBJ_ControlApplySet(copy, 1);
    ai.OBJ_ControlRenderSet(copy, 1);
    return copy;
}

void PlayableActor::itemLay(i32 type, Gear::Vec3 normal, OBJ* copy) {
    // 0x100DEFC0: only the weapons (1..0x16)
#pragma clang fp contract(off)
    if (u32(type - 1) > 0x15 || !copy) return;
    Puppet* p = puppet();
    const Gear::Vec3 sight = (p ? p->object : object)->sightGet();  // vt+0x2C
    if (type == 4) {
        copy->xAxisBankingSet(&sight, &normal);  // vt+0x28
    } else {
        // A side at the random table's draw: −1 below 0.5 (COMISS against 0), else 1
        const f32 r = g_zd_RandomTable.next();
        const f32 s = r - 0.5f < 0.0f ? -1.0f : 1.0f;
        const Gear::Vec3 x{s * normal.x, s * normal.y, normal.z * s};

        copy->xAxisBankingSet(&x, &sight);
    }

    // 3 cm off along the normal (0x10327018)
    const Gear::Vec3 lift{normal.x * 0.03f, normal.y * 0.03f, normal.z * 0.03f};
    const Gear::Vec3 pos = copy->posGet();
    const Gear::Vec3 to{lift.x + pos.x, pos.y + lift.y, pos.z + lift.z};

    copy->posSet(&to);
}

}  // namespace Rabbids
