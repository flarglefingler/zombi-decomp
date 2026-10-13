#include "rabbids/gpe/interactive_bed.h"

#include "rabbids/behaviours/player/behaviour_sleep.h"
#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/scripts/activator_event.h"

namespace rabbids {

InteractiveBed::InteractiveBed(const reflx::View& values)
    : callback_(std::make_unique<InteractiveCallback>(values.structField("m_interactiveCallback"))),
      triggerTest_(values.structField("m_TriggerTest")),
      resume_(values.structField("m_ResumeWogByMission")),
      cineToActivate_(values.keyField("m_CineToActivate").value_or(0)) {}

void InteractiveBed::zd_Reset() { callback_->zd_Reset(); }

void InteractiveBed::zd_Init() {
    // 0x1017CAF0: a callback on the bed's object; the test and use delegates.
    callback_->objectSet(object, modifier);
    callback_->zd_Reset();
    triggerTest_.bind(modifier);
    callback_->beginCheckSet([this](zd_Player* player) { return beginCheck(player); });
    callback_->activationSet([this] { activate(); });
}

void InteractiveBed::zd_Update(f32 dt) { callback_->update(dt); }

bool InteractiveBed::zd_UseForCheck(zd_Player* player) {
    if (!player || !callback_->canInteract(player)) return false;
    // The test injects the use at the callback, after the same eligibility check; an input-driven
    // interaction reaches this call after its approach animation (0x101049C0).
    callback_->use(player);
    return true;
}

bool InteractiveBed::beginCheck(zd_Player*) {
    // 0x1017C8D0: zero from m_TriggerTest refuses rest (a living enemy in the zone).
    return !triggerTest_.hasMethod() || triggerTest_.run() != 0;
}

void InteractiveBed::activate() {
    // 0x1017C9A0: a direct, non-resumable behaviour 0x4A with this bed's reference.
    zd_Player* player = callback_->user();
    if (!player || !player->actor) return;
    zd_BehaviourHandle handle;
    player->actor->startDirect(handle, std::make_unique<zd_BehaviourSleep>(this));
}

bool InteractiveBed::cineReady() const {
    // 0x1017C880: the referenced object's class-0x45 rank-0 AI instance is
    // ready only after its +0xF4 active byte clears. An empty reference is
    // ready immediately. The bed behaviour must not finish while its wake
    // cinematic still owns the player.
    if (!cineToActivate_ || !g_ai_EngineInterface) return true;
    // m_CineToActivate is an OBJRef to a placed event. The model returned by
    // zd_ObjectGet has no live class-0x45 modifier or active byte.
    zd_OBJ* cine = g_ai_EngineInterface->zd_LevelObjectGet(cineToActivate_);
    const ActivatorEvent* event = cine ? instanceOf<ActivatorEvent>(cine) : nullptr;
    return !event || !event->running();
}

}  // namespace rabbids
