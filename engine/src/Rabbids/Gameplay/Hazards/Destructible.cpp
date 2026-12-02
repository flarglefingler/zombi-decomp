// The destructible props: rabbids::GPE_Destructible (the base: the damage effect played at the destruction) and
// rabbids::GPE_Destructible_Gen (the prop with health: the explosive barrels and gas tanks). The states of the Gen
// (idle, hit, destruction, removal) are in Destructible.h; the script methods it registers are at the end.
// Specified in docs/gameplay/throwables.md 10.
#include "Rabbids/Gameplay/Hazards/Destructible.h"
#include "Rabbids/Coop/CoopLink.h"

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

// OBJ_MDFGet's modifier classes (Abi/AiFunctionTable.h)
constexpr i64 kVisualModifier = 3;       // the visual (0x101428B0 hides the first, shows the second)
constexpr i64 kGroupModifier = 4;        // the GRP modifier (a dust's, 0x10142930)
constexpr i64 kActionKitModifier = 0xF;  // the action kit
constexpr i64 kZoneModifier = 0x13;      // the zone (the kick prompt's)
constexpr i64 kSoundKitModifier = 0x16;  // the sound kit
constexpr i64 kMotionModifier = 0x44;    // the MOTION modifier (its first body)

// The object's custom bits (OBJ_CustomBitsSet)
constexpr i64 kStartCustomBit = 4;          // [I] set by the start (0x10140140): no name traced
constexpr i64 kDestroyedCustomBit = 0x100;  // [I] set at the destruction (0x10142580): no name traced

// An entity's m_type
constexpr i32 kEntityTypePlayer = 0x15;  // the player's actor

// The paf types (DamageInfo::type bits) that m_ReactPafType and m_ExcludedReactPafType select (0x10141DD0)
constexpr u32 kPafTypeBullet = 0x100;      // bullets (the paf that 0x10142930 passes on too)
constexpr u32 kPafTypeFire = 0x200;        // fire
constexpr u32 kPafTypeFlag800 = 0x800;     // [I] the comment of accepts lists it with the explosions, no name
constexpr u32 kPafTypeExplosion = 0x1000;  // explosions
constexpr u32 kPafTypePush = 0x8000;       // the push (the boots' kick)
constexpr u32 kPafTypeMelee = 0x100000;    // melee

// m_ReactPafType 0..5 takes only the paf type at its index (the table is accepts' own)
constexpr i32 kReactPafTypeCount = 6;   // the types a m_ReactPafType and an excluded type can name
constexpr i32 kReactPafTypePush = 0;    // the push alone: the kick prompt's type (0x10141B30)
constexpr i32 kExcludedCrossbow = 6;    // an excluded type 6: the crossbow's bolts
constexpr i32 kWeaponTypeCrossbow = 4;  // the crossbow's weapon type

// The sound items and actions used when the object names none (0x10142580, 0x10142630, 0x10142830)
constexpr i32 kPafSoundDefault = 1;          // Sound_OnPaf
constexpr i32 kDestructionSoundDefault = 2;  // Sound_OnDestruction
constexpr i32 kAfterSoundDefault = 3;        // Sound_OnPafAfterDestruction
constexpr i32 kPafActionDefault = 1;          // animation_OnPaf
constexpr i32 kDestructionActionDefault = 2;  // animation_OnDestruction
constexpr i32 kAfterActionDefault = 3;        // animation_OnPafAfterDestruction

constexpr i64 kActionNodeTypeAction = 2;     // ACT_NodeAdd's node type 2: an action (Abi/AiFunctionTable.h)
constexpr u32 kSoundFlagsAll = 0xFFFFFFFFu;  // the play flags of the untracked sound lists (all bits)

// Seconds, metres and scales
constexpr f32 kHitTimerSeconds = 3.0f;     // how long a hit keeps the force tests running (0x10141DD0)
constexpr f32 kLeakPeriodSeconds = 1.0f;   // the leak's dose comes once its timer reaches this (0x10141B30)
constexpr f32 kPercentToFraction = 0.01f;  // TrigTest_PafThreshold's percent (0x10143400)
constexpr f32 kRayBackOffMetres = 0.1f;    // transmitPaf's ray starts this far before the object's position
constexpr f32 kRayLengthMetres = 0.2f;     // and is this long (0x10142930)
constexpr f32 kDropMetres = -2.0f;         // the down ray's scale of kUp: 2 m down (0x1013FDC0, 0x10142930)

std::vector<i32> ints(const reflx::View& values, const char* field) {
    std::vector<i32> out;
    for (size_t i = 0; i < values.arraySize(field); ++i) out.push_back(i32(values.keyElement(field, i).value_or(0)));
    return out;
}

std::vector<ai::Trigger> triggers(const reflx::View& values, const char* field) {
    std::vector<ai::Trigger> out;
    for (size_t i = 0; i < values.arraySize(field); ++i) out.emplace_back(values.element(field, i));
    return out;
}

// Each trigger of a list that has a method run (0x102FE8D0), in order
void run(const std::vector<ai::Trigger>& list) {
    for (const ai::Trigger& trigger : list)
        if (trigger.hasMethod()) trigger.run();
}

OBJ* resource(u32 key) { return key ? g_ai_EngineInterface->objectGet(key) : nullptr; }

OBJ* resolve(OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

// The first body of the object's MOTION modifier (OBJ_MDFGet 0x44, physics::Interface vt+0x2C,
// entity vt+0x28(0)), null without
physics::Body* firstBody(OBJ* target) {
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(target, kMotionModifier, 0);
    physics::Entity* physicsEntity = motion ? g_physics_Interface->entityGet(motion) : nullptr;
    return physicsEntity ? physicsEntity->bodyGet(0) : nullptr;
}

// A ray in query context 0 of world 0, one hit, the default query parameters with the object left
// out (0x1013FDC0 and 0x10142930's two); the hit's object, normal and position copied before the
// result is released
struct Hit {
    OBJ* object = nullptr;
    Gear::Vec3 normal, position;
};

Hit castDown(OBJ* ignore, Gear::Vec3 from, Gear::Vec3 delta) {
    physics::Interface& physicsInterface = *g_physics_Interface;
    physics::QueryParams* params = physicsInterface.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = physicsInterface.rayNew();                     // vt+0xBC

    ray->set(&from, &delta);
    params->ignoreObject(ignore);
    physics::World* world = physicsInterface.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* result = physicsInterface.castRayWorld(0, world, ray, 1, params);
    physicsInterface.queriesRun(0);
    Hit found;
    if (result && result->countGet()) {
        const physics::CastHit* castHit = result->hitGet(0);
        found = {castHit->objectGet(), castHit->normal, castHit->position};
    }

    if (result) physicsInterface.resultRelease(result);
    physicsInterface.queryParamsRelease(params);
    physicsInterface.rayRelease(ray);
    return found;
}

constexpr Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};     // DAT_1035C0E8
constexpr Gear::Vec3 kSight{0.0f, 1.0f, 0.0f};  // DAT_1035C0DC

}  // namespace

// --- rabbids::GPE_Destructible ---

GPE_Destructible::GPE_Destructible(const reflx::View& values, const char* name)
    : Entity(values.base("rabbids::Entity"), name) {
    // 0x1013FC40 / 0x101401D0
    m_DamageEffectAtDestruction = Tuning(values, kClassName).readKey("m_DamageEffectAtDestruction");
}

void GPE_Destructible::reset() {
    // 0x10140190: the Entity reset, followed by the owner's destruction delegate reset.
    Entity::reset();
    destructionCallback_ = {};
}

void GPE_Destructible::start() {
    // 0x10140140
    Entity::start();  // 0x1025CA20
    g_AIFunctionTable->OBJ_CustomBitsSet(object, kStartCustomBit, 0);
}

void GPE_Destructible::damageEffect(Entity* attacker) {
    // 0x1013FDC0
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    OBJ* model = resource(m_DamageEffectAtDestruction);
    if (!model) return;
    const Gear::Vec3 pos = object->posGet();
    OBJ* copy = functions.OBJ_DuplicatePosSet(model, &pos);

    // From the first body's box centre (its vt+0x1C: min, max), else the object's position, 2 m down
    Gear::Vec3 from = object->posGet();
    if (functions.OBJ_MDFGet(object, kMotionModifier, 0))
        if (physics::Body* body = firstBody(object)) {
            Gear::Vec3 box[2];
            body->boxGet(box);
            from = {(box[1].x + box[0].x) * 0.5f, (box[0].y + box[1].y) * 0.5f, (box[0].z + box[1].z) * 0.5f};
        }
    const Hit ground = castDown(object, from, {kUp.x * kDropMetres, kUp.y * kDropMetres, kUp.z * kDropMetres});
    if (ground.object && copy) copy->bankingSightSet(&ground.normal, &kSight);  // vt+0x38(the normal, Y)

    // Its rabbids::Effect_Zone (class 0x63D28A22, 0x1013FB00): the record (0x1003B670) with the
    // attacker and its object's reference, at the destructible's position; applied (vt+0x58: offset
    // up, auto-delete, the attacker as owner, weapon type -1, no projectile, 0, 1) and started (vt+0x7C)
    if (Effect_Zone* effect = copy ? instanceOf<Effect_Zone>(copy) : nullptr) {
        WeaponPafRecord record;
        record.entity = attacker;
        record.objectRef = attacker ? functions.OBJ_ObjRefGet(attacker->object) : nullptr;  // 0x10006150
        record.position = object->posGet();
        effect->apply(kUp, record, true, attacker, -1, nullptr, 0, true);
        effect->effectStart();
    }
}

// --- rabbids::GPE_Destructible_Gen ---

GPE_Destructible_Gen::GPE_Destructible_Gen(const reflx::View& values)
    : GPE_Destructible(values.base(GPE_Destructible::kClassName), kClassName),
      force1_(values.structField("trig_forceDestruction1")), force2_(values.structField("trig_forceDestruction2")) {
    // 0x101411A0, the fields 0x10143740 registers
    Tuning tuning(values, kClassName);
    m_TotalHitPoints = tuning.readFloat("m_TotalHitPoints");
    m_CurrentHitPoints = tuning.readFloat("m_CurrentHitPoints");
    m_DelayBeforeDestruction = tuning.readFloat("m_DelayBeforeDestruction");
    m_DamageThreshold = tuning.readFloat("m_DamageThreshold");
    m_LooseHealthAutomatically = tuning.readBool("m_LooseHealthAutomatically");
    m_DamagePerSecond = tuning.readFloat("m_DamagePerSecond");
    firstTriggers_ = triggers(values, "trigger_OnFirstPaf");
    m_ReactPafType = tuning.readInt("m_ReactPafType");
    m_ExcludedReactPafType = ints(values, "m_ExcludedReactPafType");

    idleSound_ = tuning.readInt("Sound_Idle");
    idleEffect_ = tuning.readKey("m_VFX_Idle");
    impactEffect_ = tuning.readKey("m_VFX_IdleAtImpact");
    logicalTest_ = tuning.readInt("i_logicalTest");
    destructionTriggers_ = triggers(values, "trig_onDestruction");
    onPafAnimations_ = ints(values, "animation_OnPaf");
    pafTriggers_ = triggers(values, "trigger_OnPaf");
    pafSound_ = tuning.readInt("Sound_OnPaf");
    destructionAnimations_ = ints(values, "animation_OnDestruction");
    destructionSound_ = tuning.readInt("Sound_OnDestruction");
    afterAnimations_ = ints(values, "animation_OnPafAfterDestruction");
    afterSound_ = tuning.readInt("Sound_OnPafAfterDestruction");
}

GPE_Destructible_Gen::~GPE_Destructible_Gen() {
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &onPaf);
}

void GPE_Destructible_Gen::reset() {
    // 0x101434C0
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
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
    zone_ = functions.OBJ_MDFGet(object, kZoneModifier, 0);
    action_ = functions.OBJ_MDFGet(object, kActionKitModifier, 0);
    soundKit_ = functions.OBJ_MDFGet(object, kSoundKitModifier, 0);
    if (MDF* motion = functions.OBJ_MDFGet(object, kMotionModifier, 0)) functions.MDF_ControlApplySet(motion, 1);

    // (Its GRP owner's reference, +0x690 (OBJ_GRPOwnerGet), and the material flash +0x6DC, which
    // only a material slot +0x68C at or above 0 makes: the constructor's −1 is never changed, so
    // the flash has no instance and its calls, 0x10010040, 0x100100F0, 0x1000FF40, do nothing)
    state_ = (force1_.hasMethod() || force2_.hasMethod()) ? kStateHit : kStateIdle;  // +0x240 / +0x2C8
    if (action_) functions.ACT_CurActionNodeSet(action_, functions.ACT_NodeAdd(action_, 0, kActionNodeTypeAction, 0));
    sounds_.init(object);             // 0x10039B30
    destructionSounds_ = {{-1}, -1};  // 0x10039B10: untracked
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
        for (ai::Trigger& trigger : *list) trigger.bind(modifier);
    force1_.bind(modifier);
    force2_.bind(modifier);
    state_ = (force1_.hasMethod() || force2_.hasMethod()) ? kStateHit : kStateIdle;
}

bool GPE_Destructible_Gen::accepts(const DamageInfo& paf) const {
    // 0x10141DD0: m_ReactPafType 0..5 takes only its type (the push 0x8000, bullets 0x100, fire
    // 0x200, explosions 0x1000, 0x800, melee 0x100000); otherwise every paf but the excluded
    // types (the same six, and 6 the crossbow's bolts: weapon type 4)
    // the types by m_ReactPafType: push, bullets, fire, explosions, the 0x800 bit, melee
    constexpr u32 kBits[kReactPafTypeCount] = {kPafTypePush,      kPafTypeBullet,  kPafTypeFire,
                                               kPafTypeExplosion, kPafTypeFlag800, kPafTypeMelee};
    if (0 <= m_ReactPafType && m_ReactPafType < kReactPafTypeCount) return (paf.type & kBits[m_ReactPafType]) != 0;
    bool ok = true;
    for (i32 excluded : m_ExcludedReactPafType) {
        if (!ok) break;
        if (0 <= excluded && excluded < kReactPafTypeCount)
            ok = (paf.type & kBits[excluded]) == 0;
        else if (excluded == kExcludedCrossbow)
            ok = paf.weaponType != kWeaponTypeCrossbow;
    }

    return ok;
}

void GPE_Destructible_Gen::onPaf(ai::Model* listener, const DamageInfo& paf) {
    // CB_Paf (0x10141DD0): above m_DamageThreshold and of a type it reacts to
    auto& destructible = *static_cast<GPE_Destructible_Gen*>(listener);
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    CoopLink::destructiblePaf(destructible, paf);  // ours (co-op: the host's hits named to the guests, coop.md 12.23)
    if (!(destructible.m_DamageThreshold < paf.damage) || !destructible.accepts(paf)) return;
    destructible.paffed_ = true;

    // Its MiniMap_Danger (0x10140F10: class 0x452DC1DA among its AI modifiers) applied, its radius
    // from the explosion's player curve (0x101F0ED0 with the damage effect's Effect_Explosion,
    // 0x101626C0) and alerted (0x101F0EA0)
    if (MiniMap_Danger* danger = instanceOf<MiniMap_Danger>(destructible.object)) {
        functions.MDF_ControlApplySet(danger->modifier, 1);
        OBJ* explosionObject = resource(destructible.m_DamageEffectAtDestruction);
        if (const Effect_Explosion* explosion =
                explosionObject ? instanceOf<Effect_Explosion>(explosionObject) : nullptr)
            danger->radiusFromCurve(explosion->playerDamageCurve());
        danger->alertSet(true);
    }

    if (!destructible.firstHit_) {
        // The first hit: m_VFX_Idle copied at the object (+0x6D0), Z its banking, Y its own
        // sight (vt+0x38), the object its father, applied and rendered; trigger_OnFirstPaf
        if (OBJ* model = resource(destructible.idleEffect_)) {
            const Gear::Vec3 pos = destructible.object->posGet();
            OBJ* copy = functions.OBJ_DuplicatePosSet(model, &pos);
            destructible.idleFx_ = functions.OBJ_ObjRefGet(copy);
            const Gear::Vec3 sight = copy->sightGet();
            const Gear::Vec3 banking = destructible.object->bankingGet();
            copy->bankingSightSet(&banking, &sight);
            functions.OBJ_HieSetFather(copy, destructible.object);
            functions.OBJ_ControlApplySet(copy, 1);
            functions.OBJ_ControlRenderSet(copy, 1);
        }

        run(destructible.firstTriggers_);
        destructible.firstHit_ = true;
    }

    if (destructible.m_CurrentHitPoints <= 0.0f) {
        destructible.depleted_ = true;
    } else {
        // m_VFX_IdleAtImpact copied at the hit, Y against the paf's direction, Z the object's
        // banking (vt+0x30), the object its father, kept (+0x670); the damage taken
        if (OBJ* model = resource(destructible.impactEffect_)) {
            OBJ* copy = functions.OBJ_DuplicatePosSet(model, &paf.pos);
            const Gear::Vec3 sight{-paf.dir.x, -paf.dir.y, -paf.dir.z};
            const Gear::Vec3 banking = destructible.object->bankingGet();

            copy->sightBankingSet(&sight, &banking);
            functions.OBJ_HieSetFather(copy, destructible.object);
            functions.OBJ_ControlApplySet(copy, 1);
            functions.OBJ_ControlRenderSet(copy, 1);
            destructible.impactFx_.push_back(functions.OBJ_ObjRefGet(copy));  // 0x10006150
        }

        destructible.m_CurrentHitPoints = destructible.m_CurrentHitPoints - paf.damage;
        // (without a GRP owner, the material flash's 0x10010040(0): no instance, nothing)
    }

    // The sender kept when it's a player's actor (type 0x15); the paf's type, position, direction
    // (normalised) and damage
    Entity* sender = paf.sender.get();
    destructible.attacker_ = sender && sender->type() == kEntityTypePlayer ? sender->handle() : EntityHandle{};
    destructible.lastPaf_.type = paf.type;
    destructible.lastPaf_.pos = paf.pos;
    const f32 inverseLength = 1.0f / std::sqrt(paf.dir.x * paf.dir.x + paf.dir.y * paf.dir.y + paf.dir.z * paf.dir.z);
    destructible.lastPaf_.dir = {inverseLength * paf.dir.x, inverseLength * paf.dir.y, inverseLength * paf.dir.z};
    destructible.lastPaf_.damage = paf.damage;
    destructible.hitAnimation();  // 0x10142630
    run(destructible.pafTriggers_);
    destructible.hitSound();  // 0x10142830
    destructible.hitTimer_ = kHitTimerSeconds;
    destructible.state_ = kStateHit;
}

i32 GPE_Destructible_Gen::animationPick(const std::vector<i32>& choices, i32 fallback) const {
    // One of the list (0x10046D90 over its size; 0x10142630's first case inlines the same
    // generator), else the default action; -1 when the kit hasn't it (ACT_ActionExists)
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    const i32 action = choices.empty() ? fallback : choices[size_t(randomRange(0, i32(choices.size())))];

    return functions.ACT_ActionExists(action_, action) ? action : -1;
}

void GPE_Destructible_Gen::hitAnimation() {
    // 0x10142630: standing, animation_OnPaf (action 1); out of health, animation_OnDestruction (2);
    // destroyed, once its action is over, animation_OnPafAfterDestruction (3)
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    if (!action_) return;
    i32 action;
    if (!depleted_)
        action = animationPick(onPafAnimations_, kPafActionDefault);
    else if (!destroyed_)
        action = animationPick(destructionAnimations_, kDestructionActionDefault);
    else if (!functions.ACT_CurFinished(action_))
        return;
    else
        action = animationPick(afterAnimations_, kAfterActionDefault);

    if (action != -1) functions.ACT_CurSet(action_, action, 0);
}

void GPE_Destructible_Gen::play(SoundInstanceList& list, i32 item) {
    // 0x10039F00(list, item, the object, kit 0, not forced, flags 0xFFFFFFFF, no switch, bank 0)
    sounds_.play(list, item, object, 0, false, i64(kSoundFlagsAll), -1, -1, 0);
}

void GPE_Destructible_Gen::hitSound() {
    // 0x10142830: with its sound kit
    if (!soundKit_) return;
    if (!destructionFeedback_)
        play(hitSounds_, pafSound_ == -1 ? kPafSoundDefault : pafSound_);
    else
        play(hitSounds_, afterSound_ == -1 ? kAfterSoundDefault : afterSound_);
}

void GPE_Destructible_Gen::update1(f32 dt) {
    // 0x10141B30 (the dt is TIME_GetDT's, as the update's)
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    if (m_ReactPafType == kReactPafTypePush) {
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
        if (leakTimer_ < kLeakPeriodSeconds) {
            leakTimer_ = dt + leakTimer_;
        } else {
            leakTimer_ = 0.0f;
            m_CurrentHitPoints = m_CurrentHitPoints - m_DamagePerSecond;
        }
    }

    if (!depleted_) {
        // Its danger applies while hit (+0x6B4, which TrigTest_Paf consumes)
        MiniMap_Danger* danger = instanceOf<MiniMap_Danger>(object);
        if (danger) functions.MDF_ControlApplySet(danger->modifier, paffed_ ? 1 : 0);
        if (m_CurrentHitPoints <= 0.0f) {
            depleted_ = true;
            state_ = kStateDestruction;
            hitAnimation();
            hitSound();
            if (danger) danger->goneSet();  // 0x101F0EC0
        }
    }

    if (state_ == kStateHit)
        forceTests(dt);
    else if (state_ == kStateDestruction)
        destructionDelay(dt);
    else if (state_ == kStateRemoval)
        cleanup();
}

void GPE_Destructible_Gen::forceTests(f32 dt) {
    // 0x10144300: the force tests (the first run before the second; with both, i_logicalTest's
    // and or or) or the health gone: the destruction (2); the hit's timer over: idle (0)
    const bool hasFirstTest = force1_.hasMethod();
    const bool hasSecondTest = force2_.hasMethod();
    bool force = false;

    if (hasFirstTest && hasSecondTest) {
        const i32 firstResult = force1_.run();
        const i32 secondResult = force2_.run();
        force = logicalTest_ != 0 ? (firstResult != 0 && secondResult != 0) : (firstResult != 0 || secondResult != 0);
    } else if (hasFirstTest) {
        force = force1_.run() != 0;
    } else if (hasSecondTest) {
        force = force2_.run() != 0;
    }

    if (force || depleted_) state_ = kStateDestruction;

    // (the material flash's update, 0x100100F0: nothing without its instance)
    if (0.0f <= hitTimer_) {
        hitTimer_ = hitTimer_ - dt;
        if (hitTimer_ < 0.0f) state_ = kStateIdle;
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
        state_ = removeAfterAction_ ? kStateRemoval : kStateIdle;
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
    if (soundKit_) play(destructionSounds_, destructionSound_ == -1 ? kDestructionSoundDefault : destructionSound_);
    g_AIFunctionTable->OBJ_CustomBitsSet(object, kDestroyedCustomBit, 0);
    run(destructionTriggers_);
}

void GPE_Destructible_Gen::cleanup() {
    // 0x10142400 (each update in state 3): with the kit, its hit and idle sounds stopped; the
    // idle and impact copies destroyed unless dying, the impact list emptied; the object destroyed
    // once its action is over (or without an action kit)
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    if (soundKit_) {
        soundListStop(hitSounds_);  // 0x1003A440
        soundListStop(idleSounds_);
    }

    if (OBJ* idleObject = resolve(idleFx_); idleObject && !functions.OBJ_IsDying(idleObject))
        functions.OBJ_DestroyRequest(idleObject);
    for (OBJRef* ref : impactFx_)
        if (OBJ* impactObject = resolve(ref); impactObject && !functions.OBJ_IsDying(impactObject))
            functions.OBJ_DestroyRequest(impactObject);
    impactFx_.clear();
    if (!action_ || functions.ACT_CurFinished(action_)) functions.OBJ_DestroyRequest(object);
}

bool GPE_Destructible_Gen::threshold(f32 percent, bool invert) const {
    // 0x10143400
    const f32 limit = m_TotalHitPoints * percent * kPercentToFraction;
    return invert ? !(m_CurrentHitPoints < limit) : m_CurrentHitPoints < limit;
}

void GPE_Destructible_Gen::transmitPaf() {
    // 0x10142930's i_transmit_paf: a bullet's (type 0x100) last hit passed on through the
    // destroyed object: a ray from 0.1 m before its position along its direction, 0.2 m, the
    // object left out; a GPE_Destructible_Gen hit is reset first (vt+0x10, its +0x6B8 being always
    // clear), then sent the same paf (0x10010780 with a default body part)
    if (!(lastPaf_.type & kPafTypeBullet)) return;
    const Gear::Vec3 direction = lastPaf_.dir;
    const Gear::Vec3 position = lastPaf_.pos;
    const f32 rayLength =
        std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z) * kRayLengthMetres;
    const f32 inverseLength =
        1.0f / std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    const Hit hit =
        castDown(object,
                 {position.x - direction.x * kRayBackOffMetres, position.y - direction.y * kRayBackOffMetres,
                  position.z - direction.z * kRayBackOffMetres},
                 {direction.x * inverseLength * rayLength, direction.y * inverseLength * rayLength,
                  direction.z * inverseLength * rayLength});

    if (!hit.object) return;
    if (GPE_Destructible_Gen* next = instanceOf<GPE_Destructible_Gen>(hit.object)) next->reset();
    pafMessageSend(g_AIFunctionTable->OBJ_MdfByRankGet(hit.object, 0), lastPaf_.type, direction, lastPaf_.damage, 0.0f,
                   attacker_.get(), position, -1, 0, 0, DamageInfoBodyPart{}, nullptr);
}

i32 GPE_Destructible_Gen::scriptDestroy(const reflx::View& parameters) {
    // TrigExec_ObjectDestroy (0x10142930), its rabbids::GPE_Destructible_Gen::TriggerParam
    // (0x10144090: o_mode, o_dust, o_SfxPosition, i_Dust_orientToPaf, i_duplicate_obj,
    // o_destroy_object, i_transmit_paf). The shipped barrels and tanks give mode 0 alone.
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;

    // The destruction's action (animation_OnDestruction, else 2)
    if (action_) {
        const i32 action = animationPick(destructionAnimations_, kDestructionActionDefault);
        if (action != -1) functions.ACT_CurSet(action_, action, 0);
    }

    OBJ* dust = paramObject(parameters, "o_dust");
    OBJ* sfxPosition = paramObject(parameters, "o_SfxPosition");
    if (dust) {
        const Gear::Vec3 pos = object->posGet();
        const Gear::Vec3 sight = object->sightGet();
        const Gear::Vec3 banking = object->bankingGet();

        if (parameters.boolField("i_duplicate_obj").value_or(false)) {
            // A copy at o_SfxPosition (else the object) takes the dust's place, applied and rendered
            const Gear::Vec3 copyPosition = sfxPosition ? sfxPosition->posGet() : pos;
            dust = functions.OBJ_DuplicatePosSet(dust, &copyPosition);
            functions.OBJ_ControlApplySet(dust, 1);
            functions.OBJ_ControlRenderSet(dust, 1);
        }

        // o_destroy_object's objects copied, applied and rendered, at the object
        for (OBJ* destroyObject : paramObjects(parameters, "o_destroy_object")) {
            if (!destroyObject) continue;
            OBJ* copy = functions.OBJ_Duplicate(destroyObject);
            functions.OBJ_ControlApplySet(copy, 1);
            functions.OBJ_ControlRenderSet(copy, 1);
            functions.OBJ_RejoinAndOrient(copy, object);
        }

        if (functions.OBJ_MDFGet(dust, kGroupModifier, 0)) {
            // [I] T204: a dust with a GRP modifier (class 4) is applied, rendered and placed through
            // GRP_ApplySet / GRP_RenderSet / GRP_OwnerPosSet / GRP_SightSet, which the engine
            // hasn't; no shipped Gen object names a dust (docs/gameplay/throwables.md 10.3)
            (void)sight, (void)banking;
        } else {
            const Gear::Vec3 pafDirection = lastPaf_.dir;
            const bool orient = parameters.boolField("i_Dust_orientToPaf").value_or(false) &&
                                !functions.MTH_VecNullEpsilon(&pafDirection);

            if (!sfxPosition) {
                if (orient) {
                    // At the object (OBJ_Rejoin), Y against the paf, Z the object's banking (vt+0x30)
                    functions.OBJ_Rejoin(dust, object);
                    const Gear::Vec3 awaySight{-pafDirection.x, -pafDirection.y, -pafDirection.z};
                    dust->sightBankingSet(&awaySight, &banking);
                } else {
                    // The object's transform, then Z to the ground 2 m under the first body's
                    // local centre of mass (vt+0x58, not transformed: the object's position when
                    // it's exactly zero)
                    functions.OBJ_RejoinAndOrient(dust, object);
                    Gear::Vec3 from{};
                    if (functions.OBJ_MDFGet(object, kMotionModifier, 0))
                        if (physics::Body* body = firstBody(object)) body->localCenterOfMassGet(&from);
                    if (from.x == 0.0f && from.y == 0.0f && from.z == 0.0f) from = object->posGet();
                    const Hit ground =
                        castDown(object, from, {kUp.x * kDropMetres, kUp.y * kDropMetres, kUp.z * kDropMetres});
                    if (ground.object) dust->bankingSightSet(&ground.normal, &kSight);
                }
            }

            functions.OBJ_ControlApplySet(dust, 1);
            functions.OBJ_ControlRenderSet(dust, 1);
        }
    }

    if (parameters.boolField("i_transmit_paf").value_or(false)) transmitPaf();
    if (parameters.i32Field("o_mode").value_or(0) == 0) {
        removeAfterAction_ = true;
    } else {
        // 0x101428B0: its first visual hidden, the second shown
        removeAfterAction_ = false;
        if (MDF* first = functions.OBJ_MDFGet(object, kVisualModifier, 0)) {
            MDF* second = functions.OBJ_MDFGet(object, kVisualModifier, 1);
            functions.MDF_ControlRenderSet(first, 0);
            if (second) functions.MDF_ControlRenderSet(second, 1);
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

i32 destroy(ai::Model* model, const reflx::MethodParams* methodArguments) {
    // TrigExec_ObjectDestroy: 1 without parameters (0x10142930's first test)
    const reflx::View* parameters = methodParams(methodArguments);
    return parameters ? static_cast<GPE_Destructible_Gen*>(model)->scriptDestroy(*parameters) : 1;
}

i32 stopText(ai::Model* model, const reflx::MethodParams*) {
    static_cast<GPE_Destructible_Gen*>(model)->stopText();
    return 0;
}

i32 testDestroy(ai::Model* model, const reflx::MethodParams*) {
    return static_cast<GPE_Destructible_Gen*>(model)->destroyed() ? 1 : 0;
}

i32 testNotDestroy(ai::Model* model, const reflx::MethodParams*) {
    return static_cast<GPE_Destructible_Gen*>(model)->destroyed() ? 0 : 1;
}

i32 testPaf(ai::Model* model, const reflx::MethodParams*) {
    return static_cast<GPE_Destructible_Gen*>(model)->takePaf() ? 1 : 0;
}

i32 testThreshold(ai::Model* model, const reflx::MethodParams* methodArguments) {
    // rabbids::GPE_Destructible_Gen::TriggerPafThreshold {m_Threshold, m_InvertResult}; 0 without
    const reflx::View* parameters = methodParams(methodArguments);
    if (!parameters) return 0;
    return static_cast<GPE_Destructible_Gen*>(model)->threshold(parameters->f32Field("m_Threshold").value_or(0.0f),
                                                                parameters->boolField("m_InvertResult").value_or(false))
               ? 1
               : 0;
}

reflx::Method methods[] = {
    {"TrigExec_ObjectDestroy", 0, 0, &destroy},  // 0x10142930
    {"TrigTest_Paf", 0, 0, &testPaf},  // 0x101433E0
    {"TrigTest_Destroy", 0, 0, &testDestroy},  // 0x101433C0
    {"TrigTest_NotDestroy", 0, 0, &testNotDestroy},  // 0x101433D0
    {"TrigTest_PafThreshold", 0, 0, &testThreshold},  // 0x10143400
    {"TrigExec_StopText", 0, 0, &stopText},  // 0x101433B0
};

}  // namespace

void GPE_Destructible_Gen::methodsRegister() { Rabbids::methodsRegister(kClassName, methods); }

}  // namespace Rabbids
