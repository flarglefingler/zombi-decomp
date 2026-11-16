#include "Rabbids/Entity/entity.h"

#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Puppet.h"

namespace Rabbids {

Entity::Entity(const reflx::View& values, const char*) {
    // 0x1025AEA0 (m_circleSelectionScale and m_NetPosition aren't read by what's mirrored)
    m_aiPuppetObject = values.keyField("m_aiPuppetObject").value_or(0);
    m_type = values.i32Field("m_type").value_or(-1);
}

Entity::~Entity() {
    // 0x1025B0A0: (the puppet's actor cleared, 0x10274B00(0), and the modifier's world callbacks taken out,
    // vt+0x58: the callers of the destroy path do both before the instance goes) the entity manager (the
    // AI manager's +0x58), when there is one, drops the entity from its requests and lists (0x102A6EC0)
    if (EntityManager* manager = EntityManager::instance()) manager->entityRemove(this);
}

void Entity::reset() {
    // 0x1025CE00: BeforeDestroy_CB hooked on the AI modifier with 0xEFFFF (0x1000B280), then
    // ApplyOff_CB with 0x15FFFF
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroyRequested, modifier, &callbackBeforeDestroy);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);
    if (active_) {
        active_ = false;
        deactivated();  // vt+0xBC
    }

    followMode_ = 0;               // vt+0xD4 (0x1006D420)
    puppet_ = nullptr;             // +0xBC
    handle_ = {};                  // +0x198 / +0x19C: the null handle (DAT_1035AD88 / 8C)
    const i64 r = rank();  // vt+0xC4
    g_AIFunctionTable->OBJ_ApplyRankSet(object, r);
    g_AIFunctionTable->OBJ_RenderRankSet(object, r);
}

void Entity::init() {
    // 0x1025CAA0: the puppet from m_aiPuppetObject (0x1025BB10; the doors have none, and the zombie
    // actor's, 8AD00A0B in Zombie_Actor.reflx, isn't in the data: the spawn links the zombie's
    // puppet after, 0x1025C7C0; the weapons' are their first-person puppets)
    puppetFromTemplate();
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.OBJ_IsApply(object) != 0) {
        // Out of the world until it's spawned: not applied, rendered unless it's a copy (vt+0x54)
        controlSet(false, ai.OBJ_IsDuplicated(object) == 0);

        // The entity manager (the AI manager's +0x58, rabbids::EntityManager) queues its spawn
        // (0x102A70E0: itself, once, with the callback 0x1025C2F0), which places it where it is,
        // applied and rendered, on the manager's next update. (Without a manager, or on a network's
        // client, 0x102D5830: none.)
        if (EntityManager* m = EntityManager::instance()) m->request(this, false, 1, this, &spawnCallback, 0, false);
    }

    sounds_.init(object);  // +0x78 (0x10039B30)
}

void Entity::puppetFromTemplate() {
    // 0x1025BB10: the template's rabbids::Puppet (0x10140E70: the object's first AI instance of
    // class 0x83535F61)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Puppet* fromTemplate = nullptr;
    OBJ* model = m_aiPuppetObject ? g_ai_EngineInterface->objectGet(m_aiPuppetObject) : nullptr;

    if (model) fromTemplate = instanceOf<Puppet>(model);
    const bool copy = !(ai.OBJ_IsDuplicated(object) == 0 && handle_.ref == nullptr && handle_.entity == nullptr);

    // [I] A template the engine reads on demand (a kit world's object, as the weapons' puppets in
    // _kit_PC_weapons: the kit worlds aren't loaded, docs/deviations.md T10) has no instance of its
    // class: for a copy, the copy's instance tells whether it's a puppet (docs/deviations.md T37)
    Puppet* p = nullptr;
    if (!fromTemplate && copy && model) {
        p = instanceOf<Puppet>(ai.OBJ_Duplicate(model));
        if (!p) m_aiPuppetObject = 0;
    } else {
        if (!fromTemplate) m_aiPuppetObject = 0;  // (the reference released)
        if (fromTemplate) {
            if (!copy) {
                // The level's own entity: the template's puppet itself, unless another entity has it
                p = fromTemplate;
                if (p->entity() && p->entity() != this) p = nullptr;
            } else {
                // A copy: a copy of the template's object
                p = instanceOf<Puppet>(ai.OBJ_Duplicate(model));
            }
        }
    }

    Puppet* old = puppet_;
    if (old) old->setActor(nullptr);  // 0x10274B00(0)
    puppet_ = p;
    if (p) p->setActor(this);

    // vt+0xC8 with the old one (0x1025C2D0 -> vt+0xA0, the puppet's vt+0x150; the actors'
    // 0x10255460, Callback_Paf)
    puppetChanged(old);
}

EntityHandle Entity::handle() {
    // 0x10259B20: made the first time (0x102A7070: the entity manager keeps the object's
    // reference with the entity)
    if (!handle_.ref && !handle_.entity) handle_ = {g_AIFunctionTable->OBJ_ObjRefGet(object), this};
    return handle_;
}

void Entity::spawnCallback(ai::Model* owner, Entity*, Entity*, i32) {
    // 0x1025C2F0: the object's position and sight (vt+0x18, +0x2C), then (no network replica, +0x18)
    // vt+0x58 with apply and render
    Entity& e = *static_cast<Entity*>(owner);
    e.spawn(e.object->posGet(), e.object->sightGet(), true, true);
}

void Entity::start() {
    // 0x1025CA20: AfterPhysics_CB on the world's event 1 (0x1000B220, list 0); with a puppet, in
    // follow mode 2 the entity takes the puppet's position, sight and banking, and in the others
    // but 3 the puppet is placed at the entity (vt+0xB0(1, 0, 1))
    afterPhysicsHook();
    if (!puppet_) return;
    if (followMode_ == 2) {
        const Gear::Vec3 p = puppet_->object->posGet();
        object->posSet(&p);
        const Gear::Vec3 banking = puppet_->object->bankingGet(), sight = puppet_->object->sightGet();
        object->sightBankingSet(&sight, &banking);
    } else if (followMode_ != 3) {
        puppetPlace(true, false, true);
    }
}

void Entity::update(f32 dt) {
    // 0x10251910
    update1(dt);
    update2(dt);
    update3(dt);
}

void Entity::entityUpdate(f32) {
    // 0x1025B790. 0x1025B980: active while the object and the AI modifier apply; a change calls
    // vt+0xB8 / vt+0xBC (nothing for the doors), then reset the move command (0x10259F00).
    // In follow mode 0, resynchronise a puppet more than 0.5 m from its entity (vt+0xB0).
    activeUpdate();
    command_.reset();

    if (puppet_ && followMode_ == 0) {
        const Gear::Vec3 delta = object->posGet() - puppet_->object->posGet();
        if (Gear::dot(delta, delta) > 0.25f) puppetPlace(true, false, true);
    }
}

void Entity::activeUpdate() {
    // 0x1025B980
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const bool a = ai.OBJ_IsApply(object) != 0 && ai.MDF_IsApply(modifier) != 0;
    if (active_ == a) return;
    active_ = a;
    if (a)
        activated();
    else
        deactivated();
}

void Entity::puppetSet(Puppet* puppet) {
    // 0x1025C7C0 / 0x1025C780: the old one's actor cleared, the new one's set, vt+0xC8 with the old
    if (!puppet) return;
    Puppet* old = puppet_;
    if (old) old->setActor(nullptr);
    puppet_ = puppet;
    puppet_->setActor(this);
    puppetChanged(old);
}

void Entity::viewportSet(u32 value, u32 mask) {
    // 0x100574D0
    if (puppet_) puppet_->viewportSet(value, mask);
}

void Entity::controlSet(bool apply, bool render) {
    // 0x1025B820
    g_AIFunctionTable->OBJ_ControlApplySet(object, apply ? 1 : 0);
    g_AIFunctionTable->OBJ_ControlRenderSet(object, render ? 1 : 0);
    if (puppet_) puppet_->controlSet(apply, render);  // vt+0x84
}

void Entity::spawn(Gear::Vec3 position, Gear::Vec3 sight, bool apply, bool render) {
    // 0x1025C850: the banking read first (vt+0x34), the position set (vt+0x1C), the sight and
    // banking set (vt+0x30); the puppet placed at it (vt+0xB0(1, 0, 1)); vt+0x60(1); vt+0x54
    const Gear::Vec3 banking = object->bankingGet();
    object->posSet(&position);
    object->sightBankingSet(&sight, &banking);
    if (puppet_) puppetPlace(true, false, true);
    lookReset(true);
    controlSet(apply, render);
}

void Entity::placeAt(Gear::Vec3 position, Gear::Vec3 sight, Gear::Vec3 banking, bool full, bool still, bool look,
                     bool cut) {
    // 0x1025C8C0
    object->posSet(&position);                  // vt+0x1C
    object->sightBankingSet(&sight, &banking);  // vt+0x30
    if (puppet_) puppetPlace(full, still, cut);    // vt+0xB0
    lookReset(look);                               // vt+0x60
}

void Entity::puppetAt(bool full, bool still, bool cut) {
    // 0x1025C910: a target block (0x100909D0) with the entity's position, sight and banking
    // (vt+0x18, +0x2C, +0x34), the look left (0, 1, 0), the speed and the cruise speed the entity's
    // vt+0x6C (0x100539F0: the puppet's vt+0xAC, +0x264) or 0 when `still`, placed rather than moved
    // with `cut` (+0x51), given to the puppet (vt+0xD8)
    SteeringTarget t;
    t.pos = object->posGet();
    t.dir = object->sightGet();
    t.up = object->bankingGet();
    t.speed = t.cruiseSpeed = still ? 0.0f : speed();
    t.f51 = cut;
    puppet_->place(t);
    lastPuppetPos_ = puppet_->position();  // +0x188
    if (full) puppet_->categorySet(puppet_->categoryDefault());  // vt+0x120(vt+0x124())
}

f32 Entity::speed() const { return puppet_ ? puppet_->animationSpeed() : 0.0f; }

void Entity::afterPhysicsHook() { g_ai_EngineInterface->worldCallbackAdd(modifier, 0, 1, &callbackAfterPhysics); }

void Entity::callbackAfterPhysics(ai::Model* entity) {
    // 0x1025AD50 -> 0x1025B8B0: vt+0xC0 with TIME's dt
    static_cast<Entity*>(entity)->afterPhysics(g_AIFunctionTable->TIME_GetDT());
}

void Entity::afterPhysics(f32 dt) {
    // 0x1025B140. Follow mode (+0x1A4) 2, on a ladder: the puppet's position (vt+0x1C) and its
    // object's sight and banking (vt+0x2C, vt+0x34), exactly.
    if (followMode_ == 2 && puppet_) {
        const Gear::Vec3 p = puppet_->position();
        object->posSet(&p);
        Gear::Mat4 m;
        puppet_->object->matrixGetM44(&m);
        const Gear::Vec3 sight{m.at(0, 1), m.at(1, 1), m.at(2, 1)}, banking{m.at(0, 2), m.at(1, 2), m.at(2, 2)};
        object->sightBankingSet(&sight, &banking);
    }

    // Mode 0: the entity moves by what the puppet moved since the last follow, less the steering's
    // error correction (+0xC0, 0x1027F6C0), and takes the puppet's sight (vt+0xE8 -> its object's
    // vt+0x2C) and banking (vt+0xEC -> vt+0x34).
    if (followMode_ == 0 && puppet_) {
        const Gear::Vec3 p = puppet_->position();
        const Gear::Vec3 c = puppet_->steeringCorrection();
        const Gear::Vec3 d{(p.x - lastPuppetPos_.x) - c.x, (p.y - lastPuppetPos_.y) - c.y,
                           (p.z - lastPuppetPos_.z) - c.z};
        const Gear::Vec3 a = object->posGet();
        const Gear::Vec3 to{a.x + d.x, a.y + d.y, a.z + d.z};

        object->posSet(&to);  // vt+0x1C
        Gear::Mat4 m;
        puppet_->object->matrixGetM44(&m);
        const Gear::Vec3 sight{m.at(0, 1), m.at(1, 1), m.at(2, 1)}, banking{m.at(0, 2), m.at(1, 2), m.at(2, 2)};
        object->sightBankingSet(&sight, &banking);  // vt+0x30
    }

    // (+0x18's check, a network replica's, isn't mirrored: none.) In mode 0 the position is kept at
    // +0x68 (and its sector at +0x64 the first time, 0x1009FB80: not kept), for the AI's perception
    if (followMode_ == 0) position_ = object->posGet();
    if (puppet_) {
        lastPuppetPos_ = puppet_->position();  // +0x188
        puppet_->afterPhysics(dt);             // vt+0x80
    }
}

i32 Entity::playSound(i32 item, SoundInstanceList& list, i32 switchVariable, i32 switchValue, i32 kitRank) {
    // 0x1025C000 -> the puppet's 0x10274DE0
    return puppet_ ? puppet_->playSound(item, list, switchVariable, switchValue, kitRank) : -1;
}

void Entity::playItem(i32 item, i32 kitRank) {
    // 0x1025C040 -> the puppet's 0x10274F20
    if (puppet_) puppet_->playItem(item, kitRank);
}

void Entity::playAfter(i32 next, i32 nextKitRank, i32 item) {
    // 0x1025C060 -> the puppet's 0x10274DB0
    if (puppet_) puppet_->playAfter(next, nextKitRank, item);
}

void Entity::playSoundAt(i32 item, SoundInstanceList& list, OBJ* at, i32 switchVariable, i32 switchValue, i32 kitRank) {
    // 0x1025C020 -> the puppet's 0x10274E90
    if (puppet_) puppet_->playSoundAt(item, list, at, switchVariable, switchValue, kitRank);
}

void Entity::commandResolve() {
    // 0x1025B300: with the follow mode (+0x1A4) 0; 2 (a ladder) pushes nothing, 1 places the
    // puppet at the actor (vt+0xB0(1, 0, 1): no mode-1 user here)
    if (!puppet_ || followMode_ != 0) return;
    CommandContext ctx;
    ctx.maxSpeed = maxSpeed();  // vt+0x64
    Gear::Mat4 m;
    object->matrixGetM44(&m);
    ctx.look = puppet_->look();             // the puppet's vt+0xFC
    ctx.sight = {m.m[4], m.m[5], m.m[6]};   // vt+0x2C
    ctx.position = object->posGet();     // vt+0x18
    ctx.eye = eye();                        // vt+0x5C
    ctx.up = {m.m[8], m.m[9], m.m[10]};     // vt+0x34
    ctx.puppetPos = lastPuppetPos_;         // +0x188
    ctx.i14C = command_.look.type;          // +0x14C: the command's look type, before its resolve
    puppet_->targetSet(entityCommandResolve(command_, ctx));  // vt+0x110
}

void Entity::callbackApplyOff(ai::Model* instance) {
    // 0x1025AD80 -> 0x1025B8E0: active, it is not any more (vt+0xBC: an actor's paf record taken out)
    Entity& e = *static_cast<Entity*>(instance);
    if (!e.active_) return;
    e.active_ = false;
    e.deactivated();
}

void Entity::callbackBeforeDestroy(ai::Model* instance) {
    // 0x1025B930
    Entity& e = *static_cast<Entity*>(instance);
    g_ai_EngineInterface->worldCallbacksRemove(e.modifier);  // vt+0x58 (0x6059A0)
    e.controlSet(false, false);                                  // vt+0x54
    e.teardown();                                                // vt+0xB4
}

void Entity::puppetRelease() {
    // 0x1025C270
    if (!puppet_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // 0x100717C0, 0x1027AF40
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(puppet_->object)) shapes->release();
    puppet_->stop();            // vt+0x68
    puppet_->setActor(nullptr);  // 0x10274B00(0)
    ai.OBJ_DestroyRequest(puppet_->object);
    puppet_ = nullptr;
}

}  // namespace Rabbids
