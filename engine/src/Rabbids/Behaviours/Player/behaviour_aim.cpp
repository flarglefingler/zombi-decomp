#include "Rabbids/Behaviours/Player/behaviour_aim.h"

#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Behaviours/Player/behaviour_refire.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

namespace {
constexpr i32 kNeutreToAim = 0x2F, kAimToNeutre = 0x30, kTakeOut = 0x1E, kTakeOutToAim = 0x33, kRushToAim = 0x3E;
}

void BehaviourAim::enter(bool resumed) {
    // 0x100F6AD0: (+0x11 cleared; resumed, 0x100DC4B0 asked, its answer unused) the HUD's flag
    // (+0x10) cleared; aiming (0x100DC1F0(1)); the weapon in hand aiming too (0x10057320(1)); the
    // action: from a take-out in mode 0, 51 TakeOutToAim at the take-out's ratio; mode 1 (after a
    // reload), 93 ReloadToAim, 94 for a one-by-one reload (+0x28C) at an expert level (vt+0x210 at
    // the handling level, 0x1019ABE0); else 47 NeutreToAim, or 62 from the rush (44 / 53)
    // when the kit has it, mode 2; the blend (+0xC) 0; with a weapon in hand its action's speed the
    // handling modifiers' Aim_Out (+0x10: 0x1019ABE0, 0x10289D90, 0x1025BF00)
    (void)resumed;
    PlayableActor* pa = actor_;
    if (!pa) return;
    HumanPuppet* p = pa->puppet();
    hud_ = false;
    pa->aimSet(true);

    if (Weapon_Entity* w = pa->weaponInHand()) w->aimingSet(true);
    const i32 current = p ? p->actions().action() : -1;
    i32 a = kNeutreToAim;
    if (mode_ == 0 && current == kTakeOut) {
        a = kTakeOutToAim;
        p->playAction(a, true, false, 0);
        p->actions().ratioSet(p->actions().nodeRatio(kTakeOut));  // 0x10273260(0x1E), 0x10273610
    } else if (mode_ == 1) {
        a = 0x5D;
        if (const Weapon_Entity* w = pa->weaponInHand(); w && w->reloadOneByOne()) {
            const u32 level = pa->player() ? pa->player()->weaponLevel(u32(w->handlingCategory())) : 0;
            if (pa->expertReload(i32(level))) a = 0x5E;
        }

        p->playAction(a, true, false, 0);
    } else {
        if ((current == 0x2C || current == 0x35) && p->hasAction(kRushToAim, true)) a = kRushToAim;
        p->playAction(a, true, false, 0);
        mode_ = 2;
    }

    blend_ = 0.0f;
    if (const WeaponModifiers* m = pa->handlingModifiers(pa->weaponInHand()); m && p)
        p->actions().speedSet(a, m->aimOut);
}

i32 BehaviourAim::update(f32 dt, bool abort) {
    // 0x100FA8F0
    PlayableActor* pa = actor_;
    if (!pa || !pa->aiming()) return kDone;

    // Aborted: unless the weapon in hand's shot runs (vt+0x1F4 = 0x10255F20: its vt+0x138)
    if (abort) {
        Weapon_Entity* w = pa->weaponInHand();
        if (!(w && w->shotRunning())) return kAborted;
    }

    HumanPuppet* p = pa->puppet();

    // While the aim's zoom curve (the running zoom's slot, +0xBB4) hasn't reached its last x, none
    // of this: the gait 2 (0x100E0780(2)) when the puppet's isn't; the first-person puppet's
    // category 5; the weapon in use (+0xDE0) armed for the re-fire (+0x4B8, +0x4B9) with a round:
    // behaviour 0x5F (0x100EB560) started directly (0x10253F60), its chambering. (The DRC's parts:
    // [I] not mirrored.)
    if (!(pa->zoomCurve() && pa->zoomDone() < 1.0f)) {
        if (p) {
            if (p->gait() != 2) pa->setGait(2);
            if (Puppet* first = p->puppetOfKind(1); first && !first->category(5)) first->categorySet(5);
        }

        if (const Weapon_Entity* w = pa->weaponInUse(); w && w->autoRefireReady() && !w->clipEmpty()) {
            BehaviourHandle h;
            pa->startDirect(h, std::make_unique<BehaviourRefire>());
        }
    }

    // 0x100FA8F0: after the aim zoom has completed, the held action 5 opens application 7
    // for a weapon with m_DRC_HaveAimApplication. Behaviour 0x22 (reload) blocks the switch.
    if (Weapon_Entity* w = pa->weaponInHand(); w && w->drcHaveAimApplication()) {
        DRCManager* drc = DRCManager::instance();
        const PlayerManager* in = pa->manager();
        if (drc && drc->applicationAt(DRCManager::kSniper) && drc->current() != DRCManager::kSniper && in &&
            in->held(action::Scope) && !pa->isRunning(0x22) && !(pa->zoomCurve() && pa->zoomDone() < 1.0f)) {
            w->scopeSet(true);  // 0x100552C0
            drc->sniperOpen();
            hud_ = false;
        }
    }

    // Mode 0: the take-out's action blended into 51 over a third of a second (vt+0x13C on 51)
    if (mode_ == 0 && p) {
        f32 b = dt * 3.0f + blend_;
        if (1.0f - b < 0.0f) b = 1.0f;
        blend_ = b;

        // 0x100FA8F0: the active puppet's action 51 blends its take-out
        // and aim branches through tree variables 0 and 1 (vt+0x13C, 0x10273630).
        if (Puppet* active = p->puppetOfKind(0)) {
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
    PlayableActor* pa = actor_;
    if (pa) {
        if (Weapon_Entity* w = pa->weaponInHand()) {
            w->aimingSet(false);

            // 0x100F8C10: close application 7 and restore the two opening angles on aim exit.
            if (w->drcHaveAimApplication()) {
                if (DRCManager* drc = DRCManager::instance(); drc && drc->current() == DRCManager::kSniper) {
                    drc->sniperClose();
                    w->scopeSet(false);
                }
            }
        }

        mode_ = 2;
        exit(reason == kAborted);
        if (pa->aiming()) pa->aimSet(false);
        HumanPuppet* p = pa->puppet();
        if (p) {
            if (Puppet* first = p->puppetOfKind(0); first && first->category(5)) first->categorySet(0);
            if (p->gait() == 2) pa->setGait(0);
            p->playAction(kAimToNeutre, true, false, 0);
            if (const WeaponModifiers* m = pa->handlingModifiers(pa->weaponInHand()))
                p->actions().speedSet(kAimToNeutre, m->aimIn);
        }
    }

    return reason == kAborted ? kFailed : reason;
}

}  // namespace rabbids
