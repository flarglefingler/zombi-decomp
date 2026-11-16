#include "Rabbids/Zombies/Spawning/ai_spawner_template.h"

#include "Abi/slib_ai.h"
#include "Abi/snk_interface.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Managers/characters_cycling_manager.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Managers/entity_manager.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Puppet/puppet.h"
#include "Rabbids/Library/tuning.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"

namespace rabbids {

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
    core::Vec3 sight = horde_ ? core::Vec3{1, 0, 0} : object->sightGet();
    core::Vec3 pos = horde_ ? entity->object->posGet() : object->posGet();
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

}  // namespace rabbids
