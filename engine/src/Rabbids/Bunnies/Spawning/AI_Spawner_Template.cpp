#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Coop/CoopLink.h"

#include <cstring>

#include "Abi/SoundInterfaces.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"
#include "Rabbids/Bunnies/BunnyController/BunnyController.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"

// The spawner placed in the levels: a zombie's spawn, its script methods and the tuning it hands the zombie.
// rabbids::AI_Spawner_Template (registration 0x1023DEF0, constructor 0x1023C600): counts its delay, makes the zombie
// once (spawn(), 0x1023CF20; the entity manager places it through ready(), 0x1023D390), keeps its status up (post(),
// 0x1023DBF0) and answers the level scripts' methods (the Test_ and Exec_ natives of the table below, the DLL's
// own names). ZombiTunning::read reads the spawner's zombi_type struct (registration 0x1023EBD0).
// Was: ai_spawner_template.cpp, ai_spawner_template_methods.cpp, ZombiTunning.cpp (wave 4.2)
// Specified by docs/gameplay/zombies.md 3.1, docs/gameplay/zombie_types.md, docs/gameplay/flow/scripts.md 2 and
// (the death delegates) T84 of docs/deviations.md. Built with -ffp-contract=off.

namespace Rabbids {

namespace {

// Component classes of OBJ_MDFGet (docs/gameplay/flow/scripts.md 2)
constexpr i64 kMdfAi = 0x45;  // class 69 "AI": the object's AI instances (0x10259AE0)
constexpr i64 kMdfSoundKit = 0x16;  // the sound kit read through g_snk_Interface (a puppet's rank 1 is its voice kit)

// The perception's capacity bits, one per stimulus of the spawner's tuning (0x1023D390)
constexpr u32 kPerceptionVision = 0x100;  // m_Stimulus_vision
constexpr u32 kPerceptionAudition = 0x10;  // m_Stimulus_Audition
constexpr u32 kPerceptionSmell = 1;  // m_Stimulus_Smell
constexpr u32 kPerceptionFlashLight = 2;  // m_Stimulus_FlashLight
constexpr u32 kPerceptionLastKnown = 0x2000;  // m_Stimulus_LastKnownPosition

// [I] item type 0x219: the one spawn() (0x1023CF20) never gives to a zombie's loot, with -1; what it is is not traced
constexpr i32 kItemNeverGivenToLoot = 0x219;

// A constrained zombie stands this far below its constraint object's position, over m_ConstraintLength (0x1023D390)
constexpr f32 kConstraintDrop = 1.5f;

// The players' slots screamForce looks through (0x102DB660, max 4)
constexpr int kPlayerSlotCount = 4;

// The bytes of the SCR stock a method reads or fills (the stock is the script's argument block)
constexpr size_t kStockStatusWord = 0;  // Test_SpawnerTemplateStatusGet: m_Value
constexpr size_t kStockHealthRatioWord = 4;  // Test_ZombieHealthRatio: m_HealthRatio (word 1)
constexpr size_t kStockHealth = 0x14;  // Exec_ZombieInfoGet: the zombie's health (a float's bits)
constexpr size_t kStockZombieObject = 0x28;  // Exec_ZombieInfoGet: the zombie's object
constexpr size_t kStockPuppetObject = 0x2C;  // Exec_ZombieInfoGet: its puppet of kind 0's object

std::vector<AI_Spawner_Template*>& spawners() {
    static std::vector<AI_Spawner_Template*> instances;
    return instances;
}
}  // namespace

const std::vector<AI_Spawner_Template*>& AI_Spawner_Template::allInstances() { return spawners(); }

AI_Spawner_Template::~AI_Spawner_Template() {
    callbacksRemove();
    std::erase(spawners(), this);
}

AI_Spawner_Template::AI_Spawner_Template(const reflx::View& values) {
    // 0x1023C600 (status −1, no zombie, not a horde's nor a screamer's) and the reflected fields
    Tuning tuningFields(values, kClassName);
    m_DelaiBeforeActivation = tuningFields.readFloat("m_DelaiBeforeActivation");
    tuning_ = ZombiTunning::read(values.structField("zombi_type"));
    m_Save = tuningFields.readBool("m_Save");
    spawners().push_back(this);
}

void AI_Spawner_Template::reset() {
    // 0x1023DD80
    callbacksRemove();
    status_ = -1;
    zombieRef_ = nullptr;
    zombie_ = nullptr;
    timer_ = 0;
    screamer_ = false;
    perceptionPending_ = false;  // +0x178

    if (g_AIFunctionTable->OBJ_IsDuplicated(object) != 0) m_Save = false;  // its object's vt+0x84

    g_ai_EngineInterface->callbackRemove(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
}

void AI_Spawner_Template::init() {
    // 0x1023DC60
    self_ = g_AIFunctionTable->OBJ_ObjRefGet(object);

    for (auto& phase : tuning_.scriptedPhases) phase.trigger.bind(modifier);

    if (m_Save && object) {
        Universe* universe = Universe::instance();
        if (universe && universe->saves().spawnerDontRespawn(object->saveKeyGet())) {
            status_ = 2;  // saved `dontRespawn`: this template must not spawn again
        }
    }
}

OBJ* AI_Spawner_Template::zombieObject() const {
    return zombieRef_ ? g_AIFunctionTable->SCR_ObjRefResolve(zombieRef_) : nullptr;
}

BunnyActor* AI_Spawner_Template::liveZombie() const {
    // 0x1023CEF0
    if (status_ != 0) return nullptr;

    return zombieObject() && zombie_ ? zombie_ : nullptr;
}

void AI_Spawner_Template::coopSpawnProcess() {
    if (!coopSpawnAsked_) return;
    coopSpawnAsked_ = false;
    if (!zombieObject()) spawn();
    coopForced_ = ZombieLook{};
}

void AI_Spawner_Template::update(f32 dt) {
    // 0x1023DCB0 (its frame's parts, 0x10251910, are empty)
    const f32 timerAtStart = timer_;

    // Ours (co-op): a guest's zombies are the host's: this spawner makes one when the host's states name it (CoopLink)
    if (CoopLink::guest()) {
        coopSpawnProcess();

        if (0.0f <= timerAtStart) timer_ = timerAtStart + dt;
        post();
        return;
    }

    if (m_DelaiBeforeActivation <= timerAtStart) {
        EntityManager* entities = EntityManager::instance();

        // ([I] without an AI manager the DLL reads and writes address 0x30; never here)
        if (entities && !entities->locked()) {
            if (status_ == -1) {
                spawn();
                entities->lock();
            }

            timer_ = -1.0f;
            post();
            return;
        }
    }

    if (0.0f <= timerAtStart) timer_ = timerAtStart + dt;
    post();
}

OBJ* AI_Spawner_Template::spawn() {
    // 0x1023CF20
    CharactersCyclingManager* charactersCycling = CharactersCyclingManager::instance();
    OBJ* actorTemplate = tuning_.zombiActor ? g_ai_EngineInterface->objectGet(tuning_.zombiActor) : nullptr;
    if (!AIManager::instance() || !charactersCycling || !actorTemplate) return nullptr;

    OBJ* actorObject = nullptr;
    if (tuning_.zombieType == 0) {
        // (0x1023CF60..0x1023CF7E: the shape -1, the variant -1, the head 0, so one is picked)
        actorObject = charactersCycling->zombieMake(actorTemplate, tuning_.familySet, tuning_.outfit, -1, -1, 0,
                                                    coopForced_.known ? &coopForced_ : nullptr, &look_);
    } else {
        // 0x102BCC80: a special body, m_SpecialsZombies' for m_ZombieSpecialType
        // (docs/gameplay/zombie_types.md 2)
        actorObject = charactersCycling->specialMake(actorTemplate, tuning_.specialType,
                                                     coopForced_.known ? &coopForced_ : nullptr, &look_);
    }

    if (!actorObject) return nullptr;

    if (BunnyActor* bunny = instanceOf<BunnyActor>(actorObject)) {  // 0x10049490
        // +0xEDC = m_ItemPolicy; with 1 or 2, each item but −1 and 0x219 given to its loot
        // (0x10095380; docs/gameplay/loot.md 6)
        bunny->itemPolicySet(tuning_.itemPolicy);

        if (tuning_.itemPolicy == 2 || tuning_.itemPolicy == 1) {
            for (const ZombiTunning::Item& item : tuning_.items) {
                if (item.type != -1 && item.type != kItemNeverGivenToLoot) bunny->lootAdd(item.type, item.quantity);
            }
        }
    }

    Entity* entity = instanceOf<Entity>(actorObject);  // 0x1001AF10
    if (!entity) return actorObject;

    // (m_Door's spawn position, +0x160: no spawner has a door)
    if (EntityManager* entities = EntityManager::instance()) {
        // 0x102A70E0: the entity itself (duplicate false, count 1), no parameter, not a priority request
        entities->request(entity, false, 1, this, &readyCallback, 0, false);
    }

    return actorObject;
}

void AI_Spawner_Template::readyCallback(ai::Model* owner, Entity*, Entity* ready, i32) {
    static_cast<AI_Spawner_Template*>(owner)->ready(ready);
}

void AI_Spawner_Template::ready(Entity* entity) {
    // 0x1023D390
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    if (!aiTable.SCR_ObjRefResolve(self_)) {
        // the spawner is gone: the zombie destroyed
        if (entity) {
            zombie_ = dynamic_cast<BunnyActor*>(entity);  // (vt+0xAC)
            aiTable.OBJ_DestroyRequest(entity->object);
        }

        return;
    }

    // A delayed entity request can finish after a retry has already filled this slot.
    // Never overwrite the tracked actor and leave an unowned puppet in the level.
    if (!horde_ && CoopLink::guest() && zombieObject()) {
        if (entity && zombieObject() != entity->object) aiTable.OBJ_DestroyRequest(entity->object);
        return;
    }

    // The perception's capacity from the five stimuli (+0x88)
    u32 capacity = 0;
    if (tuning_.stimulusVision) capacity = kPerceptionVision;
    if (tuning_.stimulusAudition) capacity |= kPerceptionAudition;
    if (tuning_.stimulusSmell) capacity |= kPerceptionSmell;
    if (tuning_.stimulusFlashLight) capacity |= kPerceptionFlashLight;
    if (tuning_.stimulusLastKnown) capacity |= kPerceptionLastKnown;
    tuning_.perceptionCapacity = capacity;

    // The spawner's position and sight (a horde's: the entity's own position, sight (1, 0, 0)); a
    // constraint's object's position, m_ConstraintLength + 1.5 below ([I] none of the subway's)
    Gear::Vec3 sight = horde_ ? Gear::Vec3{1, 0, 0} : object->sightGet();
    Gear::Vec3 position = horde_ ? entity->object->posGet() : object->posGet();
    if (tuning_.constraint) {
        if (OBJ* constraintObject = g_ai_EngineInterface->levelObjectGet(tuning_.constraint)) {
            position = constraintObject->posGet();
            position.z = position.z - (tuning_.constraintLength + kConstraintDrop);
        }
    }

    // The entity spawned there, applied and rendered (vt+0x58 with 0x101; the network's message,
    // 0x100CABC0, and +0x18's vt+0x3C aren't mirrored: no network)
    entity->spawn(position, sight, true, true);
    zombie_ = dynamic_cast<BunnyActor*>(entity);  // vt+0xAC
    status_ = 0;
    zombieRef_ = aiTable.OBJ_ObjRefGet(entity->object);  // 0x1000B810
    if (zombie_ && zombieObject()) {
        if (screamer_) zombie_->screamerSpawnedSet();  // +0xD18
        zombie_->tuningTake(tuning_);  // 0x100994A0
    }

    // A spawner's own sound kit (5 spawners in the data: the Nightmare's pursuers, the Palace's grilles)
    // gives its bank 0's items to the voice kit (rank 1) of the zombie's puppet: slib::ai vt+0xF0 with
    // flags 1 (the spawner's non-empty items replace the zombie's)
    if (MDF* ownKit = aiTable.OBJ_MDFGet(object, kMdfSoundKit, 0)) {
        Puppet* firstPuppet = zombie_ && zombie_->puppet() ? zombie_->puppet()->puppetOfKind(0) : nullptr;
        MDF* voiceKit = firstPuppet ? aiTable.OBJ_MDFGet(firstPuppet->object, kMdfSoundKit, 1) : nullptr;
        if (voiceKit) {
            const SnkBank* ownBank = g_snk_Interface->kitBankGet(ownKit, 0);
            const SnkBank* voiceBank = g_snk_Interface->kitBankGet(voiceKit, 0);
            if (const SnkBank* merged = g_slib_ai->bankMerge(voiceBank, ownBank, 1))
                g_snk_Interface->kitBankSet(voiceKit, 0, merged);
        }
    }

    // The perception change a script asked for before the zombie was there (+0x178:
    // Exec_ChangeZombiPerception), given to it now (vt+0x150)
    if (perceptionPending_) {
        perceptionPending_ = false;
        if (BunnyActor* liveBunny = liveZombie()) {
            liveBunny->omniscientSet(m_VisionCapacity, m_DurationOnlyForOmniscient);
        }
    }

    // 0x1023D390 -> 0x1023D7F0: the same delegate handles death and object deletion.
    if (!horde_ && zombie_) {
        zombie_->deathCallbackAdd(this, &spawnedGone);
        g_ai_EngineInterface->callbackAdd(zombie_->modifier, ai::kCallbackBeforeDestroy, modifier, &spawnedGone);
        callbacksHooked_ = true;
    }
}

void AI_Spawner_Template::callbacksRemove() {
    // 0x1023DB70: unregister both sides while the spawned actor still exists.
    if (callbacksHooked_ && zombieObject() && zombie_) {
        zombie_->deathCallbackRemove(this, &spawnedGone);
        g_ai_EngineInterface->callbackRemove(zombie_->modifier, ai::kCallbackBeforeDestroy, modifier, &spawnedGone);
    }

    callbacksHooked_ = false;
}

void AI_Spawner_Template::beforeDestroy(ai::Model* owner) {
    static_cast<AI_Spawner_Template*>(owner)->callbacksRemove();
}

void AI_Spawner_Template::spawnedGone(ai::Model* owner) {
    // 0x1023D7B0: a death is recorded immediately, not when a later frame notices a missing body.
    auto& spawner = *static_cast<AI_Spawner_Template*>(owner);
    spawner.callbacksRemove();
    spawner.status_ = 1;
    spawner.zombie_ = nullptr;

    if (spawner.m_Save) {
        if (Universe* universe = Universe::instance()) {
            universe->saves().spawnerWrite(spawner.object->saveKeyGet(), true);
        }
    }
}

void AI_Spawner_Template::post() {
    // 0x1023DBF0
    if (status_ < 0) return;

    if (!zombieObject()) {
        status_ = 2;
        return;
    }

    if (zombie_ && zombie_->health() <= 0.0f) status_ = 1;  // (vt+0x180, reviving: never here)
}

// rabbids::AI_Spawner_Template's script methods (registration 0x1023DEF0): what the level scripts
// ask of a spawner and do to its zombie (docs/gameplay/zombies.md 3.1; docs/gameplay/flow/scripts.md
// 2). Each thunk (0x1023C390...) calls its body on the instance (+0x1C back to the class).
namespace {
// OBJ_MDFGet(object, 0x45, 0) and ai::EngineInterface vt+0x2C: the object's first AI instance
ai::Model* firstInstance(OBJ* object) {
    if (!object) return nullptr;

    MDF* aiModifier = g_AIFunctionTable->OBJ_MDFGet(object, kMdfAi, 0);
    return aiModifier ? g_ai_EngineInterface->modelGet(aiModifier) : nullptr;
}

// DAT_10389DA0: a command as its constructor makes it (0x1000CBA0, the DLL's static initializer
// 0x103066C0)
const EntityCommand& noCommand() {
    static const EntityCommand command{};
    return command;
}
}  // namespace

void AI_Spawner_Template::perceptionChange(i32 mode, f32 duration) {
    // 0x1023CA30
    if (BunnyActor* liveBunny = liveZombie()) {
        liveBunny->omniscientSet(mode, duration);  // vt+0x150
        return;
    }

    perceptionPending_ = true;
    m_VisionCapacity = mode;
    m_DurationOnlyForOmniscient = duration;
}

bool AI_Spawner_Template::statusIs(i32 value) {
    // 0x1023D8F0
    post();  // 0x1023DBF0
    return status_ == value || (value == 1 && status_ == 2);
}

bool AI_Spawner_Template::jammerDeathFinished() const {
    // 0x1023D870: spawned (status not −1) and its zombie gone: the reference not resolving, no
    // zombie (+0x14C), or her death handled (+0xCC3)
    return status_ != -1 && (!zombieObject() || !zombie_ || zombie_->jammerDeathHandled());
}

bool AI_Spawner_Template::zombieRemove() {
    // 0x1023CCF0
    OBJ* zombieObj = zombieObject();
    if (!zombieObj) return false;

    g_AIFunctionTable->OBJ_DestroyRequest(zombieObj);

    return true;
}

bool AI_Spawner_Template::sleeperWake() {
    // 0x1023CDF0 (an instance that isn't a zombie: [I] C++'s class test; the DLL calls 0x100963E0 on
    // whatever the first instance is, always a BunnyActor in the data's zombies)
    auto* bunny = dynamic_cast<BunnyActor*>(firstInstance(zombieObject()));
    return bunny && bunny->sleeperWake();
}

bool AI_Spawner_Template::zombieHasTarget() const {
    // 0x1023D960: status not −1, the reference resolving, +0x14C, then 0x10096700 (the brain's +0x5C,
    // a new reference released after the test) resolving
    if (status_ == -1 || !zombieObject() || !zombie_) return false;

    const BunnyController* controller = zombie_->controller();
    OBJRef* targetRef = controller ? controller->targetRef() : nullptr;

    return targetRef && g_AIFunctionTable->SCR_ObjRefResolve(targetRef);
}

bool AI_Spawner_Template::screamForce() {
    // 0x1023CD30: his attacker (+0x410) the first live player's actor's object (0x102DB660, max 4;
    // its +0x44's +0x1C), none for an actor-less one, and the scream forced (+0xCED)
    BunnyActor* bunny = liveZombie();
    if (!bunny || !bunny->screamer()) return false;  // +0xCEC

    PlayerManager* playerManager = PlayerManager::instance();
    Player* firstPlayer = nullptr;
    for (int i = 0; playerManager && i < kPlayerSlotCount && !firstPlayer; i++) {
        Player* player = playerManager->slot(i);
        if (player && player->state == 0 && player->actor) firstPlayer = player;  // 0x1019A080
    }

    if (!firstPlayer) return false;

    OBJ* playerObject = firstPlayer->actor->object;
    bunny->screamForcedSet(playerObject ? g_AIFunctionTable->OBJ_ObjRefGet(playerObject) : nullptr);

    return true;
}

void AI_Spawner_Template::animationPlay(i32 generic) {
    // 0x1023CC20: behaviour 0x51 (0x1023BFD0: the table's factory, else a generic action of that id,
    // vt 0x103242A4) set to the generic action until it ends (0x10263860(generic, −1, DAT_10389DA0,
    // 0, 1, 0)), started directly (0x10253F60), the handle let go (0x10024360)
    auto* actor = dynamic_cast<Actor*>(firstInstance(zombieObject()));
    if (!actor) return;

    std::unique_ptr<BehaviourGenericAction> action;
    std::unique_ptr<Behaviour> made = actor->behaviourTable().create(kBehaviourGeneric51);
    if (auto* madeGeneric = dynamic_cast<BehaviourGenericAction*>(made.get())) {
        made.release();
        action.reset(madeGeneric);
    } else {
        action = std::make_unique<BehaviourGenericAction>(kBehaviourGeneric51);
    }

    action->configure(generic, -1, noCommand(), false, true, 0.0f);
    BehaviourHandle handle;
    actor->startDirect(handle, std::move(action));
    handle.release();
}

bool AI_Spawner_Template::zombieHealthAtMost(i32 ratio) const {
    // 0x1023DA30 {m_HealthRatio}: spawned (status not -1), the zombie's reference resolving and its zombie
    // (+0x14C): its health over its maximum (0x10255200(0), 0x10255240(0)) in percent, at most `ratio`
    // (an integer converted to a float, then <=)
    if (status_ == -1 || !zombieObject() || !zombie_) return false;

    return zombie_->healthOf(false) / zombie_->maxHealth() * 100.0f <= f32(ratio);
}

void AI_Spawner_Template::headShot() {
    // 0x1023CAE0: with its zombie's object resolving and a first AI instance (an actor), behaviour 7
    // (the table's factory, else a bare hit reaction, vtable 0x103464F4: the same choice as 0x10092E50)
    // initialised by 0x102626A0 as the sniper's forced head hit (2000 damage, impulse 10, no kill flag,
    // animate) at the actor's eye (vt+0x5C), along the opposite of its object's sight (vt+0x2C
    // negated), started directly (0x10253F60), the handle let go (0x10024360)
    OBJ* zombieObj = zombieObject();
    if (!zombieObj) return;

    auto* actor = dynamic_cast<Actor*>(firstInstance(zombieObj));
    if (!actor) return;

    const Gear::Vec3 sight = actor->object->sightGet();
    const Gear::Vec3 direction{-sight.x, -sight.y, -sight.z};
    auto hit = actor->behaviourTable().create(kBehaviourHitReaction);

    if (!dynamic_cast<BehaviourHitReaction*>(hit.get())) hit = std::make_unique<BehaviourHitReaction>();

    static_cast<BehaviourHitReaction&>(*hit).initSniperHit(actor->eye(), direction);
    BehaviourHandle handle;
    actor->startDirect(handle, std::move(hit));
    handle.release();
}

namespace {
AI_Spawner_Template* spawner(ai::Model* instance) { return dynamic_cast<AI_Spawner_Template*>(instance); }

i32 changePerception(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_ChangeZombiPerception (0x1023C390 -> 0x1023CA30) {m_VisionCapacity, m_DurationOnlyForOmniscient}: 0
    AI_Spawner_Template* self = spawner(instance);
    const reflx::View* view = methodParams(params);
    if (self && view) {
        self->perceptionChange(view->i32Field("m_VisionCapacity").value_or(0),
                               view->f32Field("m_DurationOnlyForOmniscient").value_or(0.0f));
    }

    return 0;
}

i32 statusGet(ai::Model* instance, const reflx::MethodParams* params) {
    // Test_SpawnerTemplateStatusGet (0x1023C540 -> 0x1023D8F0) {m_Value}; the SCR stock's word 0
    AI_Spawner_Template* self = spawner(instance);
    if (const auto stock = methodStock(params); !stock.empty()) {
        return self && self->statusIs(i32(stockWord(stock, kStockStatusWord))) ? 1 : 0;
    }

    const reflx::View* view = methodParams(params);

    return self && view && self->statusIs(view->i32Field("m_Value").value_or(0)) ? 1 : 0;
}

i32 hasTarget(ai::Model* instance, const reflx::MethodParams* params) {
    // Test_ZombieHasTarget (0x1023C570 -> 0x1023D960) {m_Invert}
    AI_Spawner_Template* self = spawner(instance);
    const reflx::View* view = methodParams(params);
    if (!self || !view) return 0;

    const bool has = self->zombieHasTarget();
    const bool invert = view->boolField("m_Invert").value_or(false);
    const bool result = invert ? !has : has;

    return result ? 1 : 0;
}

i32 jammerDeathIsFinished(ai::Model* instance, const reflx::MethodParams*) {
    // Test_JammerDeathIsFinsihed (0x1023C4E0 -> 0x1023D870)
    AI_Spawner_Template* self = spawner(instance);
    return self && self->jammerDeathFinished() ? 1 : 0;
}

i32 jammerHasBeenScanned(ai::Model* instance, const reflx::MethodParams*) {
    // Test_JammerHasBeenScanned (0x1023C510 -> 0x1023D8B0): spawned (status not −1), its zombie's
    // object resolving and its zombie (+0x14C) with her scare by the scanner done (+0xCC1, the BOUH's
    // 0x10262D80)
    AI_Spawner_Template* self = spawner(instance);
    if (!self || self->status() == -1 || !self->zombieObject() || !self->zombie()) return 0;

    return self->zombie()->jammerFinished() ? 1 : 0;
}

i32 zombieScanState(ai::Model* instance, const reflx::MethodParams* params) {
    // Test_ZombieScanState (0x1023C5D0 -> 0x1023DAE0) {m_ScanType}: spawned, its zombie's object
    // resolving, its zombie and the scanner pickable of its zombie's object (0x1001B0F0) in the state
    // m_ScanType (+0xC8)
    AI_Spawner_Template* self = spawner(instance);
    const reflx::View* view = methodParams(params);
    if (!self || !view || self->status() == -1 || !self->zombieObject() || !self->zombie()) return 0;

    const ScannerPickable* pickable = instanceOf<ScannerPickable>(self->zombie()->object);

    return pickable && pickable->state() == view->i32Field("m_ScanType").value_or(0) ? 1 : 0;
}

i32 zombieInfoGet(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_ZombieInfoGet (0x1023C4B0 -> 0x1023CE50): the SCR stock only (the trigger's view leaves
    // it alone); always 0. Its +0x14 and +0x28 cleared; with the zombie's object (+0x148 resolving),
    // the object at +0x28, then its rabbids::Actor (0x10090330): its puppet of kind 0's object
    // (+0xBC, vt+0x94(0), +0x1C) at +0x2C when there is one (+0x2C left as it was otherwise) and its
    // health (0x10255200(0)) at +0x14
    AI_Spawner_Template* self = spawner(instance);
    const auto stock = methodStockOut(params);
    if (stock.empty()) return 0;

    stockWordSet(stock, kStockHealth, 0);
    stockWordSet(stock, kStockZombieObject, 0);

    OBJ* zombieObj = self ? self->zombieObject() : nullptr;
    if (!zombieObj) return 0;

    stockObjectSet(stock, kStockZombieObject, zombieObj);

    if (Actor* actor = instanceOf<Actor>(zombieObj)) {
        if (Puppet* puppet = actor->puppet() ? actor->puppet()->puppetOfKind(0) : nullptr)
            stockObjectSet(stock, kStockPuppetObject, puppet->object);

        const f32 health = actor->healthOf(false);
        u32 healthBits = 0;
        std::memcpy(&healthBits, &health, sizeof(healthBits));
        stockWordSet(stock, kStockHealth, healthBits);
    }

    return 0;
}

i32 zombieHealthRatio(ai::Model* instance, const reflx::MethodParams* params) {
    // Test_ZombieHealthRatio (0x1023C5A0 -> 0x1023DA30) {m_HealthRatio}: the SCR stock's word 1, else the
    // trigger's struct (0x1023C020); 0 without parameters
    AI_Spawner_Template* self = spawner(instance);
    if (!self) return 0;

    if (const auto stock = methodStock(params); !stock.empty()) {
        return self->zombieHealthAtMost(i32(stockWord(stock, kStockHealthRatioWord))) ? 1 : 0;
    }

    const reflx::View* view = methodParams(params);

    return view && self->zombieHealthAtMost(view->i32Field("m_HealthRatio").value_or(0)) ? 1 : 0;
}

i32 doHeadShot(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_DoHeadShot (0x1023C3C0 -> 0x1023CAE0): 1 whether or not there was a zombie to hit
    if (AI_Spawner_Template* self = spawner(instance)) self->headShot();

    return 1;
}

i32 removeZombie(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_RemoveSpawnedZombie (0x1023C420 -> 0x1023CCF0)
    AI_Spawner_Template* self = spawner(instance);
    return self && self->zombieRemove() ? 1 : 0;
}

i32 wakeUpSleeper(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_WakeUpSleeper (0x1023C480 -> 0x1023CDF0)
    AI_Spawner_Template* self = spawner(instance);
    return self && self->sleeperWake() ? 1 : 0;
}

i32 playAnimation(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_PlayAnimation (0x1023C3F0 -> 0x1023CC20) {m_Anim}: 1
    AI_Spawner_Template* self = spawner(instance);
    const reflx::View* view = methodParams(params);
    if (!self || !view) return 0;

    self->animationPlay(view->i32Field("m_Anim").value_or(0));

    return 1;
}

i32 forceScream(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_Screamer_ForceScream (0x1023C450 -> 0x1023CD30)
    AI_Spawner_Template* self = spawner(instance);
    return self && self->screamForce() ? 1 : 0;
}

// The registration's order (0x1023DEF0), of the mirrored ones
// Columns: the method's name, its hash and unused word (0: not set here), the native
reflx::Method g_methods[] = {
    {"Test_JammerDeathIsFinsihed", 0, 0, &jammerDeathIsFinished},
    {"Test_JammerHasBeenScanned", 0, 0, &jammerHasBeenScanned},  // 0x1023C510
    {"Test_ZombieScanState", 0, 0, &zombieScanState},  // 0x1023C5D0
    {"Test_ZombieHealthRatio", 0, 0, &zombieHealthRatio},  // 0x1023C5A0
    {"Test_SpawnerTemplateStatusGet", 0, 0, &statusGet},
    {"Test_ZombieHasTarget", 0, 0, &hasTarget},
    {"Exec_RemoveSpawnedZombie", 0, 0, &removeZombie},
    {"Exec_ChangeZombiPerception", 0, 0, &changePerception},
    {"Exec_WakeUpSleeper", 0, 0, &wakeUpSleeper},
    {"Exec_ZombieInfoGet", 0, 0, &zombieInfoGet},
    {"Exec_DoHeadShot", 0, 0, &doHeadShot},  // 0x1023C3C0
    {"Exec_PlayAnimation", 0, 0, &playAnimation},
    {"Exec_Screamer_ForceScream", 0, 0, &forceScream},
};
}  // namespace

void AI_Spawner_Template::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

ZombiTunning ZombiTunning::read(const reflx::View& values) {
    // registration 0x1023EBD0's fields (the class defaults' values when the instance hasn't any)
    ZombiTunning tuning;
    tuning.speedCategory = values.i32Field("m_SpeedCategory").value_or(0);
    tuning.radarJammer = values.i32Field("m_RadarJammer_Enabled").value_or(0) != 0;
    tuning.jammerType = values.i32Field("m_JammerType").value_or(kDefaultJammerType);
    tuning.jamRadius = values.f32Field("m_JamRadius").value_or(0.0f);

    for (size_t i = 0, count = values.arraySize("m_JammerTeleportPoints"); i < count; i++) {
        if (auto key = values.keyElement("m_JammerTeleportPoints", i)) tuning.jammerTeleportPoints.push_back(*key);
    }

    tuning.jammerNeedBooh = values.boolField("m_Jammer_NeedBooh").value_or(false);
    tuning.sleeperWakeDistance = values.f32Field("m_sleeper_distance_reveil").value_or(0.0f);
    tuning.roamingRadius = values.f32Field("m_RoamingRadius").value_or(0.0f);
    tuning.stance = values.i32Field("Stance").value_or(0);
    tuning.animation = values.i32Field("Animation").value_or(-1);
    tuning.ragdoll = values.boolField("m_Ragdoll").value_or(false);
    tuning.scriptedPhase = values.i32Field("m_ScriptedPhase").value_or(0);

    for (size_t i = 0, count = values.arraySize("m_SciptedPhasesList"); i < count; i++) {
        const reflx::View phaseValues = values.element("m_SciptedPhasesList", i);
        ScriptedPhase phase;
        phase.destination = phaseValues.keyField("m_Move_DestObj").value_or(0);
        phase.stance = phaseValues.i32Field("m_stance").value_or(-1);
        phase.animation = phaseValues.i32Field("m_Wait_Anim").value_or(-1);
        phase.checkAtDestination = phaseValues.boolField("m_Trigger_CheckAtDestination").value_or(false);
        phase.trigger = ai::Trigger(phaseValues.structField("m_Trigger_ToCheck"));
        phase.cutAnimOnHit = phaseValues.boolField("m_Phase_CutAnimOnHit").value_or(false);
        phase.ragdoll = phaseValues.boolField("m_Ragdoll").value_or(false);
        tuning.scriptedPhases.push_back(std::move(phase));
    }

    tuning.scriptedPhaseMode = values.i32Field("m_ScriptedPhaseMode").value_or(0);
    tuning.omniscient = values.i32Field("Omniscient").value_or(0);
    tuning.perceptionCapacity = values.u32Field("m_PerceptionCapacity").value_or(0);
    tuning.stimulusVision = values.boolField("m_Stimulus_vision").value_or(true);
    tuning.stimulusAudition = values.boolField("m_Stimulus_Audition").value_or(true);
    tuning.stimulusSmell = values.boolField("m_Stimulus_Smell").value_or(true);
    tuning.stimulusFlashLight = values.boolField("m_Stimulus_FlashLight").value_or(true);
    tuning.stimulusLastKnown = values.boolField("m_Stimulus_LastKnownPosition").value_or(true);
    tuning.spitter = values.i32Field("m_Spitter").value_or(0) != 0;
    tuning.explosif = values.i32Field("m_Explosif").value_or(0) != 0;
    tuning.tank = values.i32Field("m_Tank").value_or(0) != 0;
    tuning.weakPoint = values.i32Field("m_WeakPoint").value_or(0);
    tuning.armored = values.i32Field("m_Armored").value_or(0) != 0;
    tuning.armoredWithHelmet = values.boolField("m_Armored_WithHelmet").value_or(true);
    tuning.evolved = values.i32Field("m_Evolved").value_or(0) != 0;
    tuning.superZombie = values.i32Field("m_SuperZombie").value_or(0) != 0;
    tuning.stuckZombie = values.i32Field("m_StuckZombie").value_or(0) != 0;
    tuning.stuckType = values.i32Field("m_StuckZombie_Type").value_or(0);
    tuning.screamer = values.i32Field("m_Screamer").value_or(0) != 0;

    for (size_t i = 0, count = values.arraySize("m_ScreamerListToSpawn"); i < count; i++) {
        if (auto key = values.keyElement("m_ScreamerListToSpawn", i)) tuning.screamerList.push_back(*key);
    }

    tuning.screamerMax = values.u32Field("m_Screamer_MaxNbZombie").value_or(kDefaultScreamerMax);
    tuning.doctor = values.boolField("m_bIsDoctor").value_or(false);
    tuning.constraint = values.keyField("m_Constraint").value_or(0);
    tuning.constraintLength = values.f32Field("m_ConstraintLength").value_or(1.0f);
    tuning.ignoreSecto = values.boolField("m_IgnoreSecto").value_or(false);
    tuning.keepCadaver = values.boolField("m_KeepCadaver").value_or(false);
    tuning.door = values.keyField("m_Door").value_or(0);
    tuning.zombiActor = values.keyField("m_ZombiActor").value_or(0);
    tuning.zombieType = values.i32Field("m_ZombieType").value_or(0);
    tuning.outfit = values.structField("m_Template").i32Field("m_value").value_or(0);

    for (size_t i = 0, count = values.arraySize("m_FamilySet"); i < count; i++) {
        if (auto family = values.keyElement("m_FamilySet", i)) tuning.familySet.push_back(i32(*family));
    }

    tuning.specialType = values.i32Field("m_ZombieSpecialType").value_or(kDefaultSpecialType);
    tuning.itemPolicy = values.i32Field("m_ItemPolicy").value_or(0);

    for (size_t i = 0, count = values.arraySize("m_Items"); i < count; i++) {
        const reflx::View itemValues = values.element("m_Items", i);
        tuning.items.push_back(
            {itemValues.i32Field("m_Type").value_or(0), itemValues.i32Field("m_Quantity").value_or(0)});
    }

    tuning.virucidePolicy = values.i32Field("m_VirucidePolicy").value_or(0);
    tuning.removeFromMusicSystem = values.boolField("m_removeFromMusicSystem").value_or(false);
    tuning.offset = values.vec3Field("m_Offset").value_or(Gear::Vec3{});

    return tuning;
}

}  // namespace Rabbids
