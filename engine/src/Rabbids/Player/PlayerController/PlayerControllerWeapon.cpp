// PlayerController's weapon part (0x100F1A90, at the end of the explore state's update and in
// the stopped state's enter): the swing or the shot (aim held and the attack pressed: behaviour
// 0x3F for a hand-to-hand weapon, 0x20 for a fire-arm, whose hits are found here, at the press),
// the release of a continuous attack (behaviour 0x21), the push (the attack's push action without
// the aim: behaviour 0x2B), the weapon cycle (the wheel: behaviour 0x25) and the aim (behaviours
// 0x32 / 0x33), each press kept 0.3 s while it can't start. docs/gameplay/melee.md 3.1,
// docs/gameplay/firearms.md 3.1, 8.6, docs/gameplay/inventory.md 4.2.
//
// The scope's keys in the controller's set 1 (the sniper's 0x10A..0x10D) stand in for the aim,
// the attack and the reload while it's current. [I] Not mirrored: the GamePad's screens' parts (the
// inventory's reload pick and its +0xA4), the shotguns' paths, the game flags' bit 6 (RTS) parts,
// the sets' enabled masks (taken as enabled), the game flow's sequence check (0x10288D60).
// docs/deviations.md T37, T48.

#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Behaviours/Player/PlayerArms.h"
#include "Rabbids/Behaviours/Player/PlayerShooting.h"
#include "Rabbids/Behaviours/Player/PlayerWeapons.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Behaviours/Player/PlayerInteraction.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerController/PlayerController.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids {

namespace {

constexpr f32 kWeaponPressBuffer = 0.3f;        // 0x3E99999A: a press kept this long
constexpr f32 kWeaponPushLockOut = -1.35f;      // 0xBFACCCCD: after an attack, the push waits 0.35 s
#ifdef ZD_VR
constexpr f32 kTossRunning = 5.5f;  // metres a second: in a run, over what the pumping arms do (ours)
#endif
constexpr i32 kWeaponInteractionAction = 0x16;  // action 22 (the interaction's button 3)

// The scope's keys in the controller's set 1 (the sniper's GamePad application, 0x100F1AAB..0x100F1F0F)
constexpr u32 kWeaponScopeAim = 0x10A;     // RMB: the aim
constexpr u32 kWeaponScopeShot = 0x10B;    // LMB: the shot (the attack, the release's held)
constexpr u32 kWeaponScopeReload = 0x10C;  // R: the reload
constexpr u32 kWeaponScopeCycle = 0x10D;   // T: held and changed, the weapon cycle's press

// The attack action of the weapon in hand (0x100E5C30(0)): 40 for -1, 41 with an empty clip
constexpr i32 kWeaponAttackActionDefault = 0x28;
constexpr i32 kWeaponAttackActionEmptyClip = 0x29;

// The puppet's signal lists (Puppet::signalNow)
constexpr i64 kWeaponShotBlockedList = 0x1777;    // list 6007: no shot while it's live
constexpr i64 kWeaponAimEndBlockedList = 0x1778;  // list 6008 (the swing's recovery): the aim's end waits
constexpr i64 kWeaponSwitchBusyList = 0x177C;     // list 6012: no weapon cycle while it's live

// Puppet kinds (HumanPuppet::puppetOfKind / puppetOfType)
constexpr int kWeaponPuppetFirstPerson = 1;
constexpr int kWeaponPuppetThirdPerson = 2;

// The weapon types this file tests (m_WeaponType: docs/gameplay/inventory.md 4.1; the names of Weapon_Entity.cpp)
constexpr i32 kWeaponTypeUmp45 = 0xB;
constexpr i32 kWeaponTypeMp5 = 0xC;
constexpr i32 kWeaponTypeAk47 = 0x13;
constexpr i32 kWeaponTypeSa80 = 0x14;
constexpr i32 kWeaponTypeGrenade = 0x51;
constexpr i32 kWeaponTypeMolotov = 0x52;
constexpr i32 kWeaponTypeFlare = 0x55;
constexpr i32 kWeaponTypeTrapA = 0x12E;
constexpr i32 kWeaponTypeMineTrap = 0x12F;

// The reasons the weapon can't be used (PlayableActor::weaponFlags, +0xDE8)
constexpr u32 kWeaponBlockDeepWater = 0x8;   // the puppet in deep water
constexpr u32 kWeaponBlockNoWeapon = 0x100;  // no weapon in hand
constexpr u32 kWeaponBlockNoReserve = 0x1;   // "no reserve" (0x100F3839: the only reason the switch follows)

// The actor's spoolable actions (the weapon cycle's timers, PlayableActor::spoolableAction)
constexpr size_t kWeaponSpoolableNext = 1;      // +0xB84 / +0xB88
constexpr size_t kWeaponSpoolablePrevious = 2;  // +0xB8C / +0xB90

}  // namespace

void PlayerController::weaponControl(f32 dt) {
    // 0x100F1A90
    PlayableActor& actor = actor_;
    const PlayerManager* manager = actor.manager();
    if (!manager) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Weapon_Entity* weaponInUse = actor.weaponInUse();  // +0xDE0

    // --- The GamePad aim application's keys (0x100F1AAB..0x100F1F0F) ---
    // With the DRC manager (the AI manager's +0x5C), the weapon in use's m_DRC_HaveAimApplication
    // (+0x286) and the sniper the current application (0x102ABD10(7)): its actions in the
    // controller's set 1 (0x10196A90(1) at the scope's opening), each its binding's held (vt+0x1C)
    // while the set is the action's group: 0x10B (LMB) the shot, 0x10A (RMB) the aim, 0x10C (R)
    // the reload, 0x10D (T) held and changed (vt+0x20). [I] The pad's slot and the game flow's
    // sequence check pass, as elsewhere here; the GamePad inventory's reload pick (+0xDB0's +0x584,
    // or'd into the reload, 0x100F1D8B) is read in reloadControl; its application 12's +0xA4 is clear
    bool drcFire = false;    // local_5
    bool drcAim = false;     // local_15
    bool drcReload = false;  // local_17
    bool drcPress = false;   // local_21
    const DRCManager* scopeDrcManager = DRCManager::instance();

    if (scopeDrcManager && weaponInUse && weaponInUse->drcHaveAimApplication() &&
        scopeDrcManager->current() == DRCManager::kSniper) {
        drcFire = manager->menuHeld(kWeaponScopeShot);
        drcAim = manager->menuHeld(kWeaponScopeAim);
        drcReload = manager->menuHeld(kWeaponScopeReload);
        drcPress = manager->menuHeld(kWeaponScopeCycle) && manager->menuChanged(kWeaponScopeCycle);
    }

    Weapon_Entity* handToHand = weaponInUse ? weaponInUse->handToHand() : nullptr;  // vt+0x120

    // The player's selection's first template answers to action 22 (its button 3: vt+0x98 / +0x9C)
    bool interaction = false;
    if (const AIManager* aiManager = AIManager::instance(); aiManager && aiManager->interactiveObjects()) {
        const auto& selection = aiManager->interactiveObjects()->selection(0);
        if (!selection.templates.empty() && selection.templates[0]) {
            const InteractiveTemplate* firstTemplate = selection.templates[0];
            interaction = firstTemplate->primaryAction() == kWeaponInteractionAction ||
                          firstTemplate->secondaryAction() == kWeaponInteractionAction;
        }
    }

    HumanPuppet* puppet = actor.puppet();

    // --- The swing's press (action 6 with action 7 held, or the scope's 0x10B), only while the
    // aim is held or the scope's shot is ---
    bool attacking = false;  // local_7
    bool fire = false;  // local_14: a press waiting
#ifdef ZD_VR
    // With the weapon in the player's own hand it is always aimed, and the aim's trigger pushes
    const bool handWeapon = actor.handWeapon();
    const bool aimHeld = handWeapon || manager->held(action::Aim);
    const u32 pushAction = handWeapon ? action::Aim : action::Push;
#else
    const bool aimHeld = manager->held(action::Aim);
    constexpr u32 pushAction = action::Push;
#endif

    if (aimHeld || drcFire) {
        attacking = drcFire || manager->held(action::Fire);
        if (attacking) attackTime_ = attackTime_ + dt;  // +0x58
        bool pressed = false;

        // A continuous attack fires while held; the others on the attack's change (its press:
        // action 6's, or 0x10B's with the scope's shot)
        const bool continuous = weaponInUse && weaponInUse->attack(0).shootIsContinue && !weaponInUse->clipEmpty();
        if (continuous) {
            if (attacking) {
                pressed = true;
            } else {
                attackPress_ = -1.0f;
            }
        } else {
            if (attacking && (manager->changed(action::Fire) || (drcFire && manager->menuChanged(kWeaponScopeShot)))) {
                pressed = true;
            } else if (swing_.null() && 0.0f <= attackPress_ &&
                       ai.TIME_Elapsed(attackPress_, kWeaponPressBuffer) != 0) {
                attackPress_ = -1.0f;
            }
        }

#ifdef ZD_VR
        // The hand throws the throwable in it: a press of its own
        const Gear::Vec3 toss = g_io_Interface->hands().toss;
        if (swing_.null()) actor.handThrowSet({});  // one that the game did not let go
        const f32 least = actor.isRunning(kBehaviourRun) ? kTossRunning : 0.0f;
        const i32 heldType = weaponInUse ? weaponInUse->weaponType() : 0;
        if (handWeapon && !attacking && swing_.null() && Gear::dot(toss, toss) > least * least &&
            (heldType == kWeaponTypeGrenade || heldType == kWeaponTypeMolotov || heldType == kWeaponTypeFlare)) {
            actor.handThrowSet(toss);
            pressed = true;
        }
#endif

        if (pressed) {
            attackPress_ = ai.TIME_Get();  // +0x8C
            attackTime_ = 0.0f;
        }

        fire = 0.0f <= attackPress_ && ai.TIME_Elapsed(attackPress_, kWeaponPressBuffer) == 0;

        // With an interaction on action 22 and a hand-to-hand weapon: a quick press only
        // (m_Shoot_MaxInputTimeWhenInteraction)
        if (interaction && handToHand) {
            if (!attacking) {
                if (manager->changed(action::Fire)) {
                    fire = 0.0f <= attackTime_ && attackTime_ < actor.shootMaxInputInteraction();
                    attackTime_ = -1.0f;
                }
            } else {
                fire = false;
            }
        }
    }

    if (!attacking) attackTime_ = -1.0f;

    // --- The swing or the shot ---
    // The last shot's handle (+0x88) forgotten once it ended (0x100A14D0); else the chain: the
    // behaviour it holds, 0x3F with a hand-to-hand weapon or 0x20 with a fire-arm, may be followed
    // (its vt+0x34 -> PA vt+0x1F8 -> the weapon's vt+0x134; never with a hand-to-hand weapon)
    bool chain = false;  // local_8
    if (!swing_.null()) {
        if (swing_.ended()) {
            swing_.release();
        } else if (const BehaviourRecord* record = swing_.record(); record && record->behaviour) {
            const auto* shot = dynamic_cast<const BehaviourShoot*>(record->behaviour.get());
            if (shot && shot->id() == (handToHand ? kBehaviourMeleeAttack : kBehaviourShoot) && shot->chainable()) {
                chain = true;
            }
        }
    }

    if (fire && !(puppet && puppet->inDeepWater())) {
        fire = false;
        if (handToHand) {
            if (swing_.null() && actor.canDo(kBehaviourMeleeAttack, false)) fire = true;
        } else if (swing_.null() && actor.canDo(kBehaviourShoot, false)) {
            fire = true;
        } else if (weaponInUse && weaponInUse->attack(0).shootIsContinue) {
            // (0x100F2496..0x100F2510) a continuous weapon in use (0x100F3890) whose release,
            // behaviour 0x21, runs (0x1025D940, 0x100A3790 → 0x1025D6F0: its record's state 2): it's
            // killed, not to be resumed (0x10097990(1) → 0x1025DC70), and the press shoots
            if (BehaviourRecord* release = actor.behaviours().first(kBehaviourShootRelease);
                release && (release->flags & 7u) == BehaviourRecord::kRunning) {
                BehaviourHandle releaseHandle;  // (0x10093A10's copy)
                releaseHandle.assign(release);
                releaseHandle.kill(true);
                fire = true;
            }
        }

        // (The game flags' bit 6, RTS, with a one-by-one reload's wait: [I] the flags are 0)
        if (chain || fire) {
            const bool shooting = actor.isRunning(kBehaviourShoot);
            const bool blocked = puppet && puppet->signalNow(kWeaponShotBlockedList);  // list 6007
            if (!shooting && !blocked && weaponInUse) {
                WeaponHits hits;  // (room for 10)
                if (weaponInUse->computePafOnShoot()) {
                    // The holder moving (+0x5C8: vt+0x6C > 1e-7), the automatic precision's x
                    // (+0x5E0: with its first-person puppet, vt+0x94(1), its recoil gauge at the
                    // last shot, +0x768, or half the current one, +0x764, when that's 0), the hits
                    // (vt+0x144)
                    weaponInUse->movingSet(1e-07f < actor.speed());
                    if (const HumanPuppetFPS* firstPersonPuppet =
                            actor.puppet() ? actor.puppet()->puppetOfType(kWeaponPuppetFirstPerson) : nullptr) {
                        const f32 gaugeAtShot = firstPersonPuppet->recoilGaugeAtShot();
                        weaponInUse->automaticPrecisionSet(
                            gaugeAtShot == 0.0f ? firstPersonPuppet->recoilGaugeNow() * 0.5f : gaugeAtShot);
                    }

                    weaponInUse->pressHits(0, hits);
                }

                // 0x100E5C30(0): the weapon in hand's action for the attack (vt+0x118), 40 for −1,
                // 41 with an empty clip
                i32 attackAction = -1;
                if (Weapon_Entity* weaponInHand = actor.weaponInHand()) {
                    attackAction = weaponInHand->shootAction(0);
                    if (attackAction == -1) attackAction = kWeaponAttackActionDefault;
                    if (weaponInHand->clipEmpty()) attackAction = kWeaponAttackActionEmptyClip;
                }

                const bool thirdPerson = puppet && puppet->puppetOfKind(kWeaponPuppetThirdPerson) != nullptr;
                if (handToHand) {
                    auto melee = std::make_unique<BehaviourMeleeAttack>();  // 0x100EB890
                    melee->init(0, hits, attackAction, thirdPerson);  // 0x1025EBF0
                    actor.startResumable(swing_, std::move(melee));  // 0x10253DA0
                } else {
                    // +0x1F4: the weapon in use's ammunition (0x100533B0, 0x100F2757), which the
                    // release below counts the burst's rounds from. The re-fire armed with a round
                    // (0x10072470, 0x100542C0: types 2, 0x11, 0x12, a shot whose chambering wasn't
                    // seen through): behaviour
                    // 0x5F started directly; else the shot, behaviour 0x20 (0x100EB5A0), started resumably into
                    // +0x88. Then PA vt+0x12C (the actor itself) -> 0x100E22D0: the release latch
                    // (+0xBC0 / +0xBC2, PlayableActor::shotReleaseLatch) cleared
                    ammunitionAtShot_ = weaponInUse->ammunition();
                    if (!(weaponInUse->autoRefireReady() && !weaponInUse->clipEmpty())) {
                        auto shotBehaviour = std::make_unique<BehaviourShoot>();
                        shotBehaviour->init(0, hits, attackAction, thirdPerson);  // 0x1025EBF0
                        actor.startResumable(swing_, std::move(shotBehaviour));  // 0x10253DA0
                    } else {
                        // The chambering first: behaviour 0x5F (0x100EB560) started directly
                        // (0x10253F60); the press's hits go
                        BehaviourHandle refireHandle;
                        actor.startDirect(refireHandle, std::make_unique<BehaviourRefire>());
                    }
                }

                if (!handToHand) actor.shotReleaseLatchClear();  // 0x100F27DE (the melee branch jumps past it)
                attackPress_ = -1.0f;
                pushPress_ = -1.0f;
            }
        }

        pushTime_ = kWeaponPushLockOut;  // +0x5C
    }

    // --- The release of a continuous attack (0x100F2806..0x100F2A63) ---
    // With the shot's handle (+0x88) held and the attack action bound (page 0's action 6, enabled:
    // [I] taken as bound; page 1's DRC 0x10B, the game flags' 0x200, the universe's 0x240: not PC's),
    // the attack held again (its binding's vt+0x1C) and the puppet not in deep water (0x10273F60):
    // nothing. Otherwise the weapon in hand's (vt+0x1D4) attack 0 continuous: an automatic in use
    // (types 0x13, 0xC, 0x14, 0xB) with a clip that isn't endless (0x10053A70) waits until two
    // rounds of the burst have gone (+0x1F4 − 0x100533B0 ≤ 1: a tap fires two); else behaviour 0x21
    // started resumably (0x100D8570 → the table's 0x1000DAA0, 0x10253DA0) into a handle let go
    // (0x10024360), which aborts the shot, and the loop stopped (0x100550F0(0))
    // (The attack's action is the set's: 0x10B in set 1, action 6 in set 0, none in another)
    const i32 actionSet = manager->actionSet();
    if (!swing_.null() && (actionSet == 0 || actionSet == 1)) {
        const bool attackHeld = actionSet == 1 ? manager->menuHeld(kWeaponScopeShot) : manager->held(action::Fire);
        Weapon_Entity* weaponInHand = actor.weaponInHand();
        if (!(attackHeld && !(puppet && puppet->inDeepWater())) && weaponInHand &&
            weaponInHand->attack(0).shootIsContinue) {
            const i32 weaponType = weaponInUse ? weaponInUse->weaponType() : 0;
            const bool automatic = weaponType == kWeaponTypeAk47 || weaponType == kWeaponTypeMp5 ||
                                   weaponType == kWeaponTypeSa80 || weaponType == kWeaponTypeUmp45;

            if (!(automatic && !weaponInUse->clipEndless() && ammunitionAtShot_ - weaponInUse->ammunition() <= 1)) {
                BehaviourHandle releaseHandle;
                actor.startResumable(releaseHandle, kBehaviourShootRelease);
                if (weaponInHand->attack(0).shootIsContinue) weaponInHand->continuousSound(false);
            }
        }
    }

    // --- The push's press (action 9 without the aim) ---
    bool pushing = false;  // local_5
    fire = false;
    if (pushTime_ <= -1.0f) {
        pushTime_ = pushTime_ + dt;
        if (-1.0f <= pushTime_) pushTime_ = -1.0f;
    }

    if (-1.0f <= pushTime_) {
        bool skip = false;
        if (manager->held(action::Aim)) skip = true;  // aiming: no push
#ifdef ZD_VR
        const bool shove = g_io_Interface->hands().shove;  // both hands pushed out
        if (handWeapon || shove) skip = false;
        if (shove) pushPress_ = ai.TIME_Get();
#endif
        if (!skip) {
            if (manager->held(pushAction)) {
                pushing = true;
                pushTime_ = pushTime_ + dt;
                if (manager->changed(pushAction)) {
                    pushPress_ = ai.TIME_Get();  // +0x98
                    pushTime_ = 0.0f;
                }
            } else if (push_.null() && 0.0f <= pushPress_ && ai.TIME_Elapsed(pushPress_, kWeaponPressBuffer) != 0) {
                pushPress_ = -1.0f;
            }

            fire = 0.0f <= pushPress_ && ai.TIME_Elapsed(pushPress_, kWeaponPressBuffer) == 0;
            if (interaction) {
                if (!pushing) {
                    if (manager->changed(pushAction)) {
                        fire = 0.0f <= pushTime_ && pushTime_ < actor.footkickMaxInputInteraction();
                        pushTime_ = -1.0f;
                    }
                } else {
                    fire = false;
                }
            }
#ifdef ZD_VR
            fire = fire || shove;
#endif
        }

        if (skip || !pushing) pushTime_ = -1.0f;
    }

    // --- The push ---
    fire = fire && !actor.isRunning(kBehaviourCrouched) && !(puppet && puppet->inDeepWater());
    if (fire && !(puppet && puppet->puppetOfKind(kWeaponPuppetThirdPerson))) {
        const bool force = actor.isRunning(kBehaviourWeaponSwitch);
        if (actor.canDo(kBehaviourPush, force)) {
            WeaponHits hits;
            Weapon_Entity* boots = actor.frontKick();  // +0xE18
            if (boots) {
                boots->armedBy(&actor);  // vt+0x14C

                // Its aim matrix the view's (PA vt+0x200, 0x100E4EC0); its object joins the actor's
                Gear::Mat4 view = Gear::Mat4::identity();
                if (actor.camera()) actor.camera()->object->matrixGetM44(&view);
                boots->aimMatrixSet(view);
                ai.OBJ_RejoinAndOrient(boots->object, actor.object);
                ai.OBJ_HieSetFather(boots->object, actor.object);
                // (vt+0x114: the hand-to-hand weapons' 0x1000E5E0, nothing)
            }

            auto pushBehaviour = std::make_unique<BehaviourPush>();  // 0x100EB6F0
            pushBehaviour->init(hits);  // 0x10105F80
#ifdef ZD_VR
            if (g_io_Interface->hands().shove) pushBehaviour->handsPushSet();
#endif
            actor.startResumable(push_, std::move(pushBehaviour));  // 0x10253DA0
            pushPress_ = -1.0f;
            attackPress_ = -1.0f;
        }
    }

    // --- The weapon cycle ---
    cycleControl(drcPress);

    // --- The aim: the scope's 0x10A held, else the aim asked for (set 0) ---
    if (drcAim || actor.aimWanted()) {  // 0x100DC4B0
        // (0x100F3247..0x100F32C3) a one-by-one reload (0x22 running, the weapon in hand's
        // m_Reload_OneByOne) gives way to the aim when action 7 changed (page 0): forced, and the
        // aim in mode 1 (93 / 94 ReloadToAim)
        const Weapon_Entity* weaponInHand = actor.weaponInHand();
        const bool fromReload = actor.isRunning(kBehaviourReload) && manager->changed(action::Aim) && weaponInHand &&
                                weaponInHand->reloadOneByOne();

        // and only once the camera's blend is over (its +0x38, 0x100F3307; no camera: [I] none to wait for)
        const CAM_PlayableActorCamera* camera = actor.camera();
        if (actor.canDo(kBehaviourAim, fromReload) && !actor.isRunning(kBehaviourAim) &&
            (!camera || camera->blend() == 0.0f)) {
            auto aimBehaviour = std::make_unique<BehaviourAim>();  // 0x100EB600
            aimBehaviour->modeSet(fromReload ? 1 : 2);
            BehaviourHandle aimHandle;
            actor.startResumable(aimHandle, std::move(aimBehaviour));
        }
    } else if (actor.isRunning(kBehaviourAim) && actor.canDo(kBehaviourAimEnd, true) &&
               !actor.isRunning(kBehaviourAimEnd) && !(puppet && puppet->signalNow(kWeaponAimEndBlockedList))) {
        // The aim's end, unless list 6008 is live (the swing's recovery)
        BehaviourHandle aimEndHandle;
        actor.startResumable(aimEndHandle, std::make_unique<BehaviourAimEnd>());  // 0x100EB660
    }

    // 0x100F33D9..0x100F3507: the scanner (docs/gameplay/scanner.md 3), unless the backpack (0x43) or
    // the crouch (0x46) runs, the puppet is in deep water (0x10273F60) or the inventory is naked (the
    // DRC manager's 0x102ABDB0): its key held (0x100E2350) and the pad not jammed (+0x660), the
    // scanner's application (18, the controller's +0x34; its levels, 0x101DCFF0) enabled (+0x17C),
    // behaviour 0x47 may start (CanDo(0x47, 1)) and isn't running: started resumable (0x100EB7D0,
    // 0x10253DA0) into a handle let go. With the key held and the pad jammed (or the game flags'
    // bit 6, clear here [I]) a running 0x47 is killed instead.
    if (!actor.isRunning(kBehaviourBackpack) && !actor.isRunning(kBehaviourCrouched)) {
        const HumanPuppet* scannerPuppet = actor.puppet();
        DRCManager* drcManager = DRCManager::instance();
        const AppInventory* inventoryApplication = drcManager ? drcManager->inventory() : nullptr;

        if (!(scannerPuppet && scannerPuppet->inDeepWater()) &&
            !(inventoryApplication && inventoryApplication->naked()) && BehaviourScanner::keyHeld(actor) &&
            drcManager && drcManager->jammed()) {
            // 0x100F344C..0x100F3470: the key held with the pad jammed, a running 0x47 is killed
            // (0x100EB8F0 finds its record, 0x10097990 with 1 clears its resumable flag)
            if (BehaviourRecord* running = actor.behaviours().first(kBehaviourScanner)) {
                BehaviourHandle runningHandle;
                runningHandle.assign(running);
                runningHandle.kill(true);
            }
        }

        if (!(scannerPuppet && scannerPuppet->inDeepWater()) &&
            !(inventoryApplication && inventoryApplication->naked()) && BehaviourScanner::keyHeld(actor) &&
            !(drcManager && drcManager->jammed())) {
            APPAim* aimApplication =
                drcManager ? dynamic_cast<APPAim*>(drcManager->applicationAt(DRCManager::kAim)) : nullptr;
            if (aimApplication) {
                aimApplication->levelsUpdate();
                if (aimApplication->scannerEnabled() && actor.canDo(kBehaviourScanner, true) &&
                    !actor.isRunning(kBehaviourScanner)) {
                    BehaviourHandle scannerHandle;
                    actor.startResumable(scannerHandle, behaviourScannerMake());
                }
            }
        }
    }

    reloadControl(drcReload);
}

void PlayerController::cycleControl(bool drcPress) {
    // 0x100F2F1E..0x100F3222 (docs/gameplay/inventory.md 4.2, firearms.md 2.4)
    PlayableActor& actor = actor_;
    const PlayerManager* manager = actor.manager();
    if (!manager) return;
    PlayableActor::SpoolableAction& next = actor.spoolableAction(kWeaponSpoolableNext);  // +0xB84 / +0xB88
    PlayableActor::SpoolableAction& previous = actor.spoolableAction(kWeaponSpoolablePrevious);  // +0xB8C / +0xB90

    // The presses, unless the scope (action 5) is held: action 23 (the wheel up, the d-pad's up)
    // held and changed (its binding's vt+0x1C and vt+0x20) arms the next weapon's timer with its
    // delay; else action 30 (the wheel down, the d-pad's down) the previous one's. ([I] The pad's
    // slot (+4, −1 none) and the game flow's sequence check (0x10288D60) pass, as elsewhere here.)
    if (!manager->held(action::Scope)) {
        if (manager->held(action::NextWeapon) && manager->changed(action::NextWeapon)) {
            next.timer = next.delay;
        } else if (manager->held(action::PreviousWeapon) && manager->changed(action::PreviousWeapon)) {
            previous.timer = previous.delay;
        }
    }

    // The cycle, unless the inventory's application (the DRC manager's 12) has its +0xA4 (a GamePad
    // screen's flag: [I] clear, no screen here), out of a crouch area (vt+0x134) and with the puppet
    // (+0xBC's vt+0x94(0)) not in deep water (0x10273F60): with a timer running or the scope's
    // 0x10D pressed, CanDo(0x25) and the puppet's (vt+0xA8) flag list 0x177C not live: the scope's
    // press makes no application current when the sniper is (0x102ACBE0(7, 1)); behaviour 0x25
    // (0x100D8920) started resumable into a handle let go (0x10253DA0, 0x1001D5A0): mode 0 the next
    // melee weapon while the first timer runs (then cleared), else mode 1 the previous gun (that
    // timer cleared)
    if (actor.inCrouchArea()) return;
    HumanPuppet* puppet = actor.puppet();
    if (puppet && puppet->inDeepWater()) return;
    if (!(drcPress || 0.0f < next.timer || 0.0f < previous.timer)) return;
    if (!actor.canDo(kBehaviourWeaponSwitch, false)) return;
    if (puppet && puppet->signalNow(kWeaponSwitchBusyList)) return;

    if (drcPress) {
        if (DRCManager* drcManager = DRCManager::instance()) drcManager->currentClear(DRCManager::kSniper);
    }

    BehaviourHandle switchHandle;
    if (0.0f < next.timer) {
        actor.startResumable(switchHandle, std::make_unique<BehaviourWeaponSwitch>(0, -1));
        next.timer = 0.0f;
    } else if (0.0f < previous.timer) {
        actor.startResumable(switchHandle, std::make_unique<BehaviourWeaponSwitch>(1, -1));
        previous.timer = 0.0f;
    }
}

void PlayerController::reloadControl(bool drcReload) {
    // 0x100F1A90's end (0x100F3507..0x100F388A): the blocking flags 8 (the puppet in deep water) and
    // 0x100 (no weapon in hand) set or cleared (the prompt refreshed through 0x100594B0 /
    // 0x100594F0's tests, inline); then a request: the GamePad inventory's reload pick (Inv+0x584,
    // set by the screen's use of an ammunition slot, 0x101F8D25, and cleared when the reload
    // starts, 0x100F3803) or the scope's 0x10C held, else action 20 (R) held, else the
    // automatic request (0x100E6880); forced unless the shot (0x20) or a reload (0x22) runs, and
    // while running (action 2 held) only with R held and just pressed; with the actor's vt+0x1F0
    // and CanDo(0x22, forced): the requests cleared (0x100E6AB0), and the weapon usable (vt+0x1E4):
    // behaviour 0x22 started resumable (0x100EB500, 0x10253DA0); else with only "no reserve" and a
    // throwable weapon, the switch to another (0x100EC270: [I] none of the weapons mirrored;
    // docs/deviations.md T48 (6))
    PlayableActor& actor = actor_;
    const PlayerManager* manager = actor.manager();
    if (!manager) return;

    HumanPuppet* puppet = actor.puppet();
    u32 flagsToSet = 0;
    u32 flagsToClear = 0;

    if (puppet && puppet->inDeepWater()) {
        flagsToSet |= kWeaponBlockDeepWater;
    } else {
        flagsToClear |= kWeaponBlockDeepWater;
    }

    if (!actor.weaponInHand()) {
        flagsToSet |= kWeaponBlockNoWeapon;
    } else {
        flagsToClear |= kWeaponBlockNoWeapon;
    }

    actor.weaponFlagsSet(flagsToSet);
    actor.weaponFlagsClear(flagsToClear);
    const bool reloadHeld = manager->held(action::Reload);
    Inventory* inventory = actor.inventory();  // +0xDB0
    const bool request = drcReload || (inventory && inventory->reloadPick());  // local_17, 0x100F1D8B

    if (!request && !reloadHeld && !actor.reloadRequested()) return;
    bool force = !actor.isRunning(kBehaviourShoot) && !actor.isRunning(kBehaviourReload);
    if (manager->held(action::Run)) force = force && reloadHeld && manager->pressed(action::Reload);
    if (!actor.reloadAllowed()) return;  // vt+0x1F0
    if (!actor.canDo(kBehaviourReload, force)) return;
    actor.reloadRequestClear();  // 0x100E6AB0
    if (actor.weaponUsable()) {
        BehaviourHandle reloadHandle;
        actor.startResumable(reloadHandle, kBehaviourReload);
        if (inventory) inventory->reloadPickSet(false);  // 0x100F3803
    } else if (actor.weaponFlags() == kWeaponBlockNoReserve) {
        // 0x100F3839 -> 0x100EC270: only "no reserve", disposable types. The
        // reload request selects a replacement without discarding the current slot.
        const Weapon_Entity* weaponInHand = actor.weaponInHand();
        const i32 weaponType = weaponInHand ? weaponInHand->weaponType() : -1;
        const bool disposable = weaponType == kWeaponTypeGrenade || weaponType == kWeaponTypeMolotov ||
                                weaponType == kWeaponTypeFlare || weaponType == kWeaponTypeTrapA ||
                                weaponType == kWeaponTypeMineTrap;

        if (disposable) {
            if (const DRCManager* drcManager = DRCManager::instance()) {
                if (AppInventory* inventoryApplication = drcManager->inventory()) {
                    inventoryApplication->selectFallbackWeapon(false);
                }
            }
        }
    }
}

}  // namespace Rabbids
