#include "Rabbids/Gameplay/Hazards/Paffable.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Puppet/Puppet.h"

// Paffable: what reacts to a paf (a hit message, DamageInfo). AI_Paffable (rabbids::AI_Paffable, 0x10134AE0, rank
// 30) is the base of the shootable radar jammers: it listens on its object's rank-zero modifier and runs its hit
// triggers. RadarJammer (rabbids::RadarJammer, 0x1017D300) is a placed jammer that jams the pad's minimap and
// scanner and dies to shots. GPE_ZonePaf (rabbids::GPE_ZonePaf, registration 0x101857A0, class hash 0x1C69805D)
// is an authored continuous damage volume.
// Was: ai_paffable.cpp (AI_Paffable), radar_jammer.cpp (RadarJammer), zone_paf.cpp (GPE_ZonePaf).
// Docs: docs/gameplay/minimap.md (the placed radio jammers), docs/gameplay/throwables.md (GPE_ZonePaf),
// docs/gameplay/flow/scripts.md (Test_PaffableOnPaf), docs/deviations.md T284, docs/known-bugs.md #91.
// The paf zone is last on purpose: its fp-contract pragma holds to the end of the file.

namespace Rabbids {

namespace {

// The AI function table's arguments.
constexpr i64 kModifierClassAi = 0x45;  // OBJ_MDFGet's component class 69, the AI models (AiFunctionTable.h 1105)
constexpr i64 kModifierClassZone = 0x13;  // the zone modifiers (class 19) of an object
constexpr i64 kNoFlags = i64(0xFFFFFFFFu);  // the sound helper's play flags (-1)

// SCR_AddFilter's ids (QueryFilters.h: a modifier of class a, a modifier of ID a) and the body zones' ID.
constexpr i64 kFilterModifierClass = 0x10001;
constexpr i64 kFilterModifierId = 0x90001;
constexpr i64 kBodyZoneId = 0xD;  // the body zones' modifier ID (13)

// rabbids::GPE_Kinematic's name hash (the class lookup of 0x10134930, [I, T284]).
constexpr u32 kKinematicClassHash = 0xA5AC4071u;

// Entity::type() of the senders that count as the player (0x10134580): 0x15 is the player (Entity.h).
// [I] untraced: what types 0x1B, 0x1C and 0x1D are; they pass the player-only filter like the player.
constexpr i32 kEntityTypePlayer = 0x15;
constexpr i32 kEntityTypePlayerLike1B = 0x1B;
constexpr i32 kEntityTypePlayerLike1C = 0x1C;
constexpr i32 kEntityTypePlayerLike1D = 0x1D;

// The jammer's sound items (0x1017D290, 0x1017D1F0), its DRC jam mask and the players its test walks (0x1017D0F0).
constexpr i32 kItemJammerLoop = 0;  // the tracked idle loop, started at reset
constexpr i32 kItemJammerDeath = 1;  // played when its health runs out
constexpr i32 kJamMinimapAndScanner = 3;  // the DRC manager's mask (minimap.md): 1 the minimap, 2 the scanner, 3 both
constexpr u32 kPlayerSlots = 4;

// The zone's paf: its type word (the pafMessageSend of 0x10185220) and the overlaps it takes per authored zone.
// [I] untraced: what the type word 0x200 selects in the receivers.
constexpr u32 kPafTypeZone = 0x200;
constexpr i64 kMaxZoneOverlaps = 20;

// Exec_ActivateZonePaf's raw SCR stock (0x10184EB0): the byte offsets of the words it reads.
constexpr size_t kStockOn = 0;
constexpr size_t kStockSetLifetime = 4;
constexpr size_t kStockLifetime = 20;

}  // namespace

AI_Paffable::AI_Paffable(const reflx::View& values, const char* className) : Entity(values, className) {
    const reflx::View base = values.base(kClassName);
    const Tuning tuning(base, className);
    playerOnly_ = tuning.readBool("m_paffableOnlyByPJ");
    impact_ = tuning.readBool("m_Impact");
    execFrequency_ = tuning.readFloat("f_exec_frequency");
    mass_ = tuning.readFloat("m_Mass");
    trigger_ = ai::Trigger(base.structField("trig_exec"));

    for (size_t i = 0; i < base.arraySize("trig_exec_add"); ++i) {
        extraTriggers_.emplace_back(base.element("trig_exec_add", i));
    }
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
    for (i64 i = 0; MDF* model = g_AIFunctionTable->OBJ_MDFGet(object, kModifierClassAi, i); ++i) {
        const char* modelClassName = g_ai_EngineInterface->modelClassNameGet(model);
        if (modelClassName && reflx::hashName(modelClassName) == kKinematicClassHash) {  // rabbids::GPE_Kinematic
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
        if (type != kEntityTypePlayer && type != kEntityTypePlayerLike1B && type != kEntityTypePlayerLike1C &&
            type != kEntityTypePlayerLike1D)
            return;
    }

    if (execTimer_ <= 0.0f) {
        execTimer_ = execFrequency_;
        trigger_.run();

        for (const auto& trigger : extraTriggers_) trigger.run();
    }

    constexpr f32 epsilon = 0.0001f;
    if (impact_ && (std::abs(paf.dir.x) > epsilon || std::abs(paf.dir.y) > epsilon || std::abs(paf.dir.z) > epsilon)) {
        const Gear::Vec3 direction = Gear::normalize(paf.dir);
        const Gear::Vec3 xAxis = object->xAxisGet();
        auto perturb = [] { return g_zd_RandomTable.next() * 0.2f - 0.1f; };

        banking_ = banking_ + direction * 0.1f;
        offset_ = offset_ + direction * perturb();
        sight_ = sight_ + xAxis * perturb();
        offset_ = offset_ + xAxis * perturb();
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
         [](ai::Model* model, const reflx::MethodParams*) -> i32 {
             return static_cast<AI_Paffable*>(model)->paffed_;  // 0x10134190 -> 0x10134900
         }},
    };
    Rabbids::methodsRegister(kClassName, methods);
}

RadarJammer::RadarJammer(const reflx::View& values) : AI_Paffable(values, kClassName) {
    const Tuning tuning(values, kClassName);
    health_ = tuning.readFloat("m_JammerHealth");
    radius_ = tuning.readFloat("m_JamRadius");  // [I, T284] the m_DebugRadius field is omitted
}

void RadarJammer::reset() {
    // 0x1017D290: the paffable reset and tracked sound item 0.
    AI_Paffable::reset();
    jammerSounds_.init(object);
    jammerSounds_.playItem(kItemJammerLoop, true, nullptr, 0, false, kNoFlags);
}

void RadarJammer::update1(f32 dt) {
    // 0x1017D0F0
    AI_Paffable::update1(dt);
    PlayerManager* players = PlayerManager::instance();
    DRCManager* drcManager = DRCManager::instance();
    if (!players || !drcManager) return;

    const Gear::Vec3 source = object->posGet();
    for (u32 i = 0; i < kPlayerSlots; ++i) {
        const Player* player = players->player(i);
        if (!player || player->state != 0 || !player->actor || player->actor->health() <= 0.0f) continue;

        const Gear::Vec3 playerPosition = player->actor->object->posGet();
        const f32 dx = source.x - playerPosition.x;
        const f32 dy = source.y - playerPosition.y;

        // 0x1017D184: the PC uses the jammer's Z itself (known bug #91).
        if (dx * dx + dy * dy + source.z * source.z <= radius_ * radius_) {
            drcManager->jam(object, kJamMinimapAndScanner);
        }
    }
}

void RadarJammer::onHit(const DamageInfo& paf) {
    // 0x1017D1F0
    CoopLink::destructiblePaf(*this, paf);  // Relay accepted hits before the object can be destroyed.
    health_ = std::max(0.0f, health_ - paf.damage);
    if (health_ != 0.0f) return;

    jammerSounds_.playItem(kItemJammerDeath, false, nullptr, 0, false, kNoFlags);
    jammerSounds_.trackedStop();
    g_AIFunctionTable->OBJ_DestroyRequest(object);
}

namespace {
i32 activateZone(ai::Model* model, const reflx::MethodParams* params) {
    // 0x10184EB0 -> 0x10185190: raw SCR stock or ParamActivateZone.
    auto* zone = static_cast<GPE_ZonePaf*>(model);
    if (const auto stock = methodStock(params); !stock.empty()) {
        return zone->activate(stockWord(stock, kStockOn) != 0, stockWord(stock, kStockSetLifetime) != 0,
                              stockFloat(stock, kStockLifetime));
    }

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
    Tuning tuning(values, kClassName);
    active_ = tuning.readBool("m_IsActifAtStart");
    lifetime_ = tuning.readFloat("m_ZonePaf_LifeTime");
    damageRadius_ = curveGet(tuning.readKey("m_Damage_Radius"));
    playerDamageRadius_ = curveGet(tuning.readKey("m_Damage_Radius_PCOnly"));
    damage_ = tuning.readFloat("m_Constant_Damage");
    playerDamage_ = tuning.readFloat("m_Constant_Damage_ifpc");
    frequency_ = tuning.readFloat("m_CountPafBySeconde");
}

void GPE_ZonePaf::methodsRegister() { Rabbids::methodsRegister(kClassName, methods); }

void GPE_ZonePaf::init() {
    // 0x101856A0: period falls back to one second for a nonpositive frequency.
    period_ = frequency_ > 0 ? 1.0f / frequency_ : 1.0f;
    elapsed_ = 0;
    zones_.clear();

    const auto& aiTable = *g_AIFunctionTable;
    const i64 count = aiTable.OBJ_MdfCountGetByType(object, kModifierClassZone);
    for (i64 i = 0; i < count; ++i) zones_.push_back(aiTable.OBJ_MDFGet(object, kModifierClassZone, i));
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
    const auto& aiTable = *g_AIFunctionTable;
    for (MDF* zone : zones_) {
        aiTable.SCR_AddFilter(kFilterModifierClass, kModifierClassZone, 0, 0, 0);
        aiTable.SCR_AddFilter(kFilterModifierId, kBodyZoneId, 0, 0, 0);

        OBJ* overlaps[kMaxZoneOverlaps]{};
        const i64 count = aiTable.ZDE_OverlapSnPBvBvGetAllObj(zone, overlaps, kMaxZoneOverlaps);
        for (i64 i = 0; i < count; ++i) {
            OBJ* target = overlaps[i];
            bool cooling = false;
            for (const Cooling& entry : cooling_) {
                if (aiTable.SCR_ObjRefResolve(entry.object) == target) cooling = true;
            }

            if (cooling) continue;

            const Puppet* puppet = instanceOf<Puppet>(target);  // 0x10140E70
            const bool player = puppet && puppet->entity() && puppet->entity()->type() == kEntityTypePlayer;
            const Gear::Vec3 origin = object->posGet();
            const Gear::Vec3 position = target->posGet();
            const f32 dx = origin.x - position.x;
            const f32 dy = origin.y - position.y;
            const f32 distance = std::sqrt(dy * dy + dx * dx);  // horizontal, even for stacked floors
            MathCurve* curve = player ? playerDamageRadius_ : damageRadius_;
            f32 damage = player ? playerDamage_ : damage_;

            if (curve) {
                if (distance > aiTable.MTH_FloatCurveMaxXGet(curve)) continue;

                damage = aiTable.MTH_FloatCurve(curve, distance);
            }

            if (!(damage > 0)) continue;

            // The zone's banking is the PAF direction; no weapon, sender, impulse or hit part.
            pafMessageSend(aiTable.OBJ_MdfByRankGet(target, 0), kPafTypeZone, object->bankingGet(), damage, 0, nullptr,
                           origin, -1, 0, 0, DamageInfoBodyPart{}, nullptr);
            cooling_.push_back({aiTable.OBJ_ObjRefGet(target), 0});
        }
    }
}

}  // namespace Rabbids
