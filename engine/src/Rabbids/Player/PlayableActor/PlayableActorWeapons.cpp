#include "Rabbids/Coop/CoopLink.h"
#include <bit>

#include "Rabbids/Behaviours/Player/PlayerArms.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"
#include "Abi/Physics.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/MsvcRuntime.h"
// PlayableActorWeapons.cpp: rabbids::PlayableActor's weapons and the items it drops (it has no class of its
// own). The "front kick" weapon the push uses, the weapon in hand and in use, the switch, the take-out and the
// re-equip, the lowering and raising the interactions use, the shot (vt+0x1D8), the aim's state and the aim
// matrix's update, the weather's wet state on the weapon in use, and the items put on the ground as pickups
// (0x100DEA90, 0x100DECD0, 0x100DEC20, 0x100DEFC0). docs/gameplay/melee.md 2.3, 3, docs/player.md,
// Interactions and docs/gameplay/inventory.md 7.3.
// Was: playable_actor_weapon.cpp, playable_actor_drop.cpp

namespace Rabbids {

namespace {

// The puppet's actions the weapons use (docs/gameplay/melee.md 3: the melee kit's numbers, the decimal id in
// each comment; the firearms' kits keep them)
constexpr i32 kTakeOut = 0x1E;                // 30 Weapon_TakeOut
constexpr i32 kTakeIn = 0x31;                 // 49 Weapon_TakeIn
constexpr i32 kTakeOutToAim = 0x33;           // 51 TakeOutToAim
constexpr i32 kStandToCrouch = 0x34;          // 52 Weapon_StandToCrouch
constexpr i32 kTakeInFromAim = 0x36;          // 54 the take-in from the aim or a swing's action
constexpr i32 kRightShoot = 0x28;             // 40 RightShoot (the attack action when nothing else is set)
constexpr i32 kRightShootBlank = 0x29;        // 41 RightShootBlank (the attack action with the clip empty)
constexpr i32 kIronSightWait = 0x2A;          // 42 IronSight_Wait
constexpr i32 kIronSightMove = 0x2B;          // 43 IronSight_Move
constexpr i32 kAimToNeutral = 0x30;           // 48 AimToNeutre
constexpr i32 kIronSightShoot2 = 0x37;        // 55 IronSight_Shoot_2
constexpr i32 kShootBlank2 = 0x38;            // 56 ShootBlank_2
constexpr i32 kShootVariation57 = 0x39;       // 57, one of the 57..60 variations
constexpr i32 kShootVariation58 = 0x3A;       // 58
constexpr i32 kShootVariation59 = 0x3B;       // 59
constexpr i32 kShootVariation60 = 0x3C;       // 60
constexpr i32 kShootVariation66 = 0x42;       // 66, a variation
constexpr i32 kWeaponShootAction = 1;         // the weapon puppet's own 1 Shoot (refireStart)

// The behaviours' channel the aim holds (aimSet, 0x100DC1F0)
constexpr i32 kAimChannel = 0x40;

// The aim's sound global (slib::ai vt+0x88: the instance parameter 0xAC, 1 aiming, 0 not) and the weapon
// sound items of going in and out of the aim (the actor's vt+0x90, 0x1025C040)
constexpr u32 kAimSoundParameter = 0xAC;
constexpr i32 kAimInSoundItem = 0x14;
constexpr i32 kAimOutSoundItem = 0x15;

// The speeds the weapons' puppet actions play at: with the front kick out the lowering at 3 (0x100E6890,
// 0x100E5A40), its take-out at 1.75 (0x100E6170, 0x100E5870)
constexpr f32 kFrontKickLowerSpeed = 3.0f;
constexpr f32 kFrontKickTakeOutSpeed = 1.75f;

// A take-out that has played less than this (a tenth of a second) isn't lowered (0x100E6890)
constexpr f32 kTakeOutMinimumPlayed = 0.1f;

// The weapon level kept (+0xE0C) once a weapon is put away: 4, a level no weapon has ([I] the DLL's number
// is traced, its meaning is not: the application's "no level" state)
constexpr i32 kWeaponStatePutAway = 4;

// The weapon types (the DLL's m_WeaponType, +0x278; the same names as HumanPuppetFPS.cpp's): the bat and
// the two more melee weapons, the crossbow, the throwables (0x51..0x55) and the traps (0x12E, 0x12F)
constexpr i32 kWeaponTypeCrossbow = 4;
constexpr i32 kWeaponTypeBat = 6;
constexpr i32 kWeaponTypeMelee15 = 0x15;
constexpr i32 kWeaponTypeMelee16 = 0x16;
constexpr i32 kWeaponTypeGrenade = 0x51;
constexpr i32 kWeaponTypeMolotov = 0x52;
constexpr i32 kWeaponTypeThrowable53 = 0x53;
constexpr i32 kWeaponTypeFlare = 0x55;
constexpr i32 kWeaponTypeTrap12E = 0x12E;
constexpr i32 kWeaponTypeTrap12F = 0x12F;
constexpr i32 kWeaponTypeShotgun = 2;       // the types of the refire ratios (0x100E19E0)
constexpr i32 kWeaponTypeRefire11 = 0x11;
constexpr i32 kWeaponTypeRefire12 = 0x12;

// The weapon types 1..0x16 are the player's hand-held weapons: an item of those types is laid down as a
// weapon (0x100DEFC0), counted as `type - 1` against the last index
constexpr u32 kHandheldTypeLastIndex = 0x15;

// The pending ratios the refire sets by the weapon's type (0x100E19E0)
constexpr f32 kRefireRatioType11And12 = 0.15f;  // 0x3E19999A, for 0x11 and 0x12
constexpr f32 kRefireRatioType2 = 0.3f;         // 0x3E99999A, for 2

// The weather's states (+0xF8C): the material groups and the emitters' IDs 1 (light) and 2 (heavy) of a
// weapon that is exposed to it (0x100E1EF0)
constexpr i64 kWeatherLight = 1;
constexpr i64 kWeatherHeavy = 2;

// The modifier types OBJ_MDFGet asks the weapon's object for: its visual (materials) and its particles
constexpr i64 kModifierVisual = 3;
constexpr i64 kModifierParticles = 10;

// The material animation's parameters (MATANIM_GetInt / SetInt): a layer on or off, and the layer count
constexpr i64 kMatAnimLayerActive = 0x10000001;
constexpr i64 kMatAnimLayerCount = 0x10000002;

// The particle modifier's parameters (MDF_Geti: its sub-system count and a sub-system's handle; the
// sub-system's ID with PAR_SubFX_Geti, its emission with PAR_SubFX_Seti)
constexpr i64 kParticleSubSystemCount = 0x32;
constexpr i64 kParticleSubSystem = 0x33;
constexpr i64 kSubSystemId = 0x3F;
constexpr i64 kSubSystemEmitting = 0x3A;

// The dropped item's throw (0x100DEA90, 0x100DECD0, 0x100DEFC0)
constexpr f32 kDropPitch = std::bit_cast<f32>(0x3F490FDBu);  // π/4 (0x10301500): the direction tilted up
constexpr f32 kTwoPi = 6.2831855f;                          // the random turn about the banking axis
constexpr f32 kDropReach = 2.0f;                            // the throw's direction is twice the unit sight
constexpr f32 kDropBackOff = 0.01f;                         // 1 cm back along the throw (0x103199F4)
constexpr f32 kDropLift = 0.03f;                            // 3 cm off along the normal (0x10327018)

// The throw's ray: the default query mask 0x52801 without the bits 0x2000, 0x4000 and 0x40000
// (+0x10 &= 0xFFFB9FFF), world 0, one hit
constexpr u32 kDropRayMask = 0x52801u & 0xFFFB9FFFu;

bool isLowerAction(i32 actionId) {
    return actionId == kTakeIn || actionId == kStandToCrouch || actionId == kTakeInFromAim;
}

// The melee weapon types (the bat and the two more): their aim empties the slot, they have no aim sound
bool isMeleeType(i32 weaponType) {
    return weaponType == kWeaponTypeBat || weaponType == kWeaponTypeMelee15 || weaponType == kWeaponTypeMelee16;
}

void loweredCallback(void* context, i32, i32) {
    // 0x100E62B0 (any end reason)
    static_cast<PlayableActor*>(context)->weaponLowered();
}

void takeOutCallback(void* context, i32 actionId, i32) {
    // 0x100E6170 as the switch's lowering's end callback (its second argument 0)
    static_cast<PlayableActor*>(context)->takeOut(actionId, 0);
}

// 0x100DF230: the puppet plays a swing or an aim action (40..43, 48, 55..60, 66)
bool swingOrAimAction(i32 actionId) {
    switch (actionId) {
        case kRightShoot:
        case kRightShootBlank:
        case kIronSightWait:
        case kIronSightMove:
        case kAimToNeutral:
        case kIronSightShoot2:
        case kShootBlank2:
        case kShootVariation57:
        case kShootVariation58:
        case kShootVariation59:
        case kShootVariation60:
        case kShootVariation66:
            return true;
        default:
            return false;
    }
}

}  // namespace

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

    OBJ* weaponObject = weapon->puppet()->object;
    if (!weaponObject) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const bool rendered = ai.OBJ_IsRender(weaponObject) != 0;
    if (rendered && weaponHidden_) {
        ai.OBJ_ControlRenderSet(weaponObject, 0);
    } else if (!rendered && !weaponHidden_) {
        ai.OBJ_ControlRenderSet(weaponObject, 1);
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

    Puppet* actorPuppet = puppet()->puppetOfKind(0);
    const bool wanted = weapon->hasDepthRange();
    if (actorPuppet->hasDepthRange() != wanted) actorPuppet->depthRangeSet(wanted, false);  // vt+0x14C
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
    Weapon_Puppet* weaponPuppet = weaponInUse_ ? weaponInUse_->weaponPuppet(0) : nullptr;
    if (!weaponPuppet || !weaponPuppet->object) {
        if (exposed) weatherWeaponOn_ = false;
        return;
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* weaponObject = weaponPuppet->object;

    // 0x10010E20(object, 0, 1, on) then (.., 2, on): the first visual's group 1 (light) and group 2
    // (heavy) levels, each on only while the weapon is exposed to that state. [I] One pass over the
    // entries for both groups: the DLL walks them twice, and its second MATANIM_CreateInstanceAnim
    // of a never-wetted weapon (before the first instance's registration, the render's next start)
    // makes a second instance, which the render never draws (docs/deviations.md T348)
    if (MDF* visual = ai.OBJ_MDFGet(weaponObject, kModifierVisual, 0)) {
        if (MAT* material = ai.VIS_MaterialGet(visual)) {
            const i64 subMaterials = ai.MAT_SubCountGet(material);
            for (i64 subMaterial = 0; subMaterial < subMaterials; ++subMaterial) {
                const i64 instance = ai.MATANIM_CreateInstanceAnim(visual, subMaterial);
                if (!instance) continue;

                const i64 levels = ai.MATANIM_GetInt(instance, 0, kMatAnimLayerCount);
                for (i64 level = 0; level < levels; ++level) {
                    const i64 group = ai.MATANIM_CustomBitsGet(visual, subMaterial, level);
                    if (group == kWeatherLight || group == kWeatherHeavy)
                        ai.MATANIM_SetInt(instance, i32(level), kMatAnimLayerActive,
                                          exposed && weatherState == group ? 1 : 0);
                }
            }
        }
    }

    if (MDF* particles = ai.OBJ_MDFGet(weaponObject, kModifierParticles, 0)) {
        const i64 count = ai.MDF_Geti(particles, kParticleSubSystemCount, 0);
        for (i64 i = 0; i < count; ++i) {
            const i64 subSystem = ai.MDF_Geti(particles, kParticleSubSystem, i);
            const i64 id = ai.PAR_SubFX_Geti(subSystem, kSubSystemId, 0);
            if (id == kWeatherLight || id == kWeatherHeavy)
                ai.PAR_SubFX_Seti(subSystem, kSubSystemEmitting, 0, exposed && weatherState == id ? 1 : 0);
        }
    }
}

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
    const bool fromAim = aiming_ || swingOrAimAction(puppet() ? puppet()->actions().action() : -1);
    const i32 lowerActionId = fromAim ? kTakeInFromAim : kTakeIn;
    if (!weaponInUse_) {
        takeOut(lowerActionId, 0);
        return;
    }

    bool lower = true;
    const i32 type = weaponInUse_->weaponType();
    if (type == kWeaponTypeGrenade || type == kWeaponTypeMolotov || type == kWeaponTypeFlare ||
        type == kWeaponTypeTrap12E || type == kWeaponTypeTrap12F) {
        lower = weaponInUse_->clip() >= 1 && !throwableReplacing_;
        throwableReplacing_ = false;
    }

    HumanPuppet* humanPuppet = puppet();

    // A take-out that hasn't played a tenth of a second yet isn't lowered: the new weapon comes out
    // (0x102731E0 × 0x1025BDC0: [I] of the current action, their arguments aren't read)
    if (humanPuppet &&
        (humanPuppet->actions().action() == kTakeOut || humanPuppet->actions().action() == kTakeOutToAim)) {
        const i32 currentAction = humanPuppet->actions().action();
        if (humanPuppet->actionDuration(currentAction) * humanPuppet->actions().nodeRatio(currentAction) <
            kTakeOutMinimumPlayed)
            lower = false;
    }

    weaponInUse_->swapOutSound();  // 0x100DD480 on the weapon in use (+0xDE0)
    if (lower) humanPuppet->playAction(lowerActionId, true, false, 0);  // 0x1025BF60

    // Its speed: 3 with the front kick out, else the weapon in use's handling modifiers' Switch_In
    // (+4; 1 without)
    f32 speed = kFrontKickLowerSpeed;
    if (!kickOut_) {
        const WeaponModifiers* modifiers = handlingModifiers(weaponInUse_);
        speed = modifiers ? modifiers->switchIn : 1.0f;
    }

    if (lower) {
        humanPuppet->actions().speedSet(lowerActionId, speed);                      // 0x1025BF00
        humanPuppet->actions().endCallbackSet(this, &takeOutCallback);              // 0x1025BC10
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
    weaponState_ = kWeaponStatePutAway;
    const bool again = weaponInUse_ && weaponInUse_ == frontKick_;
    weaponInUse_ = weaponInHand();
    reEquip();
    if (puppet_) puppet()->kitMergeRequest(true);
    if (how == 2) return;

    puppet()->playAction(kTakeOut, true, false, 0);  // 0x1025BF60(0x1E, 1, 0)
    f32 speed = kFrontKickTakeOutSpeed;
    if (!again) {
        const WeaponModifiers* modifiers = handlingModifiers(weaponInUse_);
        speed = modifiers ? modifiers->switchOut : 1.0f;
    }

    puppet()->actions().speedSet(kTakeOut, speed);
}

void PlayableActor::throwableFinished(i32 type, i32 count, bool forced) {
    // 0x100E5060: no switch until the current item is spent. With nothing to take out (no other
    // stack, holster, bat or Browning) the spent item stays in use: docs/known-bugs.md #201.
    if (count != 0 || !(type == kWeaponTypeGrenade || type == kWeaponTypeMolotov || type == kWeaponTypeThrowable53 ||
                        type == kWeaponTypeFlare || type == kWeaponTypeTrap12E || type == kWeaponTypeTrap12F))
        return;

    const DRCManager* drc = DRCManager::instance();
    if (AppInventory* inventory = drc ? drc->inventory() : nullptr)
        throwableReplacing_ = inventory->replaceSpentThrowable(type, forced);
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
    const GameManager* gameManager = GameManager::instance();

    return gameManager ? gameManager->weaponModifiers(category, i32(level)) : nullptr;  // 0x10289D90
}

f32 PlayableActor::zoomDone() const {
    // 0x100DCDC0
    return zoomCurve_ ? zoomT_ / g_AIFunctionTable->MTH_FloatCurveMaxXGet(zoomCurve_) : 1.0f;
}

void PlayableActor::lowerWeapon(f32 speed) {
    // 0x100E5A40: 49 Weapon_TakeIn (54 from the aim, vt+0x1CC, or a swing's action, 0x100DF230), 52
    // Weapon_StandToCrouch in a crouch area (vt+0x134)
    Weapon_Entity* inHand = weaponInHand();  // vt+0x1D4
    i32 actionId = (aiming_ || swingOrAimAction(puppet()->actions().action())) ? kTakeInFromAim : kTakeIn;
    if (inCrouchArea()) actionId = kStandToCrouch;

    if (0.0f < speed) {
        puppet()->playAction(actionId, true, false, 0);  // 0x1025BF60
        if (inHand) inHand->swapOutSound();              // 0x100DD480 on the weapon in hand
        if (kickOut_) speed = kFrontKickLowerSpeed;
        puppet()->actions().speedSet(actionId, speed);                // 0x1025BF00
        puppet()->actions().endCallbackSet(this, &loweredCallback);   // 0x1025BC10

        return;
    }

    loweredCallback(this, -1, 0);  // 0x100E62B0 at once
}

void PlayableActor::raiseWeapon(bool wait) {
    // 0x100E5870: the re-equip (0x100E5E00), the lowering cancelled when it's the action (pup
    // vt+0x130: its end callback isn't called), 30 Weapon_TakeOut (1.75× for the front kick), the
    // weapon's shapes shown (vt+0x14C(1, 0)), then with `wait` behaviour 0x48
    reEquip();
    if (isLowerAction(puppet()->actions().action())) puppet()->actions().cancel();

    puppet()->playAction(kTakeOut, true, false, 0);
    if (weaponInUse_ && weaponInUse_ == frontKick_) puppet()->actions().speedSet(kTakeOut, kFrontKickTakeOutSpeed);

    // vt+0x14C(1, 0): the weapon's shapes shown, the body's depth range on
    puppet()->depthRangeSet(true, false);
    if (wait) {
        BehaviourHandle afterRaise;
        startDirect(afterRaise, std::make_unique<BehaviourAfterRaise>());
    }
}

bool PlayableActor::lowerPending() const {
    // 0x100E6DC0
    const i32 actionId = puppet()->actions().action();
    return isLowerAction(actionId) && puppet()->actions().pending(actionId);  // 0x1025BEC0
}

bool PlayableActor::lowering() const { return isLowerAction(puppet()->actions().action()); }  // 0x100E6D90

bool PlayableActor::loweredOrNone() const {
    // 0x100E6D30
    const i32 actionId = puppet()->actions().action();
    if (!isLowerAction(actionId)) return true;

    return !puppet()->actions().pending(actionId) && puppet()->actions().notPlaying(actionId);  // 0x1025BE80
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
    weaponState_ = kWeaponStatePutAway;
    if (puppet_) puppet()->depthRangeSet(false, false);
}

void PlayableActor::shoot(i32 attack, const WeaponHits& hits) {
    // vt+0x1D8 (0x100E6760) -> the Actor's 0x10255FD0: the weapon in hand (or +0xE18's) moving or
    // not (+0x5C8, vt+0x6C > 1e-7), its matrix (0x10057500), Shoot from its translation along its Y
    // (vt+0x154), the hits into its paf records (0x100508F0)
    Weapon_Entity* weapon = weaponInHand();
    if (!weapon && !frontKick_) return;
    if (!weapon) return;  // (the DLL dereferences the null weapon here: never with the front kick)

    weapon->movingSet(1e-07f < speed());
    weapon->matrixUpdate();
    const Gear::Mat4& matrix = weapon->matrix();
    const bool dry = weapon->clipEmpty();
    weapon->shoot(attack, {matrix.m[12], matrix.m[13], matrix.m[14]}, {matrix.m[4], matrix.m[5], matrix.m[6]});
    weapon->pafRecordsFrom(hits);

    // 0x100E6760's own: the empty clip's flag (+0xDEF), and with a shot the first-person puppet's
    // vt+0x184 (+0x75C, the shot's feedback); (the DRC's and the empty clip's: [I] not mirrored)
    emptyClip_ = weapon->clipEmpty();
    if (!emptyClip_ && puppet_) puppet()->shotFeedbackSet();

    // Ours (co-op): the other players see the shot on this player's body (a remote body's own shot is its owner's)
    // (a gun's shot here; a blow's and a throw's are told when their action starts: BehaviourShoot::enter)
    // (its impacts first, coop.md 12.58: the body shows them where this machine's rays found them)
    if (!remoteBody() && !weapon->handToHand() && weapon->weaponType() < kRemoteThrowableTypeFirst) {
        if (dry) {
            CoopLink::bodyEventSend(u8(RemoteBodyEvent::DryClick), weapon->weaponType(), 0);
            return;
        }
        CoopLink::shotImpactsSend(weapon->pafRecords(), weapon->weaponType());
        CoopLink::bodyEventSend(u8(RemoteBodyEvent::Shot), weapon->weaponType(), attack);
    }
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
    i32 soundItem = -1;

    if (!on) {
        if (!m_Aiming_CrosshairActivate) crosshairHide();
        behaviourMaskSet(mask & ~u32(kAimChannel));
        g_slib_ai->instanceParamSet(0, kAimSoundParameter, 0.0f);
        if (weaponInUse_) {
            curve = weaponInUse_->aimOutCurve();
            if (zoomCurve_ == weaponInUse_->aimInCurve()) frac = 1.0f - zoomDone();
            if (!isMeleeType(weaponInUse_->weaponType())) soundItem = kAimOutSoundItem;
        }
    } else {
        behaviourMaskSet(mask | kAimChannel);
        if (!m_Aiming_CrosshairActivate) crosshairHide();
        g_slib_ai->instanceParamSet(0, kAimSoundParameter, 1.0f);
        if (weaponInUse_) {
            curve = weaponInUse_->aimInCurve();
            if (!isMeleeType(weaponInUse_->weaponType())) soundItem = kAimInSoundItem;
        }
    }

    if (soundItem != -1) playItem(soundItem, 1);  // vt+0x90 (0x1025C040)

    f32 speed = 1.0f;
    if (const WeaponModifiers* modifiers = handlingModifiers(weaponInHand()))
        speed = on ? modifiers->aimOut : modifiers->aimIn;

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
    if (Hud* hud = gameHud()) {
        if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);
    }
}

void PlayableActor::weaponAimUpdate(f32 dt) {
    // 0x100E6DF0: with a weapon in use, its aim matrix (0x100E4EC0) the view's (vt+0x200 =
    // 0x100E5BC0: the player's camera's object's matrix, 0x100DF330(4); the DRC's and the game
    // flags' bit 12's aim from the screen: [I] none); then the reload's part (+0xDE4, the automatic
    // request after a dry shot: PlayableActorInventory.cpp)
    if (!weaponInUse_) return;

    Gear::Mat4 aimMatrix = Gear::Mat4::identity();

    // The sniper the GamePad's current application (0x102ABD10(7)): its view's matrix (0x101D7F00,
    // copied by 0x10044650)
    const DRCManager* drc = DRCManager::instance();
    const APPAim* sniper = drc && drc->current() == DRCManager::kSniper
                               ? dynamic_cast<const APPAim*>(drc->applicationAt(DRCManager::kSniper))
                               : nullptr;

    if (sniper)
        aimMatrix = sniper->viewMatrix();
    else if (camera_)
        camera_->object->matrixGetM44(&aimMatrix);

    weaponInUse_->aimMatrixSet(aimMatrix);
    reloadRequestUpdate(dt);
}

f32 PlayableActor::footkickSpeed(f32 ratio, f32 strain) const {
    // 0x100DF1E0 (the curve isn't tested: PC_Actor's is PushBack_AnimSpeedRatio_Default)
    return (g_AIFunctionTable->MTH_FloatCurve(m_Footkick_AnimSpeedRatioCurve, ratio) - 1.0f) * strain + 1.0f;
}

i32 PlayableActor::attackAction() const {
    // 0x100E5C30
    Weapon_Entity* weapon = weaponInHand();
    if (!weapon) return -1;

    const bool empty = weapon->clipEmpty();  // 0x100542C0
    i32 actionId = weapon->shootAction(0);   // vt+0x118
    if (actionId == -1) actionId = kRightShoot;
    if (empty) actionId = kRightShootBlank;

    return actionId;
}

bool PlayableActor::attackActionPlaying() const {
    // 0x100E0690
    const HumanPuppet* humanPuppet = puppet();
    const i32 current = humanPuppet ? humanPuppet->actions().action() : -1;  // +0xBC's +0xE8
    return current == attackAction();
}

bool PlayableActor::chainReady() const {
    // 0x10255E70
    const Weapon_Entity* weapon = weaponInHand();
    return !weapon || weapon->chainReady();
}

void PlayableActor::refireStart() {
    // 0x100E19E0: the ratio by the weapon in use's (+0xDE0) type: 0.15 for 0x11 / 0x12, 0.3 for 2,
    // else 0; the attack action played (0x1025BF60 with b1 1) and the puppet's pending ratio set
    // (vt+0x94(0), 0x10273610); the weapon in use's puppet's (+0xBC, vt+0x94(0)) 1 Shoot (vt+0x128
    // with b1 1) and the same ratio
    if (attackActionPlaying() || !weaponInUse_) return;

    const i32 type = weaponInUse_->weaponType();
    f32 ratio = 0.0f;
    if (type == kWeaponTypeRefire11 || type == kWeaponTypeRefire12)
        ratio = kRefireRatioType11And12;
    else if (type == kWeaponTypeShotgun)
        ratio = kRefireRatioType2;

    const i32 actionId = attackAction();
    HumanPuppet* humanPuppet = puppet();
    if (humanPuppet) {
        humanPuppet->playAction(actionId, true, false, 0);
        humanPuppet->actions().ratioSet(ratio);
    }

    if (Puppet* weaponPuppet = weaponInUse_->puppet()) {
        weaponPuppet->playAction(kWeaponShootAction, true, false, 0);
        weaponPuppet->actions().ratioSet(ratio);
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
    Puppet* humanPuppet = puppet();      // +0xBC

    if (MDF* dyn = humanPuppet ? humanPuppet->dyn() : nullptr) {  // its +0x1F8
        (void)ai.DYN_ZDMSizeGet(dyn, 0);  // (read, unused)
        ai.DYN_ZDMGlobalPosGet(dyn, 0, &from);
        const OBJ* sightObject = humanPuppet ? humanPuppet->object : object;
        Gear::Vec3 direction = sightObject->sightGet();                                      // vt+0x2C
        direction = turnAbout(direction, kDropPitch, object->xAxisGet());                    // 0x10301500, π/4
        const f32 draw = g_zd_RandomTable.next();
        direction = turnAbout(direction, draw * kTwoPi, object->bankingGet());               // vt+0x34
        along = {direction.x * kDropReach, direction.y * kDropReach, direction.z * kDropReach};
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
    if (Puppet* humanPuppet = puppet()) {
        if (Puppet* bodyPuppet = humanPuppet->puppetOfKind(0)) params->ignoreObject(bodyPuppet->object);
    }

    params->queryMaskSet(kDropRayMask, 0);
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
        at = {hit->position.x - along.x * kDropBackOff, hit->position.y - along.y * kDropBackOff,
              hit->position.z - along.z * kDropBackOff};
        normal = hit->normal;
    }

    OBJ* copy = ai.OBJ_DuplicatePosSet(model, &at);
    itemLay(type, normal, copy);  // 0x100DEFC0
    if (PickableObject* pickable = copy ? instanceOf<PickableObject>(copy) : nullptr) {
        pickable->capacitySet(count);  // +0x434
        if (0 <= countMax) pickable->capacityMaxSet(countMax);  // +0x438
        pickable->dropSound();  // vt+0xF0
    }

    ai.OBJ_ControlApplySet(copy, 1);
    ai.OBJ_ControlRenderSet(copy, 1);
    CoopLink::pickupMade(copy, type, count, countMax, false);  // ours (co-op): a dropped item is the host's, shared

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
    if (PickableObject* pickable = instanceOf<PickableObject>(copy)) {
        pickable->capacitySet(count);
        if (0 <= countMax) pickable->capacityMaxSet(countMax);
        pickable->dropSound();  // vt+0xF0
    }

    ai.OBJ_ControlApplySet(copy, 1);
    ai.OBJ_ControlRenderSet(copy, 1);
    CoopLink::pickupMade(copy, type, count, countMax, false);  // ours (co-op): a dropped item is the host's, shared
    return copy;
}

void PlayableActor::itemLay(i32 type, Gear::Vec3 normal, OBJ* copy) {
    // 0x100DEFC0: only the weapons (1..0x16)
#pragma clang fp contract(off)
    if (u32(type - 1) > kHandheldTypeLastIndex || !copy) return;

    Puppet* humanPuppet = puppet();
    const Gear::Vec3 sight = (humanPuppet ? humanPuppet->object : object)->sightGet();  // vt+0x2C
    if (type == kWeaponTypeCrossbow) {
        copy->xAxisBankingSet(&sight, &normal);  // vt+0x28
    } else {
        // A side at the random table's draw: −1 below 0.5 (COMISS against 0), else 1
        const f32 draw = g_zd_RandomTable.next();
        const f32 side = draw - 0.5f < 0.0f ? -1.0f : 1.0f;
        const Gear::Vec3 flipped{side * normal.x, side * normal.y, normal.z * side};

        copy->xAxisBankingSet(&flipped, &sight);
    }

    // 3 cm off along the normal (0x10327018)
    const Gear::Vec3 lift{normal.x * kDropLift, normal.y * kDropLift, normal.z * kDropLift};
    const Gear::Vec3 pos = copy->posGet();
    const Gear::Vec3 to{lift.x + pos.x, pos.y + lift.y, pos.z + lift.z};

    copy->posSet(&to);
}

}  // namespace Rabbids
