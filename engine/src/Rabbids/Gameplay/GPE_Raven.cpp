#include "Rabbids/Gameplay/GPE_Raven.h"

#include <array>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Physics.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Audio/SoundManager.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// rabbids::GPE_Raven (registration 0x10182C70, hash 0xE6D23CD1): the one animal class of the game. Crows, rats and
// pigeons share it (m_AnimalType 0, 1, 2); an animal has no brain, it only dies when shot (the paf at 0x101819C0),
// falls as a copy (0x10181B60) and becomes a scanner-marked corpse that the player can pick up (0x10181440).
// The file runs in this order: constructor and lifecycle (reset, init, start), the callbacks and methods, update and
// the death state machine, the paf and die, the fall, the pickup.
// Was: gpe_raven.cpp (class, lifecycle, callbacks), gpe_raven_damage.cpp (paf, die), gpe_raven_fall.cpp (fallUpdate),
// gpe_raven_pickup.cpp (pickup); the header was gpe_raven.h.
// Docs: docs/gameplay/ambient_animals.md (the animals, the shot, the corpse and the pickup), docs/gameplay/scanner.md
// (the scan point and the marker).

namespace Rabbids {

namespace {

// OBJ_MDFGet component types: the skeleton and the action kit of the animal's object.
constexpr i64 kMdfSkeleton = 6;
constexpr i64 kMdfActionKit = 0xF;

// m_AnimalType (docs/gameplay/ambient_animals.md: 0 crow, 1 rat, 2 pigeon; no pigeon object ships).
constexpr i32 kAnimalRaven = 0;
constexpr i32 kAnimalRat = 1;
constexpr i32 kAnimalPigeon = 2;

// The death actions of the model's kit (docs/gameplay/ambient_animals.md: 50 Hit Idle, 51 Hit Fly, 52 Fall, 53 Crash).
constexpr i32 kActionHitIdle = 0x32;
constexpr i32 kActionHitFly = 0x33;
constexpr i32 kActionFall = 0x34;
constexpr i32 kActionCrash = 0x35;
constexpr i64 kActionMergeLast = 0x37;  // 0x10182930: actions 0x32..0x37 of the model's kit are merged into the crow's

constexpr u32 kAnimalResourceRaven = 0x5AD05AD0;  // AnimalResource_Raven, the model whose kit holds the death actions
constexpr u32 kScanBone = 0x530EC1CB;  // 0x10181990: the bone the scan point follows (Spine, as Sondra's aim)
constexpr u32 kBodyBone = 0xDED10611;  // 0x10181620: the bone the corpse copy is made at (both branches)
constexpr u32 kInteractiveText = 0xA6D027CE;  // the prompt texts' owner (InteractiveText.obj; PickableObject.cpp)

// The pickup's text rows (txdRank of the StringStruct) and its marker.
constexpr i32 kPickupPromptTextRank = 2;
constexpr i32 kInventoryFullTextRank = 0x24;  // docs/gameplay/ambient_animals.md: full: row 0x24
constexpr i32 kMarkerKindItem = 0xC;  // 0x101DF010's kind for a container or an item (docs/gameplay/minimap.md)

// The code's own impact effects when the instance names none (docs/gameplay/ambient_animals.md: the same objects as
// VFX_Impact_Generic_Crow and VFX_Impact_Generic_Rat).
constexpr u32 kDefaultImpactRaven = 0x06D103AA;
constexpr u32 kDefaultImpactRat = 0x5800BAAB;

// The three materials a falling animal splashes on (animalWater, 0x102A4EE0); the same three as the projectiles' water
// test (Projectile_Base.cpp). [I] untraced: which water each is.
constexpr u32 kMaterialWaterA = 0x14;
constexpr u32 kMaterialWaterB = 0x12;
constexpr u32 kMaterialWaterC = 0x13;

// 0x10181B60: one motion ray and five ground rays, all in physics context 2.
constexpr size_t kFallQueryCount = 6;
constexpr i32 kFallContext = 2;
constexpr u32 kFallQueryMask = 0x801;  // [I] untraced: the motion and ground rays' query mask word
constexpr f32 kPi = 3.1415927f;

// The inventory items of the pickup (0x10181440).
constexpr i32 kItemRaven = 211;
constexpr i32 kItemRat = 212;
constexpr i32 kItemPigeon = 213;

// The inventory item a picked-up animal becomes: rat 212, pigeon 213, raven 211.
i32 pickupItem(i32 animalType) {
    if (animalType == kAnimalRat) return kItemRat;
    if (animalType == kAnimalPigeon) return kItemPigeon;
    return kItemRaven;
}

}  // namespace

GPE_Raven::GPE_Raven(const reflx::View& values)
    : ScannerPickable(values), pickup_(values.structField("m_PickableCallback")) {
    // 0x10180ED0 / 0x10182C70.
    const Tuning tuning(values, kClassName);
    animalType_ = tuning.readInt("m_AnimalType");
    ravenImpact_ = tuning.readKey("m_VFX_Impact_Raven");
    ratImpact_ = tuning.readKey("m_VFX_Impact_Rat");
}

GPE_Raven::~GPE_Raven() {
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &paf);
}

void GPE_Raven::reset() {
    // 0x10182C00: callback registration, ScannerPickable reset, sonar reset (raw instructions).
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &applyOff);
    ScannerPickable::reset();
    sonar_.reset();
    // ApplyOn_CB is 0x1002DF20 -> 0x101CB1F0, which only returns 1.
}

void GPE_Raven::init() {
    // 0x10182930.
    const auto& ai = *g_AIFunctionTable;
    if (!ai.OBJ_IsDuplicated(object)) dying_ = false;
    dead_ = bounced_ = false;
    fallTime_ = 0;
    skeleton_ = ai.OBJ_MDFGet(object, kMdfSkeleton, 0);
    action_ = ai.OBJ_MDFGet(object, kMdfActionKit, 0);
    if (animalType_ == kAnimalRaven) {
        OBJ* kitOwner = g_ai_EngineInterface->objectGet(kAnimalResourceRaven);
        ai.ACT_KitMerge(action_, ai.OBJ_MDFGet(kitOwner, kMdfActionKit, 0), 1, kActionHitIdle, kActionMergeLast);
    }

    if (ai.ACT_CurGet(action_) < 0) ai.ACT_CurSet(action_, kActionHitIdle, 0);
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &paf);
    pafTarget_ = ai.OBJ_MdfByRankGet(object, 0);
    pafListenerAdd(pafTarget_, this, &paf);
    pickup_.objectSet(object, modifier);
    pickup_.reset();

    // 0x10161D40 registers the owner's BeforeDestroy_InteractiveTemplate_CB (0x10180E70).
    g_ai_EngineInterface->callbackRemove(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    pickup_.activationSet([this] { pickup(); });
    StringStruct text;
    text.owner = kInteractiveText;
    text.txdRank = kPickupPromptTextRank;
    pickup_.textSet(text);
    sonar_.registerAs(object);
    pickedUp_ = false;
}

void GPE_Raven::start() {
    // 0x10182910 -> 0x1000B220: AfterPhysics_CB on world list 0, event 1.
    g_ai_EngineInterface->worldCallbackAdd(modifier, 0, 1, &afterPhysics);
}

void GPE_Raven::afterPhysics(ai::Model* model) {
    // 0x101813C0 -> 0x101828A0. A dead/unregistered animal retains its last point.
    auto* raven = static_cast<GPE_Raven*>(model);
    if (!raven->sonar_.registered) return;

    raven->scanPoint_ = raven->object->posGet();
    if (raven->skeleton_) {
        g_AIFunctionTable->SKL_GlobalTranslationGet(raven->skeleton_, kScanBone, &raven->scanPoint_);
    }

    raven->sonar_.position = raven->scanPoint_;
    raven->sonar_.detectable = true;
}

void GPE_Raven::applyOff(ai::Model* model) {
    // 0x10180E40 -> 0x101813D0.
    auto* raven = static_cast<GPE_Raven*>(model);
    raven->sonar_.unregister();
    if (GameManager* game = GameManager::instance()) game->markerRemove(raven->object, nullptr);
}

void GPE_Raven::beforeDestroy(ai::Model* model) {
    // 0x10180E70 -> 0x10181420.
    static_cast<GPE_Raven*>(model)->pickup_.beforeDestroy();
}

void GPE_Raven::methodsRegister() {
    // The DLL's records: {name, hash (0: computed from the name), unused, function}.
    static reflx::Method methods[] = {
        {"ApplyOn_CB", 0, 0, [](ai::Model*, const reflx::MethodParams*) -> i32 { return 1; }},
        {"ApplyOff_CB", 0, 0,
         [](ai::Model* model, const reflx::MethodParams*) -> i32 {
             applyOff(model);
             return 1;
         }},
        {"BeforeDestroy_CB", 0, 0,
         [](ai::Model* model, const reflx::MethodParams*) -> i32 {
             applyOff(model);
             return 1;
         }},
        {"BeforeDestroy_InteractiveTemplate_CB", 0, 0,
         [](ai::Model* model, const reflx::MethodParams*) -> i32 {
             beforeDestroy(model);
             return 0;
         }},
        {"AfterPhysics_CB", 0, 0,
         [](ai::Model* model, const reflx::MethodParams*) -> i32 {
             afterPhysics(model);
             return 0;
         }},
    };
    Rabbids::methodsRegister(kClassName, methods);
}

void GPE_Raven::update(f32 dt) {
    // 0x10182BA0: scanner update, death update, then the pickup's point/range/enabled writes.
    ScannerPickable::update(dt);
    deathUpdate(dt);
    pickup_.rangeSet(30);
    pickup_.pointSet(object->posGet() + Gear::Vec3{0, 0, 0.2f});
    pickup_.enable(dead_);
}

void GPE_Raven::deathUpdate(f32 dt) {
    // 0x10181280.
    if (!dying_) return;

    const auto& ai = *g_AIFunctionTable;
    const bool finished = ai.ACT_CurFinished(action_);
    if (deathAction_ == kActionHitIdle && finished) {
        if (animalType_ != kAnimalRat) {
            if (!grounded_) {
                fallUpdate(dt);
                if (dead_) pickup_.callbackUpdate(dt);
                return;
            }

            deathAction_ = kActionCrash;
            ai.ACT_CurSet(action_, kActionCrash, 0);
        }

        dead_ = true;
    } else if (deathAction_ == kActionHitFly && finished) {
        deathAction_ = kActionFall;
        ai.ACT_CurSet(action_, kActionFall, 0);
    } else if (animalType_ != kAnimalRat &&
               (deathAction_ == kActionFall ||
                ((deathAction_ == kActionHitFly || deathAction_ == kActionHitIdle) && !finished))) {
        fallUpdate(dt);
    }

    if (dead_) pickup_.callbackUpdate(dt);
}

void GPE_Raven::paf(ai::Model* model, const DamageInfo& hit) {
    // 0x101819C0: every paf kills a live animal; no damage/type threshold.
    auto* raven = static_cast<GPE_Raven*>(model);
    if (raven->dying_) return;

    const auto& ai = *g_AIFunctionTable;

    // The instance's own impact effect, else the code's default for its kind. The ternaries stay: an if chain
    // (or a helper) compiled to other instructions.
    u32 key = raven->animalType_ == kAnimalRat ? raven->ratImpact_ : raven->ravenImpact_;
    if (!key) key = raven->animalType_ == kAnimalRat ? kDefaultImpactRat : kDefaultImpactRaven;
    OBJ* effect = ai.OBJ_DuplicatePosSet(g_ai_EngineInterface->objectGet(key), &hit.pos);
    ai.OBJ_ControlApplySet(effect, 1);
    ai.OBJ_ControlRenderSet(effect, 1);
    raven->die(hit.dir);
}

void GPE_Raven::die(Gear::Vec3 direction) {
    // 0x10181620: both branches use bone 0xDED10611 (verified in the raw call arguments).
    const auto& ai = *g_AIFunctionTable;
    dying_ = true;
    Gear::Mat4 bone;
    ai.SKL_GlobalGet(skeleton_, kBodyBone, &bone);
    deathAction_ = kActionHitIdle;
    if (animalType_ != kAnimalRat) {
        grounded_ = false;

        // A flying animal (its current action is not 0, the perched idle) dies by Hit Fly.
        if (ai.ACT_CurGet(action_) != 0) deathAction_ = kActionHitFly;
    }

    const Gear::Vec3 position{bone.at(0, 3), bone.at(1, 3), bone.at(2, 3)};
    ai.OBJ_ControlRenderSet(object, 0);
    ai.OBJ_ControlApplySet(object, 0);
    OBJ* corpse = ai.OBJ_DuplicatePosSet(object, &position);
    corpse_ = ai.OBJ_ObjRefGet(corpse);
    ai.OBJ_ControlRenderSet(corpse, 1);
    ai.OBJ_ControlApplySet(corpse, 1);

    // The original instance also keeps the copy's ACT, not its own old ACT.
    action_ = ai.OBJ_MDFGet(corpse, kMdfActionKit, 0);
    ai.ACT_CurSet(action_, deathAction_, 0);
    if (Gear::dot(direction, direction) != 0) direction = Gear::normalize(direction) * 1.7f;
    if (GPE_Raven* copy = instanceOf<GPE_Raven>(corpse)) {
        copy->velocity_ = direction;
        copy->dying_ = true;
        copy->speed_ = 2;
        copy->deathAction_ = deathAction_;
        corpse->posSet(&position);
        copy->sonar_.unregister();
    }

    if (GameManager* game = GameManager::instance()) game->markerRemove(object, nullptr);
    const ScannerPickable* source = instanceOf<ScannerPickable>(object);
    const bool known = source && source->scanKnown();
    if (ScannerPickable* scanner = instanceOf<ScannerPickable>(corpse)) {
        scanner->typeSet(kDestructibleAlt);
        if (known) {
            scanner->stateSet(kAnalysed, true);
            scanner->markAdd(kMarkerKindItem, nullptr, nullptr, 0, 0);
        }
    }
}

void GPE_Raven::fallUpdate(f32 dt) {
    // 0x10181B60: one motion ray and five downward ground rays, all in context 2.
    const Gear::Vec3 position = object->posGet();
    speed_ += (terminalSpeed_ - speed_) * dt;
    Gear::Vec3 delta = (object->sightGet() * 0.08f + velocity_ - Gear::Vec3{0, 0, 1}) * (dt * speed_);
    if (bounced_) delta = rotateCW(delta, kPi, {0, 0, 1});

    // The drift velocity decays by a quarter per step and stops once it is almost nothing.
    if ((std::fabs(velocity_.x) > 1e-7f || std::fabs(velocity_.y) > 1e-7f || std::fabs(velocity_.z) > 1e-7f) &&
        Gear::dot(velocity_, velocity_) > 0.001f) {
        velocity_ = velocity_ - velocity_ * 0.25f;
    } else {
        velocity_ = {};
    }

    auto& physics = *g_physics_Interface;
    struct Query {
        physics::Ray* ray;
        physics::QueryParams* params;
        physics::Result* result;
    };

    std::array<Query, kFallQueryCount> queries{};

    // The five ground rays start 0.1 m up: at the position, then 0.1 m to +X, +Y, -X and -Y of it.
    const Gear::Vec3 groundOffsets[] = {
        {0, 0, 0.1f}, {0.1f, 0, 0.1f}, {0, 0.1f, 0.1f}, {-0.1f, 0, 0.1f}, {0, -0.1f, 0.1f},
    };
    for (size_t i = 0; i < queries.size(); ++i) {
        Query& query = queries[i];
        query.ray = physics.rayNew();
        query.params = physics.queryParamsNew();

        // Ray 0 is the motion ray (from behind the step to ahead of it); the others point down 0.5 m.
        const Gear::Vec3 origin = i == 0 ? position - delta * 0.2f : position + groundOffsets[i - 1];
        const Gear::Vec3 rayDelta = i == 0 ? delta * 1.7f : Gear::Vec3{0, 0, -0.5f};
        query.ray->set(&origin, &rayDelta);
        query.params->queryMaskSet(kFallQueryMask, 0);
        query.ray->commit();
        query.params->commit();
        query.result = physics.castRayWorld(kFallContext, physics.worldGet(0), query.ray, 1, query.params);
    }

    physics.queriesRun(kFallContext);
    const auto hitAt = [&](size_t i) -> const physics::CastHit* {
        const auto* result = queries[i].result;
        return result && result->countGet() ? result->hitGet(0) : nullptr;
    };
    const auto groundFind = [&] {
        for (size_t i = 1; i < queries.size(); ++i) {
            if (const auto* hit = hitAt(i); hit && !grounded_) {
                grounded_ = true;
                groundPosition_ = hit->position;
                groundNormal_ = hit->normal;
            }
        }
    };

    const auto land = [&] {
        object->posSet(&groundPosition_);
        const Gear::Vec3 sight = object->sightGet();
        object->bankingSightSet(&groundNormal_, &sight);
        deathAction_ = kActionCrash;
        g_AIFunctionTable->ACT_CurSet(action_, deathAction_, 0);
        dead_ = true;
    };

    if (const auto* hit = hitAt(0)) {
        const u32 material = hit->materialGet();
        if (material == kMaterialWaterA || material == kMaterialWaterB || material == kMaterialWaterC) {
            if (AIManager* manager = AIManager::instance(); manager && manager->sound()) {
                manager->sound()->animalWater(object);
            }
        }

        groundPosition_ = hit->position;
        groundNormal_ = hit->normal;
        groundFind();
        if (grounded_) {
            land();
        } else {
            if (!bounced_) delta = rotateCW(delta, kPi, {0, 0, 1});
            const Gear::Vec3 next = position + delta;
            object->posSet(&next);
            bounced_ = true;
        }
    } else {
        // 0.09 s into Hit Idle (or in Fall) the ground rays may land it.
        if (deathAction_ == kActionFall || (deathAction_ == kActionHitIdle && fallTime_ >= 0.09f)) {
            groundFind();
            if (grounded_) land();
        }

        if (!grounded_) {
            const Gear::Vec3 next = position + delta;
            object->posSet(&next);
        }
    }

    fallTime_ += dt;
    for (Query& query : queries) {
        if (query.result) physics.resultRelease(query.result);
        physics.queryParamsRelease(query.params);
        physics.rayRelease(query.ray);
    }
}

bool GPE_Raven::pickup() {
    // 0x10181440: rat 212, pigeon 213, raven 211. The callback's user owns the inventory.
    if (pickedUp_) return false;

    pickedUp_ = true;
    Player* user = pickup_.user();
    Inventory* inventory = user && user->actor ? user->actor->inventory() : nullptr;
    if (!inventory) return false;

    const i32 item = pickupItem(animalType_);
    if (inventory->fits(item, 1)) {
        pickup_.promptShow(false);
        pickup_.enable(false);
        g_AIFunctionTable->OBJ_ControlRenderSet(object, 0);

        // 0x100DC1E0 -> 0x1024A1C0, the campaign path. The game-flags bit-6 versus path
        // calls 0x100E1B10 instead; versus remains outside the PC campaign (T18).
        inventory->add(item, 1, 1, true);
        if (GameManager* game = GameManager::instance()) game->markerRemove(object, nullptr);
        if (ScannerPickable* scanner = instanceOf<ScannerPickable>(object)) scanner->retiredSet(true);

        return true;
    }

    pickedUp_ = false;
    StringStruct full;
    full.owner = kInteractiveText;
    full.txdRank = kInventoryFullTextRank;
    pickup_.timedTextShow(full, 1.5f);

    return false;
}

}  // namespace Rabbids
