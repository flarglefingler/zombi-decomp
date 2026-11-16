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

#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Behaviours/Player/behaviour_aim.h"
#include "Rabbids/Behaviours/Player/behaviour_aim_end.h"
#include "Rabbids/Behaviours/Player/behaviour_melee_attack.h"
#include "Rabbids/Behaviours/Player/behaviour_push.h"
#include "Rabbids/Behaviours/Player/behaviour_shoot.h"
#include "Rabbids/Behaviours/Player/behaviour_weapon_switch.h"
#include "Rabbids/Camera/cam_playable_actor_camera.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Gameplay/Interactive/interactive_template.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Behaviours/Player/behaviour_refire.h"
#include "Rabbids/Behaviours/Player/behaviour_scanner.h"
#include "Rabbids/UserInterface/GamePad/AppAim/app_aim.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerController/player_controller.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

namespace {
constexpr f32 kBuffer = 0.3f;        // 0x3E99999A: a press kept this long
constexpr f32 kPushLockOut = -1.35f; // 0xBFACCCCD: after an attack, the push waits 0.35 s
constexpr i32 kInteractionButton = 0x16;
}  // namespace

void PlayerController::weaponControl(f32 dt) {
    // 0x100F1A90
    PlayableActor& a = actor_;
    const PlayerManager* in = a.manager();
    if (!in) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Weapon_Entity* w = a.weaponInUse();           // +0xDE0

    // --- The GamePad aim application's keys (0x100F1AAB..0x100F1F0F) ---
    // With the DRC manager (the AI manager's +0x5C), the weapon in use's m_DRC_HaveAimApplication
    // (+0x286) and the sniper the current application (0x102ABD10(7)): its actions in the
    // controller's set 1 (0x10196A90(1) at the scope's opening), each its binding's held (vt+0x1C)
    // while the set is the action's group: 0x10B (LMB) the shot, 0x10A (RMB) the aim, 0x10C (R)
    // the reload, 0x10D (T) held and changed (vt+0x20). [I] The pad's slot and the game flow's
    // sequence check pass, as elsewhere here; the GamePad inventory's reload pick (+0xDB0's +0x584,
    // or'd into the reload, 0x100F1D8B) is read in reloadControl; its application 12's +0xA4 is clear
    bool drcFire = false, drcAim = false, drcReload = false, drcPress = false;  // local_5, _15, _17, _21
    if (const DRCManager* drc = DRCManager::instance();
        drc && w && w->drcHaveAimApplication() && drc->current() == DRCManager::kSniper) {
        drcFire = in->menuHeld(0x10B);
        drcAim = in->menuHeld(0x10A);
        drcReload = in->menuHeld(0x10C);
        drcPress = in->menuHeld(0x10D) && in->menuChanged(0x10D);
    }

    Weapon_Entity* h2h = w ? w->handToHand() : nullptr;  // vt+0x120

    // The player's selection's first template answers to action 22 (its button 3: vt+0x98 / +0x9C)
    bool interaction = false;
    if (const AIManager* am = AIManager::instance(); am && am->interactiveObjects()) {
        const auto& sel = am->interactiveObjects()->selection(0);
        if (!sel.templates.empty() && sel.templates[0]) {
            const InteractiveTemplate* t = sel.templates[0];
            interaction = t->primaryAction() == kInteractionButton || t->secondaryAction() == kInteractionButton;
        }
    }

    HumanPuppet* p = a.puppet();

    // --- The swing's press (action 6 with action 7 held, or the scope's 0x10B), only while the
    // aim is held or the scope's shot is ---
    bool attacking = false;  // local_7
    bool fire = false;       // local_14: a press waiting
    const bool aimHeld = in->held(action::Aim);

    if (aimHeld || drcFire) {
        attacking = drcFire || in->held(action::Fire);
        if (attacking) attackTime_ = attackTime_ + dt;  // +0x58
        bool pressed = false;

        // A continuous attack fires while held; the others on the attack's change (its press:
        // action 6's, or 0x10B's with the scope's shot)
        const bool continuous = w && w->attack(0).shootIsContinue && !w->clipEmpty();
        if (continuous) {
            if (attacking)
                pressed = true;
            else
                attackPress_ = -1.0f;
        } else {
            if (attacking && (in->changed(action::Fire) || (drcFire && in->menuChanged(0x10B))))
                pressed = true;
            else if (swing_.null() && 0.0f <= attackPress_ && ai.TIME_Elapsed(attackPress_, kBuffer) != 0)
                attackPress_ = -1.0f;
        }

        if (pressed) {
            attackPress_ = ai.TIME_Get();  // +0x8C
            attackTime_ = 0.0f;
        }

        fire = 0.0f <= attackPress_ && ai.TIME_Elapsed(attackPress_, kBuffer) == 0;

        // With an interaction on action 22 and a hand-to-hand weapon: a quick press only
        // (m_Shoot_MaxInputTimeWhenInteraction)
        if (interaction && h2h) {
            if (!attacking) {
                if (in->changed(action::Fire)) {
                    fire = 0.0f <= attackTime_ && attackTime_ < a.shootMaxInputInteraction();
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
        } else if (const BehaviourRecord* r = swing_.record(); r && r->behaviour) {
            const auto* shot = dynamic_cast<const BehaviourShoot*>(r->behaviour.get());
            if (shot && shot->id() == (h2h ? 0x3F : 0x20) && shot->chainable()) chain = true;
        }
    }

    if (fire && !(p && p->inDeepWater())) {
        fire = false;
        if (h2h) {
            if (swing_.null() && a.canDo(0x3F, false)) fire = true;
        } else if (swing_.null() && a.canDo(0x20, false)) {
            fire = true;
        } else if (w && w->attack(0).shootIsContinue) {
            // (0x100F2496..0x100F2510) a continuous weapon in use (0x100F3890) whose release,
            // behaviour 0x21, runs (0x1025D940, 0x100A3790 → 0x1025D6F0: its record's state 2): it's
            // killed, not to be resumed (0x10097990(1) → 0x1025DC70), and the press shoots
            if (BehaviourRecord* r = a.behaviours().first(0x21); r && (r->flags & 7u) == BehaviourRecord::kRunning) {
                BehaviourHandle h;  // (0x10093A10's copy)
                h.assign(r);
                h.kill(true);
                fire = true;
            }
        }

        // (The game flags' bit 6, RTS, with a one-by-one reload's wait: [I] the flags are 0)
        if (chain || fire) {
            const bool shooting = a.isRunning(0x20);
            const bool blocked = p && p->signalNow(0x1777);  // list 6007
            if (!shooting && !blocked && w) {
                WeaponHits hits;  // (room for 10)
                if (w->computePafOnShoot()) {
                    // The holder moving (+0x5C8: vt+0x6C > 1e-7), the automatic precision's x
                    // (+0x5E0: with its first-person puppet, vt+0x94(1), its recoil gauge at the
                    // last shot, +0x768, or half the current one, +0x764, when that's 0), the hits
                    // (vt+0x144)
                    w->movingSet(1e-07f < a.speed());
                    if (const HumanPuppetFPS* fp = a.puppet() ? a.puppet()->puppetOfType(1) : nullptr) {
                        const f32 g = fp->recoilGaugeAtShot();
                        w->automaticPrecisionSet(g == 0.0f ? fp->recoilGaugeNow() * 0.5f : g);
                    }

                    w->pressHits(0, hits);
                }

                // 0x100E5C30(0): the weapon in hand's action for the attack (vt+0x118), 40 for −1,
                // 41 with an empty clip
                i32 action = -1;
                if (Weapon_Entity* inHand = a.weaponInHand()) {
                    action = inHand->shootAction(0);
                    if (action == -1) action = 0x28;
                    if (inHand->clipEmpty()) action = 0x29;
                }

                const bool b2 = p && p->puppetOfKind(2) != nullptr;
                if (h2h) {
                    auto b = std::make_unique<BehaviourMeleeAttack>();  // 0x100EB890
                    b->init(0, hits, action, b2);                           // 0x1025EBF0
                    a.startResumable(swing_, std::move(b));                 // 0x10253DA0
                } else {
                    // +0x1F4: the weapon in use's ammunition (0x100533B0, 0x100F2757), which the
                    // release below counts the burst's rounds from. The re-fire armed with a round
                    // (0x10072470, 0x100542C0: types 2, 0x11, 0x12, a shot whose chambering wasn't
                    // seen through): behaviour
                    // 0x5F started directly; else the shot, behaviour 0x20 (0x100EB5A0), started resumably into
                    // +0x88. Then PA vt+0x12C (the actor itself) -> 0x100E22D0: the release latch
                    // (+0xBC0 / +0xBC2, PlayableActor::shotReleaseLatch) cleared
                    ammunitionAtShot_ = w->ammunition();
                    if (!(w->autoRefireReady() && !w->clipEmpty())) {
                        auto b = std::make_unique<BehaviourShoot>();
                        b->init(0, hits, action, b2);            // 0x1025EBF0
                        a.startResumable(swing_, std::move(b));  // 0x10253DA0
                    } else {
                        // The chambering first: behaviour 0x5F (0x100EB560) started directly
                        // (0x10253F60); the press's hits go
                        BehaviourHandle h;
                        a.startDirect(h, std::make_unique<BehaviourRefire>());
                    }
                }

                if (!h2h) a.shotReleaseLatchClear();  // 0x100F27DE (the melee branch jumps past it)
                attackPress_ = -1.0f;
                pushPress_ = -1.0f;
            }
        }

        pushTime_ = kPushLockOut;  // +0x5C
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
    const i32 set = in->actionSet();
    if (!swing_.null() && (set == 0 || set == 1)) {
        const bool held = set == 1 ? in->menuHeld(0x10B) : in->held(action::Fire);
        Weapon_Entity* inHand = a.weaponInHand();
        if (!(held && !(p && p->inDeepWater())) && inHand && inHand->attack(0).shootIsContinue) {
            const i32 type = w ? w->weaponType() : 0;
            const bool automatic = type == 0x13 || type == 0xC || type == 0x14 || type == 0xB;
            if (!(automatic && !w->clipEndless() && ammunitionAtShot_ - w->ammunition() <= 1)) {
                BehaviourHandle h;
                a.startResumable(h, 0x21);
                if (inHand->attack(0).shootIsContinue) inHand->continuousSound(false);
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
        if (in->held(action::Aim)) skip = true;  // aiming: no push
        if (!skip) {
            if (in->held(action::Push)) {
                pushing = true;
                pushTime_ = pushTime_ + dt;
                if (in->changed(action::Push)) {
                    pushPress_ = ai.TIME_Get();  // +0x98
                    pushTime_ = 0.0f;
                }
            } else if (push_.null() && 0.0f <= pushPress_ && ai.TIME_Elapsed(pushPress_, kBuffer) != 0) {
                pushPress_ = -1.0f;
            }

            fire = 0.0f <= pushPress_ && ai.TIME_Elapsed(pushPress_, kBuffer) == 0;
            if (interaction) {
                if (!pushing) {
                    if (in->changed(action::Push)) {
                        fire = 0.0f <= pushTime_ && pushTime_ < a.footkickMaxInputInteraction();
                        pushTime_ = -1.0f;
                    }
                } else {
                    fire = false;
                }
            }
        }

        if (skip || !pushing) pushTime_ = -1.0f;
    }

    // --- The push ---
    fire = fire && !a.isRunning(0x46) && !(p && p->inDeepWater());
    if (fire && !(p && p->puppetOfKind(2))) {
        const bool force = a.isRunning(0x25);
        if (a.canDo(0x2B, force)) {
            WeaponHits hits;
            Weapon_Entity* boots = a.frontKick();  // +0xE18
            if (boots) {
                boots->armedBy(&a);  // vt+0x14C

                // Its aim matrix the view's (PA vt+0x200, 0x100E4EC0); its object joins the actor's
                core::Mat4 view = core::Mat4::identity();
                if (a.camera()) a.camera()->object->matrixGetM44(&view);
                boots->aimMatrixSet(view);
                ai.OBJ_RejoinAndOrient(boots->object, a.object);
                ai.OBJ_HieSetFather(boots->object, a.object);
                // (vt+0x114: the hand-to-hand weapons' 0x1000E5E0, nothing)
            }

            auto b = std::make_unique<BehaviourPush>();  // 0x100EB6F0
            b->init(hits);                                  // 0x10105F80
            a.startResumable(push_, std::move(b));          // 0x10253DA0
            pushPress_ = -1.0f;
            attackPress_ = -1.0f;
        }
    }

    // --- The weapon cycle ---
    cycleControl(drcPress);

    // --- The aim: the scope's 0x10A held, else the aim asked for (set 0) ---
    if (drcAim || a.aimWanted()) {  // 0x100DC4B0
        // (0x100F3247..0x100F32C3) a one-by-one reload (0x22 running, the weapon in hand's
        // m_Reload_OneByOne) gives way to the aim when action 7 changed (page 0): forced, and the
        // aim in mode 1 (93 / 94 ReloadToAim)
        const Weapon_Entity* held = a.weaponInHand();
        const bool b = a.isRunning(0x22) && in->changed(action::Aim) && held && held->reloadOneByOne();

        // and only once the camera's blend is over (its +0x38, 0x100F3307; no camera: [I] none to wait for)
        const CAM_PlayableActorCamera* camera = a.camera();
        if (a.canDo(0x32, b) && !a.isRunning(0x32) && (!camera || camera->blend() == 0.0f)) {
            auto aim = std::make_unique<BehaviourAim>();  // 0x100EB600
            aim->modeSet(b ? 1 : 2);
            BehaviourHandle h;
            a.startResumable(h, std::move(aim));
        }
    } else if (a.isRunning(0x32) && a.canDo(0x33, true) && !a.isRunning(0x33) && !(p && p->signalNow(0x1778))) {
        // The aim's end, unless list 6008 is live (the swing's recovery)
        BehaviourHandle h;
        a.startResumable(h, std::make_unique<BehaviourAimEnd>());  // 0x100EB660
    }

    // 0x100F33D9..0x100F3507: the scanner (docs/gameplay/scanner.md 3), unless the backpack (0x43) or
    // the crouch (0x46) runs, the puppet is in deep water (0x10273F60) or the inventory is naked (the
    // DRC manager's 0x102ABDB0): its key held (0x100E2350) and the pad not jammed (+0x660), the
    // scanner's application (18, the controller's +0x34; its levels, 0x101DCFF0) enabled (+0x17C),
    // behaviour 0x47 may start (CanDo(0x47, 1)) and isn't running: started resumable (0x100EB7D0,
    // 0x10253DA0) into a handle let go. With the key held and the pad jammed (or the game flags'
    // bit 6, clear here [I]) a running 0x47 is killed instead.
    if (!a.isRunning(0x43) && !a.isRunning(0x46)) {
        const HumanPuppet* pp = a.puppet();
        DRCManager* drc = DRCManager::instance();
        const AppInventory* inv = drc ? drc->inventory() : nullptr;

        if (!(pp && pp->inDeepWater()) && !(inv && inv->naked()) && BehaviourScanner::keyHeld(a) && drc &&
            drc->jammed()) {
            // 0x100F344C..0x100F3470: the key held with the pad jammed, a running 0x47 is killed
            // (0x100EB8F0 finds its record, 0x10097990 with 1 clears its resumable flag)
            if (BehaviourRecord* running = a.behaviours().first(0x47)) {
                BehaviourHandle h;
                h.assign(running);
                h.kill(true);
            }
        }

        if (!(pp && pp->inDeepWater()) && !(inv && inv->naked()) && BehaviourScanner::keyHeld(a) &&
            !(drc && drc->jammed())) {
            if (APPAim* s = drc ? dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr) {
                s->levelsUpdate();
                if (s->scannerEnabled() && a.canDo(0x47, true) && !a.isRunning(0x47)) {
                    BehaviourHandle h;
                    a.startResumable(h, behaviourScannerMake());
                }
            }
        }
    }

    reloadControl(drcReload);
}

void PlayerController::cycleControl(bool drcPress) {
    // 0x100F2F1E..0x100F3222 (docs/gameplay/inventory.md 4.2, firearms.md 2.4)
    PlayableActor& a = actor_;
    const PlayerManager* in = a.manager();
    if (!in) return;
    PlayableActor::SpoolableAction& next = a.spoolableAction(1);      // +0xB84 / +0xB88
    PlayableActor::SpoolableAction& previous = a.spoolableAction(2);  // +0xB8C / +0xB90

    // The presses, unless the scope (action 5) is held: action 23 (the wheel up, the d-pad's up)
    // held and changed (its binding's vt+0x1C and vt+0x20) arms the next weapon's timer with its
    // delay; else action 30 (the wheel down, the d-pad's down) the previous one's. ([I] The pad's
    // slot (+4, −1 none) and the game flow's sequence check (0x10288D60) pass, as elsewhere here.)
    if (!in->held(action::Scope)) {
        if (in->held(action::NextWeapon) && in->changed(action::NextWeapon))
            next.timer = next.delay;
        else if (in->held(action::PreviousWeapon) && in->changed(action::PreviousWeapon))
            previous.timer = previous.delay;
    }

    // The cycle, unless the inventory's application (the DRC manager's 12) has its +0xA4 (a GamePad
    // screen's flag: [I] clear, no screen here), out of a crouch area (vt+0x134) and with the puppet
    // (+0xBC's vt+0x94(0)) not in deep water (0x10273F60): with a timer running or the scope's
    // 0x10D pressed, CanDo(0x25) and the puppet's (vt+0xA8) flag list 0x177C not live: the scope's
    // press makes no application current when the sniper is (0x102ACBE0(7, 1)); behaviour 0x25
    // (0x100D8920) started resumable into a handle let go (0x10253DA0, 0x1001D5A0): mode 0 the next
    // melee weapon while the first timer runs (then cleared), else mode 1 the previous gun (that
    // timer cleared)
    if (a.inCrouchArea()) return;
    HumanPuppet* p = a.puppet();
    if (p && p->inDeepWater()) return;
    if (!(drcPress || 0.0f < next.timer || 0.0f < previous.timer)) return;
    if (!a.canDo(0x25, false)) return;
    if (p && p->signalNow(0x177C)) return;
    if (drcPress)
        if (DRCManager* drc = DRCManager::instance()) drc->currentClear(DRCManager::kSniper);
    BehaviourHandle h;
    if (0.0f < next.timer) {
        a.startResumable(h, std::make_unique<BehaviourWeaponSwitch>(0, -1));
        next.timer = 0.0f;
    } else if (0.0f < previous.timer) {
        a.startResumable(h, std::make_unique<BehaviourWeaponSwitch>(1, -1));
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
    PlayableActor& a = actor_;
    const PlayerManager* in = a.manager();
    if (!in) return;

    HumanPuppet* p = a.puppet();
    u32 set = 0, clear = 0;
    if (p && p->inDeepWater())
        set |= 8;
    else
        clear |= 8;
    if (!a.weaponInHand())
        set |= 0x100;
    else
        clear |= 0x100;
    a.weaponFlagsSet(set);
    a.weaponFlagsClear(clear);
    const bool rHeld = in->held(action::Reload);
    Inventory* inventory = a.inventory();  // +0xDB0
    const bool request = drcReload || (inventory && inventory->reloadPick());  // local_17, 0x100F1D8B

    if (!request && !rHeld && !a.reloadRequested()) return;
    bool force = !a.isRunning(0x20) && !a.isRunning(0x22);
    if (in->held(action::Run)) force = force && rHeld && in->pressed(action::Reload);
    if (!a.reloadAllowed()) return;  // vt+0x1F0
    if (!a.canDo(0x22, force)) return;
    a.reloadRequestClear();  // 0x100E6AB0
    if (a.weaponUsable()) {
        BehaviourHandle h;
        a.startResumable(h, 0x22);
        if (inventory) inventory->reloadPickSet(false);  // 0x100F3803
    } else if (a.weaponFlags() == 1) {
        // 0x100F3839 -> 0x100EC270: only "no reserve", disposable types. The
        // reload request selects a replacement without discarding the current slot.
        const Weapon_Entity* w = a.weaponInHand();
        const i32 type = w ? w->weaponType() : -1;
        if (type == 0x51 || type == 0x52 || type == 0x55 || type == 0x12E || type == 0x12F)
            if (const DRCManager* drc = DRCManager::instance())
                if (AppInventory* inv = drc->inventory()) inv->selectFallbackWeapon(false);
    }
}

}  // namespace rabbids
