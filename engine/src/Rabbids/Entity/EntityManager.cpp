// rabbids::EntityManager (source, see EntityManager.h): the entities' spawns. A request asks for an entity (or copies
// of it) to be made ready; each update of the manager makes only as many as a small budget allows, runs the requests'
// callbacks on the ready entities, and destroys the objects of the destroy list. The AI manager runs it before every
// object (docs/gpe/doors.md 3, docs/gameplay/zombies.md 3.2). The file only kept its name (no Was line).
#include "Rabbids/Entity/EntityManager.h"

#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Managers/ai_manager.h"

namespace Rabbids {

namespace {

// The update's budget (0x102A71F0): 5 per update; making an entity costs 2, each callback 1.
constexpr i32 kUpdateBudget = 5;
constexpr i32 kMakeEntityCost = 2;

// [I] OBJ_MDFGet's type for the entity's first AI instance (index 0), named by what the copy's lookup does with it
// (0x102A6A60: "OBJ_MDFGet 0x45, 0", ai::EngineInterface vt+0x2C).
constexpr i32 kEntityAiMdfType = 0x45;

}  // namespace

EntityManager::EntityManager(const reflx::View&) {}

EntityManager::~EntityManager() {
    // 0x102A67C0: the same request/list cleanup as reset, then unlink the manager.
    reset();
    if (AIManager* aiManager = AIManager::instance(); aiManager && aiManager->entities() == this)
        aiManager->entitiesSet(nullptr);
}

void EntityManager::reset() {
    // 0x102A7B30, vtable 0x1034A4D8 +0x10: free requests, clear +0x34/+0x38,
    // clear the entity map through 0x102A77B0, and empty the destruction list (+0x64).
    for (Request* request : requests_) delete request;
    requests_.clear();
    map_.clear();

    for (Request* request : abandoned_) delete request;
    abandoned_.clear();
    destroy_.clear();
}

void EntityManager::init() {
    // vt+0x0C (0x102A77A0)
    if (AIManager* aiManager = AIManager::instance()) aiManager->entitiesSet(this);
}

EntityManager* EntityManager::instance() {
    const AIManager* aiManager = AIManager::instance();

    return aiManager ? aiManager->entities() : nullptr;
}

void EntityManager::request(Entity* entity, bool duplicate, u32 count, ai::Model* owner, Callback callback, i32 param,
                            bool priority) {
    // 0x102A6B70
    Request* newRequest = new Request;
    newRequest->entity = entity;
    newRequest->duplicate = duplicate;
    newRequest->priority = priority;
    newRequest->count = count;
    newRequest->owner = owner;
    newRequest->fn = callback;
    newRequest->param = param;

    if (newRequest->priority) {
        // before the first request whose priority is lower (0x102A6460 at that node)
        auto position = requests_.begin();
        while (position != requests_.end() && u32(newRequest->priority) <= u32((*position)->priority)) ++position;
        requests_.insert(position, newRequest);

        return;
    }

    requests_.push_back(newRequest);
}

bool EntityManager::cancel(ai::Model* owner, Callback callback) {
    // 0x102A6940
    bool found = false;
    for (auto position = requests_.begin(); position != requests_.end();) {
        Request* request = *position;
        if (request->owner != owner || request->fn != callback) {
            ++position;
            continue;
        }

        for (Entity* readyEntity : request->ready) destroyAdd(readyEntity);

        delete request;
        position = requests_.erase(position);
        found = true;
    }

    return found;
}

void EntityManager::entityRemove(Entity* entity) {
    // 0x102A6EC0: the first request whose entity it is
    for (auto position = requests_.begin(); position != requests_.end(); ++position) {
        if ((*position)->entity != entity) continue;

        abandoned_.push_back(*position);
        requests_.erase(position);
        break;
    }

    // (0x102A7A80, 0x102A7910) the map's entry, then the destroy list's
    map_.erase(entity);
    std::erase(destroy_, entity);
}

void EntityManager::destroyAdd(Entity* entity) {
    // 0x102A7010: once; its vt+0x54(apply 0, render 0)
    if (!entity) return;

    for (Entity* queued : destroy_)
        if (queued == entity) return;

    destroy_.push_back(entity);
    entity->controlSet(false, false);
}

Entity* EntityManager::make(Request& pendingRequest) {
    // 0x102A6A60. (0x102D5830, the network's host test, passes without a network.)
    Entity* made = nullptr;
    if (!pendingRequest.duplicate) {
        if (map_.count(pendingRequest.entity)) {
            pendingRequest.count--;  // another request has it: this one won't make it
            return nullptr;
        }

        made = pendingRequest.entity;
    } else {
        // the entity's object copied (OBJ_Duplicate), its first AI's instance (OBJ_MDFGet 0x45, 0;
        // ai::EngineInterface vt+0x2C)
        const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
        OBJ* copiedObject = aiFunctions.OBJ_Duplicate(pendingRequest.entity->object);
        MDF* aiInstance = copiedObject ? aiFunctions.OBJ_MDFGet(copiedObject, kEntityAiMdfType, 0) : nullptr;

        made = aiInstance ? dynamic_cast<Entity*>(g_ai_EngineInterface->modelGet(aiInstance)) : nullptr;
        if (!made) {
            pendingRequest.count--;
            return nullptr;
        }
    }

    pendingRequest.created++;
    map_[made] = &pendingRequest;

    return made;
}

void EntityManager::readyNotice(Entity* readyEntity) {
    // 0x102A6F70 (an entity whose +0x18 says it isn't ready: none here)
    auto owningRequest = map_.find(readyEntity);
    if (owningRequest != map_.end()) owningRequest->second->ready.push_back(readyEntity);
}

u32 EntityManager::callbacksRun(Request& pendingRequest) {
    // 0x102A7310: for each ready entity its object reference into +0x198 (not kept here), the
    // callback when its function pointer is nonzero (0x102A68F0), the request's done count, the entity out of the map
    const std::vector<Entity*> readyEntities = std::move(pendingRequest.ready);
    pendingRequest.ready.clear();

    for (Entity* readyEntity : readyEntities) {
        if (pendingRequest.fn)
            pendingRequest.fn(pendingRequest.owner, pendingRequest.entity, readyEntity, pendingRequest.param);

        pendingRequest.done++;
        map_.erase(readyEntity);
    }

    return u32(readyEntities.size());
}

void EntityManager::managerUpdate(f32) {
    // 0x102A7180
    lock_ = false;

    // 0x102A71F0: a budget of 5 per update; making an entity costs 2, each callback 1. A request
    // with nothing ready makes its next entity (then visits it again at once: its callback runs in
    // the same update when the budget allows); one with ready entities runs their callbacks, and
    // goes once its count is done.
    i32 budget = kUpdateBudget;

    auto position = requests_.begin();
    while (position != requests_.end()) {
        if (budget < 1) break;

        Request& pendingRequest = **position;
        auto next = position;
        if (pendingRequest.ready.empty()) {
            if (pendingRequest.created < pendingRequest.count) {
                if (Entity* made = make(pendingRequest)) {
                    budget -= kMakeEntityCost;
                    readyNotice(made);
                }
            } else {
                ++next;
            }
        } else {
            budget -= i32(callbacksRun(pendingRequest));
            if (pendingRequest.count <= pendingRequest.done) {
                delete *position;
                next = requests_.erase(position);
            }
        }

        position = next;
    }

    // 0x102A71A0: the destroy list's objects destroyed (OBJ_DestroyRequest)
    for (Entity* doomed : destroy_) g_AIFunctionTable->OBJ_DestroyRequest(doomed->object);

    destroy_.clear();
}

}  // namespace Rabbids
