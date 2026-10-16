#include "rabbids/gpe/destructible.h"

#include <cmath>

#include "abi/physics.h"
#include "rabbids/class_registration.h"
#include "rabbids/gpe/minimap/minimap_danger.h"
#include "rabbids/projectiles/effect_zone.h"
#include "rabbids/random.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

#pragma clang fp contract(off)

namespace rabbids {
namespace {
std::vector<i32> ints(const reflx::View& v, const char* field) {
    std::vector<i32> out;
    for (size_t i = 0; i < v.arraySize(field); ++i) out.push_back(i32(v.keyElement(field, i).value_or(0)));
    return out;
}
std::vector<ai::Trigger> triggers(const reflx::View& v, const char* field) {
    std::vector<ai::Trigger> out;
    for (size_t i = 0; i < v.arraySize(field); ++i) out.emplace_back(v.element(field, i));
    return out;
}
void run(const std::vector<ai::Trigger>& list) {
    for (const auto& t : list) if (t.hasMethod()) t.run();
}
zd_OBJ* resource(u32 key) { return key ? g_ai_EngineInterface->zd_ObjectGet(key) : nullptr; }
void enable(zd_OBJ* o) {
    if (!o) return;
    g_AIFunctionTable->OBJ_ControlApplySet(o, 1);
    g_AIFunctionTable->OBJ_ControlRenderSet(o, 1);
}
// 0x1013FDC0 / 0x10142930: context/world 0, default params, ignore the source, one hit.
// Copy the hit's values before releasing the query result.
struct Hit { zd_OBJ* object = nullptr; core::Vec3 normal, position; };
Hit ray(zd_OBJ* ignore, core::Vec3 from, core::Vec3 delta) {
    auto& p = *g_physics_Interface;
    auto* params = p.zd_QueryParamsNew();
    auto* r = p.zd_RayNew();
    params->zd_IgnoreObject(ignore);
    r->zd_Set(&from, &delta);
    r->zd_Commit(); params->zd_Commit();
    auto* result = p.zd_CastRayWorld(0, p.zd_WorldGet(0), r, 1, params);
    p.zd_QueriesRun(0);
    Hit hit;
    if (result && result->zd_CountGet()) {
        const auto* h = result->zd_HitGet(0);
        hit = {h->zd_ObjectGet(), h->normal, h->position};
    }
    if (result) p.zd_ResultRelease(result);
    p.zd_QueryParamsRelease(params); p.zd_RayRelease(r);
    return hit;
}
physics::zd_Body* body(zd_OBJ* o) {
    auto* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x44, 0);
    auto* e = m ? g_physics_Interface->zd_EntityGet(m) : nullptr;
    return e ? e->zd_BodyGet(0) : nullptr;
}
}
GPE_Destructible::GPE_Destructible(const reflx::View& v, const char* name)
    : Entity(v.base("rabbids::Entity"), name) {
    damageEffect_ = Tuning(v, kClassName).key("m_DamageEffectAtDestruction");
}
void GPE_Destructible::zd_Start() {
    Entity::zd_Start(); // 0x10140140
    g_AIFunctionTable->OBJ_CustomBitsSet(object, 4, 0);
}
void GPE_Destructible::damageEffect(Entity* attacker) {
    // 0x1013FDC0: duplicate, orient to the ground below the first body's AABB centre,
    // apply the Effect_Base record with weapon -1, then start its machine.
    auto* model = resource(damageEffect_);
    if (!model) return;
    const auto pos = object->zd_PosGet();
    auto* copy = g_AIFunctionTable->OBJ_DuplicatePosSet(model, &pos);
    if (!copy) return;
    auto centre = pos;
    if (auto* b = body(object)) {
        core::Vec3 box[2]; b->zd_BoxGet(box);
        centre = {(box[0].x+box[1].x)*.5f, (box[0].y+box[1].y)*.5f, (box[0].z+box[1].z)*.5f};
    }
    const auto hit = ray(object, centre, {0,0,-2});
    const core::Vec3 sight{0,1,0};
    if (hit.object) copy->zd_BankingSightSet(&hit.normal, &sight);
    if (auto* effect = instanceOf<Effect_Zone>(copy)) {
        zd_WeaponPafRecord record;
        record.position = pos;
        record.entity = attacker;
        record.objectRef = attacker ? g_AIFunctionTable->OBJ_ObjRefGet(attacker->object) : nullptr;
        effect->apply({0,0,1}, record, true, attacker, -1, nullptr, 0, true);
        effect->start();
    }
}
GPE_Destructible_Gen::GPE_Destructible_Gen(const reflx::View& v)
    : GPE_Destructible(v.base(GPE_Destructible::kClassName), kClassName),
      force1_(v.structField("trig_forceDestruction1")), force2_(v.structField("trig_forceDestruction2")) {
    Tuning t(v, kClassName); // 0x10143740
    totalHP_ = t.f("m_TotalHitPoints"); hp_ = t.f("m_CurrentHitPoints");
    delay_ = t.f("m_DelayBeforeDestruction"); threshold_ = t.f("m_DamageThreshold");
    autoDamage_ = t.b("m_LooseHealthAutomatically"); damagePerSecond_ = t.f("m_DamagePerSecond");
    reactType_ = t.i("m_ReactPafType"); logicalTest_ = t.i("i_logicalTest");
    excluded_ = ints(v, "m_ExcludedReactPafType");
    onPafAnimations_ = ints(v, "animation_OnPaf");
    destructionAnimations_ = ints(v, "animation_OnDestruction");
    afterAnimations_ = ints(v, "animation_OnPafAfterDestruction");
    firstTriggers_ = triggers(v, "trigger_OnFirstPaf"); pafTriggers_ = triggers(v, "trigger_OnPaf");
    destructionTriggers_ = triggers(v, "trig_onDestruction");
    idleSound_ = t.i("Sound_Idle"); pafSound_ = t.i("Sound_OnPaf");
    destructionSound_ = t.i("Sound_OnDestruction"); afterSound_ = t.i("Sound_OnPafAfterDestruction");
    idleEffect_ = t.key("m_VFX_Idle"); impactEffect_ = t.key("m_VFX_IdleAtImpact");
}
GPE_Destructible_Gen::~GPE_Destructible_Gen() {
    if (pafTarget_) zd_PafListenerRemove(pafTarget_, this, &onPaf);
}
void GPE_Destructible_Gen::zd_Reset() {
    GPE_Destructible::zd_Reset(); // 0x101434C0 -> 0x10140190
    // [I] T204: optional material-hit helper (+0x68C, constructor -1) is not mirrored.
    hp_ = totalHP_;
    paffed_ = depleted_ = destroyed_ = destructionFeedback_ = firstHit_ = false;
    idlePending_ = showKick_ = true;
    damageTimer_ = 0; hitTimer_ = -1; attacker_ = {};
    state_ = (force1_.hasMethod() || force2_.hasMethod()) ? 1 : 0;
    action_ = g_AIFunctionTable->OBJ_MDFGet(object, 0xF, 0);
    soundKit_ = g_AIFunctionTable->OBJ_MDFGet(object, 0x16, 0);
    if (auto* m = g_AIFunctionTable->OBJ_MDFGet(object, 0x44, 0)) g_AIFunctionTable->MDF_ControlApplySet(m, 1);
    if (action_) {
        const auto node = g_AIFunctionTable->ACT_NodeAdd(action_, 0, 2, 0);
        g_AIFunctionTable->ACT_CurActionNodeSet(action_, node);
    }
    effectsSounds_.init(object);
    destructionSounds_.instances = {-1}; destructionSounds_.item = -1;
}
void GPE_Destructible_Gen::zd_Init() {
    GPE_Destructible::zd_Init(); // 0x10143460
    if (pafTarget_) zd_PafListenerRemove(pafTarget_, this, &onPaf);
    pafTarget_ = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
    if (pafTarget_) zd_PafListenerAdd(pafTarget_, this, &onPaf);
    for (auto* list : {&firstTriggers_, &pafTriggers_, &destructionTriggers_})
        for (auto& t : *list) t.bind(modifier);
    force1_.bind(modifier); force2_.bind(modifier);
    state_ = (force1_.hasMethod() || force2_.hasMethod()) ? 1 : 0;
}
bool GPE_Destructible_Gen::accepts(const zd_Paf& p) const {
    // 0x10141DD0: the selected reaction, or all except the exclusions. Crossbow is
    // an exclusion only (6); an out-of-range selection takes the exclusions path.
    constexpr u32 bits[] = {0x8000,0x100,0x200,0x1000,0x800,0x100000};
    if (reactType_ >= 0 && reactType_ < 6) return (p.type & bits[reactType_]) != 0;
    for (i32 e : excluded_) {
        if (e >= 0 && e < 6 && (p.type & bits[e])) return false;
        if (e == 6 && p.weaponType == 4) return false;
    }
    return true;
}
void GPE_Destructible_Gen::attachEffect(u32 key, core::Vec3 pos, const core::Vec3* direction) {
    auto* model = resource(key);
    auto* copy = model ? g_AIFunctionTable->OBJ_DuplicatePosSet(model, &pos) : nullptr;
    if (!copy) return;
    const auto banking = object->zd_BankingGet();
    const auto sight = direction ? *direction : copy->zd_SightGet();
    if (direction) copy->zd_SightBankingSet(&sight, &banking);
    else copy->zd_BankingSightSet(&banking, &sight);
    g_AIFunctionTable->OBJ_HieSetFather(copy, object);
    enable(copy);
    effects_.push_back(g_AIFunctionTable->OBJ_ObjRefGet(copy));
}
void GPE_Destructible_Gen::onPaf(ai::Model* m, const zd_Paf& p) {
    auto& d = *static_cast<GPE_Destructible_Gen*>(m);
    if (!d.accepts(p) || !(p.damage > d.threshold_)) return;
    // [I] T204: the optional material-hit flash (0x10010040) is not mirrored.
    d.paffed_ = true;
    if (auto* danger = instanceOf<MiniMap_Danger>(d.object)) {
        g_AIFunctionTable->MDF_ControlApplySet(danger->modifier, 1);
        if (auto* fx = instanceOf<Effect_Zone>(resource(d.damageEffect_))) danger->radiusFromCurve(fx->playerDamageCurve());
        danger->alertSet(true);
    }
    if (!d.firstHit_) {
        d.attachEffect(d.idleEffect_, d.object->zd_PosGet(), nullptr);
        run(d.firstTriggers_); d.firstHit_ = true;
    }
    if (d.hp_ <= 0) d.depleted_ = true;
    else {
        const core::Vec3 sight{-p.dir.x,-p.dir.y,-p.dir.z};
        d.attachEffect(d.impactEffect_, p.pos, &sight);
        d.hp_ -= p.damage;
    }
    auto* attacker = p.sender.get();
    d.attacker_ = attacker && attacker->type() == 0x15 ? attacker->handle() : zd_EntityHandle{};
    d.lastPaf_ = p;
    const f32 inv = 1.f / std::sqrt(p.dir.x*p.dir.x + p.dir.y*p.dir.y + p.dir.z*p.dir.z);
    d.lastPaf_.dir = {p.dir.x*inv,p.dir.y*inv,p.dir.z*inv};
    // 0x10142630, trigger_OnPaf, then 0x10142830 (the sound flag differs from depleted).
    if (!d.depleted_) d.animation(d.onPafAnimations_, 1);
    else if (!d.destroyed_) d.animation(d.destructionAnimations_, 2);
    else if (!d.action_ || g_AIFunctionTable->ACT_CurFinished(d.action_)) d.animation(d.afterAnimations_, 3);
    run(d.pafTriggers_);
    d.sound(d.hitSounds_, d.destructionFeedback_ ? (d.afterSound_ == -1 ? 3 : d.afterSound_)
                                               : (d.pafSound_ == -1 ? 1 : d.pafSound_));
    d.hitTimer_ = 3; d.state_ = 1;
}
void GPE_Destructible_Gen::animation(const std::vector<i32>& choices, i32 fallback) {
    if (!action_) return;
    const i32 a = choices.empty() ? fallback : choices[size_t(zd_RandomRange(0, i32(choices.size())))];
    if (g_AIFunctionTable->ACT_ActionExists(action_, a)) g_AIFunctionTable->ACT_CurSet(action_, a, 0);
}
void GPE_Destructible_Gen::sound(zd_SoundInstanceList& list, i32 item) {
    if (soundKit_) effectsSounds_.play(list, item, object, 0, false, -1, -1, -1, 0);
}
void GPE_Destructible_Gen::hitFeedback() {
    if (!depleted_) animation(onPafAnimations_, 1);
    else if (!destroyed_) animation(destructionAnimations_, 2);
    else if (!action_ || g_AIFunctionTable->ACT_CurFinished(action_)) animation(afterAnimations_, 3);
    sound(hitSounds_, destructionFeedback_ ? (afterSound_ == -1 ? 3 : afterSound_) : (pafSound_ == -1 ? 1 : pafSound_));
}
void GPE_Destructible_Gen::destroyNow() {
    // 0x10142580: damage effect first, then the destruction sound, custom bit and six triggers.
    damageEffect(attacker_.get());
    // [I] T204: 0x1013FD60's optional external owner callback has no host binding.
    hp_ = 0; destructionFeedback_ = true;
    sound(destructionSounds_, destructionSound_ == -1 ? 2 : destructionSound_);
    g_AIFunctionTable->OBJ_CustomBitsSet(object, 0x100, 0);
    run(destructionTriggers_);
}
void GPE_Destructible_Gen::cleanup() {
    // 0x10142400: stop leak/hit sounds and attached effects; remove the prop after its action.
    soundListStop(hitSounds_); soundListStop(idleSounds_);
    for (auto* ref : effects_) if (auto* o = g_AIFunctionTable->SCR_ObjRefResolve(ref))
        if (!g_AIFunctionTable->OBJ_IsDying(o)) g_AIFunctionTable->OBJ_DestroyRequest(o);
    effects_.clear();
    if (!action_ || g_AIFunctionTable->ACT_CurFinished(action_)) g_AIFunctionTable->OBJ_DestroyRequest(object);
}
void GPE_Destructible_Gen::zd_Update1(f32 dt) {
    // 0x10141B30: decrement is a fixed dose on the update AFTER the timer reaches 1;
    // neither dt-scaled continuous damage nor a catch-up loop.
    // [I] T204: reaction-type-0 overlap HUD "Kick!" hint is not mirrored.
    if (idlePending_) { idlePending_ = false; sound(idleSounds_, idleSound_); }
    if (firstHit_ && autoDamage_ && !depleted_) {
        if (damageTimer_ < 1) damageTimer_ += dt;
        else { damageTimer_ = 0; hp_ -= damagePerSecond_; }
    }
    if (!depleted_) {
        auto* danger = instanceOf<MiniMap_Danger>(object);
        if (danger) g_AIFunctionTable->MDF_ControlApplySet(danger->modifier, paffed_);
        if (hp_ <= 0) {
            depleted_ = true; state_ = 2; hitFeedback();
            if (danger) danger->goneSet();
        }
    }
    if (state_ == 1) { // 0x10144300: test1 is evaluated before test2, including AND/OR.
        const bool a = force1_.hasMethod(), b = force2_.hasMethod();
        i32 x = 0, y = 0;
        if (a) x = force1_.run();
        if (b) y = force2_.run();
        const bool force = a && b ? (logicalTest_ ? (x && y) : (x || y)) : (a ? x != 0 : y != 0);
        if (force || depleted_) state_ = 2;
        if (hitTimer_ >= 0) { hitTimer_ -= dt; if (hitTimer_ < 0) state_ = 0; }
    } else if (state_ == 2) { // 0x10144260
        if (delay_ > 0) delay_ -= dt;
        else if (!destroyed_) {
            destroyed_ = true; destroyNow();
            state_ = removeAfterAction_ ? 3 : 0;
        }
    } else if (state_ == 3) cleanup();
}
bool GPE_Destructible_Gen::threshold(f32 percent, bool invert) const {
    const f32 limit = totalHP_ * percent * .01f; // 0x10143400
    return invert ? hp_ >= limit : hp_ < limit;
}
void GPE_Destructible_Gen::transmitPaf() {
    // 0x10142930: the bullet can continue through the destroyed object, over a 0.2 m ray.
    if (!(lastPaf_.type & 0x100)) return;
    const auto d = lastPaf_.dir, p = lastPaf_.pos;
    const auto h = ray(object, {p.x-d.x*.1f,p.y-d.y*.1f,p.z-d.z*.1f}, {d.x*.2f,d.y*.2f,d.z*.2f});
    if (!h.object) return;
    if (auto* next = instanceOf<GPE_Destructible_Gen>(h.object)) next->zd_Reset(); // +0x6B8 stays clear in this class
    if (auto* target = g_AIFunctionTable->OBJ_MdfByRankGet(h.object, 0)) {
        zd_PafBodyPart part; part.position = h.position; part.normal = h.normal;
        zd_PafSend(target, lastPaf_.type, d, lastPaf_.damage, 0, attacker_.get(), lastPaf_.pos,
                   -1, 0, 0, part, nullptr);
    }
}
i32 GPE_Destructible_Gen::scriptDestroy(const reflx::View& v) {
    // 0x10142930 / TriggerParam registration 0x10144090. The barrel/tank stocks use
    // mode 0 and no dust/extra objects; their damage/FX comes from m_DamageEffectAtDestruction.
    animation(destructionAnimations_, 2);
    auto* dust = paramObject(v, "o_dust");
    auto* at = paramObject(v, "o_SfxPosition");
    if (dust) {
        if (v.boolField("i_duplicate_obj").value_or(false)) {
            const auto p = at ? at->zd_PosGet() : object->zd_PosGet();
            dust = g_AIFunctionTable->OBJ_DuplicatePosSet(dust, &p);
            enable(dust);
        }
        for (auto* o : paramObjects(v, "o_destroy_object")) if (o) {
            auto* copy = g_AIFunctionTable->OBJ_Duplicate(o);
            enable(copy);
            if (copy) g_AIFunctionTable->OBJ_RejoinAndOrient(copy, object);
        }
        if (dust && !at) {
            g_AIFunctionTable->OBJ_RejoinAndOrient(dust, object);
            const auto d = lastPaf_.dir;
            if (v.boolField("i_Dust_orientToPaf").value_or(false) &&
                !g_AIFunctionTable->MTH_VecNullEpsilon(&d)) {
                const core::Vec3 sight{-d.x,-d.y,-d.z}, banking = object->zd_BankingGet();
                dust->zd_SightBankingSet(&sight, &banking);
            } else {
                // 0x10142EA5: local COM (not transformed), with the object's position
                // only when the COM is exactly zero. Preserve the DLL's unusual choice.
                core::Vec3 centre{};
                if (auto* b = body(object)) b->zd_LocalCenterOfMassGet(&centre);
                if (centre.x == 0 && centre.y == 0 && centre.z == 0) centre = object->zd_PosGet();
                const auto hit = ray(object, centre, {0,0,-2});
                const core::Vec3 sight{0,1,0};
                if (hit.object) dust->zd_BankingSightSet(&hit.normal, &sight);
            }
        }
        // [I] T204: GRP dust activation is not yet exposed by the engine ABI.
        enable(dust);
    }
    if (v.boolField("i_transmit_paf").value_or(false)) transmitPaf();
    removeAfterAction_ = v.i32Field("o_mode").value_or(0) == 0;
    if (!removeAfterAction_) { // 0x101428B0: swap first and second visuals, keep the object.
        auto* first = g_AIFunctionTable->OBJ_MDFGet(object, 3, 0);
        if (first) {
            g_AIFunctionTable->MDF_ControlRenderSet(first, 0);
            if (auto* second = g_AIFunctionTable->OBJ_MDFGet(object, 3, 1)) g_AIFunctionTable->MDF_ControlRenderSet(second, 1);
        }
    }
    return 1;
}
namespace {
i32 destroy(ai::Model* m, const reflx::zd_MethodParams* p) {
    const auto* v = methodParams(p);
    return v ? static_cast<GPE_Destructible_Gen*>(m)->scriptDestroy(*v) : 1;
}
i32 stop(ai::Model* m, const reflx::zd_MethodParams*) { static_cast<GPE_Destructible_Gen*>(m)->stopText(); return 0; }
i32 destroyed(ai::Model* m, const reflx::zd_MethodParams*) { return static_cast<GPE_Destructible_Gen*>(m)->destroyed(); }
i32 notDestroyed(ai::Model* m, const reflx::zd_MethodParams*) { return !static_cast<GPE_Destructible_Gen*>(m)->destroyed(); }
i32 paf(ai::Model* m, const reflx::zd_MethodParams*) { return static_cast<GPE_Destructible_Gen*>(m)->takePaf(); }
i32 threshold(ai::Model* m, const reflx::zd_MethodParams* p) {
    const auto* v = methodParams(p);
    return v ? static_cast<GPE_Destructible_Gen*>(m)->threshold(v->f32Field("m_Threshold").value_or(0),
                                                             v->boolField("m_InvertResult").value_or(false)) : 0;
}
reflx::zd_Method methods[] = {
    {"TrigExec_ObjectDestroy",0,0,&destroy}, {"TrigExec_StopText",0,0,&stop},
    {"TrigTest_Destroy",0,0,&destroyed}, {"TrigTest_NotDestroy",0,0,&notDestroyed},
    {"TrigTest_Paf",0,0,&paf}, {"TrigTest_PafThreshold",0,0,&threshold}
};
}
void GPE_Destructible_Gen::methodsRegister() { rabbids::methodsRegister(kClassName, methods); }
} // namespace rabbids
