#include "Rabbids/Gameplay/Hazards/Destructible.h"

#include <cmath>

#include "Abi/Physics.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/Weapons/Projectiles/Effect_Explosion.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"

#pragma clang fp contract(off)

namespace Rabbids {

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

// Each trigger of a list that has a method run (0x102FE8D0), in order
void run(const std::vector<ai::Trigger>& list) {
    for (const ai::Trigger& t : list)
        if (t.hasMethod()) t.run();
}

OBJ* resource(u32 key) { return key ? g_ai_EngineInterface->objectGet(key) : nullptr; }

OBJ* resolve(OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

// The first body of the object's MOTION modifier (OBJ_MDFGet 0x44, physics::Interface vt+0x2C,
// entity vt+0x28(0)), null without
physics::Body* firstBody(OBJ* o) {
    MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x44, 0);
    physics::Entity* e = m ? g_physics_Interface->entityGet(m) : nullptr;
    return e ? e->bodyGet(0) : nullptr;
}

// A ray in query context 0 of world 0, one hit, the default query parameters with the object left
// out (0x1013FDC0 and 0x10142930's two); the hit's object, normal and position copied before the
// result is released
struct Hit {
    OBJ* object = nullptr;
    Gear::Vec3 normal, position;
};

Hit castDown(OBJ* ignore, Gear::Vec3 from, Gear::Vec3 delta) {
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = phys.rayNew();                     // vt+0xBC

    ray->set(&from, &delta);
    params->ignoreObject(ignore);
    physics::World* world = phys.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);
    phys.queriesRun(0);
    Hit hit;
    if (result && result->countGet()) {
        const physics::CastHit* h = result->hitGet(0);
        hit = {h->objectGet(), h->normal, h->position};
    }

    if (result) phys.resultRelease(result);
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);
    return hit;
}

constexpr Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};     // DAT_1035C0E8
constexpr Gear::Vec3 kSight{0.0f, 1.0f, 0.0f};  // DAT_1035C0DC

}  // namespace

// --- rabbids::GPE_Destructible ---

GPE_Destructible::GPE_Destructible(const reflx::View& v, const char* name) : Entity(v.base("rabbids::Entity"), name) {
    // 0x1013FC40 / 0x101401D0
    m_DamageEffectAtDestruction = Tuning(v, kClassName).readKey("m_DamageEffectAtDestruction");
}

void GPE_Destructible::reset() {
    // 0x10140190: the Entity reset, followed by the owner's destruction delegate reset.
    Entity::reset();
    destructionCallback_ = {};
}

void GPE_Destructible::start() {
    // 0x10140140
    Entity::start();  // 0x1025CA20
    g_AIFunctionTable->OBJ_CustomBitsSet(object, 4, 0);
}

void GPE_Destructible::damageEffect(Entity* attacker) {
    // 0x1013FDC0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model = resource(m_DamageEffectAtDestruction);
    if (!model) return;
    const Gear::Vec3 pos = object->posGet();
    OBJ* copy = ai.OBJ_DuplicatePosSet(model, &pos);

    // From the first body's box centre (its vt+0x1C: min, max), else the object's position, 2 m down
    Gear::Vec3 from = object->posGet();
    if (ai.OBJ_MDFGet(object, 0x44, 0))
        if (physics::Body* b = firstBody(object)) {
            Gear::Vec3 box[2];
            b->boxGet(box);
            from = {(box[1].x + box[0].x) * 0.5f, (box[0].y + box[1].y) * 0.5f, (box[0].z + box[1].z) * 0.5f};
        }
    const Hit hit = castDown(object, from, {kUp.x * -2.0f, kUp.y * -2.0f, kUp.z * -2.0f});
    if (hit.object && copy) copy->bankingSightSet(&hit.normal, &kSight);  // vt+0x38(the normal, Y)

    // Its rabbids::Effect_Zone (class 0x63D28A22, 0x1013FB00): the record (0x1003B670) with the
    // attacker and its object's reference, at the destructible's position; applied (vt+0x58: offset
    // up, auto-delete, the attacker as owner, weapon type -1, no projectile, 0, 1) and started (vt+0x7C)
    if (Effect_Zone* effect = copy ? instanceOf<Effect_Zone>(copy) : nullptr) {
        WeaponPafRecord record;
        record.entity = attacker;
        record.objectRef = attacker ? ai.OBJ_ObjRefGet(attacker->object) : nullptr;  // 0x10006150
        record.position = object->posGet();
        effect->apply(kUp, record, true, attacker, -1, nullptr, 0, true);
        effect->effectStart();
    }
}

// --- rabbids::GPE_Destructible_Gen ---

GPE_Destructible_Gen::GPE_Destructible_Gen(const reflx::View& v)
    : GPE_Destructible(v.base(GPE_Destructible::kClassName), kClassName),
      force1_(v.structField("trig_forceDestruction1")), force2_(v.structField("trig_forceDestruction2")) {
    // 0x101411A0, the fields 0x10143740 registers
    Tuning tuning(v, kClassName);
    m_TotalHitPoints = tuning.readFloat("m_TotalHitPoints");
    m_CurrentHitPoints = tuning.readFloat("m_CurrentHitPoints");
    m_DelayBeforeDestruction = tuning.readFloat("m_DelayBeforeDestruction");
    m_DamageThreshold = tuning.readFloat("m_DamageThreshold");
    m_LooseHealthAutomatically = tuning.readBool("m_LooseHealthAutomatically");
    m_DamagePerSecond = tuning.readFloat("m_DamagePerSecond");
    firstTriggers_ = triggers(v, "trigger_OnFirstPaf");
    m_ReactPafType = tuning.readInt("m_ReactPafType");
    m_ExcludedReactPafType = ints(v, "m_ExcludedReactPafType");

    idleSound_ = tuning.readInt("Sound_Idle");
    idleEffect_ = tuning.readKey("m_VFX_Idle");
    impactEffect_ = tuning.readKey("m_VFX_IdleAtImpact");
    logicalTest_ = tuning.readInt("i_logicalTest");
    destructionTriggers_ = triggers(v, "trig_onDestruction");
    onPafAnimations_ = ints(v, "animation_OnPaf");
    pafTriggers_ = triggers(v, "trigger_OnPaf");
    pafSound_ = tuning.readInt("Sound_OnPaf");
    destructionAnimations_ = ints(v, "animation_OnDestruction");
    destructionSound_ = tuning.readInt("Sound_OnDestruction");
    afterAnimations_ = ints(v, "animation_OnPafAfterDestruction");
    afterSound_ = tuning.readInt("Sound_OnPafAfterDestruction");
}

GPE_Destructible_Gen::~GPE_Destructible_Gen() {
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &onPaf);
}

void GPE_Destructible_Gen::reset() {
    // 0x101434C0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    GPE_Destructible::reset();  // 0x10140190: the Entity's (0x1025CE00), the owner's callback cleared
    m_CurrentHitPoints = m_TotalHitPoints;
    destructionFeedback_ = false;  // (+0x6B7, +0x6B8 0)
    paffed_ = depleted_ = false;
    destroyed_ = false;
    hitTimer_ = -1.0f;
    attacker_ = {};
    leakTimer_ = 0.0f;
    firstHit_ = false;
    idlePending_ = true;
    kickShown_ = false;
    kickPrompt_ = true;
    zone_ = ai.OBJ_MDFGet(object, 0x13, 0);
    action_ = ai.OBJ_MDFGet(object, 0xF, 0);
    soundKit_ = ai.OBJ_MDFGet(object, 0x16, 0);
    if (MDF* motion = ai.OBJ_MDFGet(object, 0x44, 0)) ai.MDF_ControlApplySet(motion, 1);

    // (Its GRP owner's reference, +0x690 (OBJ_GRPOwnerGet), and the material flash +0x6DC, which
    // only a material slot +0x68C at or above 0 makes: the constructor's −1 is never changed, so
    // the flash has no instance and its calls, 0x10010040, 0x100100F0, 0x1000FF40, do nothing)
    state_ = (force1_.hasMethod() || force2_.hasMethod()) ? 1 : 0;  // +0x240 / +0x2C8
    if (action_) ai.ACT_CurActionNodeSet(action_, ai.ACT_NodeAdd(action_, 0, 2, 0));
    sounds_.init(object);                 // 0x10039B30
    destructionSounds_ = {{-1}, -1};      // 0x10039B10: untracked
}

void GPE_Destructible_Gen::init() {
    // 0x10143460
    GPE_Destructible::init();  // 0x1025CAA0
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &onPaf);
    pafTarget_ = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
    if (pafTarget_) pafListenerAdd(pafTarget_, this, &onPaf);  // CB_Paf (0x100106E0)

    // [I] The triggers' methods are bound here, once the object has its modifiers (T70: the
    // original's are at the object's load), so the reset's force-test state is taken again
    for (std::vector<ai::Trigger>* list : {&firstTriggers_, &destructionTriggers_, &pafTriggers_})
        for (ai::Trigger& t : *list) t.bind(modifier);
    force1_.bind(modifier);
    force2_.bind(modifier);
    state_ = (force1_.hasMethod() || force2_.hasMethod()) ? 1 : 0;
}

bool GPE_Destructible_Gen::accepts(const DamageInfo& p) const {
    // 0x10141DD0: m_ReactPafType 0..5 takes only its type (the push 0x8000, bullets 0x100, fire
    // 0x200, explosions 0x1000, 0x800, melee 0x100000); otherwise every paf but the excluded
    // types (the same six, and 6 the crossbow's bolts: weapon type 4)
    constexpr u32 kBits[6] = {0x8000, 0x100, 0x200, 0x1000, 0x800, 0x100000};
    if (0 <= m_ReactPafType && m_ReactPafType < 6) return (p.type & kBits[m_ReactPafType]) != 0;
    bool ok = true;
    for (i32 e : m_ExcludedReactPafType) {
        if (!ok) break;
        if (0 <= e && e < 6)
            ok = (p.type & kBits[e]) == 0;
        else if (e == 6)
            ok = p.weaponType != 4;
    }

    return ok;
}

void GPE_Destructible_Gen::onPaf(ai::Model* m, const DamageInfo& p) {
    // CB_Paf (0x10141DD0): above m_DamageThreshold and of a type it reacts to
    auto& d = *static_cast<GPE_Destructible_Gen*>(m);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!(d.m_DamageThreshold < p.damage) || !d.accepts(p)) return;
    d.paffed_ = true;

    // Its MiniMap_Danger (0x10140F10: class 0x452DC1DA among its AI modifiers) applied, its radius
    // from the explosion's player curve (0x101F0ED0 with the damage effect's Effect_Explosion,
    // 0x101626C0) and alerted (0x101F0EA0)
    if (MiniMap_Danger* danger = instanceOf<MiniMap_Danger>(d.object)) {
        ai.MDF_ControlApplySet(danger->modifier, 1);
        OBJ* fx = resource(d.m_DamageEffectAtDestruction);
        if (const Effect_Explosion* e = fx ? instanceOf<Effect_Explosion>(fx) : nullptr)
            danger->radiusFromCurve(e->playerDamageCurve());
        danger->alertSet(true);
    }

    if (!d.firstHit_) {
        // The first hit: m_VFX_Idle copied at the object (+0x6D0), Z its banking, Y its own
        // sight (vt+0x38), the object its father, applied and rendered; trigger_OnFirstPaf
        if (OBJ* model = resource(d.idleEffect_)) {
            const Gear::Vec3 pos = d.object->posGet();
            OBJ* copy = ai.OBJ_DuplicatePosSet(model, &pos);
            d.idleFx_ = ai.OBJ_ObjRefGet(copy);
            const Gear::Vec3 sight = copy->sightGet();
            const Gear::Vec3 banking = d.object->bankingGet();
            copy->bankingSightSet(&banking, &sight);
            ai.OBJ_HieSetFather(copy, d.object);
            ai.OBJ_ControlApplySet(copy, 1);
            ai.OBJ_ControlRenderSet(copy, 1);
        }

        run(d.firstTriggers_);
        d.firstHit_ = true;
    }

    if (d.m_CurrentHitPoints <= 0.0f) {
        d.depleted_ = true;
    } else {
        // m_VFX_IdleAtImpact copied at the hit, Y against the paf's direction, Z the object's
        // banking (vt+0x30), the object its father, kept (+0x670); the damage taken
        if (OBJ* model = resource(d.impactEffect_)) {
            OBJ* copy = ai.OBJ_DuplicatePosSet(model, &p.pos);
            const Gear::Vec3 sight{-p.dir.x, -p.dir.y, -p.dir.z};
            const Gear::Vec3 banking = d.object->bankingGet();

            copy->sightBankingSet(&sight, &banking);
            ai.OBJ_HieSetFather(copy, d.object);
            ai.OBJ_ControlApplySet(copy, 1);
            ai.OBJ_ControlRenderSet(copy, 1);
            d.impactFx_.push_back(ai.OBJ_ObjRefGet(copy));  // 0x10006150
        }

        d.m_CurrentHitPoints = d.m_CurrentHitPoints - p.damage;
        // (without a GRP owner, the material flash's 0x10010040(0): no instance, nothing)
    }

    // The sender kept when it's a player's actor (type 0x15); the paf's type, position, direction
    // (normalised) and damage
    Entity* sender = p.sender.get();
    d.attacker_ = sender && sender->type() == 0x15 ? sender->handle() : EntityHandle{};
    d.lastPaf_.type = p.type;
    d.lastPaf_.pos = p.pos;
    const f32 k = 1.0f / std::sqrt(p.dir.x * p.dir.x + p.dir.y * p.dir.y + p.dir.z * p.dir.z);
    d.lastPaf_.dir = {k * p.dir.x, k * p.dir.y, k * p.dir.z};
    d.lastPaf_.damage = p.damage;
    d.hitAnimation();  // 0x10142630
    run(d.pafTriggers_);
    d.hitSound();      // 0x10142830
    d.hitTimer_ = 3.0f;
    d.state_ = 1;
}

i32 GPE_Destructible_Gen::animationPick(const std::vector<i32>& choices, i32 fallback) const {
    // One of the list (0x10046D90 over its size; 0x10142630's first case inlines the same
    // generator), else the default action; -1 when the kit hasn't it (ACT_ActionExists)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i32 a = choices.empty() ? fallback : choices[size_t(randomRange(0, i32(choices.size())))];

    return ai.ACT_ActionExists(action_, a) ? a : -1;
}

void GPE_Destructible_Gen::hitAnimation() {
    // 0x10142630: standing, animation_OnPaf (action 1); out of health, animation_OnDestruction (2);
    // destroyed, once its action is over, animation_OnPafAfterDestruction (3)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!action_) return;
    i32 a;
    if (!depleted_)
        a = animationPick(onPafAnimations_, 1);
    else if (!destroyed_)
        a = animationPick(destructionAnimations_, 2);
    else if (!ai.ACT_CurFinished(action_))
        return;
    else
        a = animationPick(afterAnimations_, 3);
    if (a != -1) ai.ACT_CurSet(action_, a, 0);
}

void GPE_Destructible_Gen::play(SoundInstanceList& list, i32 item) {
    // 0x10039F00(list, item, the object, kit 0, not forced, flags 0xFFFFFFFF, no switch, bank 0)
    sounds_.play(list, item, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
}

void GPE_Destructible_Gen::hitSound() {
    // 0x10142830: with its sound kit
    if (!soundKit_) return;
    if (!destructionFeedback_)
        play(hitSounds_, pafSound_ == -1 ? 1 : pafSound_);
    else
        play(hitSounds_, afterSound_ == -1 ? 3 : afterSound_);
}

void GPE_Destructible_Gen::update1(f32 dt) {
    // 0x10141B30 (the dt is TIME_GetDT's, as the update's)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (m_ReactPafType == 0) {
        // [I] T204: the kick prompt (a pushable prop's "Kick!" for a player puppet in its zone, the
        // HUD's 0x100241F0 / 0x1012E530) isn't mirrored; no shipped Gen object reacts to the push
        // alone (docs/gameplay/throwables.md 10.3)
        kickShown_ = false;
    }

    if (idlePending_) {
        idlePending_ = false;
        play(idleSounds_, idleSound_);
    }

    if (firstHit_ && m_LooseHealthAutomatically && !depleted_) {
        // The leak: one m_DamagePerSecond dose on the update after its timer reaches 1 s
        if (leakTimer_ < 1.0f)
            leakTimer_ = dt + leakTimer_;
        else {
            leakTimer_ = 0.0f;
            m_CurrentHitPoints = m_CurrentHitPoints - m_DamagePerSecond;
        }
    }

    if (!depleted_) {
        // Its danger applies while hit (+0x6B4, which TrigTest_Paf consumes)
        MiniMap_Danger* danger = instanceOf<MiniMap_Danger>(object);
        if (danger) ai.MDF_ControlApplySet(danger->modifier, paffed_ ? 1 : 0);
        if (m_CurrentHitPoints <= 0.0f) {
            depleted_ = true;
            state_ = 2;
            hitAnimation();
            hitSound();
            if (danger) danger->goneSet();  // 0x101F0EC0
        }
    }

    if (state_ == 1)
        forceTests(dt);
    else if (state_ == 2)
        destructionDelay(dt);
    else if (state_ == 3)
        cleanup();
}

void GPE_Destructible_Gen::forceTests(f32 dt) {
    // 0x10144300: the force tests (the first run before the second; with both, i_logicalTest's
    // and or or) or the health gone: the destruction (2); the hit's timer over: idle (0)
    const bool a = force1_.hasMethod(), b = force2_.hasMethod();
    bool force = false;
    if (a && b) {
        const i32 x = force1_.run();
        const i32 y = force2_.run();
        force = logicalTest_ != 0 ? (x != 0 && y != 0) : (x != 0 || y != 0);
    } else if (a) {
        force = force1_.run() != 0;
    } else if (b) {
        force = force2_.run() != 0;
    }

    if (force || depleted_) state_ = 2;

    // (the material flash's update, 0x100100F0: nothing without its instance)
    if (0.0f <= hitTimer_) {
        hitTimer_ = hitTimer_ - dt;
        if (hitTimer_ < 0.0f) state_ = 0;
    }
}

void GPE_Destructible_Gen::destructionDelay(f32 dt) {
    // 0x10144260: m_DelayBeforeDestruction counted down, then destroyed once; the removal (3)
    // when TrigExec_ObjectDestroy asked for it, else idle
    if (0.0f < m_DelayBeforeDestruction) {
        m_DelayBeforeDestruction = m_DelayBeforeDestruction - dt;
    } else if (!destroyed_) {
        destroyed_ = true;
        destroyNow();
        state_ = removeAfterAction_ ? 3 : 0;
    }
}

void GPE_Destructible_Gen::destroyNow() {
    // 0x10142580: the damage effect with the last player attacker, the owner told (0x1013FD60:
    // none, no shipped GPE_Destructible_Group), no health left, the destruction's feedback, its
    // sound (Sound_OnDestruction, item 2 by default) with the kit, custom bit 0x100, then the six
    // trig_onDestruction triggers that have a method
    damageEffect(attacker_.get());
    if (destructionCallback_) destructionCallback_();  // 0x1013FD60, before health and feedback
    m_CurrentHitPoints = 0.0f;
    destructionFeedback_ = true;
    if (soundKit_) play(destructionSounds_, destructionSound_ == -1 ? 2 : destructionSound_);
    g_AIFunctionTable->OBJ_CustomBitsSet(object, 0x100, 0);
    run(destructionTriggers_);
}

void GPE_Destructible_Gen::cleanup() {
    // 0x10142400 (each update in state 3): with the kit, its hit and idle sounds stopped; the
    // idle and impact copies destroyed unless dying, the impact list emptied; the object destroyed
    // once its action is over (or without an action kit)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (soundKit_) {
        soundListStop(hitSounds_);   // 0x1003A440
        soundListStop(idleSounds_);
    }

    if (OBJ* o = resolve(idleFx_); o && !ai.OBJ_IsDying(o)) ai.OBJ_DestroyRequest(o);
    for (OBJRef* ref : impactFx_)
        if (OBJ* o = resolve(ref); o && !ai.OBJ_IsDying(o)) ai.OBJ_DestroyRequest(o);
    impactFx_.clear();
    if (!action_ || ai.ACT_CurFinished(action_)) ai.OBJ_DestroyRequest(object);
}

bool GPE_Destructible_Gen::threshold(f32 percent, bool invert) const {
    // 0x10143400
    const f32 limit = m_TotalHitPoints * percent * 0.01f;
    return invert ? !(m_CurrentHitPoints < limit) : m_CurrentHitPoints < limit;
}

void GPE_Destructible_Gen::transmitPaf() {
    // 0x10142930's i_transmit_paf: a bullet's (type 0x100) last hit passed on through the
    // destroyed object: a ray from 0.1 m before its position along its direction, 0.2 m, the
    // object left out; a GPE_Destructible_Gen hit is reset first (vt+0x10, its +0x6B8 being always
    // clear), then sent the same paf (0x10010780 with a default body part)
    if (!(lastPaf_.type & 0x100)) return;
    const Gear::Vec3 d = lastPaf_.dir, p = lastPaf_.pos;
    const f32 len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) * 0.2f;
    const f32 k = 1.0f / std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    const Hit hit = castDown(object, {p.x - d.x * 0.1f, p.y - d.y * 0.1f, p.z - d.z * 0.1f},
                             {d.x * k * len, d.y * k * len, d.z * k * len});

    if (!hit.object) return;
    if (GPE_Destructible_Gen* next = instanceOf<GPE_Destructible_Gen>(hit.object)) next->reset();
    pafMessageSend(g_AIFunctionTable->OBJ_MdfByRankGet(hit.object, 0), lastPaf_.type, d, lastPaf_.damage, 0.0f,
                   attacker_.get(), p, -1, 0, 0, DamageInfoBodyPart{}, nullptr);
}

i32 GPE_Destructible_Gen::scriptDestroy(const reflx::View& v) {
    // TrigExec_ObjectDestroy (0x10142930), its rabbids::GPE_Destructible_Gen::TriggerParam
    // (0x10144090: o_mode, o_dust, o_SfxPosition, i_Dust_orientToPaf, i_duplicate_obj,
    // o_destroy_object, i_transmit_paf). The shipped barrels and tanks give mode 0 alone.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The destruction's action (animation_OnDestruction, else 2)
    if (action_) {
        const i32 a = animationPick(destructionAnimations_, 2);
        if (a != -1) ai.ACT_CurSet(action_, a, 0);
    }

    OBJ* dust = paramObject(v, "o_dust");
    OBJ* at = paramObject(v, "o_SfxPosition");
    if (dust) {
        const Gear::Vec3 pos = object->posGet();
        const Gear::Vec3 sight = object->sightGet();
        const Gear::Vec3 banking = object->bankingGet();

        if (v.boolField("i_duplicate_obj").value_or(false)) {
            // A copy at o_SfxPosition (else the object) takes the dust's place, applied and rendered
            const Gear::Vec3 p = at ? at->posGet() : pos;
            dust = ai.OBJ_DuplicatePosSet(dust, &p);
            ai.OBJ_ControlApplySet(dust, 1);
            ai.OBJ_ControlRenderSet(dust, 1);
        }

        // o_destroy_object's objects copied, applied and rendered, at the object
        for (OBJ* o : paramObjects(v, "o_destroy_object")) {
            if (!o) continue;
            OBJ* copy = ai.OBJ_Duplicate(o);
            ai.OBJ_ControlApplySet(copy, 1);
            ai.OBJ_ControlRenderSet(copy, 1);
            ai.OBJ_RejoinAndOrient(copy, object);
        }

        if (ai.OBJ_MDFGet(dust, 4, 0)) {
            // [I] T204: a dust with a GRP modifier (class 4) is applied, rendered and placed through
            // GRP_ApplySet / GRP_RenderSet / GRP_OwnerPosSet / GRP_SightSet, which the engine
            // hasn't; no shipped Gen object names a dust (docs/gameplay/throwables.md 10.3)
            (void)sight, (void)banking;
        } else {
            const Gear::Vec3 d = lastPaf_.dir;
            const bool orient = v.boolField("i_Dust_orientToPaf").value_or(false) && !ai.MTH_VecNullEpsilon(&d);
            if (!at) {
                if (orient) {
                    // At the object (OBJ_Rejoin), Y against the paf, Z the object's banking (vt+0x30)
                    ai.OBJ_Rejoin(dust, object);
                    const Gear::Vec3 s{-d.x, -d.y, -d.z};
                    dust->sightBankingSet(&s, &banking);
                } else {
                    // The object's transform, then Z to the ground 2 m under the first body's
                    // local centre of mass (vt+0x58, not transformed: the object's position when
                    // it's exactly zero)
                    ai.OBJ_RejoinAndOrient(dust, object);
                    Gear::Vec3 from{};
                    if (ai.OBJ_MDFGet(object, 0x44, 0))
                        if (physics::Body* b = firstBody(object)) b->localCenterOfMassGet(&from);
                    if (from.x == 0.0f && from.y == 0.0f && from.z == 0.0f) from = object->posGet();
                    const Hit hit = castDown(object, from, {kUp.x * -2.0f, kUp.y * -2.0f, kUp.z * -2.0f});
                    if (hit.object) dust->bankingSightSet(&hit.normal, &kSight);
                }
            }

            ai.OBJ_ControlApplySet(dust, 1);
            ai.OBJ_ControlRenderSet(dust, 1);
        }
    }

    if (v.boolField("i_transmit_paf").value_or(false)) transmitPaf();
    if (v.i32Field("o_mode").value_or(0) == 0) {
        removeAfterAction_ = true;
    } else {
        // 0x101428B0: its first visual hidden, the second shown
        removeAfterAction_ = false;
        if (MDF* first = ai.OBJ_MDFGet(object, 3, 0)) {
            MDF* second = ai.OBJ_MDFGet(object, 3, 1);
            ai.MDF_ControlRenderSet(first, 0);
            if (second) ai.MDF_ControlRenderSet(second, 1);
        }
    }

    return 1;
}

void GPE_Destructible_Gen::stateGet(DestructibleState* out) const {
    out->health = m_CurrentHitPoints;
    out->totalHealth = m_TotalHitPoints;
    out->state = state_;
    out->paffed = paffed_;
    out->depleted = depleted_;
    out->destroyed = destroyed_;
    out->feedback = destructionFeedback_;
    out->firstHit = firstHit_;
    out->removeAfterAction = removeAfterAction_;
    out->leakTimer = leakTimer_;
    out->hitTimer = hitTimer_;
    out->delay = m_DelayBeforeDestruction;
    i32 copies = resolve(idleFx_) ? 1 : 0;
    for (OBJRef* ref : impactFx_) copies += resolve(ref) ? 1 : 0;
    out->copies = copies;
    out->reactType = m_ReactPafType;
}

namespace {

i32 destroy(ai::Model* m, const reflx::MethodParams* p) {
    // TrigExec_ObjectDestroy: 1 without parameters (0x10142930's first test)
    const reflx::View* v = methodParams(p);
    return v ? static_cast<GPE_Destructible_Gen*>(m)->scriptDestroy(*v) : 1;
}

i32 stopText(ai::Model* m, const reflx::MethodParams*) {
    static_cast<GPE_Destructible_Gen*>(m)->stopText();
    return 0;
}

i32 testDestroy(ai::Model* m, const reflx::MethodParams*) {
    return static_cast<GPE_Destructible_Gen*>(m)->destroyed() ? 1 : 0;
}

i32 testNotDestroy(ai::Model* m, const reflx::MethodParams*) {
    return static_cast<GPE_Destructible_Gen*>(m)->destroyed() ? 0 : 1;
}

i32 testPaf(ai::Model* m, const reflx::MethodParams*) {
    return static_cast<GPE_Destructible_Gen*>(m)->takePaf() ? 1 : 0;
}

i32 testThreshold(ai::Model* m, const reflx::MethodParams* p) {
    // rabbids::GPE_Destructible_Gen::TriggerPafThreshold {m_Threshold, m_InvertResult}; 0 without
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    return static_cast<GPE_Destructible_Gen*>(m)->threshold(v->f32Field("m_Threshold").value_or(0.0f),
                                                            v->boolField("m_InvertResult").value_or(false))
               ? 1
               : 0;
}

reflx::Method methods[] = {
    {"TrigExec_ObjectDestroy", 0, 0, &destroy},       // 0x10142930
    {"TrigTest_Paf", 0, 0, &testPaf},                 // 0x101433E0
    {"TrigTest_Destroy", 0, 0, &testDestroy},         // 0x101433C0
    {"TrigTest_NotDestroy", 0, 0, &testNotDestroy},   // 0x101433D0
    {"TrigTest_PafThreshold", 0, 0, &testThreshold},  // 0x10143400
    {"TrigExec_StopText", 0, 0, &stopText},           // 0x101433B0
};

}  // namespace

void GPE_Destructible_Gen::methodsRegister() { Rabbids::methodsRegister(kClassName, methods); }

}  // namespace Rabbids
