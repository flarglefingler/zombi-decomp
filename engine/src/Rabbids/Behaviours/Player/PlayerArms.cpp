#include "Rabbids/Behaviours/Player/PlayerArms.h"

#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Behaviours/Player/PlayerShooting.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// PlayerArms (source): the five behaviours of PlayerArms.h, in the order of the header (aim, arms, arms while
// aiming, after raise); the actions, behaviour ids and thresholds they use are named in the block below.
// Was: behaviour_aim.cpp, behaviour_arms.cpp, behaviour_arms_aim.cpp, behaviour_after_raise.cpp (behaviour_aim_end.h
// has no source: its update is in the header).
namespace Rabbids {

namespace {

// The puppet's actions of the first-person kit (the numbers are the ids the comments below use)
constexpr i32 kMove = 38;                   // 38 Weapon_Move
constexpr i32 kWait = 39;                   // 39 Weapon_Wait_WithBreathless
constexpr i32 kCrouchWait = 210;            // 210 Crouch_Wait
constexpr i32 kCrouchMove = 211;            // 211 Crouch_Move
constexpr i32 kTakeOut = 0x1E;              // 30 Weapon_TakeOut
constexpr i32 kNeutreToAim = 0x2F;          // 47 Weapon_Pickaxe_NeutreToAim (the raise into the aim)
constexpr i32 kAimToNeutre = 0x30;          // 48 AimToNeutre (the lowering out of the aim)
constexpr i32 kTakeIn = 0x31;               // 49 Weapon_TakeIn (a lowering; kTakeOut = 0x1E: the aim's, above)
constexpr i32 kTakeOutToAim = 0x33;         // 51 TakeOutToAim
constexpr i32 kTakeInFromAim = 0x36;        // 54 (a lowering)
constexpr i32 kRushToAim = 0x3E;            // 62 RushToAim
constexpr i32 kRush = 0x2C;                 // 44 the rush (generic 0x2002E)
constexpr i32 kRushLoop = 0x35;             // 53 the rush (generic 0x2002F)
constexpr i32 kReloadToAim = 0x5D;          // 93 ReloadToAim
constexpr i32 kReloadToAimOneByOne = 0x5E;  // 94 the same for a one-by-one reload at an expert level
constexpr i32 kIronSightShoot = 0x28;       // 40 IronSight_Shoot
constexpr i32 kIronSightWait = 42;          // 42 IronSight_Wait
constexpr i32 kIronSightMove = 43;          // 43 IronSight_Move

constexpr i32 kGaitWalk = 0;         // the puppet's gait: walking (1 running)
constexpr i32 kGaitAim = 2;          // the puppet's gait while aiming (0x100E0780(2))
constexpr i32 kCategoryNeutral = 0;  // the puppet's category 0
constexpr i32 kCategoryAiming = 5;   // the puppet's category 5: the aim's steering (STEERING_SPEED_MAX_AIMING)

constexpr f32 kMovingSpeed = 0.05f;      // m/s above which the arms play their move action
constexpr f32 kTakeOutBlendRate = 3.0f;  // the take-out's blend into the aim: a third of a second

// The actions the arms-aim behaviour doesn't cut while they play or are pending: 47 NeutreToAim, 62 RushToAim, 93
// ReloadToAim, 94, 51 TakeOutToAim, 40 IronSight_Shoot (not 41, IronSight_ShootBlank:
// docs/known-bugs.md #70)
bool keptWhilePlaying(i32 action) {
    return action == kNeutreToAim || action == kRushToAim || action == kReloadToAim || action == kReloadToAimOneByOne ||
           action == kTakeOutToAim || action == kIronSightShoot;
}

}  // namespace

void BehaviourAim::enter(bool resumed) {
    // 0x100F6AD0: (+0x11 cleared; resumed, 0x100DC4B0 asked, its answer unused) the HUD's flag
    // (+0x10) cleared; aiming (0x100DC1F0(1)); the weapon in hand aiming too (0x10057320(1)); the
    // action: from a take-out in mode 0, 51 TakeOutToAim at the take-out's ratio; mode 1 (after a
    // reload), 93 ReloadToAim, 94 for a one-by-one reload (+0x28C) at an expert level (vt+0x210 at
    // the handling level, 0x1019ABE0); else 47 NeutreToAim, or 62 from the rush (44 / 53)
    // when the kit has it, mode 2; the blend (+0xC) 0; with a weapon in hand its action's speed the
    // handling modifiers' Aim_Out (+0x10: 0x1019ABE0, 0x10289D90, 0x1025BF00)
    (void)resumed;
    PlayableActor* actor = actor_;
    if (!actor) return;

    HumanPuppet* puppet = actor->puppet();
    hud_ = false;
    actor->aimSet(true);

    if (Weapon_Entity* weapon = actor->weaponInHand()) weapon->aimingSet(true);

    const i32 current = puppet ? puppet->actions().action() : -1;
    i32 aimAction = kNeutreToAim;

    if (mode_ == 0 && current == kTakeOut) {
        aimAction = kTakeOutToAim;
        puppet->playAction(aimAction, true, false, 0);
        puppet->actions().ratioSet(puppet->actions().nodeRatio(kTakeOut));  // 0x10273260(0x1E), 0x10273610
    } else if (mode_ == 1) {
        aimAction = kReloadToAim;
        if (const Weapon_Entity* weapon = actor->weaponInHand(); weapon && weapon->reloadOneByOne()) {
            const u32 level = actor->player() ? actor->player()->weaponLevel(u32(weapon->handlingCategory())) : 0;
            if (actor->expertReload(i32(level))) aimAction = kReloadToAimOneByOne;
        }

        puppet->playAction(aimAction, true, false, 0);
    } else {
        if ((current == kRush || current == kRushLoop) && puppet->hasAction(kRushToAim, true)) aimAction = kRushToAim;
        puppet->playAction(aimAction, true, false, 0);
        mode_ = 2;
    }

    blend_ = 0.0f;

    if (const WeaponModifiers* modifiers = actor->handlingModifiers(actor->weaponInHand()); modifiers && puppet)
        puppet->actions().speedSet(aimAction, modifiers->aimOut);
}

i32 BehaviourAim::update(f32 dt, bool abort) {
    // 0x100FA8F0
    PlayableActor* actor = actor_;
    if (!actor || !actor->aiming()) return kDone;

    // Aborted: unless the weapon in hand's shot runs (vt+0x1F4 = 0x10255F20: its vt+0x138)
    if (abort) {
        Weapon_Entity* weapon = actor->weaponInHand();
        if (!(weapon && weapon->shotRunning())) return kAborted;
    }

    HumanPuppet* puppet = actor->puppet();

    // While the aim's zoom curve (the running zoom's slot, +0xBB4) hasn't reached its last x, none
    // of this: the gait 2 (0x100E0780(2)) when the puppet's isn't; the first-person puppet's
    // category 5; the weapon in use (+0xDE0) armed for the re-fire (+0x4B8, +0x4B9) with a round:
    // behaviour 0x5F (0x100EB560) started directly (0x10253F60), its chambering. (The DRC's parts:
    // [I] not mirrored.)
    if (!(actor->zoomCurve() && actor->zoomDone() < 1.0f)) {
        if (puppet) {
            if (puppet->gait() != kGaitAim) actor->setGait(kGaitAim);

            Puppet* firstPerson = puppet->puppetOfKind(1);
            if (firstPerson && !firstPerson->category(kCategoryAiming)) firstPerson->categorySet(kCategoryAiming);
        }

        const Weapon_Entity* weaponInUse = actor->weaponInUse();
        if (weaponInUse && weaponInUse->autoRefireReady() && !weaponInUse->clipEmpty()) {
            BehaviourHandle handle;
            actor->startDirect(handle, std::make_unique<BehaviourRefire>());
        }
    }

    // 0x100FA8F0: after the aim zoom has completed, the held action 5 opens application 7
    // for a weapon with m_DRC_HaveAimApplication. Behaviour 0x22 (reload) blocks the switch.
    if (Weapon_Entity* weapon = actor->weaponInHand(); weapon && weapon->drcHaveAimApplication()) {
        DRCManager* drc = DRCManager::instance();
        const PlayerManager* playerManager = actor->manager();

        if (drc && drc->applicationAt(DRCManager::kSniper) && drc->current() != DRCManager::kSniper && playerManager &&
            playerManager->held(action::Scope) && !actor->isRunning(kBehaviourReload) &&
            !(actor->zoomCurve() && actor->zoomDone() < 1.0f)) {
            weapon->scopeSet(true);  // 0x100552C0
            drc->sniperOpen();
            hud_ = false;
        }
    }

    // Mode 0: the take-out's action blended into 51 over a third of a second (vt+0x13C on 51)
    if (mode_ == 0 && puppet) {
        f32 newBlend = dt * kTakeOutBlendRate + blend_;
        if (1.0f - newBlend < 0.0f) newBlend = 1.0f;
        blend_ = newBlend;

        // 0x100FA8F0: the active puppet's action 51 blends its take-out
        // and aim branches through tree variables 0 and 1 (vt+0x13C, 0x10273630).
        if (Puppet* active = puppet->puppetOfKind(0)) {
            active->actionVariableSet(kTakeOutToAim, 0, 1.0f - blend_);
            active->actionVariableSet(kTakeOutToAim, 1, blend_);
        }
    }

    return kRunning;
}

i32 BehaviourAim::stop(i32 reason) {
    // 0x100F8C10: (+0x11 cleared) the weapon in hand not aiming (0x10057320(0)); (the HUD's and the
    // DRC's parts); mode 2; the exit (vt+0x1C: nothing); not aiming (0x100DC1F0(0)); the first-person
    // puppet's category back to 0; the gait 0 when it was 2; 48 AimToNeutre, with a weapon in hand at
    // its handling modifiers' Aim_In (+0xC); a stop to resume (3) returns 2
    PlayableActor* actor = actor_;

    if (actor) {
        if (Weapon_Entity* weapon = actor->weaponInHand()) {
            weapon->aimingSet(false);

            // 0x100F8C10: close application 7 and restore the two opening angles on aim exit.
            if (weapon->drcHaveAimApplication()) {
                if (DRCManager* drc = DRCManager::instance(); drc && drc->current() == DRCManager::kSniper) {
                    drc->sniperClose();
                    weapon->scopeSet(false);
                }
            }
        }

        mode_ = 2;
        exit(reason == kAborted);
        if (actor->aiming()) actor->aimSet(false);

        HumanPuppet* puppet = actor->puppet();
        if (puppet) {
            Puppet* firstPerson = puppet->puppetOfKind(0);
            if (firstPerson && firstPerson->category(kCategoryAiming)) firstPerson->categorySet(kCategoryNeutral);

            if (puppet->gait() == kGaitAim) actor->setGait(kGaitWalk);

            puppet->playAction(kAimToNeutre, true, false, 0);
            if (const WeaponModifiers* modifiers = actor->handlingModifiers(actor->weaponInHand()))
                puppet->actions().speedSet(kAimToNeutre, modifiers->aimIn);
        }
    }

    return reason == kAborted ? kFailed : reason;
}

i32 BehaviourArms::update(f32, bool abort) {
    // 0x1000E8A0
    if (abort) return kDone;

    HumanPuppet* puppet = actor_->puppet();
    i32 wanted = kWait;
    if (kMovingSpeed < actor_->speed() && puppet && puppet->onGround()) wanted = kMove;  // vt+0x6C, vt+0xCC

    if (actor_->inCrouchArea() && actor_->isRunning(kBehaviourCrouched))
        wanted = wanted == kMove ? kCrouchMove : kCrouchWait;

    if (!puppet) return kRunning;

    const PuppetActions& actions = puppet->actions();
    const i32 current = actions.action();

    // (48, AimToNeutre, isn't interrupted while it plays or is pending)
    if (current == kAimToNeutre) {
        if (!actions.notPlaying(kAimToNeutre)) return kRunning;
        if (actions.pending(kAimToNeutre)) return kRunning;
    }

#ifdef ZD_VR
    // The player's own hand shoots without the aim, whose arms leave the shot's action to its end (BehaviourArmsAim): the
    // chambering and a throw's release are in it
    if (actor_->handWeapon() && current == kIronSightShoot &&
        (!actions.notPlaying(current) || actions.pending(current)))
        return kRunning;
#endif

    if (current == wanted && !actions.notPlaying(wanted)) return kRunning;

    play(wanted, true, false);  // 0x1000EBC0
    return kRunning;
}

i32 BehaviourArmsAim::update(f32, bool abort) {
    // 0x1000E7D0
    if (abort) return kAborted;

    HumanPuppet* puppet = actor_->puppet();
    const bool moving = kMovingSpeed < actor_->speed() && puppet && puppet->onGround();  // vt+0x6C, vt+0xCC
    const i32 wanted = moving ? kIronSightMove : kIronSightWait;

    if (!puppet) return kRunning;

    const PuppetActions& actions = puppet->actions();
    const i32 current = actions.action();  // +0xE8

    // 0x1025BE80 (it has played) / 0x1025BEC0 (pending)
    if ((!actions.notPlaying(current) || actions.pending(current)) && keptWhilePlaying(current)) return kRunning;

    if (current == wanted && !actions.notPlaying(wanted)) return kRunning;

    play(wanted, true, false);  // 0x1000EBC0

    return kRunning;
}

i32 BehaviourAfterRaise::update(f32, bool) {
    // 0x100FB390 (dt and abort ignored)
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();
    if (!puppet) return kDone;

    // 0x100E6AC0: done unless the action is a lowering (49, 54) or the TakeOut still asked or
    // playing
    const PuppetActions& actions = puppet->actions();
    const i32 current = actions.action();
    bool done;

    if (current == kTakeIn || current == kTakeInFromAim)
        done = false;
    else if (current != kTakeOut)
        done = true;
    else
        done = !actions.pending(kTakeOut) && actions.notPlaying(kTakeOut);

    if (done) return kDone;

    // A run waiting (its record pending, 0x1025D940 / 0x1025D730): its command meanwhile
    if (actor.behaviours().pendingNow(kBehaviourRun)) actor.runCommand();

    // The aim held (0x100DC4B0) with 30 Weapon_TakeOut the puppet's action: +8 set and done, and the
    // stop starts the aim (the same test as the weapon switch's, PlayerWeapons.cpp); else
    // running, whatever the abort (the original ignores it)
    if (!actor.aimWanted() || actions.action() != kTakeOut) return kRunning;

    aimed_ = true;

    return kDone;
}

i32 BehaviourAfterRaise::stop(i32 reason) {
    // 0x100F8F40 (shared with the weapon switch, 0x10104290): done with +8: the aim (0x100EB600, its +8 =
    // 0: the take-out's) started directly (0x10253F60); aborted: failed (no resumption)
    if (reason == kDone) {
        if (aimed_ && actor_) {
            auto aim = std::make_unique<BehaviourAim>();
            aim->modeSet(0);

            BehaviourHandle handle;
            actor_->startDirect(handle, std::move(aim));
        }
    } else if (reason == kAborted) {
        return kFailed;
    }

    return reason;
}

}  // namespace Rabbids
