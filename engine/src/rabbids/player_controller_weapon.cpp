// zd_PlayerController's weapon part (0x100F1A90, at the end of the explore state's update and in
// the stopped state's enter): the swing (aim held and the attack pressed: behaviour 0x3F), the push
// (the attack's push action without the aim: behaviour 0x2B) and the aim (behaviours 0x32 / 0x33),
// each press kept 0.3 s while it can't start. docs/gameplay/melee.md 3.1.
//
// [I] Not mirrored: the Wii U pad's (DRC) parts (its aim application, actions 0x10A..0x10C), the
// fire-arms' paths (behaviour 0x20, the continuous fire, the reload's and the shotguns'), the game
// flags' bit 6 (RTS) parts, the input's page (+0x250: page 0) and its enabled masks (taken as
// enabled), the game flow's sequence check (0x10288D60), and the actions after the aim's (the
// weapon switch, the scope, the reload). docs/deviations.md T37.

#include "rabbids/ai_manager.h"
#include "rabbids/behaviour_aim.h"
#include "rabbids/behaviour_aim_end.h"
#include "rabbids/behaviour_melee_attack.h"
#include "rabbids/behaviour_push.h"
#include "rabbids/cam_playable_actor_camera.h"
#include "rabbids/human_puppet_fps.h"
#include "rabbids/interactive_objects_manager.h"
#include "rabbids/interactive_template.h"
#include "rabbids/interfaces.h"
#include "rabbids/playable_actor.h"
#include "rabbids/player_controller.h"
#include "rabbids/player_manager.h"
#include "rabbids/weapon_entity.h"

namespace rabbids {

namespace {
constexpr f32 kBuffer = 0.3f;        // 0x3E99999A: a press kept this long
constexpr f32 kPushLockOut = -1.35f; // 0xBFACCCCD: after an attack, the push waits 0.35 s
constexpr i32 kInteractionButton = 0x16;
}  // namespace

void zd_PlayerController::weaponControl(f32 dt) {
    // 0x100F1A90
    PlayableActor& a = actor_;
    const PlayerManager* in = a.manager();
    if (!in) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Weapon_Entity* w = a.weaponInUse();           // +0xDE0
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
    HumanPuppetFPS* p = a.puppet();

    // --- The swing's press (action 6 with action 7 held), only while the aim is held ---
    bool attacking = false;  // local_7
    bool fire = false;       // local_14: a press waiting
    if (in->held(action::Aim)) {
        attacking = in->held(action::Fire);
        if (attacking) attackTime_ = attackTime_ + dt;  // +0x58
        bool pressed = false;
        // A continuous attack fires while held; the others on the attack's change (its press)
        const bool continuous = w && w->attack(0).shootIsContinue && !w->clipEmpty();
        if (continuous) {
            if (attacking) pressed = true;
            else attackPress_ = -1.0f;
        } else {
            if (attacking && in->changed(action::Fire)) pressed = true;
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

    // --- The swing ---
    // The last swing's handle forgotten once it ended (0x100A14D0). (A running swing that may chain,
    // vt+0x34 -> PA vt+0x1F8 -> the weapon's vt+0x134, never does with a hand-to-hand weapon.)
    if (!swing_.null() && swing_.ended()) swing_.release();
    if (fire && !(p && p->zd_InDeepWater())) {
        fire = false;
        if (h2h) {
            if (swing_.null() && a.canDo(0x3F, false)) fire = true;
        }
        // (A fire-arm: behaviour 0x20, the grabs' 0x21 escape: [I] not mirrored)
        if (fire) {
            const bool shooting = a.isRunning(0x20);
            const bool blocked = p && p->signalNow(0x1777);  // list 6007
            if (!shooting && !blocked && w) {
                zd_WeaponHits hits;
                if (w->computePafOnShoot()) w->pressHits(0, hits);  // vt+0x144 ([I] not mirrored)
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
                    auto b = std::make_unique<zd_BehaviourMeleeAttack>();  // 0x100EB890
                    b->init(0, hits, action, b2);                           // 0x1025EBF0
                    a.startResumable(swing_, std::move(b));                 // 0x10253DA0
                }
                attackPress_ = -1.0f;
                pushPress_ = -1.0f;
            }
        }
        pushTime_ = kPushLockOut;  // +0x5C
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
    fire = fire && !a.isRunning(0x46) && !(p && p->zd_InDeepWater());
    if (fire && !(p && p->puppetOfKind(2))) {
        const bool force = a.isRunning(0x25);
        if (a.canDo(0x2B, force)) {
            zd_WeaponHits hits;
            Weapon_Entity* boots = a.frontKick();  // +0xE18
            if (boots) {
                boots->armedBy(&a);  // vt+0x14C
                // Its aim matrix the view's (PA vt+0x200, 0x100E4EC0); its object joins the actor's
                core::Mat4 view = core::Mat4::identity();
                if (a.camera()) a.camera()->object->zd_MatrixGetM44(&view);
                boots->aimMatrixSet(view);
                ai.OBJ_RejoinAndOrient(boots->object, a.object);
                ai.OBJ_HieSetFather(boots->object, a.object);
                // (vt+0x114: the hand-to-hand weapons' 0x1000E5E0, nothing)
            }
            auto b = std::make_unique<zd_BehaviourPush>();  // 0x100EB6F0
            b->init(hits);                                  // 0x10105F80
            a.startResumable(push_, std::move(b));          // 0x10253DA0
            pushPress_ = -1.0f;
            attackPress_ = -1.0f;
        }
    }

    // --- The aim ---
    if (a.aimWanted()) {  // 0x100DC4B0
        // (0x22's reload: b with action 7 changed and m_Reload_OneByOne: [I] the fire-arms')
        const bool b = false;
        if (a.canDo(0x32, b) && !a.isRunning(0x32)) {
            // (and the camera's +0x38 at 0: [I] taken as 0)
            auto aim = std::make_unique<zd_BehaviourAim>();  // 0x100EB600
            aim->modeSet(b ? 1 : 2);
            zd_BehaviourHandle h;
            a.startResumable(h, std::move(aim));
        }
    } else if (a.isRunning(0x32) && a.canDo(0x33, true) && !a.isRunning(0x33) && !(p && p->signalNow(0x1778))) {
        // The aim's end, unless list 6008 is live (the swing's recovery)
        zd_BehaviourHandle h;
        a.startResumable(h, std::make_unique<zd_BehaviourAimEnd>());  // 0x100EB660
    }
}

}  // namespace rabbids
