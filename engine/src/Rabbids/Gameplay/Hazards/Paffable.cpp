#include "Rabbids/Gameplay/Hazards/Paffable.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Puppet/Puppet.h"

// Paffable (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ai_paffable.cpp                 (no class of its own)
//   radar_jammer.cpp               (no class of its own)
//   zone_paf.cpp                       (no class of its own)

namespace Rabbids {

AI_Paffable::AI_Paffable(const reflx::View& values, const char* className) : Entity(values, className) {
    const reflx::View base = values.base(kClassName);
    const Tuning t(base, className);
    playerOnly_ = t.b("m_paffableOnlyByPJ");
    impact_ = t.b("m_Impact");
    execFrequency_ = t.f("f_exec_frequency");
    mass_ = t.f("m_Mass");
    trigger_ = ai::Trigger(base.structField("trig_exec"));
    for (size_t i = 0; i < base.arraySize("trig_exec_add"); ++i)
        extraTriggers_.emplace_back(base.element("trig_exec_add", i));
}

AI_Paffable::~AI_Paffable() {
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &onPaf);
}

void AI_Paffable::reset() {
    // 0x10134930: register the hit on the object's rank-zero modifier.
    Entity::reset();
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &onPaf);
    pafTarget_ = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
    if (pafTarget_) pafListenerAdd(pafTarget_, this, &onPaf);  // [I, T284] typed hit callback

    // [I, T284] The host has no registry ancestry query here.
    kinematic_ = false;
    for (i64 i = 0; MDF* m = g_AIFunctionTable->OBJ_MDFGet(object, 0x45, i); ++i) {
        const char* name = g_ai_EngineInterface->modelClassNameGet(m);
        if (name && reflx::hashName(name) == 0xA5AC4071u) {  // rabbids::GPE_Kinematic
            kinematic_ = true;
            break;
        }
    }

    banking_ = initialBanking_ = object->bankingGet();
    sight_ = initialSight_ = object->sightGet();
    initialPosition_ = object->posGet();
}

void AI_Paffable::init() {
    Entity::init();
    trigger_.bind(modifier);
    for (auto& trigger : extraTriggers_) trigger.bind(modifier);
}

void AI_Paffable::onPaf(ai::Model* instance, const DamageInfo& paf) {
    static_cast<AI_Paffable*>(instance)->receive(paf);
}

void AI_Paffable::receive(const DamageInfo& paf) {
    // 0x10134580
    if (playerOnly_) {
        const Entity* sender = paf.sender.get();
        if (!sender) return;
        const i32 type = sender->type();
        if (type != 0x15 && type != 0x1B && type != 0x1C && type != 0x1D) return;
    }

    if (execTimer_ <= 0.0f) {
        execTimer_ = execFrequency_;
        trigger_.run();
        for (const auto& trigger : extraTriggers_) trigger.run();
    }

    constexpr f32 epsilon = 0.0001f;
    if (impact_ && (std::abs(paf.dir.x) > epsilon || std::abs(paf.dir.y) > epsilon || std::abs(paf.dir.z) > epsilon)) {
        const Gear::Vec3 direction = Gear::normalize(paf.dir);
        const Gear::Vec3 x = object->xAxisGet();
        auto perturb = [] { return g_zd_RandomTable.next() * 0.2f - 0.1f; };

        banking_ = banking_ + direction * 0.1f;
        offset_ = offset_ + direction * perturb();
        sight_ = sight_ + x * perturb();
        offset_ = offset_ + x * perturb();
        offset_.z += g_zd_RandomTable.next() * 0.1f;
        impactTime_ = 1.0f;
    }

    paffed_ = paffedThisFrame_ = true;
    onHit(paf);
}

void AI_Paffable::update1(f32 dt) {
    // 0x10134290
    entityUpdate(dt);
    if (paffed_) {
        paffed_ = paffedThisFrame_;
        paffedThisFrame_ = false;
    }

    if (execTimer_ >= 0.0f) execTimer_ -= dt;
    if (!impact_ || impactTime_ <= 0.0f || kinematic_) return;

    const f32 speed = mass_ * dt;
    banking_ = vecSlerp(banking_, initialBanking_, speed, true);
    sight_ = vecSlerp(sight_, initialSight_, speed, true);
    g_AIFunctionTable->OBJ_BankingSet(object, &banking_, &sight_);
    offset_ = offset_ * (1.0f - std::clamp(speed * 2.0f, 0.0f, 1.0f));
    const Gear::Vec3 from = object->posGet();
    const Gear::Vec3 to = from + (initialPosition_ + offset_ - from) * std::clamp(speed, 0.0f, 1.0f);
    object->posSet(&to);

    impactTime_ -= dt;
    if (impactTime_ <= 0.0f) {
        g_AIFunctionTable->OBJ_BankingSet(object, &initialBanking_, &initialSight_);
        object->posSet(&initialPosition_);
    }
}

void AI_Paffable::methodsRegister() {
    static reflx::Method methods[] = {
        {"Test_PaffableOnPaf", 0, 0,
         [](ai::Model* m, const reflx::MethodParams*) -> i32 {
             return static_cast<AI_Paffable*>(m)->paffed_;  // 0x10134190 -> 0x10134900
         }},
    };
    Rabbids::methodsRegister(kClassName, methods);
}

RadarJammer::RadarJammer(const reflx::View& values) : AI_Paffable(values, kClassName) {
    const Tuning t(values, kClassName);
    health_ = t.f("m_JammerHealth");
    radius_ = t.f("m_JamRadius");  // [I, T284] the m_DebugRadius field is omitted
}

void RadarJammer::reset() {
    // 0x1017D290: the paffable reset and tracked sound item 0.
    AI_Paffable::reset();
    jammerSounds_.init(object);
    jammerSounds_.playItem(0, true, nullptr, 0, false, i64(0xFFFFFFFFu));
}

void RadarJammer::update1(f32 dt) {
    // 0x1017D0F0
    AI_Paffable::update1(dt);
    PlayerManager* players = PlayerManager::instance();
    DRCManager* drc = DRCManager::instance();
    if (!players || !drc) return;

    const Gear::Vec3 source = object->posGet();
    for (u32 i = 0; i < 4; ++i) {
        const Player* player = players->player(i);
        if (!player || player->state != 0 || !player->actor || player->actor->health() <= 0.0f) continue;
        const Gear::Vec3 at = player->actor->object->posGet();
        const f32 dx = source.x - at.x, dy = source.y - at.y;

        // 0x1017D184: the PC uses the jammer's Z itself (known bug #91).
        if (dx * dx + dy * dy + source.z * source.z <= radius_ * radius_) drc->jam(object, 3);
    }
}

void RadarJammer::onHit(const DamageInfo& paf) {
    // 0x1017D1F0
    health_ = std::max(0.0f, health_ - paf.damage);
    if (health_ != 0.0f) return;
    jammerSounds_.playItem(1, false, nullptr, 0, false, i64(0xFFFFFFFFu));
    jammerSounds_.trackedStop();
    g_AIFunctionTable->OBJ_DestroyRequest(object);
}

namespace {
i32 activateZone(ai::Model* model, const reflx::MethodParams* params) {
    // 0x10184EB0 -> 0x10185190: raw SCR stock or ParamActivateZone.
    auto* zone = static_cast<GPE_ZonePaf*>(model);
    if (const auto stock = methodStock(params); !stock.empty())
        return zone->activate(stockWord(stock, 0) != 0, stockWord(stock, 4) != 0, stockFloat(stock, 20));
    const reflx::View* values = methodParams(params);
    if (!values) return 0;

    return zone->activate(values->boolField("m_On").value_or(false),
                          values->boolField("m_SetLifeTimeByTrigger").value_or(false),
                          values->f32Field("m_LifeTimeActif").value_or(0));
}

i32 zoneActive(ai::Model* model, const reflx::MethodParams*) {
    // 0x10184EE0 -> 0x10185210: parameters are not read.
    return static_cast<GPE_ZonePaf*>(model)->active();
}

reflx::Method methods[] = {{"Exec_ActivateZonePaf", 0, 0, activateZone}, {"Test_ZonePafIsActivate", 0, 0, zoneActive}};
}  // namespace

GPE_ZonePaf::GPE_ZonePaf(const reflx::View& values) {
    // 0x10184F10 / 0x101857A0: reflected defaults supply the damage and active lifetime.
    Tuning t(values, kClassName);
    active_ = t.b("m_IsActifAtStart");
    lifetime_ = t.f("m_ZonePaf_LifeTime");
    damageRadius_ = curveGet(t.key("m_Damage_Radius"));
    playerDamageRadius_ = curveGet(t.key("m_Damage_Radius_PCOnly"));
    damage_ = t.f("m_Constant_Damage");
    playerDamage_ = t.f("m_Constant_Damage_ifpc");
    frequency_ = t.f("m_CountPafBySeconde");
}

void GPE_ZonePaf::methodsRegister() { Rabbids::methodsRegister(kClassName, methods); }

void GPE_ZonePaf::init() {
    // 0x101856A0: period falls back to one second for a nonpositive frequency.
    period_ = frequency_ > 0 ? 1.0f / frequency_ : 1.0f;
    elapsed_ = 0;
    zones_.clear();
    const auto& ai = *g_AIFunctionTable;
    const i64 count = ai.OBJ_MdfCountGetByType(object, 0x13);
    for (i64 i = 0; i < count; ++i) zones_.push_back(ai.OBJ_MDFGet(object, 0x13, i));
}

bool GPE_ZonePaf::activate(bool on, bool setLifetime, f32 lifetime) {
    // 0x10185190: preserve target cooldowns when a script changes activation.
    active_ = on;
    if (setLifetime) lifetime_ = lifetime;
    elapsed_ = 0;

    return active_;
}

void GPE_ZonePaf::update(f32 dt) {
    // 0x10185090: overlap first, expire the active lifetime, then age/remove cooldowns.
    if (active_) {
        pafPass();
        if (lifetime_ >= 0 && elapsed_ >= lifetime_) active_ = false;
        elapsed_ += dt;
    }

    for (size_t i = 0; i < cooling_.size();) {
        cooling_[i].elapsed += dt;
        if (cooling_[i].elapsed < period_)
            ++i;
        else
            cooling_.erase(cooling_.begin() + i);
    }
}

void GPE_ZonePaf::pafPass() {
    // 0x10185220: at most twenty filtered sweep-and-prune overlaps per authored zone.
#pragma clang fp contract(off)
    const auto& ai = *g_AIFunctionTable;
    for (MDF* zone : zones_) {
        ai.SCR_AddFilter(0x10001, 0x13, 0, 0, 0);
        ai.SCR_AddFilter(0x90001, 0xD, 0, 0, 0);
        OBJ* overlaps[20]{};
        const i64 count = ai.ZDE_OverlapSnPBvBvGetAllObj(zone, overlaps, 20);
        for (i64 i = 0; i < count; ++i) {
            OBJ* target = overlaps[i];
            bool cooling = false;
            for (const Cooling& entry : cooling_)
                if (ai.SCR_ObjRefResolve(entry.object) == target) cooling = true;
            if (cooling) continue;

            const Puppet* puppet = instanceOf<Puppet>(target);  // 0x10140E70
            const bool player = puppet && puppet->entity() && puppet->entity()->type() == 0x15;
            const Gear::Vec3 origin = object->posGet(), position = target->posGet();
            const f32 dx = origin.x - position.x, dy = origin.y - position.y;
            const f32 distance = std::sqrt(dy * dy + dx * dx);  // horizontal, even for stacked floors
            MathCurve* curve = player ? playerDamageRadius_ : damageRadius_;
            f32 damage = player ? playerDamage_ : damage_;

            if (curve) {
                if (distance > ai.MTH_FloatCurveMaxXGet(curve)) continue;
                damage = ai.MTH_FloatCurve(curve, distance);
            }

            if (!(damage > 0)) continue;

            // The zone's banking is the PAF direction; no weapon, sender, impulse or hit part.
            pafMessageSend(ai.OBJ_MdfByRankGet(target, 0), 0x200, object->bankingGet(), damage, 0, nullptr, origin, -1,
                           0, 0, DamageInfoBodyPart{}, nullptr);
            cooling_.push_back({ai.OBJ_ObjRefGet(target), 0});
        }
    }
}

}  // namespace Rabbids
