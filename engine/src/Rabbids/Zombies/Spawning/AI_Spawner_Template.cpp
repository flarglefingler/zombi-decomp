#include "Rabbids/Zombies/Spawning/AI_Spawner_Template.h"

#include <cstring>

#include "Abi/SLibAi.h"
#include "Abi/SnkInterface.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"
#include "Rabbids/Zombies/BunnyController/BunnyController.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/methods.h"

// AI_Spawner_Template (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ai_spawner_template.cpp            (no class of its own)
//   ai_spawner_template_methods.cpp    (no class of its own)
//   ZombiTunning.cpp                   (no class of its own)

namespace Rabbids {

namespace {
std::vector<AI_Spawner_Template*>& spawners() {
    static std::vector<AI_Spawner_Template*> s;
    return s;
}
}  // namespace

const std::vector<AI_Spawner_Template*>& AI_Spawner_Template::allInstances() { return spawners(); }

AI_Spawner_Template::~AI_Spawner_Template() {
    callbacksRemove();
    std::erase(spawners(), this);
}

AI_Spawner_Template::AI_Spawner_Template(const reflx::View& values) {
    // 0x1023C600 (status −1, no zombie, not a horde's nor a screamer's) and the reflected fields
    Tuning t(values, kClassName);
    m_DelaiBeforeActivation = t.f("m_DelaiBeforeActivation");
    tuning_ = ZombiTunning::read(values.structField("zombi_type"));
    m_Save = t.b("m_Save");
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
    if (m_Save && object)
        if (Universe* u = Universe::instance(); u && u->saves().spawnerDontRespawn(object->saveKeyGet()))
            status_ = 2;  // saved `dontRespawn`: this template must not spawn again
}

OBJ* AI_Spawner_Template::zombieObject() const {
    return zombieRef_ ? g_AIFunctionTable->SCR_ObjRefResolve(zombieRef_) : nullptr;
}

BunnyActor* AI_Spawner_Template::liveZombie() const {
    // 0x1023CEF0
    if (status_ != 0) return nullptr;
    return zombieObject() && zombie_ ? zombie_ : nullptr;
}

void AI_Spawner_Template::update(f32 dt) {
    // 0x1023DCB0 (its frame's parts, 0x10251910, are empty)
    const f32 t = timer_;
    if (m_DelaiBeforeActivation <= t) {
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

    if (0.0f <= t) timer_ = t + dt;
    post();
}

OBJ* AI_Spawner_Template::spawn() {
    // 0x1023CF20
    CharactersCyclingManager* ccm = CharactersCyclingManager::instance();
    OBJ* actorTemplate = tuning_.zombiActor ? g_ai_EngineInterface->objectGet(tuning_.zombiActor) : nullptr;
    if (!AIManager::instance() || !ccm || !actorTemplate) return nullptr;
    OBJ* actorObject = nullptr;
    if (tuning_.zombieType == 0) {
        // (0x1023CF60..0x1023CF7E: the shape -1, the variant -1, the head 0, so one is picked)
        actorObject = ccm->zombieMake(actorTemplate, tuning_.familySet, tuning_.outfit, -1, -1, 0);
    } else {
        // 0x102BCC80: a special body, m_SpecialsZombies' for m_ZombieSpecialType
        // (docs/gameplay/zombie_types.md 2)
        actorObject = ccm->specialMake(actorTemplate, tuning_.specialType);
    }

    if (!actorObject) return nullptr;
    if (BunnyActor* bunny = instanceOf<BunnyActor>(actorObject)) {  // 0x10049490
        // +0xEDC = m_ItemPolicy; with 1 or 2, each item but −1 and 0x219 given to its loot
        // (0x10095380; docs/gameplay/loot.md 6)
        bunny->itemPolicySet(tuning_.itemPolicy);
        if (tuning_.itemPolicy == 2 || tuning_.itemPolicy == 1)
            for (const ZombiTunning::Item& it : tuning_.items)
                if (it.type != -1 && it.type != 0x219) bunny->lootAdd(it.type, it.quantity);
    }

    Entity* entity = instanceOf<Entity>(actorObject);  // 0x1001AF10
    if (!entity) return actorObject;

    // (m_Door's spawn position, +0x160: no spawner has a door)
    if (EntityManager* entities = EntityManager::instance())
        entities->request(entity, false, 1, this, &readyCallback, 0, false);  // 0x102A70E0
    return actorObject;
}

void AI_Spawner_Template::readyCallback(ai::Model* owner, Entity*, Entity* ready, i32) {
    static_cast<AI_Spawner_Template*>(owner)->ready(ready);
}

void AI_Spawner_Template::ready(Entity* entity) {
    // 0x1023D390
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!ai.SCR_ObjRefResolve(self_)) {
        // the spawner is gone: the zombie destroyed
        if (entity) {
            zombie_ = dynamic_cast<BunnyActor*>(entity);  // (vt+0xAC)
            ai.OBJ_DestroyRequest(entity->object);
        }

        return;
    }

    // The perception's capacity from the five stimuli (+0x88)
    u32 capacity = 0;
    if (tuning_.stimulusVision) capacity = 0x100;
    if (tuning_.stimulusAudition) capacity |= 0x10;
    if (tuning_.stimulusSmell) capacity |= 1;
    if (tuning_.stimulusFlashLight) capacity |= 2;
    if (tuning_.stimulusLastKnown) capacity |= 0x2000;
    tuning_.perceptionCapacity = capacity;

    // The spawner's position and sight (a horde's: the entity's own position, sight (1, 0, 0)); a
    // constraint's object's position, m_ConstraintLength + 1.5 below ([I] none of the subway's)
    Gear::Vec3 sight = horde_ ? Gear::Vec3{1, 0, 0} : object->sightGet();
    Gear::Vec3 pos = horde_ ? entity->object->posGet() : object->posGet();
    if (tuning_.constraint) {
        if (OBJ* c = g_ai_EngineInterface->levelObjectGet(tuning_.constraint)) {
            pos = c->posGet();
            pos.z = pos.z - (tuning_.constraintLength + 1.5f);
        }
    }

    // The entity spawned there, applied and rendered (vt+0x58 with 0x101; the network's message,
    // 0x100CABC0, and +0x18's vt+0x3C aren't mirrored: no network)
    entity->spawn(pos, sight, true, true);
    zombie_ = dynamic_cast<BunnyActor*>(entity);  // vt+0xAC
    status_ = 0;
    zombieRef_ = ai.OBJ_ObjRefGet(entity->object);  // 0x1000B810
    if (zombie_ && zombieObject()) {
        if (screamer_) zombie_->screamerSpawnedSet();  // +0xD18
        zombie_->tuningTake(tuning_);                   // 0x100994A0
    }

    // A spawner's own sound kit (5 spawners in the data: the Nightmare's pursuers, the Palace's grilles)
    // gives its bank 0's items to the voice kit (rank 1) of the zombie's puppet: slib::ai vt+0xF0 with
    // flags 1 (the spawner's non-empty items replace the zombie's)
    if (MDF* ownKit = ai.OBJ_MDFGet(object, 0x16, 0)) {
        Puppet* first = zombie_ && zombie_->puppet() ? zombie_->puppet()->puppetOfKind(0) : nullptr;
        MDF* voiceKit = first ? ai.OBJ_MDFGet(first->object, 0x16, 1) : nullptr;
        if (voiceKit) {
            const SnkBank* own = g_snk_Interface->kitBankGet(ownKit, 0);
            const SnkBank* voice = g_snk_Interface->kitBankGet(voiceKit, 0);
            if (const SnkBank* merged = g_slib_ai->bankMerge(voice, own, 1))
                g_snk_Interface->kitBankSet(voiceKit, 0, merged);
        }
    }

    // The perception change a script asked for before the zombie was there (+0x178:
    // Exec_ChangeZombiPerception), given to it now (vt+0x150)
    if (perceptionPending_) {
        perceptionPending_ = false;
        if (BunnyActor* z = liveZombie()) z->omniscientSet(m_VisionCapacity, m_DurationOnlyForOmniscient);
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
    if (spawner.m_Save)
        if (Universe* universe = Universe::instance())
            universe->saves().spawnerWrite(spawner.object->saveKeyGet(), true);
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
ai::Model* firstInstance(OBJ* o) {
    if (!o) return nullptr;
    MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, 0);
    return m ? g_ai_EngineInterface->modelGet(m) : nullptr;
}

// DAT_10389DA0: a command as its constructor makes it (0x1000CBA0, the DLL's static initializer
// 0x103066C0)
const EntityCommand& noCommand() {
    static const EntityCommand c{};
    return c;
}
}  // namespace

void AI_Spawner_Template::perceptionChange(i32 mode, f32 duration) {
    // 0x1023CA30
    if (BunnyActor* z = liveZombie()) {
        z->omniscientSet(mode, duration);  // vt+0x150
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
    OBJ* o = zombieObject();
    if (!o) return false;
    g_AIFunctionTable->OBJ_DestroyRequest(o);

    return true;
}

bool AI_Spawner_Template::sleeperWake() {
    // 0x1023CDF0 (an instance that isn't a zombie: [I] C++'s class test; the DLL calls 0x100963E0 on
    // whatever the first instance is, always a BunnyActor in the data's zombies)
    auto* z = dynamic_cast<BunnyActor*>(firstInstance(zombieObject()));
    return z && z->sleeperWake();
}

bool AI_Spawner_Template::zombieHasTarget() const {
    // 0x1023D960: status not −1, the reference resolving, +0x14C, then 0x10096700 (the brain's +0x5C,
    // a new reference released after the test) resolving
    if (status_ == -1 || !zombieObject() || !zombie_) return false;
    const BunnyController* c = zombie_->controller();
    OBJRef* t = c ? c->targetRef() : nullptr;

    return t && g_AIFunctionTable->SCR_ObjRefResolve(t);
}

bool AI_Spawner_Template::screamForce() {
    // 0x1023CD30: his attacker (+0x410) the first live player's actor's object (0x102DB660, max 4;
    // its +0x44's +0x1C), none for an actor-less one, and the scream forced (+0xCED)
    BunnyActor* z = liveZombie();
    if (!z || !z->screamer()) return false;  // +0xCEC
    PlayerManager* pm = PlayerManager::instance();
    Player* first = nullptr;
    for (int i = 0; pm && i < 4 && !first; i++)
        if (Player* p = pm->slot(i); p && p->state == 0 && p->actor) first = p;  // 0x1019A080
    if (!first) return false;
    z->screamForcedSet(first->actor->object ? g_AIFunctionTable->OBJ_ObjRefGet(first->actor->object) : nullptr);

    return true;
}

void AI_Spawner_Template::animationPlay(i32 generic) {
    // 0x1023CC20: behaviour 0x51 (0x1023BFD0: the table's factory, else a generic action of that id,
    // vt 0x103242A4) set to the generic action until it ends (0x10263860(generic, −1, DAT_10389DA0,
    // 0, 1, 0)), started directly (0x10253F60), the handle let go (0x10024360)
    auto* a = dynamic_cast<Actor*>(firstInstance(zombieObject()));
    if (!a) return;
    std::unique_ptr<BehaviourGenericAction> b;
    std::unique_ptr<Behaviour> made = a->behaviourTable().create(0x51);
    if (auto* g = dynamic_cast<BehaviourGenericAction*>(made.get())) {
        made.release();
        b.reset(g);
    } else {
        b = std::make_unique<BehaviourGenericAction>(0x51);
    }

    b->configure(generic, -1, noCommand(), false, true, 0.0f);
    BehaviourHandle h;
    a->startDirect(h, std::move(b));
    h.release();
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
    OBJ* o = zombieObject();
    if (!o) return;
    auto* a = dynamic_cast<Actor*>(firstInstance(o));
    if (!a) return;
    const Gear::Vec3 sight = a->object->sightGet();
    const Gear::Vec3 direction{-sight.x, -sight.y, -sight.z};
    auto hit = a->behaviourTable().create(7);

    if (!dynamic_cast<BehaviourHitReaction*>(hit.get())) hit = std::make_unique<BehaviourHitReaction>();
    static_cast<BehaviourHitReaction&>(*hit).initSniperHit(a->eye(), direction);
    BehaviourHandle handle;
    a->startDirect(handle, std::move(hit));
    handle.release();
}

namespace {
AI_Spawner_Template* spawner(ai::Model* instance) { return dynamic_cast<AI_Spawner_Template*>(instance); }

i32 changePerception(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_ChangeZombiPerception (0x1023C390 -> 0x1023CA30) {m_VisionCapacity, m_DurationOnlyForOmniscient}: 0
    AI_Spawner_Template* s = spawner(instance);
    const reflx::View* v = methodParams(p);
    if (s && v)
        s->perceptionChange(v->i32Field("m_VisionCapacity").value_or(0),
                            v->f32Field("m_DurationOnlyForOmniscient").value_or(0.0f));

    return 0;
}

i32 statusGet(ai::Model* instance, const reflx::MethodParams* p) {
    // Test_SpawnerTemplateStatusGet (0x1023C540 -> 0x1023D8F0) {m_Value}; the SCR stock's word 0
    AI_Spawner_Template* s = spawner(instance);
    if (const auto stock = methodStock(p); !stock.empty()) return s && s->statusIs(i32(stockWord(stock, 0))) ? 1 : 0;
    const reflx::View* v = methodParams(p);

    return s && v && s->statusIs(v->i32Field("m_Value").value_or(0)) ? 1 : 0;
}

i32 hasTarget(ai::Model* instance, const reflx::MethodParams* p) {
    // Test_ZombieHasTarget (0x1023C570 -> 0x1023D960) {m_Invert}
    AI_Spawner_Template* s = spawner(instance);
    const reflx::View* v = methodParams(p);
    if (!s || !v) return 0;
    const bool has = s->zombieHasTarget();

    return (v->boolField("m_Invert").value_or(false) ? !has : has) ? 1 : 0;
}

i32 jammerDeathIsFinished(ai::Model* instance, const reflx::MethodParams*) {
    // Test_JammerDeathIsFinsihed (0x1023C4E0 -> 0x1023D870)
    AI_Spawner_Template* s = spawner(instance);
    return s && s->jammerDeathFinished() ? 1 : 0;
}

i32 jammerHasBeenScanned(ai::Model* instance, const reflx::MethodParams*) {
    // Test_JammerHasBeenScanned (0x1023C510 -> 0x1023D8B0): spawned (status not −1), its zombie's
    // object resolving and its zombie (+0x14C) with her scare by the scanner done (+0xCC1, the BOUH's
    // 0x10262D80)
    AI_Spawner_Template* s = spawner(instance);
    if (!s || s->status() == -1 || !s->zombieObject() || !s->zombie()) return 0;

    return s->zombie()->jammerFinished() ? 1 : 0;
}

i32 zombieScanState(ai::Model* instance, const reflx::MethodParams* p) {
    // Test_ZombieScanState (0x1023C5D0 -> 0x1023DAE0) {m_ScanType}: spawned, its zombie's object
    // resolving, its zombie and the scanner pickable of its zombie's object (0x1001B0F0) in the state
    // m_ScanType (+0xC8)
    AI_Spawner_Template* s = spawner(instance);
    const reflx::View* v = methodParams(p);
    if (!s || !v || s->status() == -1 || !s->zombieObject() || !s->zombie()) return 0;
    const ScannerPickable* pickable = instanceOf<ScannerPickable>(s->zombie()->object);

    return pickable && pickable->state() == v->i32Field("m_ScanType").value_or(0) ? 1 : 0;
}

i32 zombieInfoGet(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_ZombieInfoGet (0x1023C4B0 -> 0x1023CE50): the SCR stock only (the trigger's view leaves
    // it alone); always 0. Its +0x14 and +0x28 cleared; with the zombie's object (+0x148 resolving),
    // the object at +0x28, then its rabbids::Actor (0x10090330): its puppet of kind 0's object
    // (+0xBC, vt+0x94(0), +0x1C) at +0x2C when there is one (+0x2C left as it was otherwise) and its
    // health (0x10255200(0)) at +0x14
    AI_Spawner_Template* s = spawner(instance);
    const auto stock = methodStockOut(p);
    if (stock.empty()) return 0;
    stockWordSet(stock, 0x14, 0);
    stockWordSet(stock, 0x28, 0);
    OBJ* o = s ? s->zombieObject() : nullptr;
    if (!o) return 0;
    stockObjectSet(stock, 0x28, o);
    if (Actor* a = instanceOf<Actor>(o)) {
        if (Puppet* puppet = a->puppet() ? a->puppet()->puppetOfKind(0) : nullptr)
            stockObjectSet(stock, 0x2c, puppet->object);
        const f32 health = a->healthOf(false);
        u32 bits = 0;
        std::memcpy(&bits, &health, 4);
        stockWordSet(stock, 0x14, bits);
    }

    return 0;
}

i32 zombieHealthRatio(ai::Model* instance, const reflx::MethodParams* p) {
    // Test_ZombieHealthRatio (0x1023C5A0 -> 0x1023DA30) {m_HealthRatio}: the SCR stock's word 1, else the
    // trigger's struct (0x1023C020); 0 without parameters
    AI_Spawner_Template* s = spawner(instance);
    if (!s) return 0;
    if (const auto stock = methodStock(p); !stock.empty())
        return s->zombieHealthAtMost(i32(stockWord(stock, 4))) ? 1 : 0;
    const reflx::View* v = methodParams(p);

    return v && s->zombieHealthAtMost(v->i32Field("m_HealthRatio").value_or(0)) ? 1 : 0;
}

i32 doHeadShot(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_DoHeadShot (0x1023C3C0 -> 0x1023CAE0): 1 whether or not there was a zombie to hit
    if (AI_Spawner_Template* s = spawner(instance)) s->headShot();
    return 1;
}

i32 removeZombie(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_RemoveSpawnedZombie (0x1023C420 -> 0x1023CCF0)
    AI_Spawner_Template* s = spawner(instance);
    return s && s->zombieRemove() ? 1 : 0;
}

i32 wakeUpSleeper(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_WakeUpSleeper (0x1023C480 -> 0x1023CDF0)
    AI_Spawner_Template* s = spawner(instance);
    return s && s->sleeperWake() ? 1 : 0;
}

i32 playAnimation(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_PlayAnimation (0x1023C3F0 -> 0x1023CC20) {m_Anim}: 1
    AI_Spawner_Template* s = spawner(instance);
    const reflx::View* v = methodParams(p);
    if (!s || !v) return 0;
    s->animationPlay(v->i32Field("m_Anim").value_or(0));

    return 1;
}

i32 forceScream(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_Screamer_ForceScream (0x1023C450 -> 0x1023CD30)
    AI_Spawner_Template* s = spawner(instance);
    return s && s->screamForce() ? 1 : 0;
}

// The registration's order (0x1023DEF0), of the mirrored ones
reflx::Method g_methods[] = {
    {"Test_JammerDeathIsFinsihed", 0, 0, &jammerDeathIsFinished},
    {"Test_JammerHasBeenScanned", 0, 0, &jammerHasBeenScanned},  // 0x1023C510
    {"Test_ZombieScanState", 0, 0, &zombieScanState},            // 0x1023C5D0
    {"Test_ZombieHealthRatio", 0, 0, &zombieHealthRatio},        // 0x1023C5A0
    {"Test_SpawnerTemplateStatusGet", 0, 0, &statusGet},
    {"Test_ZombieHasTarget", 0, 0, &hasTarget},
    {"Exec_RemoveSpawnedZombie", 0, 0, &removeZombie},
    {"Exec_ChangeZombiPerception", 0, 0, &changePerception},
    {"Exec_WakeUpSleeper", 0, 0, &wakeUpSleeper},
    {"Exec_ZombieInfoGet", 0, 0, &zombieInfoGet},
    {"Exec_DoHeadShot", 0, 0, &doHeadShot},                      // 0x1023C3C0
    {"Exec_PlayAnimation", 0, 0, &playAnimation},
    {"Exec_Screamer_ForceScream", 0, 0, &forceScream},
};
}  // namespace

void AI_Spawner_Template::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

ZombiTunning ZombiTunning::read(const reflx::View& v) {
    // registration 0x1023EBD0's fields (the class defaults' values when the instance hasn't any)
    ZombiTunning t;
    t.speedCategory = v.i32Field("m_SpeedCategory").value_or(0);
    t.radarJammer = v.i32Field("m_RadarJammer_Enabled").value_or(0) != 0;
    t.jammerType = v.i32Field("m_JammerType").value_or(3);
    t.jamRadius = v.f32Field("m_JamRadius").value_or(0.0f);
    for (size_t i = 0, n = v.arraySize("m_JammerTeleportPoints"); i < n; i++)
        if (auto k = v.keyElement("m_JammerTeleportPoints", i)) t.jammerTeleportPoints.push_back(*k);
    t.jammerNeedBooh = v.boolField("m_Jammer_NeedBooh").value_or(false);
    t.sleeperWakeDistance = v.f32Field("m_sleeper_distance_reveil").value_or(0.0f);
    t.roamingRadius = v.f32Field("m_RoamingRadius").value_or(0.0f);
    t.stance = v.i32Field("Stance").value_or(0);
    t.animation = v.i32Field("Animation").value_or(-1);
    t.ragdoll = v.boolField("m_Ragdoll").value_or(false);
    t.scriptedPhase = v.i32Field("m_ScriptedPhase").value_or(0);

    for (size_t i = 0, n = v.arraySize("m_SciptedPhasesList"); i < n; i++) {
        const reflx::View phase = v.element("m_SciptedPhasesList", i);
        ScriptedPhase p;
        p.destination = phase.keyField("m_Move_DestObj").value_or(0);
        p.stance = phase.i32Field("m_stance").value_or(-1);
        p.animation = phase.i32Field("m_Wait_Anim").value_or(-1);
        p.checkAtDestination = phase.boolField("m_Trigger_CheckAtDestination").value_or(false);
        p.trigger = ai::Trigger(phase.structField("m_Trigger_ToCheck"));
        p.cutAnimOnHit = phase.boolField("m_Phase_CutAnimOnHit").value_or(false);
        p.ragdoll = phase.boolField("m_Ragdoll").value_or(false);
        t.scriptedPhases.push_back(std::move(p));
    }

    t.scriptedPhaseMode = v.i32Field("m_ScriptedPhaseMode").value_or(0);
    t.omniscient = v.i32Field("Omniscient").value_or(0);
    t.perceptionCapacity = v.u32Field("m_PerceptionCapacity").value_or(0);
    t.stimulusVision = v.boolField("m_Stimulus_vision").value_or(true);
    t.stimulusAudition = v.boolField("m_Stimulus_Audition").value_or(true);
    t.stimulusSmell = v.boolField("m_Stimulus_Smell").value_or(true);
    t.stimulusFlashLight = v.boolField("m_Stimulus_FlashLight").value_or(true);
    t.stimulusLastKnown = v.boolField("m_Stimulus_LastKnownPosition").value_or(true);
    t.spitter = v.i32Field("m_Spitter").value_or(0) != 0;
    t.explosif = v.i32Field("m_Explosif").value_or(0) != 0;
    t.tank = v.i32Field("m_Tank").value_or(0) != 0;
    t.weakPoint = v.i32Field("m_WeakPoint").value_or(0);
    t.armored = v.i32Field("m_Armored").value_or(0) != 0;
    t.armoredWithHelmet = v.boolField("m_Armored_WithHelmet").value_or(true);
    t.evolved = v.i32Field("m_Evolved").value_or(0) != 0;
    t.superZombie = v.i32Field("m_SuperZombie").value_or(0) != 0;
    t.stuckZombie = v.i32Field("m_StuckZombie").value_or(0) != 0;
    t.stuckType = v.i32Field("m_StuckZombie_Type").value_or(0);
    t.screamer = v.i32Field("m_Screamer").value_or(0) != 0;

    for (size_t i = 0, n = v.arraySize("m_ScreamerListToSpawn"); i < n; i++)
        if (auto k = v.keyElement("m_ScreamerListToSpawn", i)) t.screamerList.push_back(*k);
    t.screamerMax = v.u32Field("m_Screamer_MaxNbZombie").value_or(6);
    t.doctor = v.boolField("m_bIsDoctor").value_or(false);
    t.constraint = v.keyField("m_Constraint").value_or(0);
    t.constraintLength = v.f32Field("m_ConstraintLength").value_or(1.0f);
    t.ignoreSecto = v.boolField("m_IgnoreSecto").value_or(false);
    t.keepCadaver = v.boolField("m_KeepCadaver").value_or(false);
    t.door = v.keyField("m_Door").value_or(0);
    t.zombiActor = v.keyField("m_ZombiActor").value_or(0);
    t.zombieType = v.i32Field("m_ZombieType").value_or(0);
    t.outfit = v.structField("m_Template").i32Field("m_value").value_or(0);
    for (size_t i = 0, n = v.arraySize("m_FamilySet"); i < n; i++)
        if (auto f = v.keyElement("m_FamilySet", i)) t.familySet.push_back(i32(*f));
    t.specialType = v.i32Field("m_ZombieSpecialType").value_or(4);
    t.itemPolicy = v.i32Field("m_ItemPolicy").value_or(0);
    for (size_t i = 0, n = v.arraySize("m_Items"); i < n; i++) {
        const reflx::View e = v.element("m_Items", i);
        t.items.push_back({e.i32Field("m_Type").value_or(0), e.i32Field("m_Quantity").value_or(0)});
    }

    t.virucidePolicy = v.i32Field("m_VirucidePolicy").value_or(0);
    t.removeFromMusicSystem = v.boolField("m_removeFromMusicSystem").value_or(false);
    t.offset = v.vec3Field("m_Offset").value_or(Gear::Vec3{});
    return t;
}

}  // namespace Rabbids
