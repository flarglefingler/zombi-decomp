#include "rabbids/actor.h"

#include "rabbids/behaviour_table.h"
#include "rabbids/interfaces.h"
#include "rabbids/playable_actor.h"

namespace rabbids {

Actor::Actor(const reflx::View& values, const char* className) : Entity(values.base("rabbids::Entity"), className) {
    // 0x10256C10: the reflected fields this code reads
    health_ = values.f32Field("m_Health").value_or(0.0f);
    headHealth_ = values.f32Field("m_HeadHealth").value_or(0.0f);
    useHeadHealth_ = values.boolField("m_UseHeadHealth").value_or(false);
}

void Actor::actorReset() {
    // 0x10256AC0, after the Entity's reset: the controller and the behaviour manager made again
    // (the manager's lists emptied: a fresh actor's are empty), +0x2C0 = m_Health, +0x2BC = the head
    // health (with m_UseHeadHealth) or m_Health, +0x2F4 / +0x300 / +0x304 = 0
    maxHealth_ = health_;
    fallReference_ = 0;
}

void Actor::healthSet(f32 value, bool head, bool) {
    // 0x10255280's end: +0x1B8 with `head` and m_UseHeadHealth, else +0x1B4; never below 0
    f32& h = head && useHeadHealth_ ? headHealth_ : health_;
    h = value < 0.0f ? 0.0f : value;
}

void zd_Behaviour::actorSet(Actor* actor) {
    // 0x10262460
    owner_ = actor;
    actor_ = actor ? static_cast<PlayableActor*>(actor->zd_PlayableGet()) : nullptr;
}

void Actor::startDirect(zd_BehaviourHandle& h, std::unique_ptr<zd_Behaviour> b) {
    // 0x10253F60
    if (!b || !zd_BehaviourSlotGet(b->id())) {
        h.release();  // (the behaviour deleted)
        return;
    }
    b->actorSet(this);  // vt+0x30
    behaviours_.schedule(h, std::move(b), false);
}

void Actor::startResumable(zd_BehaviourHandle& h, i32 id) {
    // 0x10253DA0. (Its gate, +0x18's vt+8, and the rewrite of the request by +0x18's vt+0x48: [I]
    // +0x18 is null here.) The table's factory makes the behaviour that's scheduled.
    std::unique_ptr<zd_Behaviour> b = zd_BehaviourSlotGet(id) ? zd_BehaviourCreate(id) : nullptr;
    if (!b) {
        h.release();
        return;
    }
    b->actorSet(this);
    behaviours_.schedule(h, std::move(b), true);
}

void Actor::puppetPlace(bool full, bool still, bool cut) {
    // 0x10255A20
    puppetAt(full, still, cut);                   // 0x1025C910
    if (full) behaviours_.kill(2);                // 0x1025DB70 on +0x320
    fallReference_ = object->zd_PosGet().z;       // +0x304
}

}  // namespace rabbids
