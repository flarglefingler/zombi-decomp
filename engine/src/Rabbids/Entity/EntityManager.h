#pragma once

#include <list>
#include <map>
#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::EntityManager (Mng_Entity.obj in _kit_interne; hash 0x39E4BC21, size 0x70,
// registration 0x102A7C00, constructor 0x102A65F0, vtable 0x1034A4D8): the entities' spawns. An
// entity (or a copy of one) is "made ready" through a request and a callback runs on it on the
// manager's next update, which the AI manager runs before every object (its +0x58, second in its
// order): the doors' and the zombies' spawns go through it (docs/gpe/doors.md 3, docs/gameplay/
// zombies.md 3.2). It also holds the one-spawn-per-frame lock the spawners test (+0x30) and a list of
// objects to destroy (+0x60).
namespace Rabbids {

class Entity;

class EntityManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::EntityManager";

    // A request's callback (the owner's member function in the DLL, called as owner->fn(model,
    // ready, param)): the entity asked for and the entity made ready (itself, or its copy)
    using Callback = void (*)(ai::Model* owner, Entity* model, Entity* ready, i32 param);

    explicit EntityManager(const reflx::View& values);
    ~EntityManager() override;

    // vt+0x0C (0x102A77A0): the AI manager's +0x58
    void init() override;

    // vt+0x10 (0x102A7B30): world reinit discards pending requests and destruction entries.
    void reset() override;

    // [I] Through the AI manager's +0x58 (the gamecode's way); null without one
    static EntityManager* instance();

    // 0x102A6B70: a request (0x40 bytes): `entity` itself (0x102A70E0: `duplicate` false) or `count`
    // copies of it (0x102A70A0) made ready, and `fn` called on `owner` for each on the update that
    // makes it; queued at the end, or with `priority` before the first request without one
    void request(Entity* entity, bool duplicate, u32 count, ai::Model* owner, Callback callback, i32 param,
                 bool priority);

    // 0x102A6940: the requests of that owner and callback dropped (their ready entities' objects
    // into the destroy list); whether there was one
    bool cancel(ai::Model* owner, Callback callback);

    // 0x102A6EC0, from the entity's destructor (0x1025B0A0): the first request that asks for this entity itself
    // dropped from the list, the entity out of the map of the entities being made, and out of the destroy list.
    // The original frees only the request's list node; its other ready entities stay in the map under it
    void entityRemove(Entity* entity);

    // 0x102A7010: an entity's object queued for destruction at the next update (its vt+0x54 with
    // apply and render off)
    void destroyAdd(Entity* entity);

    // vt+0x4C (0x102A7180): the lock cleared (+0x30), the requests (0x102A71F0), the destroy list
    // (0x102A71A0)
    void managerUpdate(f32 dt);

    // 0x102A6EB0's negation: requests are pending (the list's size, +0x38)
    bool busy() const { return !requests_.empty(); }

    // +0x30: a spawner spawned this frame (rabbids::AI_Spawner_Template, 0x1023DCB0)
    bool locked() const { return lock_; }
    void lock() { lock_ = true; }

private:
    struct Request {
        Entity* entity = nullptr;      // [0]
        bool duplicate = false;        // [1]
        bool priority = false;         // [2]
        u32 count = 0;                 // [3]
        ai::Model* owner = nullptr;    // [4]
        Callback fn = nullptr;         // [6]
        i32 param = 0;                 // [8]
        u32 created = 0;               // [9] +0x24
        std::vector<Entity*> ready;    // [0xB..0xD] +0x2C
        u32 done = 0;                  // [0xE] +0x38
    };

    // 0x102A6A60: the request's entity (itself, unless another request has it already: then none
    // and the count one less) or a copy of it (OBJ_Duplicate and its AI's instance), kept in the
    // map (+0x3C) under its request; null when none
    Entity* make(Request& pendingRequest);

    // the entity's ready notice (its second vtable's +4, 0x1025CC40 -> 0x102A6F70): onto its
    // request's ready list
    void readyNotice(Entity* readyEntity);

    // 0x102A7310: the callback on each ready entity, then out of the map; how many
    u32 callbacksRun(Request& pendingRequest);

    bool lock_ = false;                      // +0x30
    std::list<Request*> requests_;           // +0x34
    std::map<Entity*, Request*> map_;        // +0x3C
    std::vector<Entity*> destroy_;           // +0x60

    // The requests entityRemove took out of the list: their node alone is freed in the original, which leaves the
    // request under the map's entries; kept here until the reset
    std::vector<Request*> abandoned_;
};

}  // namespace Rabbids
