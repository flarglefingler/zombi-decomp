#include "rabbids/managers/entity_manager.h"

#include "rabbids/managers/ai_manager.h"
#include "rabbids/entity/entity.h"
#include "rabbids/interfaces.h"

namespace rabbids {

EntityManager::EntityManager(const reflx::View&) {}

EntityManager::~EntityManager() {
    // 0x102A67C0: the same request/list cleanup as reset, then unlink the manager.
    zd_Reset();
    if (AIManager* m = AIManager::instance(); m && m->entities() == this) m->entitiesSet(nullptr);
}

void EntityManager::zd_Reset() {
    // 0x102A7B30, vtable 0x1034A4D8 +0x10: free requests, clear +0x34/+0x38,
    // clear the entity map through 0x102A77B0, and empty the destruction list (+0x64).
    for (Request* r : requests_) delete r;
    requests_.clear();
    map_.clear();
    for (Request* r : abandoned_) delete r;
    abandoned_.clear();
    destroy_.clear();
}

void EntityManager::zd_Init() {
    // vt+0x0C (0x102A77A0)
    if (AIManager* m = AIManager::instance()) m->entitiesSet(this);
}

EntityManager* EntityManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->entities() : nullptr;
}

void EntityManager::request(Entity* entity, bool duplicate, u32 count, ai::Model* owner, Callback fn, i32 param,
                            bool priority) {
    // 0x102A6B70
    Request* r = new Request;
    r->entity = entity;
    r->duplicate = duplicate;
    r->priority = priority;
    r->count = count;
    r->owner = owner;
    r->fn = fn;
    r->param = param;
    if (r->priority) {
        // before the first request whose priority is lower (0x102A6460 at that node)
        auto it = requests_.begin();
        while (it != requests_.end() && u32(r->priority) <= u32((*it)->priority)) ++it;
        requests_.insert(it, r);

        return;
    }

    requests_.push_back(r);
}

bool EntityManager::cancel(ai::Model* owner, Callback fn) {
    // 0x102A6940
    bool found = false;
    for (auto it = requests_.begin(); it != requests_.end();) {
        Request* r = *it;
        if (r->owner != owner || r->fn != fn) {
            ++it;
            continue;
        }

        for (Entity* e : r->ready) destroyAdd(e);
        delete r;
        it = requests_.erase(it);
        found = true;
    }

    return found;
}

void EntityManager::entityRemove(Entity* entity) {
    // 0x102A6EC0: the first request whose entity it is
    for (auto it = requests_.begin(); it != requests_.end(); ++it) {
        if ((*it)->entity != entity) continue;
        abandoned_.push_back(*it);
        requests_.erase(it);
        break;
    }

    // (0x102A7A80, 0x102A7910) the map's entry, then the destroy list's
    map_.erase(entity);
    std::erase(destroy_, entity);
}

void EntityManager::destroyAdd(Entity* entity) {
    // 0x102A7010: once; its vt+0x54(apply 0, render 0)
    if (!entity) return;
    for (Entity* e : destroy_)
        if (e == entity) return;
    destroy_.push_back(entity);
    entity->controlSet(false, false);
}

Entity* EntityManager::make(Request& r) {
    // 0x102A6A60. (0x102D5830, the network's host test, passes without a network.)
    Entity* e = nullptr;
    if (!r.duplicate) {
        if (map_.count(r.entity)) {
            r.count--;  // another request has it: this one won't make it
            return nullptr;
        }

        e = r.entity;
    } else {
        // the entity's object copied (OBJ_Duplicate), its first AI's instance (OBJ_MDFGet 0x45, 0;
        // ai::EngineInterface vt+0x2C)
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        zd_OBJ* o = ai.OBJ_Duplicate(r.entity->object);
        zd_MDF* m = o ? ai.OBJ_MDFGet(o, 0x45, 0) : nullptr;

        e = m ? dynamic_cast<Entity*>(g_ai_EngineInterface->zd_ModelGet(m)) : nullptr;
        if (!e) {
            r.count--;
            return nullptr;
        }
    }

    r.created++;
    map_[e] = &r;
    return e;
}

void EntityManager::readyNotice(Entity* e) {
    // 0x102A6F70 (an entity whose +0x18 says it isn't ready: none here)
    auto it = map_.find(e);
    if (it != map_.end()) it->second->ready.push_back(e);
}

u32 EntityManager::callbacksRun(Request& r) {
    // 0x102A7310: for each ready entity its object reference into +0x198 (not kept here), the
    // callback when its function pointer is nonzero (0x102A68F0), the request's done count, the entity out of the map
    const std::vector<Entity*> ready = std::move(r.ready);
    r.ready.clear();
    for (Entity* e : ready) {
        if (r.fn) r.fn(r.owner, r.entity, e, r.param);
        r.done++;
        map_.erase(e);
    }

    return u32(ready.size());
}

void EntityManager::update(f32) {
    // 0x102A7180
    lock_ = false;

    // 0x102A71F0: a budget of 5 per update; making an entity costs 2, each callback 1. A request
    // with nothing ready makes its next entity (then visits it again at once: its callback runs in
    // the same update when the budget allows); one with ready entities runs their callbacks, and
    // goes once its count is done.
    i32 budget = 5;

    auto it = requests_.begin();
    while (it != requests_.end()) {
        if (budget < 1) break;
        Request& r = **it;
        auto next = it;
        if (r.ready.empty()) {
            if (r.created < r.count) {
                if (Entity* e = make(r)) {
                    budget -= 2;
                    readyNotice(e);
                }
            } else {
                ++next;
            }
        } else {
            budget -= i32(callbacksRun(r));
            if (r.count <= r.done) {
                delete *it;
                next = requests_.erase(it);
            }
        }

        it = next;
    }

    // 0x102A71A0: the destroy list's objects destroyed (OBJ_DestroyRequest)
    for (Entity* e : destroy_) g_AIFunctionTable->OBJ_DestroyRequest(e->object);
    destroy_.clear();
}

}  // namespace rabbids
