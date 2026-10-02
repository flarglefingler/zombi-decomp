#include "rabbids/behaviours/player/behaviour_interaction.h"

#include "rabbids/managers/ai_manager.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/gpe/interactive_objects_manager.h"
#include "rabbids/gpe/interactive_template.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

namespace {
constexpr i32 kMove = 38, kWait = 39, kCrouchWait = 210, kCrouchMove = 211;
constexpr i64 kSignalViewMode = 1009, kSignalWalk = 6005;

// 0x100F5080: a signal of `list` with id `id` crossed this frame (any flags)
bool signalCrossed(HumanPuppetFPS& p, i64 list, i64 id) {
    zd_MDF* kit = p.actions().kit();
    if (!kit) return false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 n = ai.ACT_CurNumSignalsGet(kit, list);
    for (i64 i = 0; i < n; i++)
        if (ai.ACT_CurSignalIdIdGet(kit, list, i) == id) return true;
    return false;
}
}  // namespace

void zd_BehaviourInteraction::enter(bool) {
    // 0x100F8520, a template without the third-person view (+0x34)
    PlayableActor& a = *actor_;
    state_ = 0;
    viewMode_ = false;
    timer_ = 0.0f;  // (vt+0xA0: 1.5 s of walk-in; none for a crouch area)
    if (HumanPuppetFPS* p = a.puppet()) p->object->zd_MatrixGetM44(&start_);
    if (!template_ || !template_->object) return;
    // The template's objects the puppet doesn't collide with (its own: 0x10272350)
    if (HumanPuppetFPS* p = a.puppet())
        for (i32 i = 0; i < template_->unColCount(); i++) p->unColAdd(template_->unColObject(i));
    // 38 Weapon_Move (211 already in a crouch area) unless the template asks for 0x35 (vt+0xE8)
    if (!template_->interaction35()) {
        if (HumanPuppetFPS* p = a.puppet()) p->playAction(a.inCrouchArea() ? kCrouchMove : kMove, true, false, 0);
    }
    a.interactionsAllow(template_->canUseInteractiveTemp());  // +0xF60 = m_CanUseInteractiveTemp
    // The soft collision's excluded bits 6 (vt+0x94(0) -> vt+0xE0 -> 0x100130C0)
    if (HumanPuppetFPS* p = a.puppet()) p->softCol().excludedSet(6, 0);
}

i32 zd_BehaviourInteraction::update(f32 dt, bool abort) {
    // 0x101049C0
    PlayableActor& a = *actor_;
    const AIManager* am = AIManager::instance();
    const InteractiveObjectsManager* m = am ? am->interactiveObjects() : nullptr;
    if (!template_ || !template_->object || !m || !m->registered(template_) || template_->cancelled()) {
        if (template_) template_->cancelledClear();
        return kAborted;
    }
    HumanPuppetFPS* p = a.puppet();
    if (p) p->setAccelScale(1.0f);  // the actor's vt+0x78
    template_->refresh(a.player());  // vt+0xBC
    const i32 generic = template_->genericAction();  // vt+0xB0
    if (state_ == 0) {
        timer_ = timer_ - dt;
        // (timer_ > 0: the walk-in toward the template's point; not a crouch area's)
        template_->use(a.player());  // vt+0xC8 (a crouch area marks the actor in it)
        if (!template_->interaction35()) {
            if (p) {
                p->playAction(a.inCrouchArea() ? kCrouchWait : kWait, true, false, 0);
                p->playGenericAction(generic, false, false, 0);  // 0x1025BF90
            }
            state_ = 1;
        } else {
            state_ = 2;
        }
    } else if (state_ == 1) {
        if (generic_ != generic && p) p->playGenericAction(generic, false, false, 0);
        generic_ = generic;
        if (p) viewMode(signalCrossed(*p, kSignalViewMode, 0));  // 0x100F5080, 0x100F6450
        // (+0x35 m_needToResetAimOrientation: the aim's reset, not a crouch area's)
        if (p && p->actions().genericDone(generic_)) state_ = 2;  // 0x1025BEA0
        if (p && p->signalNow(kSignalWalk)) a.walkCommand();  // 0x100F5A50
    }
    if (state_ == 2) return kDone;
    return abort ? kAborted : kRunning;
}

void zd_BehaviourInteraction::viewMode(bool on) {
    // 0x100F6450: the puppet's view mode 2 while on (vt+0x1C8, 0.2 s), 0 after
    if (viewMode_ == on) return;
    viewMode_ = on;
    if (HumanPuppetFPS* p = actor_->puppet()) p->viewModeSet(on ? 2 : 0, 0.2f);
}

void zd_BehaviourInteraction::exit(bool aborted) {
    // 0x100FA480: the template's use over (vt+0xCC), the collisions back, the camera's state
    // (0x101935F0: not mirrored), interactions allowed again, the soft collision's excluded bits 6
    // cleared, the view mode back
    PlayableActor& a = *actor_;
    HumanPuppetFPS* p = a.puppet();
    if (template_) {
        template_->endUse(aborted);
        if (p)
            for (i32 i = 0; i < template_->unColCount(); i++) p->unColRemove(template_->unColObject(i));
    }
    a.interactionsAllow(true);
    if (p) p->softCol().excludedSet(0, 6);
    if (viewMode_ && p) p->viewModeSet(0, 0.2f);
}

}  // namespace rabbids
